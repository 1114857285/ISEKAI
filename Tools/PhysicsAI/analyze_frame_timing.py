"""AI_NAV_PHYSICS_RENDER_CAPTURE analyzer.

Reads a Crown City output.log captured with DX12_GPU_PASS_TIMING=1 and
answers one question: which GPU passes grow when ruins are on screen?

Frames are split by total GPU time into the lightest and heaviest quarter.
Per-pass medians of both groups are compared, and the latest
[FractureSkin] visible-instance count is carried onto each frame so the
growth can be tied to how many debris instances were drawn.

Usage: python analyze_frame_timing.py output.log [summary.txt]
"""
import re
import statistics
import sys
from collections import defaultdict

PASS = re.compile(r'\[IsekaiGpuPassTiming\] recordingSerial=(\d+) .*?name="([^"]*)".*?gpuMs=([0-9.]+)')
FRAME = re.compile(r'\[CrownFrame\] frame=(\d+) dt=([0-9.]+) .*?serial=(\d+)')
SKIN = re.compile(r'\[FractureSkin\] sample=\d+ .*?chipDraw=(\d+) solidDraw=(\d+) .*?visible=(\d+)(?:.*?enclosed=(\d+))?')


def main(path, out_path=None):
    passes = defaultdict(dict)      # serial -> {pass: ms}
    frame_dt = {}                   # serial -> cpu frame ms
    visible_at = {}                 # serial -> visible instances (carried)
    last_visible = None
    last_serial = 0
    with open(path, encoding='utf-8', errors='replace') as f:
        for line in f:
            m = PASS.search(line)
            if m:
                serial, name, ms = int(m.group(1)), m.group(2), float(m.group(3))
                passes[serial][name] = passes[serial].get(name, 0.0) + ms
                last_serial = max(last_serial, serial)
                if last_visible is not None:
                    visible_at.setdefault(serial, last_visible)
                continue
            m = FRAME.search(line)
            if m:
                frame_dt[int(m.group(3))] = float(m.group(2))
                continue
            m = SKIN.search(line)
            if m:
                last_visible = (int(m.group(1)), int(m.group(2)), int(m.group(3)), int(m.group(4) or 0))

    frames = [(sum(p.values()), s) for s, p in passes.items() if p]
    lines = []
    if len(frames) < 40:
        lines.append(f'Only {len(frames)} timed frames; play longer or check DX12_GPU_PASS_TIMING.')
    else:
        frames.sort()
        q = len(frames) // 4
        light = [s for _, s in frames[:q]]
        heavy = [s for _, s in frames[-q:]]
        names = sorted({n for s in light + heavy for n in passes[s]})

        def med(group, name):
            vals = [passes[s].get(name, 0.0) for s in group]
            return statistics.median(vals)

        lt = statistics.median(t for t, _ in frames[:q])
        ht = statistics.median(t for t, _ in frames[-q:])
        lines.append(f'timed frames={len(frames)}  light-quarter GPU median={lt:.2f} ms  heavy-quarter GPU median={ht:.2f} ms')
        lines.append(f'{"pass":<16}{"light ms":>10}{"heavy ms":>10}{"growth":>10}')
        rows = sorted(((med(heavy, n) - med(light, n), n) for n in names), reverse=True)
        for delta, n in rows:
            lines.append(f'{n:<16}{med(light, n):>10.3f}{med(heavy, n):>10.3f}{delta:>+10.3f}')

        def vis(group):
            v = [visible_at[s] for s in group if s in visible_at]
            if not v:
                return 'n/a'
            return ('chips=%d solids=%d visible=%d enclosed(not drawn)=%d'
                    % tuple(int(statistics.median(x[i] for x in v)) for i in range(4)))
        lines.append(f'debris instances, light quarter: {vis(light)}')
        lines.append(f'debris instances, heavy quarter: {vis(heavy)}')
        cpu = [frame_dt[s] for s in heavy if s in frame_dt]
        if cpu:
            lines.append(f'heavy-quarter CPU frame dt median={statistics.median(cpu):.2f} ms '
                         '(if this is far above the GPU time, the frame is CPU or physics bound)')
    text = '\n'.join(lines)
    print(text)
    if out_path:
        with open(out_path, 'w', encoding='utf-8') as f:
            f.write(text + '\n')


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else None)
