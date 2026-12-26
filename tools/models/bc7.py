"""Pictures in BC7, which graphics cards read as they are and which takes a quarter of the room. Only its mode 6: two colors with their
opacity for each 4 x 4 pixels and 16 steps between them, which is close to the picture."""
import numpy as np

import bfres

STEPS = np.array([0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64])


def blocks(a):
    """a: RGBA, 0 to 255; its sizes are multiples of 4."""
    h, w = a.shape[:2]
    p = a.reshape(h // 4, 4, w // 4, 4, 4).transpose(0, 2, 1, 3, 4).reshape(-1, 16, 4).astype(np.float32)
    out = []
    for at in range(0, len(p), 65536):
        out.append(some(p[at:at + 65536]))
    return np.concatenate(out).tobytes()


def some(p):
    n, middle = len(p), p.mean(1, keepdims=True)
    d = p - middle
    spread = np.einsum('nki,nkj->nij', d, d)
    axis = np.take_along_axis(d, np.abs(d).sum(2).argmax(1)[:, None, None].repeat(4, 2), 1)[:, 0] + 1e-3
    for _ in range(6):
        axis = np.einsum('nij,nj->ni', spread, axis) + axis * 1e-3
        axis /= np.maximum(np.linalg.norm(axis, axis=1, keepdims=True), 1e-9)
    along = np.einsum('nki,ni->nk', d, axis)
    ends = np.stack([middle[:, 0] + axis * along.min(1)[:, None], middle[:, 0] + axis * along.max(1)[:, None]], 1)       # n x 2 x 4
    # Each end has 7 bits and one more for all four of its values: the one that fits better.
    best, last = None, None
    for bit in (0, 1):
        q = np.clip(np.round((ends - bit) / 2), 0, 127)
        wrong = np.abs(q * 2 + bit - ends).sum(2)
        if best is None:
            best, last, off = q, np.zeros((n, 2)), wrong
        else:
            better = wrong < off
            best, last = np.where(better[..., None], q, best), np.where(better, bit, last)
    real = best * 2 + last[..., None]
    colors = np.round((real[:, :1] * (64 - STEPS)[None, :, None] + real[:, 1:] * STEPS[None, :, None]) / 64)             # n x 16 x 4
    line = real[:, 1] - real[:, 0]
    t = np.einsum('nki,ni->nk', p - real[:, :1], line) / np.maximum((line ** 2).sum(1), 1e-3)[:, None]
    guess = np.abs(np.clip(t, 0, 1)[..., None] * 64 - STEPS).argmin(2)
    index = guess
    small = np.abs(np.take_along_axis(colors, guess[..., None].repeat(4, 2), 1) - p).sum(2)
    for step in (-1, 1):
        k = np.clip(guess + step, 0, 15)
        wrong = np.abs(np.take_along_axis(colors, k[..., None].repeat(4, 2), 1) - p).sum(2)
        index, small = np.where(wrong < small, k, index), np.minimum(wrong, small)
    turn = index[:, 0] >= 8                             # (the first one's highest bit isn't kept)
    index = np.where(turn[:, None], 15 - index, index).astype(np.uint64)
    best = np.where(turn[:, None, None], best[:, ::-1], best).astype(np.uint64)
    last = np.where(turn[:, None], last[:, ::-1], last).astype(np.uint64)
    low, high = np.full(n, 64, np.uint64), np.zeros(n, np.uint64)

    def put(v, at, bits):
        nonlocal low, high
        if at < 64:
            low |= v << np.uint64(at)
            if at + bits > 64:
                high |= v >> np.uint64(64 - at)
        else:
            high |= v << np.uint64(at - 64)
    at = 7
    for c in range(4):
        for e in range(2):
            put(best[:, e, c], at, 7)
            at += 7
    for e in range(2):
        put(last[:, e], at, 1)
        at += 1
    for k in range(16):
        bits = 3 if k == 0 else 4
        put(index[:, k], at, bits)
        at += bits
    return np.stack([low, high], 1).astype('<u8')


def texture(name, a):
    """With its smaller ones. a: RGBA, 0 to 255, its sizes powers of two."""
    a, h, w, mips = a.astype(np.float32), *a.shape[:2], []
    while True:
        whole = np.clip(a + .5, 0, 255).astype(np.uint8)
        whole = np.pad(whole, ((0, -whole.shape[0] % 4), (0, -whole.shape[1] % 4), (0, 0)), 'edge')
        mips.append(blocks(whole))
        if a.shape[0] == a.shape[1] == 1:
            return bfres.Texture(name, w, h, 'BC7', True, (2, 3, 4, 5), mips)
        a = (a[::2] + a[1::2]) / 2 if a.shape[0] > 1 else a
        a = (a[:, ::2] + a[:, 1::2]) / 2 if a.shape[1] > 1 else a
