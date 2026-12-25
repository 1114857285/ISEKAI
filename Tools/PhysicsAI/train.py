"""AI_NAV_PHYSICS_AI: train the GNS on PHYSTRJ1 trajectories and export it.

  python train.py --data DIR --out DIR [--iters 600] [--gradcheck]

Trains on all but the last .trj file, validates on the last one. Writes:
  gns_weights.bin   float32 weights in gns.LAYOUT order
  gns_case.bin      one validation frame + numpy reference output (HLSL parity)
  metrics.json      validation error against two trivial predictors
"""
import argparse
import glob
import json
import os
import time

import numpy as np

import autograd as ag
import gns
import trj

GRAVITY = 9.80665


def samples(run):
    frames = run['pos'].shape[0]
    for t in range(frames - 1):
        nodes = gns.node_features(run['pos'][t], run['vel'][t], run['half'], run['mass'])
        src, dst = gns.build_graph(run['pos'][t])
        edges = gns.edge_features(run['pos'][t], src, dst)
        target = ((run['vel'][t + 1] - run['vel'][t]) / gns.DV_SCALE).astype(np.float32)
        yield nodes, edges, src, dst, target


def gradcheck():
    rng = np.random.default_rng(3)
    n = 12
    pos = rng.uniform(-3, 3, (n, 3)).astype(np.float32)
    nodes = rng.normal(size=(n, gns.NODE_IN)).astype(np.float32)
    src, dst = gns.build_graph(pos)
    edges = gns.edge_features(pos, src, dst)
    target = rng.normal(size=(n, 3)).astype(np.float32)
    p = gns.init_params(1)
    p['dec.1.w'].v *= 100.0  # undo the near-zero start so gradients are visible
    # Double precision for both sides so finite differences are meaningful.
    for t in p.values():
        t.v = t.v.astype(np.float64)
    nodes, edges, target = nodes.astype(np.float64), edges.astype(np.float64), target.astype(np.float64)
    loss = ag.mse(gns.forward_ag(p, nodes, edges, src, dst), target)
    loss.backward()
    w64 = {k: t.v for k, t in p.items()}
    worst = 0.0
    for name in ('enc_node.0.w', 'edge0.0.w', 'node1.1.b', 'dec.1.w'):
        analytic = p[name].g.copy()
        for _ in range(4):
            idx = tuple(rng.integers(0, s) for s in p[name].v.shape)
            old = float(p[name].v[idx])
            eps = 1e-6
            p[name].v[idx] = old + eps
            up = float(np.mean((gns.forward_np(w64, nodes, edges, src, dst) - target) ** 2))
            p[name].v[idx] = old - eps
            down = float(np.mean((gns.forward_np(w64, nodes, edges, src, dst) - target) ** 2))
            p[name].v[idx] = old
            numeric = (up - down) / (2 * eps)
            denom = max(1e-4, abs(numeric) + abs(analytic[idx]))
            worst = max(worst, abs(numeric - analytic[idx]) / denom)
    print(f'[gradcheck] worst relative error {worst:.2e}')
    return worst < 1e-3


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--data', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--iters', type=int, default=600)
    ap.add_argument('--lr', type=float, default=1e-3)
    ap.add_argument('--gradcheck', action='store_true')
    args = ap.parse_args()
    if args.gradcheck and not gradcheck():
        raise SystemExit('gradient check failed')

    files = sorted(glob.glob(os.path.join(args.data, '*.trj')))
    if len(files) < 2:
        raise SystemExit('need at least two .trj files (train + validation)')
    runs = [trj.load(f) for f in files]
    dt = runs[0]['dt']
    train = [s for r in runs[:-1] for s in samples(r)]
    valid = list(samples(runs[-1]))
    print(f'[train] files={len(files)} train={len(train)} valid={len(valid)} dt={dt:.4f}s weights={gns.WEIGHT_COUNT}')

    params = gns.init_params(0)
    order = sorted(params)
    opt = ag.Adam([params[k] for k in order], lr=args.lr)
    rng = np.random.default_rng(0)
    start = time.time()
    for it in range(1, args.iters + 1):
        nodes, edges, src, dst, target = train[rng.integers(len(train))]
        loss = ag.mse(gns.forward_ag(params, nodes, edges, src, dst), target)
        loss.backward()
        opt.step()
        if it % 100 == 0 or it == 1:
            print(f'[train] iter={it} loss={float(loss.v):.5f} elapsed={time.time() - start:.1f}s')

    w = gns.to_numpy(params)
    gravity = np.array([0.0, -GRAVITY * dt / gns.DV_SCALE, 0.0], dtype=np.float32)
    err_model = err_zero = err_gravity = 0.0
    for nodes, edges, src, dst, target in valid:
        pred = gns.forward_np(w, nodes, edges, src, dst)
        err_model += float(np.mean((pred - target) ** 2))
        err_zero += float(np.mean(target ** 2))
        err_gravity += float(np.mean((gravity - target) ** 2))
    k = max(1, len(valid))
    metrics = {
        'validMseModel': err_model / k, 'validMseNoChange': err_zero / k, 'validMseGravityOnly': err_gravity / k,
        'iters': args.iters, 'weights': gns.WEIGHT_COUNT, 'latent': gns.LATENT, 'steps': gns.STEPS,
        'intervalSeconds': dt, 'trainFiles': [os.path.basename(f) for f in files[:-1]],
        'validFile': os.path.basename(files[-1]),
    }
    print('[train] ' + json.dumps(metrics))

    os.makedirs(args.out, exist_ok=True)
    gns.save_weights(w, os.path.join(args.out, 'gns_weights.bin'))
    nodes, edges, src, dst, _ = valid[len(valid) // 3]
    gns.save_case(os.path.join(args.out, 'gns_case.bin'), nodes, edges, src, dst,
                  gns.forward_np(gns.load_weights(os.path.join(args.out, 'gns_weights.bin')), nodes, edges, src, dst))
    with open(os.path.join(args.out, 'metrics.json'), 'w', encoding='utf-8') as f:
        json.dump(metrics, f, indent=2)


if __name__ == '__main__':
    main()
