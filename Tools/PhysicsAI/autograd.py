"""AI_NAV_PHYSICS_AI: minimal reverse-mode autodiff on numpy.

Only the operations the GNS needs: matmul, bias add, relu, concat,
row gather, segment sum, mean squared error. Used because the workstation
has no PyTorch; swap the training loop for PyTorch later without changing
the model layout or the HLSL.
"""
import numpy as np


class T:
    __slots__ = ('v', 'g', 'parents', 'back')

    def __init__(self, value, parents=(), back=None):
        self.v = value
        self.g = None
        self.parents = parents
        self.back = back

    def backward(self):
        order, seen = [], set()

        def visit(t):
            if id(t) in seen:
                return
            seen.add(id(t))
            for p in t.parents:
                visit(p)
            order.append(t)

        visit(self)
        self.g = np.ones_like(self.v)
        for t in reversed(order):
            if t.back is not None and t.g is not None:
                t.back(t.g)


def _acc(t, g):
    t.g = g if t.g is None else t.g + g


def param(value):
    return T(np.asarray(value, dtype=np.float32))


def const(value):
    return T(np.asarray(value, dtype=np.float32))


def linear(x, w, b):
    out = T(x.v @ w.v + b.v, (x, w, b))

    def back(g):
        _acc(x, g @ w.v.T)
        _acc(w, x.v.T @ g)
        _acc(b, g.sum(axis=0))
    out.back = back
    return out


def relu(x):
    mask = x.v > 0
    out = T(x.v * mask, (x,))
    out.back = lambda g: _acc(x, g * mask)
    return out


def add(a, b):
    out = T(a.v + b.v, (a, b))

    def back(g):
        _acc(a, g)
        _acc(b, g)
    out.back = back
    return out


def concat(parts):
    widths = [p.v.shape[1] for p in parts]
    out = T(np.concatenate([p.v for p in parts], axis=1), tuple(parts))

    def back(g):
        start = 0
        for p, w in zip(parts, widths):
            _acc(p, g[:, start:start + w])
            start += w
    out.back = back
    return out


def gather(x, index):
    out = T(x.v[index], (x,))

    def back(g):
        full = np.zeros_like(x.v)
        np.add.at(full, index, g)
        _acc(x, full)
    out.back = back
    return out


def segment_sum(x, index, count):
    total = np.zeros((count, x.v.shape[1]), dtype=x.v.dtype)
    np.add.at(total, index, x.v)
    out = T(total, (x,))
    out.back = lambda g: _acc(x, g[index])
    return out


def mse(pred, target):
    diff = pred.v - target
    out = T(np.array(np.mean(diff * diff), dtype=np.float32), (pred,))
    out.back = lambda g: _acc(pred, g * 2.0 * diff / diff.size)
    return out


class Adam:
    def __init__(self, params, lr=1e-3, b1=0.9, b2=0.999, eps=1e-8):
        self.p = params
        self.lr, self.b1, self.b2, self.eps = lr, b1, b2, eps
        self.m = [np.zeros_like(p.v) for p in params]
        self.s = [np.zeros_like(p.v) for p in params]
        self.t = 0

    def step(self):
        self.t += 1
        for i, p in enumerate(self.p):
            if p.g is None:
                continue
            self.m[i] = self.b1 * self.m[i] + (1 - self.b1) * p.g
            self.s[i] = self.b2 * self.s[i] + (1 - self.b2) * p.g * p.g
            mh = self.m[i] / (1 - self.b1 ** self.t)
            sh = self.s[i] / (1 - self.b2 ** self.t)
            p.v -= self.lr * mh / (np.sqrt(sh) + self.eps)
            p.g = None
