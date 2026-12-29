"""New Super Mario Bros. U's fonts (Wii U) in the places of Deluxe's: a .bffnt of the same kind, the other way round in memory, with GX2's
pictures. That game has fewer: its letters without an outline are made here from those with one, and what its title font lacks (X, most
punctuation, accents) is its message font's."""
import struct

import numpy as np

import bfres
import deluxe
import gx2

# A sheet's format -> its number among GX2's
SHEETS = {0: 0x1A, 8: 0x34, 9: 0x35, 12: 0x34, 13: 0x35, 15: 0x33}


class Font(deluxe.Font):
    """The same as deluxe.Font."""

    def __init__(self, d):
        self.d, self.map, self.widths, self.cells, p = d, {}, {}, {}, struct.unpack_from('>H', d, 6)[0]
        for _ in range(struct.unpack_from('>H', d, 16)[0]):
            kind, size = d[p:p + 4], struct.unpack_from('>I', d, p + 4)[0]
            if kind == b'TGLP':
                self.w, self.h = d[p + 8], d[p + 9]
                self.each, _, self.form, self.across, self.down, self.sheet_w, self.sheet_h, self.at = struct.unpack_from('>IHHHHHHI', d, p + 12)
            elif kind == b'CWDH':
                a, b = struct.unpack_from('>HH', d, p + 8)
                self.widths.update({a + i: struct.unpack_from('>bBB', d, p + 16 + 3 * i) for i in range(b - a + 1)})
            elif kind == b'CMAP':
                a, b, how = struct.unpack_from('>HHH', d, p + 8)
                q = p + 20
                if how == 0:
                    first, = struct.unpack_from('>H', d, q)
                    self.map.update({c: first + c - a for c in range(a, b + 1)})
                elif how == 1:
                    glyphs = struct.unpack_from('>%dH' % (b - a + 1), d, q)
                    self.map.update({a + i: g for i, g in enumerate(glyphs) if g != 0xFFFF})
                else:
                    count, = struct.unpack_from('>H', d, q)
                    self.map.update(struct.unpack_from('>HH', d, q + 2 + 4 * i) for i in range(count))
            p += size
        self.mask, self.sheet = self.form in (8, 12), self.page(0)

    def page(self, n):
        """A sheet, RGBA."""
        w, h, kind = self.sheet_w, self.sheet_h, SHEETS[self.form]
        name, edge, size = gx2.FORMATS[kind]
        d = self.d[self.at + n * self.each:][:self.each]
        mode, pitch = gx2.level(w, h, edge, size, gx2.MACRO, 0)
        d = gx2.untiled(d, w, h, edge, size, mode, pitch, 0)
        return deluxe.picture(bfres.Texture('', w, h, name, True, (2, 2, 2, 2) if name == 'BC4' else (2, 3, 4, 5), [d]))[::-1]


# What the title's font doesn't have, from the font of the numbers, whose signs are of the same kind; and those that are another one's
# mirror image or lower: (from, mirrored, how much lower)
SIGNS = '"#$%&()*+,;=>?'
TURNED = {'<': ('>', True, 0), '\\': ('/', True, 0), '_': ('-', False, 26), '[': ('(', False, 0), ']': (')', False, 0), '{': ('(', False, 0), '}': (')', False, 0)}
# Deluxe's fonts of these letters: how much larger, their room (width, height), how far right and down in it, how much of the outline
# there is, how much nearer the next one is
KINDS = {'MarioFontOutline_86': (1, 92, 104, 0, 0, True, 0), 'MarioFontOutline_160': (1.862, 170, 192, 0, 0, True, 0),
         'MarioFontSolid_86': (1.163, 89, 103, -8.6, -9.2, False, 8), 'MarioFontSolid_42': (.614, 48, 55, -4.6, -4.8, False, 4.3)}
SMALLER = .88                                       # the numbers' signs beside the letters
LOW = 5                                             # Deluxe's letters are that much lower in their room


def resized(a, k, w, h, x, y):
    """A picture k times as large, moved by (x, y) in a new one of w x h."""
    a = np.pad(a, 4)
    at = lambda n, move, size: np.clip((np.arange(n) + .5 - move) / k - .5 + 4, 0, size - 1.001)
    u, v = at(w, x, a.shape[1]), at(h, y, a.shape[0])
    iu, iv = u.astype(int), v.astype(int)
    fu, fv = (u - iu)[None], (v - iv)[:, None]
    rows, more = a[iv], a[iv + 1]
    return (rows[:, iu] * (1 - fu) + rows[:, iu + 1] * fu) * (1 - fv) + (more[:, iu] * (1 - fu) + more[:, iu + 1] * fu) * fv


class Letters:
    """One of Deluxe's fonts of Mario's letters, out of this game's title font and its numbers."""

    mask = True

    def __init__(self, title, numbers, name):
        self.k, self.w, self.h, self.x, self.y, self.outline, nearer = KINDS[name]
        self.title, self.numbers, self.map, self.widths, self.made, self.cells = title, numbers, {}, {}, {}, {}
        for c in [*map(chr, title.map), *SIGNS, *TURNED, 'X']:
            code = ord(c)
            if code in self.map:
                continue
            v, (left, _, step) = self.letter(c)
            xs = np.nonzero((v > (.02 if self.outline else .75)).any(0))[0]
            self.map[code] = len(self.map)
            if not len(xs):
                self.widths[self.map[code]] = (0, 0, round(step * self.k))
            elif self.outline:
                self.widths[self.map[code]] = (round(left * self.k), min(round((xs[-1] + 1) * self.k) + 1, self.w), round(step * self.k))
            else:
                self.widths[self.map[code]] = (round((left + xs[0]) * self.k - nearer / 2), min(round((xs[-1] + 2 - xs[0]) * self.k) + 1, self.w),
                                               round(step * self.k - nearer))

    def letter(self, c):
        """As large as it is there: 0 where nothing is, .5 on the outline, 1 inside; and its widths."""
        if c not in self.made:
            if ord(c) in self.title.map:
                v, wide = self.title.cell(c, True), self.title.widths[self.title.map[ord(c)]]
                v = resized(v, 1, 92, 104, 0, LOW)
            elif c == 'X':
                v, (left, wide, step) = self.letter('x')
                v, wide = resized(v, 1.2, 92, 104, 0, -17.5), (round(left * 1.2), round(wide * 1.2), round(step * 1.2))
            elif c in SIGNS:
                light, show = self.numbers.cell(c)
                v, wide = np.clip(show, 0, 1) * .5 + np.clip((light - .12) / .25, 0, 1) * show * .5, self.numbers.widths[self.numbers.map[ord(c)]]
                xs = np.nonzero((v > .02).any(0))[0]
                n = (xs[-1] + 1 - xs[0]) * SMALLER
                v, wide = resized(v, SMALLER, 92, 104, -xs[0] * SMALLER, 86 * (1 - SMALLER)), (-3, round(n) + 1, round(n) - 6)
            else:
                other, mirrored, low = TURNED[c]
                v, wide = self.letter(other)
                if mirrored:
                    v = resized(v[:, ::-1], 1, 92, 104, wide[1] - 92, 0)
                v = resized(v, 1, 92, 104, 0, low)
            self.made[c] = v, wide
        return self.made[c]

    def value(self, c):
        """The letter in this font's room, with edges as sharp as if it was drawn so large."""
        if c not in self.cells:
            v = resized(self.letter(c)[0], self.k, self.w, self.h, self.x, self.y)
            if self.k > 1.2:                                # (each of its two edges by itself)
                sharper = lambda a: np.clip((a - .5) * self.k + .5, 0, 1)
                v = sharper(np.clip(v * 2, 0, 1)) * .5 + sharper(np.clip(v * 2 - 1, 0, 1)) * .5
            self.cells[c] = v
        return self.cells[c]

    def cell(self, c, whole=False):
        v = self.value(c)
        if not self.outline:
            v = np.clip((v - .75) * 2.5 + .5, 0, 1)
        return v if whole else (np.clip((v - .55) / .4, 0, 1), np.clip(v / .45, 0, 1))

    def raw(self, c):
        return self.cell(c, True)

    def glyph(self, c):
        light, show = self.cell(c)
        ys, xs = np.nonzero(show > .02)
        light = np.repeat(light[..., None], 3, -1)
        return light[ys.min():ys.max() + 1, xs.min():xs.max() + 1], show[ys.min():ys.max() + 1, xs.min():xs.max() + 1]

    def top(self, c):
        return np.nonzero(self.value(c) > .02)[0].min()


def font(game, name):
    """game: a wiiu.Game."""
    if name in KINDS:
        return Letters(Font(game.letters('MarioFontOutline_86')), Font(game.letters('MarioNumberFont')), name)
    return Font(game.letters(name))
