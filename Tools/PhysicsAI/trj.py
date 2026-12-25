"""AI_NAV_PHYSICS_AI: reader for PHYSTRJ1 trajectories (Tests/PhysicsPileBench.cpp).

Layout (little endian):
  char[8]  magic "PHYSTRJ1"
  u32      version (1)
  u32      bodies
  u32      frames
  u32      every   (solver ticks between frames)
  f32      tick    (seconds per solver tick)
  f32[bodies*4]            half extents xyz, mass (tonnes)
  f32[frames*bodies*13]    pos xyz, quat xyzw, vel xyz, angvel xyz
"""
import numpy as np


def load(path):
    with open(path, 'rb') as f:
        magic = f.read(8)
        if magic != b'PHYSTRJ1':
            raise ValueError(f'{path}: not a PHYSTRJ1 file')
        version, bodies, frames, every = np.frombuffer(f.read(16), dtype='<u4')
        tick = float(np.frombuffer(f.read(4), dtype='<f4')[0])
        if version != 1:
            raise ValueError(f'{path}: unsupported version {version}')
        statics = np.frombuffer(f.read(int(bodies) * 16), dtype='<f4').reshape(int(bodies), 4)
        data = np.frombuffer(f.read(), dtype='<f4')
    data = data[: int(frames) * int(bodies) * 13].reshape(int(frames), int(bodies), 13)
    return {
        'half': statics[:, :3].copy(),
        'mass': statics[:, 3].copy(),
        'pos': data[:, :, 0:3].copy(),
        'quat': data[:, :, 3:7].copy(),
        'vel': data[:, :, 7:10].copy(),
        'ang': data[:, :, 10:13].copy(),
        'dt': tick * int(every),
    }
