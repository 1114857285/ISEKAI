"""AI_NAV_PHYSICS_AI: the GNS model shared by training, export and the HLSL parity case.

Graph: one node per rigid block, a directed edge src -> dst for every pair
closer than RADIUS. Messages are summed at dst. Edges are sorted by dst so
the GPU can read each node's incoming edges as one contiguous range (CSR).

Model (Sanchez-Gonzalez et al. 2020, encode-process-decode):
  node encoder  NODE_IN -> LATENT -> LATENT
  edge encoder  EDGE_IN -> LATENT -> LATENT
  STEPS x { edge += MLP([edge, node[src], node[dst]])
            node += MLP([node, sum of incoming edges]) }
  decoder       LATENT -> LATENT -> 3   (velocity change over one interval)

Every MLP is Linear-ReLU-Linear. Weights are stored row-major W[in][out]
followed by b[out], in LAYOUT order. Res/physics_gns.hlsl reads the same
layout; keep LATENT / STEPS / NODE_IN / EDGE_IN identical there.

AI_NAV_PHYSICS_EXTEND: change the constants here and in the shader together.
"""
import numpy as np

import autograd as ag

NODE_IN = 8
EDGE_IN = 4
LATENT = 32
STEPS = 2
OUT = 3
RADIUS = 4.5          # m
VEL_SCALE = 10.0      # m/s
DV_SCALE = 1.0        # m/s per interval


def _mlp(name, din):
    return [(f'{name}.0', din, LATENT), (f'{name}.1', LATENT, LATENT)]


def _layout():
    layers = _mlp('enc_node', NODE_IN) + _mlp('enc_edge', EDGE_IN)
    for k in range(STEPS):
        layers += _mlp(f'edge{k}', 3 * LATENT) + _mlp(f'node{k}', 2 * LATENT)
    layers += [('dec.0', LATENT, LATENT), ('dec.1', LATENT, OUT)]
    table, offset = [], 0
    for name, din, dout in layers:
        table.append((name, din, dout, offset))
        offset += din * dout + dout
    return table, offset


LAYOUT, WEIGHT_COUNT = _layout()


def node_features(pos, vel, half, mass):
    return np.concatenate([
        vel / VEL_SCALE,
        half,
        (np.log(np.maximum(mass, 1e-3)) / 5.0)[:, None],
        (pos[:, 1:2] / 20.0),
    ], axis=1).astype(np.float32)


def build_graph(pos):
    """Directed edges src -> dst within RADIUS, sorted by dst then src."""
    n = pos.shape[0]
    src_list, dst_list = [], []
    chunk = 1024
    for start in range(0, n, chunk):
        block = pos[start:start + chunk]
        d2 = ((block[:, None, :] - pos[None, :, :]) ** 2).sum(-1)
        dst_local, src = np.nonzero(d2 < RADIUS * RADIUS)
        dst = dst_local + start
        keep = src != dst
        src_list.append(src[keep])
        dst_list.append(dst[keep])
    src = np.concatenate(src_list).astype(np.int64)
    dst = np.concatenate(dst_list).astype(np.int64)
    order = np.lexsort((src, dst))
    return src[order], dst[order]


def edge_features(pos, src, dst):
    rel = (pos[src] - pos[dst]) / RADIUS
    dist = np.linalg.norm(rel, axis=1, keepdims=True)
    return np.concatenate([rel, dist], axis=1).astype(np.float32)


def init_params(seed=0):
    rng = np.random.default_rng(seed)
    params = {}
    for name, din, dout, _ in LAYOUT:
        scale = np.sqrt(2.0 / din)
        params[name + '.w'] = ag.param(rng.normal(0, scale, (din, dout)).astype(np.float32))
        params[name + '.b'] = ag.param(np.zeros(dout, dtype=np.float32))
    # Start the decoder near zero so the first prediction is "no change".
    params['dec.1.w'].v *= 0.01
    return params


def _mlp_ag(p, name, x):
    h = ag.relu(ag.linear(x, p[name + '.0.w'], p[name + '.0.b']))
    return ag.linear(h, p[name + '.1.w'], p[name + '.1.b'])


def forward_ag(p, nodes, edges, src, dst):
    n = nodes.shape[0]
    h = _mlp_ag(p, 'enc_node', ag.const(nodes))
    e = _mlp_ag(p, 'enc_edge', ag.const(edges))
    for k in range(STEPS):
        msg = ag.concat([e, ag.gather(h, src), ag.gather(h, dst)])
        e = ag.add(e, _mlp_ag(p, f'edge{k}', msg))
        agg = ag.segment_sum(e, dst, n)
        h = ag.add(h, _mlp_ag(p, f'node{k}', ag.concat([h, agg])))
    hidden = ag.relu(ag.linear(h, p['dec.0.w'], p['dec.0.b']))
    return ag.linear(hidden, p['dec.1.w'], p['dec.1.b'])


def _mlp_np(w, name, x):
    h = np.maximum(x @ w[name + '.0.w'] + w[name + '.0.b'], 0)
    return h @ w[name + '.1.w'] + w[name + '.1.b']


def forward_np(w, nodes, edges, src, dst):
    """Plain forward pass in the weights' dtype (float32 for the HLSL reference,
    float64 for the gradient check)."""
    n = nodes.shape[0]
    h = _mlp_np(w, 'enc_node', nodes)
    e = _mlp_np(w, 'enc_edge', edges)
    for k in range(STEPS):
        e = e + _mlp_np(w, f'edge{k}', np.concatenate([e, h[src], h[dst]], axis=1))
        agg = np.zeros((n, LATENT), dtype=e.dtype)
        np.add.at(agg, dst, e)
        h = h + _mlp_np(w, f'node{k}', np.concatenate([h, agg], axis=1))
    hidden = np.maximum(h @ w['dec.0.w'] + w['dec.0.b'], 0)
    return hidden @ w['dec.1.w'] + w['dec.1.b']


def to_numpy(params):
    return {k: v.v.astype(np.float32) for k, v in params.items()}


def save_weights(w, path):
    flat = np.zeros(WEIGHT_COUNT, dtype='<f4')
    for name, din, dout, offset in LAYOUT:
        flat[offset:offset + din * dout] = w[name + '.w'].reshape(-1)
        flat[offset + din * dout:offset + din * dout + dout] = w[name + '.b']
    flat.tofile(path)


def load_weights(path):
    flat = np.fromfile(path, dtype='<f4')
    if flat.size != WEIGHT_COUNT:
        raise ValueError(f'{path}: {flat.size} floats, layout needs {WEIGHT_COUNT}')
    w = {}
    for name, din, dout, offset in LAYOUT:
        w[name + '.w'] = flat[offset:offset + din * dout].reshape(din, dout)
        w[name + '.b'] = flat[offset + din * dout:offset + din * dout + dout]
    return w


def save_case(path, nodes, edges, src, dst, expected):
    """GNSCASE1: u32 nodes, u32 edges, f32 nodes*NODE_IN, f32 edges*EDGE_IN,
    u32 src[edges], u32 dst[edges], f32 expected nodes*OUT."""
    with open(path, 'wb') as f:
        f.write(b'GNSCASE1')
        np.array([nodes.shape[0], edges.shape[0]], dtype='<u4').tofile(f)
        nodes.astype('<f4').tofile(f)
        edges.astype('<f4').tofile(f)
        src.astype('<u4').tofile(f)
        dst.astype('<u4').tofile(f)
        expected.astype('<f4').tofile(f)
