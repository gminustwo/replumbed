"""The Wii U's pictures: its order of the pixels (GX2's tiles) and its formats, as bfres.Texture has them."""
import functools
import struct

import numpy as np

# The format's number without its color space -> the name, pixels to a block's side, bytes of a block
FORMATS = {0x01: ('R8', 1, 1), 0x07: ('RG8', 1, 2), 0x08: ('R5G6B5', 1, 2), 0x1A: ('RGBA8', 1, 4), 0x31: ('BC1', 4, 8), 0x32: ('BC2', 4, 16),
           0x33: ('BC3', 4, 16), 0x34: ('BC4', 4, 8), 0x35: ('BC5', 4, 16)}
LINEAR, MICRO, MACRO = 1, 2, 4                              # the tile modes that these games have
# Where in a tile of 8 x 8 a pixel is: the bits of x (0 to 2) and y (3 to 5), the lowest first, by the bits of a pixel
ORDER = {8: (0, 1, 2, 4, 3, 5), 16: (0, 1, 2, 3, 4, 5), 32: (0, 1, 3, 2, 4, 5), 64: (0, 3, 1, 2, 4, 5), 128: (3, 0, 1, 2, 4, 5)}


def up(n, to):
    return -(-n // to) * to


def power(n):
    return 1 << max(n - 1, 0).bit_length()


@functools.lru_cache(64)
def places(w, h, size, mode, pitch, swizzle):
    """Where each block of a picture is in its data. All in blocks but for size, a block's bytes."""
    x, y = np.arange(w), np.arange(h)[:, None]
    if mode in (0, LINEAR):
        return (y * pitch + x) * size
    n = np.zeros((h, w), np.int64)
    for i, bit in enumerate(ORDER[size * 8]):
        n |= ((x >> bit if bit < 3 else y >> bit - 3) & 1) << i
    n *= size
    if mode == MICRO:
        return n + (y // 8 * (pitch // 8) + x // 8) * 64 * size
    assert mode == MACRO, 'tile mode %d is not known' % mode
    # 2 pipes and 4 banks, which take turns every 256 bytes
    pipe = (x >> 3 ^ y >> 3) & 1
    bank = (x >> 3 ^ y >> 5) & 1 | ((x >> 4 ^ y >> 4) & 1) << 1
    both = (pipe | bank << 1) ^ (swizzle >> 8 & 7)
    n = n + ((x // 32 + pitch // 32 * (y // 16)) * (32 * 16 * size) >> 3)
    return (both >> 1) << 9 | (both & 1) << 8 | n & 255 | (n & ~255) << 3


def level(w, h, edge, size, mode, i):
    """A smaller picture's own tile mode and how many blocks a row of it has in memory."""
    bw, bh = (max(v >> i, 1) for v in (w, h))
    if i:
        bw, bh = power(bw), power(bh)
    bw, bh = -(-bw // edge), -(-bh // edge)
    if mode == MACRO:
        if i and (power(bw) < 32 * max(256 // (64 * size), 1) or power(bh) < 16):
            mode = MICRO
        else:
            return mode, up(bw, 32 * max(256 // (64 * size), 1))
    if mode == MICRO:
        return mode, up(bw, max(8, 256 // (8 * size)))
    return mode, up(bw, max(64, 2048 // (8 * size)))


def untiled(d, w, h, edge, size, mode, pitch, swizzle):
    """A picture's blocks, one row after the other."""
    at = places(-(-w // edge), -(-h // edge), size, mode, pitch, swizzle)
    rest = len(d) % size
    a = np.frombuffer(d, np.dtype((np.void, size)), (len(d) - rest) // size)
    i = at // size
    out = np.zeros(i.shape, a.dtype)
    inside = i < len(a)
    out[inside] = a[i[inside]]
    return out.tobytes()


def surface(d, at):
    """What a GX2Surface says: width, height, how many pictures, format, tile mode, swizzle, pitch, where the smaller ones begin."""
    _, w, h, _, mips, kind, _, _, size, _, small, _, mode, swizzle, _, pitch = struct.unpack_from('>16I', d, at)
    return w, h, max(mips, 1), kind, mode, swizzle, pitch, struct.unpack_from('>13I', d, at + 0x40), size, small


def pictures(w, h, mips, kind, mode, swizzle, pitch, starts, data, small):
    """All sizes of a picture. data: the largest's, small: the others'."""
    name, edge, size = FORMATS[kind & 0x3F]
    out = [untiled(data, w, h, edge, size, mode, pitch, swizzle)]
    for i in range(1, mips):
        m, p = level(w, h, edge, size, mode, i)
        out.append(untiled(small[starts[i - 1] if i > 1 else 0:], max(w >> i, 1), max(h >> i, 1), edge, size, m, p, swizzle))
    if name == 'BC5' and kind & 0x200:
        name = 'BC5S'
    return name, out


def bflim(d):
    """A picture of a layout: (width, height, format, the picture). Its channels are as the format's name says (LA8: light and opacity)."""
    foot = d[-0x28:]
    if foot[:4] != b'FLIM' or foot[0x14:0x18] != b'imag':
        raise ValueError('not a picture of a layout')
    w, h, _, kind, how, size = struct.unpack_from('>HHHBBI', foot, 0x1C)
    name, edge, n = {0: ('L8', 1, 1), 1: ('A8', 1, 1), 3: ('LA8', 1, 2), 5: ('R5G6B5', 1, 2), 9: ('RGBA8', 1, 4), 0x14: ('RGBA8', 1, 4), 0x0C: ('BC1', 4, 8), 0x15: ('BC1', 4, 8),
                     0x0D: ('BC2', 4, 16), 0x16: ('BC2', 4, 16), 0x0E: ('BC3', 4, 16), 0x17: ('BC3', 4, 16), 0x0F: ('BC4L', 4, 8),
                     0x10: ('BC4A', 4, 8), 0x11: ('BC5', 4, 16)}[kind]
    mode = how & 31
    m, pitch = level(w, h, edge, n, mode, 0)
    return w, h, name, untiled(d[:size], w, h, edge, n, m, pitch, (how >> 5) << 8)
