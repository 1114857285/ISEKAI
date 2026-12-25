"""AI_NAV_FRACTURE_FORESEE: teaches the network of FractureForesee.h.

  python foresee.py lessons.csv [more.csv] --out FractureForeseeWeights.h

Lessons come from the game itself (DX12_CROWN_TEACH=<file>): 7 features, then
how far the block came to rest from the ballistic answer (along, sideways), the
logarithm of how much longer it took, and the scale in metres. The network
gives a mean and two spreads, trained on their likelihood, so it also learns
how sure it can be. numpy only.
"""
import argparse
import numpy as np

HIDDEN = 20


def load(paths):
    rows = [np.genfromtxt(p, delimiter=',', invalid_raise=False) for p in paths]
    d = np.concatenate([r.reshape(-1, 11) for r in rows]).astype(np.float64)
    return d[np.isfinite(d).all(axis=1)]


class Net:
    def __init__(self, n, rng):
        s = lambda a, b: rng.normal(0, 1 / np.sqrt(a), (a, b))
        self.p = [s(n, HIDDEN), np.zeros(HIDDEN), s(HIDDEN, HIDDEN), np.zeros(HIDDEN), .1 * s(HIDDEN, 4), np.array([0, -1., -1., .3])]
        self.m = [np.zeros_like(x) for x in self.p]
        self.v = [np.zeros_like(x) for x in self.p]
        self.t = 0

    def run(self, x):
        a = np.tanh(x @ self.p[0] + self.p[1])
        b = np.tanh(a @ self.p[2] + self.p[3])
        return a, b, b @ self.p[4] + self.p[5]

    def step(self, x, along, side, late, rate):
        a, b, y = self.run(x)
        sa, sb = np.clip(y[:, 1], -4, 1.5), np.clip(y[:, 2], -4, 1.5)
        ea, eb = np.exp(-2 * sa), np.exp(-2 * sb)
        r, n = along - y[:, 0], len(x)
        loss = np.mean(.5 * r * r * ea + sa + .5 * side * side * eb + sb + .5 * (late - y[:, 3]) ** 2)
        g = np.stack([-r * ea, 1 - r * r * ea, 1 - side * side * eb, y[:, 3] - late], 1) / n
        gb = (g @ self.p[4].T) * (1 - b * b)
        ga = (gb @ self.p[2].T) * (1 - a * a)
        grads = [x.T @ ga, ga.sum(0), a.T @ gb, gb.sum(0), b.T @ g, g.sum(0)]
        self.t += 1
        for k, d in enumerate(grads):
            self.m[k] = .9 * self.m[k] + .1 * d
            self.v[k] = .999 * self.v[k] + .001 * d * d
            self.p[k] -= rate * (self.m[k] / (1 - .9 ** self.t)) / (np.sqrt(self.v[k] / (1 - .999 ** self.t)) + 1e-8)
        return loss


def words(a):
    a = np.asarray(a, dtype=np.float32)
    if a.ndim == 1:
        return '{' + ','.join(f'{v:.6g}f' if ('.' in f'{v:.6g}' or 'e' in f'{v:.6g}') else f'{v:.6g}.f' for v in a) + '}'
    return '{' + ',\n    '.join(words(r) for r in a) + '}'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('lessons', nargs='+')
    ap.add_argument('--out')
    ap.add_argument('--steps', type=int, default=6000)
    o = ap.parse_args()
    d = load(o.lessons)
    rng = np.random.default_rng(7)
    rng.shuffle(d)
    x, along, side, late, scale = d[:, :7], np.clip(d[:, 7], -3, 6), np.clip(d[:, 8], -4, 4), np.clip(d[:, 9], -1, 3), d[:, 10]
    middle, width = x.mean(0), x.std(0) + 1e-6
    x = (x - middle) / width
    held = len(d) // 8
    net = Net(7, rng)
    for k in range(o.steps):
        i = rng.integers(held, len(d), 2048)
        rate = 4e-3 * .5 * (1 + np.cos(np.pi * k / o.steps)) + 1e-5
        loss = net.step(x[i], along[i], side[i], late[i], rate)
        if k % 1000 == 0:
            print(f'step {k} loss {loss:.4f}')
    y = net.run(x[:held])[2]
    a, b, s = along[:held], side[:held], scale[:held]
    miss = lambda along_: np.hypot(a - along_, b) * s
    sa = np.exp(np.clip(y[:, 1], -4, 1.5))
    print(f'lessons {len(d)}, held back {held}')
    print(f'miss, median / mean: ballistic {np.median(miss(0)):.2f} / {miss(0).mean():.2f} m, taught {np.median(miss(y[:, 0])):.2f} / {miss(y[:, 0]).mean():.2f} m')
    print(f'within one spread {np.mean(abs(a - y[:, 0]) < sa) * 100:.0f} % (68 is right), within two {np.mean(abs(a - y[:, 0]) < 2 * sa) * 100:.0f} % (95)')
    # What matters is the heap: where its volume lies, not where one block does.
    draw = y[:, 0] + sa * rng.normal(size=held)
    print(f'spread of the heap along the way: solved {np.std(a * s):.2f} m, drawn {np.std(draw * s):.2f} m, ballistic 0')
    if o.out:
        f = net.run(x[:3])[2]
        with open(o.out, 'w', newline='\n') as w:
            w.write('#pragma once\n// Written by Tools/PhysicsAI/foresee.py from %d lessons. Do not edit.\nnamespace Fracture::Foresee {\n' % len(d))
            w.write('inline constexpr bool taught=true;\ninline constexpr int inputs=7,hidden=%d,outputs=4;\n' % HIDDEN)
            for name, shape, v in [('middle', '[inputs]', middle), ('rcpWidth', '[inputs]', 1 / width), ('weightA', '[inputs][hidden]', net.p[0]), ('biasA', '[hidden]', net.p[1]),
                                   ('weightB', '[hidden][hidden]', net.p[2]), ('biasB', '[hidden]', net.p[3]), ('weightC', '[hidden][outputs]', net.p[4]), ('biasC', '[outputs]', net.p[5]),
                                   ('caseIn', '[3][inputs]', x[:3] * width + middle), ('caseOut', '[3][outputs]', f)]:
                w.write(f'inline constexpr float {name}{shape}={words(v)};\n')
            w.write('}\n')
        print('written', o.out)


if __name__ == '__main__':
    main()
