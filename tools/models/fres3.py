"""Models of New Super Mario Bros. U (Wii U): .bfres files of version 3 (big-endian, with GX2 pictures in them), as bfres.File has
Deluxe's: that game was made from this one, and what is in both has the same names."""
import struct

import numpy as np

import bfres
import gx2

# GX2's kinds of numbers in a corner -> (type, how many, what is 1)
ATTRIBUTES = {0x000: ('u1', 1, 255), 0x004: ('u1', 2, 255), 0x00A: ('u1', 4, 255), 0x007: ('>u2', 2, 65535), 0x00E: ('>u2', 4, 65535),
              0x200: ('i1', 1, 127), 0x204: ('i1', 2, 127), 0x20A: ('i1', 4, 127), 0x207: ('>i2', 2, 32767), 0x20E: ('>i2', 4, 32767),
              0x100: ('u1', 1, 0), 0x104: ('u1', 2, 0), 0x10A: ('u1', 4, 0), 0x102: ('>u2', 1, 0), 0x107: ('>u2', 2, 0), 0x10E: ('>u2', 4, 0),
              0x105: ('>u4', 1, 0), 0x10C: ('>u4', 2, 0), 0x110: ('>u4', 3, 0), 0x112: ('>u4', 4, 0), 0x803: ('>f2', 1, 0), 0x808: ('>f2', 2, 0), 0x80F: ('>f2', 4, 0),
              0x806: ('>f4', 1, 0), 0x80D: ('>f4', 2, 0), 0x811: ('>f4', 3, 0), 0x813: ('>f4', 4, 0)}
FACTORS = ('zero', 'one', 'src_color', 'one_minus_src_color', 'src_alpha', 'one_minus_src_alpha', 'dst_alpha', 'one_minus_dst_alpha', 'dst_color',
           'one_minus_dst_color')
CHANNELS = (2, 3, 4, 5, 0, 1)                               # GX2's numbers of them -> Texture's


def texture(name, d, at, data, small):
    """The picture that a GX2Surface (at) says: its pixels are at data, those of its smaller sizes at small."""
    w, h, mips, kind, mode, swizzle, pitch, starts, size, size_small = gx2.surface(d, at)
    form, levels = gx2.pictures(w, h, mips, kind, mode, swizzle, pitch, starts, d[data:data + size], d[small:small + size_small])
    channels = bytes(CHANNELS[c] for c in d[at + 0x84:at + 0x88])
    if form == 'R5G6B5':
        levels, form = [wide(m) for m in levels], 'RGBA8'
    return bfres.Texture(name, w, h, form, bool(kind & 0x400), channels, levels)


def gtx(name, d):
    """A picture of a .gtx file, which has it in blocks: what the picture is (11), its pixels (12), those of its smaller sizes (13)."""
    p, parts = struct.unpack_from('>I', d, 4)[0], {}
    while p + 32 <= len(d) and d[p:p + 4] == b'BLK{':
        size, _, _, kind, n = struct.unpack_from('>5I', d, p + 4)
        parts.setdefault(kind, d[p + size:p + size + n])
        p += size + n
    return texture(name, parts[11] + parts[12] + parts.get(13, b''), 0, len(parts[11]), len(parts[11]) + len(parts[12]))


def wide(d):
    v = np.frombuffer(d, '<u2').astype(np.uint32)
    return np.stack([(v & 31) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v >> 11) * 255 // 31, np.full(v.shape, 255)], -1).astype(np.uint8).tobytes()


class File(bfres.File):
    """The same as bfres.File."""

    def __init__(self, d):
        if d[:4] != b'FRES' or d[4] != 3 or d[8:10] != b'\xfe\xff':
            raise ValueError('not a model file of this game')
        self.d = d
        self.textures = {n: self.texture(n, p) for n, p in self.group(0x24) if d[p:p + 4] == b'FTEX'}
        self.models = {n: self.model(n, p) for n, p in self.group(0x20)}
        self.motions = {n: self.motion(n, p) for n, p in self.group(0x28)}

    def w(self, at): return struct.unpack_from('>I', self.d, at)[0]
    def h(self, at): return struct.unpack_from('>H', self.d, at)[0]
    def f(self, at, n): return struct.unpack_from('>%df' % n, self.d, at)

    def q(self, at):
        """Where something is, which is kept as how far from here."""
        far, = struct.unpack_from('>i', self.d, at)
        return at + far if far else 0

    def s(self, at): return self.d[at:self.d.index(b'\0', at)].decode('utf-8', 'replace') if at else ''

    def group(self, at):
        """(name, where) of all in a list with names, whose place is told here."""
        p = self.q(at)
        return [(self.s(self.q(e + 8)), self.q(e + 12)) for e in range(p + 24, p + 24 + 16 * self.w(p + 4), 16)] if p else []

    def texture(self, name, p):
        return texture(name, self.d, p + 4, self.q(p + 0xB0), self.q(p + 0xB4))

    def model(self, name, p):
        bones, list_ = self.skeleton(self.q(p + 0xC))
        materials = [self.material(n, a) for n, a in self.group(p + 0x18)]
        return bfres.Model(name, bones, materials, [self.shape(n, a, bones, list_) for n, a in self.group(p + 0x14)])

    def skeleton(self, p):
        first, bones = self.q(p + 0x14), []
        for i in range(self.h(p + 8)):
            b = first + i * 0x70                            # (with a matrix at its end)
            parent = struct.unpack_from('>h', self.d, b + 6)[0]
            r = self.f(b + 0x20, 4)
            if self.w(b + 0x10) & 0x1000:
                r = bfres.euler(*r[:3])
            local = bfres.matrix(self.f(b + 0x14, 3), r, self.f(b + 0x30, 3))
            bones.append(bfres.Bone(self.s(self.q(b)), parent, local, bones[parent].world @ local if parent >= 0 else local))
        count = self.h(p + 0xA) + self.h(p + 0xC)
        return bones, np.frombuffer(self.d, '>u2', count, self.q(p + 0x18)).astype(int) if count else np.zeros(0, int)

    def material(self, name, p):
        refs, samplers = self.q(p + 0x28), [n for n, _ in self.group(p + 0x30)]
        textures = [self.s(self.q(refs + 8 * i)) for i in range(self.d[p + 0x10])]
        clamp = [self.w(self.q(p + 0x2C) + 0x18 * i) for i in range(len(samplers))]
        wraps = {n: (min(c & 7, 2), min(c >> 3 & 7, 2)) for n, c in zip(samplers, clamp)}
        options = {n: self.s(a) for n, a in self.group(self.q(p + 0x24) + 0x18)}
        params, source, list_ = {}, self.q(p + 0x3C), self.q(p + 0x34)
        for i, (n, _) in enumerate(self.group(p + 0x38)):
            kind, _, at = struct.unpack_from('>BBH', self.d, list_ + 12 * i)
            params[n] = self.param(kind, source + at)
        infos = {}
        for n, e in self.group(p + 0x1C):
            count, kind = self.h(e), self.d[e + 2]
            infos[n] = [self.s(self.q(e + 8 + 4 * k)) if kind == 2 else struct.unpack_from('>i' if kind == 0 else '>f', self.d, e + 8 + 4 * k)[0] for k in range(count)]
        return bfres.Material(name, dict(zip(samplers, textures)), params, {**self.state(self.q(p + 0x20), params), **infos}, wraps, options)

    def param(self, kind, at):
        """(the last kinds are a picture's place: its scale, turn and move, or, before those, how they are meant)"""
        if kind < 16:
            return struct.unpack_from('>%d%s' % (kind % 4 + 1, '?iIf'[kind // 4]), self.d, at)
        if kind in (30, 31):                                # (a number, not a float, as in Deluxe's: 0 is 0 in both)
            return self.f(at, 5) if kind == 30 else self.f(at, 6)
        return self.f(at, {28: 5, 29: 9}[kind] if kind > 27 else ((kind - 16) // 4 + 2) * ((kind - 16) % 4 + 1))

    def state(self, p, params):
        """How it is drawn, out of the values for the GPU's registers, in Deluxe's words."""
        polygon, depth, alpha, ref, color = self.w(p + 4), self.w(p + 8), self.w(p + 0xC), self.f(p + 0x10, 1), self.w(p + 0x14)
        mix = self.w(p + 0x1C)
        params.setdefault('gsys_alpha_test_ref_value', ref)
        return {'gsys_render_state_blend_mode': ['color' if color >> 8 & 1 else 'none'],
                'gsys_color_blend_rgb_src_func': [FACTORS[mix & 31]], 'gsys_color_blend_rgb_dst_func': [FACTORS[mix >> 8 & 31]],
                'gsys_render_state_mode': ['mask' if alpha & 8 else 'translucent' if color >> 8 & 1 else 'opaque'],
                'gsys_render_state_display_face': [('both', 'back', 'front', 'none')[polygon & 3]],
                'gsys_depth_test_enable': ['true' if depth & 2 else 'false'], 'gsys_depth_test_write': ['true' if depth & 4 else 'false']}

    def curves(self, at, count):
        """What each moves (a byte offset), of which kind it is, its times and values."""
        out = []
        for c in range(at, at + 0x20 * count, 0x20):
            kind, keys, target = self.h(c), self.h(c + 2), self.w(c + 4)
            size, offset = self.f(c + 0x10, 2)
            times = np.frombuffer(self.d, ('>f4', '>i2', 'u1')[kind & 3], keys, self.q(c + 0x18)).astype(float) / (32 if kind & 3 == 1 else 1)
            n = {0: 4, 1: 2}.get(kind >> 4 & 7, 1)
            values = np.frombuffer(self.d, ('>f4', '>i2', 'i1')[kind >> 2 & 3], keys * n, self.q(c + 0x1C)).astype(float).reshape(keys, n) * size
            values[:, 0] += offset
            out.append((target, kind >> 4 & 7, times, values))
        return out

    def motion(self, name, p):
        flags, joints = self.w(p + 0xC), {}
        for i in range(self.h(p + 0x12)):
            b = self.q(p + 0x20) + i * 0x18
            what, at, base = self.w(b), self.q(b + 0x14), {}
            for bit, key, n in ((3, 's', 3), (4, 'r', 4), (5, 't', 3)):
                if what >> bit & 1:
                    base[key] = self.f(at, n)
                    at += 4 * n
            joints[self.s(self.q(b + 4))] = (base.get('s'), base.get('r'), base.get('t'), self.curves(self.q(b + 0x10), self.d[b + 0xA]))
        return bfres.Motion(name, self.h(p + 0x10), bool(flags & 4), joints, bool(flags & 0x1000))

    def material_motions(self):
        """As scenes.material_motions."""
        out = []
        for _, p in self.group(0x30) + self.group(0x34):    # (colors, then where the pictures are)
            mats, first = {}, self.q(p + 0x2C)
            for m in range(first, first + 0x20 * self.h(p + 0x12), 0x20):
                infos, curves, still, params = self.q(m + 0x14), self.q(m + 0x18), self.q(m + 0x1C), {}
                for e in range(infos, infos + 0x10 * self.h(m), 0x10):
                    start, floats, _, fixed, n = struct.unpack_from('>5H', self.d, e)
                    params[self.s(self.q(e + 12))] = ([struct.unpack_from('>If', self.d, still + 8 * (fixed + x)) for x in range(n)],
                                                      self.curves(curves + 0x20 * start, floats) if floats else [])
                mats[self.s(self.q(m + 0x10))] = params
            out.append((self.h(p + 0x10), mats))
        return out

    def shape(self, name, p, bones, list_):
        v = self.q(p + 0x20)
        count, a = self.w(v + 8), {}
        for i in range(self.d[v + 4]):
            e = self.q(v + 0x10) + 12 * i
            buf, off, kind = self.d[e + 4], self.h(e + 6), self.w(e + 8)
            buf = self.q(v + 0x18) + 0x18 * buf
            stride, start = self.h(buf + 0xC), self.q(buf + 0x14) + off
            if kind == 0x20B:
                u = np.ndarray(count, '>u4', self.d, start, (stride,)).astype(np.int64)
                a[self.s(self.q(e))] = np.stack([((u >> s & 0x3FF) ^ 0x200) - 0x200 for s in (0, 10, 20)], 1) / 511
                continue
            form, n, whole = ATTRIBUTES[kind]
            x = np.ndarray((count, n), form, self.d, start, (stride, np.dtype(form).itemsize))
            a[self.s(self.q(e))] = x / whole if whole else x.astype(float if 'f' in form else int)
        lod = self.q(p + 0x24)
        if self.w(lod) != 4:
            raise ValueError('its faces are not triangles')
        form, buf = {4: '>u2', 9: '>u4'}[self.w(lod + 4)], self.q(lod + 0x14)
        index = np.frombuffer(self.d, form, self.w(lod + 8), self.q(buf + 0x14)).astype(int) + self.w(lod + 0x18)
        return self.formed(name, self.h(p + 0xE), a, self.d[p + 0x16], self.h(p + 0x10), index, bones, list_)
