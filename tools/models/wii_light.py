"""The light on New Super Mario Bros. Wii's models: two small pictures of a ball, which the game draws while it runs, out of what its
environment files say (Env/Env_course.arc: light/NAME.blight has the lights, .blmap which of them are in which picture)."""
import struct

import numpy as np

import wii

SIZE = 64
# How bright a surface is by how much it faces a light (1: all, -1: away from it). The first is measured on Deluxe's, which has them drawn.
CURVES = {0: lambda x: np.ones_like(x), 1: lambda x: np.maximum(x, 0), 2: lambda x: np.clip(.335 + .62 * x, 0, .94), 3: lambda x: np.maximum(1 - np.abs(x + .4) * 1.6, 0) * .12,
          4: lambda x: np.maximum(x, 0) ** 4, 5: lambda x: np.maximum(x, 0) ** 3, 6: lambda x: np.maximum(x, 0) ** 6, 7: lambda x: np.maximum(x, 0) ** 8,
          8: lambda x: np.maximum(x, 0) ** 2}


def pictures(files, scene, names):
    """{name: RGBA, 0 to 255}; files: what Env_course.arc has; names: lm_01m, ..."""
    d = files['light/%s.blight' % scene]
    lights, around = struct.unpack_from('>HH', d, 0x10)
    light = lambda k: (np.array(struct.unpack_from('>3f', d, 0x28 + 0x50 * k + 0x18)), np.array(list(d[0x28 + 0x50 * k + 0x34:][:3])))
    base = lambda k: np.array(list(d[0x28 + 0x50 * lights + 8 * k:][:3]), float)
    y, x = (np.mgrid[0:SIZE, 0:SIZE] + .5) / SIZE * 2 - 1
    far = np.maximum(np.hypot(x, y), 1)
    x, y = x / far, y / far
    normal = np.stack([x, -y, np.sqrt(np.maximum(1 - x * x - y * y, 0))], -1)
    d2, at, out = files['light/%s.blmap' % scene], 0x20, {}
    for _ in range(struct.unpack_from('>H', d2, 0x10)[0]):
        part = d2[at:at + struct.unpack_from('>I', d2, at + 4)[0]]
        at += len(part)
        name = wii.text(part, 0x14)
        if name not in names:
            continue
        a = np.zeros((SIZE, SIZE, 3)) + (base(part[0x13]) if part[0x12] else 0)
        for k in range(min(struct.unpack_from('>H', part, 0x10)[0], lights)):
            size, curve, on = struct.unpack_from('>fBB', part, 0x48 + 8 * k)
            if on:
                place, color = light(k)
                a += CURVES.get(curve, CURVES[2])(normal @ (place / max(np.linalg.norm(place), 1e-9)))[..., None] * color * size
        out[name] = np.dstack([np.clip(a, 0, 255), np.full((SIZE, SIZE), 255.0)])
    return out
