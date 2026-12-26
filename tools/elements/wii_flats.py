"""New Super Mario Bros. Wii's pictures where flats.py has some of Deluxe's that the Wii game doesn't have."""
import numpy as np

import flats
import ground_things as things


def rope(d):
    """untei_rope, one of its turns; the DS's is 8 x 8 and goes on along x."""
    a = things.seen(d.texture('untei_rope', 'rope'))
    w = a.shape[1]
    line = a[..., :3].sum(-1)
    turns = min(range(3, 9), key=lambda n: np.abs(line - np.roll(line, round(w / n), 1)).mean())
    piece = a[:, :round(w / turns)]
    count = max(1, round(piece.shape[0] / piece.shape[1]))
    return flats.sheet((8, 8), [(np.concatenate([piece] * count, 1), 0, .25, 8, 7.75)])


def leaf():
    """A leaf's face: light at its middle and at the veins that go up from there."""
    v, u = np.mgrid[0:1:256j, -1:1:128j]
    veins = np.clip(np.cos((v + np.abs(u) * .22) * 2 * np.pi * 7) * 3 - 1.9, 0, 1) * (1 - np.abs(u))
    light = 96 + 40 * np.sqrt(np.clip(1 - u * u, 0, 1)) + 34 * np.clip(1 - np.abs(u) / .09, 0, 1) + 22 * veins - 26 * (u > 0)
    return np.dstack([light * .5, light, light * .4, np.full_like(light, 255)]).astype(np.float32)


def net(part):
    """Its nets are tiles, with a frame around them of four blocks by four."""
    n = {'1': 0xB0, '2': 0xC0, '3': 0xE0}[part[1]] + {'L': 0, 'M': 1, 'R': 3}[part[0]]
    return lambda d: things.resize(d.cell('Pa3_rail', n), flats.T, flats.T)


def puffs(d):
    """A small cloud, 36 x 22 units: five balls of white, darker below."""
    k = 16
    y, x = (np.mgrid[0:22 * k, 0:36 * k] + .5) / k
    out = np.zeros((*x.shape, 4), np.float32)
    for cx, cy, r in ((18, 14.5, 7), (8, 11, 7.2), (28, 11, 7.2), (13.5, 8.4, 7.6), (22.5, 8.2, 7.8)):
        u, v = (x - cx) / r, (y - cy) / r
        z = np.sqrt(np.clip(1 - u * u - v * v, 0, 1))
        light = np.clip(.62 + .42 * z - .3 * v - .06 * u, 0, 1)[..., None]
        color = np.float32((126, 176, 222)) * (1 - light) + np.float32((255, 255, 255)) * light
        show = np.clip((1 - np.hypot(u, v)) * r * k / 2 + .5, 0, 1)[..., None]
        out[..., :3] = out[..., :3] * (1 - show) + color * show
        out[..., 3:] = np.maximum(out[..., 3:], show * 255)
    return out


def bar(part):
    """The bar that falls when somebody hangs on it, 8 pixels high: its ends and what is between them."""
    def make(d):
        p = np.concatenate([s.position for s in d.shapes('lift_rakka_ashiba', 'lift_rakka_ashiba')])
        (x0, y0), (x1, y1) = p.min(0)[:2], p.max(0)[:2]
        k = (y1 - y0) / 9
        box = {'L': (x0, x0 + 13 * k), 'M': ((x0 + x1) / 2 - 8 * k, (x0 + x1) / 2 + 8 * k), 'R': (x1 - 13 * k, x1)}[part]
        a = flats.front(d, 'lift_rakka_ashiba', 'lift_rakka_ashiba', (box[0], y0, box[1], y1), 16 / k)
        return flats.sheet((16, 16), [(a, *{'L': (3, 0, 16, 9), 'M': (0, 0, 16, 9), 'R': (0, 0, 13, 9)}[part])])
    return make


def block(d):
    """The yellow block of its bonus rooms, two blocks large there."""
    a = np.concatenate([np.concatenate([d.cell('Pa2_sora', n) for n in r], 1) for r in ((0x13, 0x14), (0x23, 0x24))])
    a[..., 3] = 255
    return things.resize(a, flats.T, flats.T)


def blue(d):
    """A mushroom that grows on a wall: its pink cap in the DS's blue."""
    a = flats.cap('lift_kinoko_shiso', ('lift_kinoko_shiso_L', 'lift_kinoko_shiso_M'), (-8, 8))(d)
    r, g, b = a[..., 0], a[..., 1], a[..., 2]
    cap = np.clip((b - g - 10) / 30, 0, 1)[..., None]
    a[..., :3] = a[..., :3] * (1 - cap) + np.stack([g * .9, r * .5 + g * .5, np.clip(r * 1.08, 0, 255)], -1) * cap
    return a


def table(base):
    return {**base, 'I_m_yuka': {None: bar('M')}, 'I_m_yuka_hidari': {None: bar('L')}, 'I_m_yuka_migi': {None: bar('R')},
            'obj_lift_block': {None: block},
            'I_kinoko_ashib_t': {None: flats.fitted((128, 32), flats.cap('obj_kinoko', ('obj_kinoko_s_L',) + ('obj_kinoko_s_M',) * 4 + ('obj_kinoko_s_R',), (-8, 8), (0, 2, 1), (1.02, 1.1, .95), 0.0, (1, 1, .28)),
                                                    (0, 0, 96, 24), 1024)},
            'I_kinoko_ashib_y': {None: flats.fitted((32, 16), blue, (0, 0, 32, 16), 512)}}
