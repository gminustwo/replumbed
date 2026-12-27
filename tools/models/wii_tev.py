"""How the materials of New Super Mario Bros. Wii put their pictures and colors together, as the backgrounds' packs have it (scene_looks.py):
a model's file has the settings of the console's graphics chip, stage by stage; this writes them down as formulas."""
import struct

GX_COLORS = ['mat0', 'tev0', 'tev1', 'tev2', 'k0', 'k1', 'k3']          # what the program can change while it runs (k2: only as it is)


def registers(d, at, size):
    """What a list of commands sets: the chip's registers (those for colors twice: a color, a constant) and the vertex unit's."""
    bp, xf, end, mask = {}, {}, at + size, 0xFFFFFF
    while at < end:
        c = d[at]
        if c == 0x61:
            r, v = d[at + 1], int.from_bytes(d[at + 2:at + 5], 'big')
            at += 5
            if r == 0xFE:
                mask = v
                continue
            r = (r, v >> 23) if 0xE0 <= r <= 0xE7 else r
            bp[r], mask = bp.get(r, 0) & ~mask | v & mask, 0xFFFFFF
        elif c == 0x10:
            n, r = struct.unpack_from('>HH', d, at + 1)
            for k in range(n + 1):
                xf[r + k], = struct.unpack_from('>I', d, at + 5 + 4 * k)
            at += 9 + 4 * n
        elif c == 8:
            at += 6
        elif c == 0:
            at += 1
        else:
            break
    return bp, xf


def signed(v, bits):
    return (v & (1 << bits) - 1 ^ 1 << bits - 1) - (1 << bits - 1)


def number(v):
    s = ('%.5f' % v).rstrip('0')
    return s + '0' if s.endswith('.') else s


def mixed(a, b, c, zero, one):
    """a on the way to b, c of it."""
    if c == zero or a == b:
        return a
    if c == one:
        return b
    if a == zero:
        return zero if b == zero else c if b == one else '%s * %s' % (b, c)
    if b == zero:
        return '%s * (1.0 - %s)' % (a, c)
    return 'mix(%s, %s, %s)' % (a, b, c)


class Settings:
    """A material: d: the file, o: where the material is in it."""

    def __init__(self, d, o):
        i = lambda at: struct.unpack_from('>i', d, at)[0]
        self.see_through = i(o + 0x10) < 0
        self.stages, self.cull = d[o + 0x16], i(o + 0x18)
        shader = o + i(o + 0x28)
        self.how, _ = registers(d, shader + 0x20, i(shader) - 0x20)
        self.own, self.vertex = registers(d, o + (i(o + 0x40) or i(o + 0x3C)), 0x180)
        # The pictures' places: scale, turn (degrees), shift; where they are put on by the shape itself, by its light or by the view.
        self.places = [struct.unpack_from('>5f', d, o + 0x1B0 + 20 * k) if i(o + 0x1A8) >> 4 * k & 1 else (1.0, 1.0, 0.0, 0.0, 0.0) for k in range(8)]
        self.ways = [d[o + 0x250 + 52 * k + 2] for k in range(8)]
        light = o + 0x3F0
        self.surface = tuple(v / 255 for v in d[light + 4:light + 8])
        self.around = tuple(v / 255 for v in d[light + 8:light + 12])
        self.color_from, self.alpha_from = i(light + 12), i(light + 16)

    def tested(self):
        """Whether what is drawn depends on its alpha."""
        v = self.own.get(0xF3, 0x3F0000)
        return (v >> 16 & 7, v >> 19 & 7) != (7, 7)

    def color(self, k, constant):
        """0: the picture so far, 1 to 3: tev0 to tev2; or the constants 0 to 3."""
        low, high = (self.own.get((0xE0 + 2 * k + x, int(constant)), 0) for x in (0, 1))
        return tuple(signed(v, 11) / 255 for v in (low, high >> 12, high, low >> 12))

    def numbers(self):
        """Of GX_COLORS."""
        return [self.surface] + [self.color(k, False) for k in (1, 2, 3)] + [self.color(k, True) for k in (0, 1, 3)]

    def place(self, coordinate):
        """Where a picture is put on: GLSL."""
        v = self.vertex.get(0x1040 + coordinate, 0x5280)
        row = v >> 7 & 31
        if row == 1 or self.ways[coordinate] in (1, 3, 4):
            return 'sphere' if self.places[coordinate] == (1, 1, 0, 0, 0) else 'moved(sphere, %d)' % coordinate
        if row < 5:
            return 'uv(0, %d)' % coordinate
        return 'uv(%d, %d)' % (min(row - 5, 2), coordinate)

    def swapped(self, table):
        a, b = self.how.get(0xF6 + 2 * table, 4), self.how.get(0xF7 + 2 * table, 14)
        s = ''.join('rgba'[v] for v in (a & 3, a >> 2 & 3, b & 3, b >> 2 & 3))
        return '' if s == 'rgba' else '.' + s

    def constant(self, which, alpha):
        if which < 8:
            v = number((8 - which) / 8)
            return v if alpha else 'vec3(%s)' % v
        if which < 12:
            return '0.0' if alpha else 'vec3(0.0)'
        name = lambda k: 'k%d' % k if k != 2 else 'vec4(%s)' % ', '.join(number(v) for v in self.color(2, True))
        if which < 16:
            return name(which - 12) + ('.a' if alpha else '.rgb')
        part = '%s.%s' % (name(which & 3), 'rgba'[which - 16 >> 2])
        return part if alpha else 'vec3(%s)' % part

    def bend(self, stage, size):
        """What a picture shifts another one's place by: (GLSL or ''). size: of the pictures by their number, as the console has them."""
        v = self.how.get(0x10 + stage, 0)
        which = v >> 9 & 15
        if not which & 3 or which > 3:
            return ''
        ind = v & 3
        ref = self.how.get(0x27, 0) >> 6 * ind & 63
        scale = self.own.get(0x25 + (ind >> 1), 0) >> 8 * (ind & 1) & 255
        k = 3 * ((which & 3) - 1)
        a, b, c = (self.own.get(0x06 + k + x, 0) for x in range(3))
        power = 2.0 ** ((a >> 22 & 3 | (b >> 22 & 3) << 2 | (c >> 22 & 3) << 4) - 17)
        m = [signed(x, 11) / 1024 * power for x in (a, b, c)] + [signed(x >> 11, 11) / 1024 * power for x in (a, b, c)]
        bias, w, h = v >> 4 & 7, *size[self.how.get(0x28 + stage // 2, 0) >> 12 * (stage & 1) & 7]
        at = self.place(ref >> 3 & 7)
        at = at if not scale else '%s * vec2(%s, %s)' % (at, number(.5 ** (scale & 15)), number(.5 ** (scale >> 4)))
        parts = ['P%d(%s).%s * 255.0%s' % (ref & 7, at, c_, ' - 128.0' if bias >> x & 1 else '') for x, c_ in enumerate('abg')]
        row = lambda m, n: '(%s) / %s' % (' + '.join('(%s) * %s' % (p, '%.6g' % q if '.' in '%.6g' % q or 'e' in '%.6g' % q else '%.6g.0' % q) for p, q in zip(parts, m) if q) or '0.0', number(n))
        return ' + vec2(%s, %s)' % (row(m[:3], w), row(m[3:], h))

    def look(self, size):
        """(what comes first, color, how opaque), GLSL as in scene_looks.LOOKS."""
        say = ['vec4 ras = vec4(%s, %s)' % ('C.rgb' if self.color_from & 1 else 'mat0.rgb', 'C.a' if self.alpha_from & 1 else 'mat0.a'),
               'vec4 r0 = vec4(0.0), r1 = tev0, r2 = tev1, r3 = tev2, t']
        for n in range(self.stages):
            ref = self.how.get(0x28 + n // 2, 0) >> 12 * (n & 1)
            c, a = self.how.get(0xC0 + 2 * n, 0), self.how.get(0xC1 + 2 * n, 0)
            kind = self.how.get(0xF6 + n // 2, 0) >> (4 + 10 * (n & 1))
            light = (ref >> 7 & 7) < 2
            ras = 'ras' + self.swapped(a & 3) if light else 'vec4(0.0)' if (ref >> 7 & 7) == 7 else 'vec4(1.0)'
            if ref >> 6 & 1:
                say.append('t = P%d(%s%s)%s' % (ref & 7, self.place(ref >> 3 & 7), self.bend(n, size), self.swapped(a >> 2 & 3)))
            else:
                say.append('t = vec4(1.0)')
            k3, k1 = self.constant(kind & 31, False), self.constant(kind >> 5 & 31, True)
            colors = ['r0.rgb', 'r0.aaa', 'r1.rgb', 'r1.aaa', 'r2.rgb', 'r2.aaa', 'r3.rgb', 'r3.aaa', 't.rgb', 't.aaa', ras + '.rgb', ras + '.aaa',
                      'vec3(1.0)', 'vec3(0.5)', k3, 'vec3(0.0)']
            alphas = ['r0.a', 'r1.a', 'r2.a', 'r3.a', 't.a', ras + '.a', k1, '0.0']
            parts = []
            for v, names, bits, zero, one in ((c, colors, 4, 'vec3(0.0)', 'vec3(1.0)'), (a, alphas, 3, '0.0', '1.0')):
                at = 0 if bits == 4 else 4
                D, Cc, B, A = (names[v >> at + bits * x & (1 << bits) - 1] for x in range(4))
                bias, op, clamp, shift = v >> 16 & 3, v >> 18 & 1, v >> 19 & 1, v >> 20 & 3
                if bias == 3:                                   # a comparison: of the red, of several as one number, or of each
                    x, y = (A, B) if zero == '0.0' or shift == 3 else ('%s.r' % A, '%s.r' % B)
                    test = 'greaterThan' if not op else 'equal'
                    if zero != '0.0' and shift == 3:
                        s = '%s + %s * vec3(%s(%s, %s))' % (D, Cc, test, x, y)
                    else:
                        s = '%s + (%s %s %s ? %s : %s)' % (D, x, '==' if op else '>', y, Cc, zero)
                else:
                    m = mixed(A, B, Cc, zero, one)
                    s = m if D == zero and not op else '-(%s)' % m if D == zero else D if m == zero else '%s %s %s' % (D, '-' if op else '+', '(%s)' % m if op else m)
                    s = s if not bias else '%s %s 0.5' % (s, '+' if bias == 1 else '-')
                    s = s if not shift else '(%s) * %s' % (s, ('2.0', '4.0', '0.5')[shift - 1])
                parts.append(('sat(%s)' % s if clamp else s, v >> 22 & 3))
            say.append('t = vec4(%s, %s)' % (parts[0][0], parts[1][0]))
            say.append('r%d.rgb = t.rgb' % parts[0][1])
            say.append('r%d.a = t.a' % parts[1][1])
        return '; '.join(say), 'sat(r0.rgb)', 'sat(r0.a)'

    def cut(self):
        """Pixels less opaque than this are left out; None: none."""
        v = self.own.get(0xF3, 0x3F0000)
        tests = [(v >> 16 & 7, v & 255), (v >> 19 & 7, v >> 8 & 255)]
        ends = [(ref + (kind == 4)) / 255 for kind, ref in tests if kind in (4, 6) and ref + (kind == 4)]
        return max(ends) if ends and v >> 22 == 0 else min(ends) if len(ends) == 2 else ends[0] if ends else None

    def blend(self):
        """As the program numbers them (scenery.cpp)."""
        v = self.own.get(0x41, 0)
        if not v & 1:
            return 0
        if v >> 11 & 1:
            return 1
        return {(4, 5): 1, (4, 1): 2, (1, 5): 3, (1, 1): 4, (3, 1): 5, (2, 0): 6, (0, 2): 6, (1, 3): 5, (1, 0): 0}.get((v >> 8 & 7, v >> 5 & 7), 1)

    def depth(self):
        v = self.own.get(0x40, 0x17)
        return bool(v & 1), bool(v >> 4 & 1)
