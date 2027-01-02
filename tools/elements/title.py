"""The pictures between the start and the map, for make.py: the Nintendo logo, the title's logo and copyright line, and the words
of the file select in Deluxe's Mario font.

Deluxe has no Nintendo logo (the Switch shows its own), so that one is drawn from the DS's: a shape of two colors whose edges
are where the DS's many shades say they are. The title's logo is cut from a large picture of it that the player has; without
one it is drawn from the DS's too. Beside that there is the logo of the game that the pack is from, without that one's "Wii", "U" or
"U Deluxe" (logos.py): the program's menu chooses.
"""
import collections
import json
import os
import re
import struct
import sys

import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, '..', '..', 'decomp', 'tools'), os.path.join(HERE, '..', 'textures'), os.path.join(HERE, '..', 'models')]
import common
import crisp
import ground
import ground_things as things
import logos
import ndsrom
import nintendo
import rom

S = 8                                   # new pixels to a DS pixel (make.py)
OUTLINE = 32                            # of the title's letters, in the pixels of a logo 2408 wide
LOGO, TILTED, LOGO_COLORS, LOGO_LAYOUT = ('UI_O_menu_title_logo_o_u_ncg.bin', 'd_2d_UI_O_menu_title_logo2_o_u_ncg.bin',
                                          'd_2d_UI_O_menu_title_logo_o_u_ncl.bin', 'UI_O_menu_title_logo_u.bncl')
ON_SCREEN = {'marioBros': (0, -13), 'super': (1, -1), 'new': (2, 3), 'logo': (5, 3)}      # which of the layout's places each has, how far to the right of it
FILES, FILES_COLORS = 'UI_O_menu_select_o_d_ncg.bin', 'd_2d_UI_O_menu_select_o_d_ncl.bin'
MODES = 'UI_O_menu_title_o_d_ncg.bin'
OPTIONS, OPTIONS_COLORS = 'UI_O_menu_option_o_d_ncg.bin', 'd_2d_UI_O_menu_option_o_d_ncl.bin'
NEAR = 'd_2d_I_M_tikei_demo_castle_%s.bin'  # what is before the castle: its characters, map and colors
BACK, BACK_COLORS = 'd_2d_UI_O_menu_common_o_d_nce_ncg.bin', 'd_2d_UI_O_menu_common_o_d_ncl.bin'


# ---- What the ROM has ----
class Code:
    """The pictures that are among the game's code (decomp/config/assets.txt says where)."""

    def __init__(self, path):
        self.rom, self.places = ndsrom.Rom(path), {}
        for line in common.data('decomp', 'config', 'assets.txt').splitlines():
            if line.strip() and line[0] != '#':
                module, at, size, name = line.split()
                self.places[name] = module, int(at, 16), int(size)

    def __getitem__(self, name):
        module, at, size = self.places[name]
        if self.rom.sha1 == rom.EU_SHA1 and module == 'ov001':
            # The three boot images moved together in A2DP.
            at += 0x020DF1C4 - 0x020CD144
        if module == 'main':
            base, image = self.rom.arm9_ram, self.rom.main
        else:
            o, = (o for o in self.rom.overlays if 'ov%03d' % o.id == module)
            base, image = o.ram, o.image
        return image[at - base:at - base + size]

    def text_font(self):
        if self.rom.sha1 == rom.EU_SHA1:
            # A2DP splits the shared font archive from the translated messages.
            block = next(b for b in self.rom.autoloads if b.ram == 0x02074E40)
            at = 0x02089960 - block.ram
            size, = struct.unpack_from('<I', block.image, at + 8)
            archive, index = block.image[at:at + size], 2
        else:
            archive, index = self['_ZN2FS7Archive19messageCommonBinaryE'], 3
        fonts = [data for _, data in rom.narc('', archive)]
        return Font(rom.unpack(fonts[index][4:]))


class Font:
    """The font the game writes its messages in (Nitro's: two bits a pixel)."""

    def __init__(self, d):
        self.map, self.widths, p = {}, {}, struct.unpack_from('<H', d, 12)[0]
        for _ in range(struct.unpack_from('<H', d, 14)[0]):
            kind, size = d[p:p + 4], struct.unpack_from('<I', d, p + 4)[0]
            if kind == b'PLGC':
                self.w, self.h, self.size = d[p + 8], d[p + 9], struct.unpack_from('<H', d, p + 10)[0]
                self.glyphs = d[p + 16:p + size]
            elif kind == b'HDWC':
                a, b = struct.unpack_from('<HH', d, p + 8)
                for i in range(b - a + 1):
                    self.widths[a + i] = struct.unpack_from('<bBb', d, p + 16 + 3 * i)
            elif kind == b'PAMC':
                a, b, how = struct.unpack_from('<HHI', d, p + 8)
                q = p + 20
                if how == 0:
                    self.map.update({a + i: struct.unpack_from('<H', d, q)[0] + i for i in range(b - a + 1)})
                elif how == 1:
                    self.map.update({a + i: struct.unpack_from('<H', d, q + 2 * i)[0] for i in range(b - a + 1)})
                else:
                    self.map.update(struct.unpack_from('<HH', d, q + 2 + 4 * i) for i in range(struct.unpack_from('<H', d, q)[0]))
            p += size
        self.map = {c: g for c, g in self.map.items() if g != 0xFFFF}

    def width(self, text):
        return sum(self.widths[self.map[ord(c)]][2] + 1 for c in text)

    def draw(self, text, w=256, h=32, y=8, color=13, px=None):
        """A line in the middle, as FontRenderer draws it: its shadow, 1 pixel lower, twice, and then the letters. (px: into it.)"""
        px = np.zeros((h, w), np.uint8) if px is None else px
        width = self.width(text)
        for dx, dy, light in ((0, 1, 2), (1, 1, 2), (0, 0, 3)):
            x = (w - width + 1) // 2 + dx
            for c in text:
                g = self.map[ord(c)]
                left, _, step = self.widths[g]
                bits = np.unpackbits(np.frombuffer(self.glyphs, np.uint8, self.size, g * self.size)).reshape(-1, 2)
                on = (bits[:self.w * self.h] @ [2, 1] > 0).reshape(self.h, self.w)
                for r, k in zip(*np.nonzero(on)):
                    if k < step and 0 <= x + left + k < w and y + dy + r < h:
                        px[y + dy + r, x + left + k] = color + light - 1
                x += step + 1
        return px


def lines(d, number):
    """The texts of a message file as lines, each with its color: 0 to 2 (FontString::paletteIndices). number: what the game puts
    in place of one."""
    n, size = struct.unpack_from('<HH', d, 0x28)
    texts, out = d.find(b'DAT1') + 8, []
    for i in range(n):
        at, color = texts + struct.unpack_from('<I', d, 0x30 + i * size)[0], 0
        out.append([['', 0]])
        while True:
            c, = struct.unpack_from('<H', d, at)
            if c == 0:
                break
            if c == 0x1A:                       # an escape sequence: its bytes, its group, its tag and its parameter
                length, group, tag, what = struct.unpack_from('<BBHH', d, at + 2)
                if group == 0xFF:
                    color = what
                else:
                    out[-1][-1][0] += number
                at += length
            elif c == 10:
                out[-1].append(['', color])
            else:
                if not out[-1][-1][0]:
                    out[-1][-1][1] = color
                out[-1][-1][0] += chr(c)
            at += 2 if c != 0x1A else 0
    return out


def messages(d):
    """The texts of a message file."""
    n, size = struct.unpack_from('<HH', d, 0x28)
    texts = d[d.find(b'DAT1') + 8:]
    out = []
    for i in range(n):
        at, = struct.unpack_from('<I', d, 0x30 + i * size)
        end = at
        while texts[end:end + 2] != b'\0\0':
            end += 2
        out.append(texts[at:end].decode('utf-16-le'))
    return out


def lists():
    """The sprites of the title's pictures: name -> [(x, y, w, h, tile, palette)]."""
    if getattr(sys, 'frozen', False):
        return json.loads(common.data('title_sprites.json'))       # (tools/hd/nsmb_hd.spec)
    out = {}
    for name, body in re.findall(r'GXOamAttr\s+TitlePictures::(\w+)Picture\[\] = \{(.*?)\n\};', common.data('decomp', 'src', 'Title', 'TitlePictures.cpp'), re.S):
        out[name] = [tuple(int(v, 0) for v in s) for s in
                     re.findall(r'SPRITE\((-?\d+), (-?\d+), SPRITE_(\d+)X(\d+), (\w+), (\w+)', body)]
    return out


# ---- Shapes ----
def flood(room, x, y):
    """What can be reached from a place without leaving the room (a mask): up, down and sideways."""
    out = np.zeros_like(room)
    out[y, x] = room[y, x]
    while True:
        had = np.count_nonzero(out)
        for axis in (1, 0):
            a, r = (out, room) if axis else (out.T, room.T)
            flat, inside = a.ravel(), r.ravel()
            starts = np.pad(inside, (1, 0))[:-1] < inside           # the runs of each row: one that has a place in it is whole
            starts[::r.shape[1]] = inside[::r.shape[1]]
            run = np.cumsum(starts) * inside
            hit = np.zeros(run.max() + 1, bool)
            hit[run[flat]] = True
            hit[0] = False
            a[:] = hit[run].reshape(a.shape)
        if np.count_nonzero(out) == had:
            return out


def grow(mask, r):
    """What is within r pixels of the shape, with a soft edge."""
    n = int(np.ceil(r)) + 1
    out = np.zeros_like(mask)
    wide = np.pad(mask, n)
    for dy in range(-int(r), int(r) + 1):
        w = np.sqrt(r * r - dy * dy)
        rows = wide[n + dy:n + dy + mask.shape[0]]
        best = rows
        whole, reach = int(w), 0
        while reach < whole:                                # (twice as wide each time)
            step = min(reach + 1, whole - reach)
            best = np.maximum(best, np.maximum(np.roll(best, step, 1), np.roll(best, -step, 1)))
            reach += step
        far = np.maximum(np.roll(rows, whole + 1, 1), np.roll(rows, -whole - 1, 1)) * (w - whole)
        out = np.maximum(out, np.maximum(best, far)[:, n:-n])
    return out


def corners(mask, r, straight):
    """The squares that an outline of r pixels has beyond the square corners of a shape (grow() rounds them off)."""
    out = np.zeros_like(mask)

    def run(a):
        """Where the next pixels down are all set, but for the first ones, which a soft corner may lack."""
        n = np.cumsum(np.pad(a, ((1, straight), (0, 0))), 0)
        return n[straight:-1] - n[3:-1 - straight + 3] == straight - 3
    for fy in (1, -1):
        for fx in (1, -1):
            on = (mask > .5)[::fy, ::fx]                    # (its upper left corners)
            side = run(on & ~np.pad(on, ((0, 0), (1, 0)))[:, :-1])
            top = run((on & ~np.pad(on, ((1, 0), (0, 0)))[:-1]).T).T
            here = np.zeros_like(out)
            for y, x in zip(*np.nonzero(side & top)):
                here[max(y - r, 0):y + 1, max(x - r, 0):x + 1] = 1
            out = np.maximum(out, here[::fy, ::fx])
    return out


def polygon(points, w, h, over=4):
    """Its inside, 0 to 1."""
    im = Image.new('L', (w * over, h * over))
    ImageDraw.Draw(im).polygon([(x * over, y * over) for x, y in points], fill=255)
    return np.asarray(im.resize((w, h), Image.BOX), np.float32) / 255


def cross(p, u, q, v):
    """Where two lines meet: through p along u, through q along v."""
    t = ((q[0] - p[0]) * v[1] - (q[1] - p[1]) * v[0]) / (u[0] * v[1] - u[1] * v[0])
    return p + t * u


def burst(inside):
    """The corners of a star with many points, from its picture: the straight lines along its edges, and where they meet."""
    ys, xs = np.nonzero(inside)
    c = np.array([(xs.min() + xs.max()) / 2, (ys.min() + ys.max()) / 2])
    turns = np.linspace(0, 2 * np.pi, 7200, endpoint=False)
    way = np.stack([np.cos(turns), np.sin(turns)], 1)
    r = np.zeros(len(turns))
    far = np.arange(0, max(inside.shape), .5)
    for i, u in enumerate(way):
        x, y = (np.clip((c[k] + far * u[k]).astype(int), 0, inside.shape[1 - k] - 1) for k in (0, 1))
        r[i] = far[np.argmin(inside[y, x])]
    # (its tips and its notches: the farthest and nearest around)
    n, tips = 60, []
    wrap = np.concatenate([r[-n:], r, r[:n]])
    for i in range(len(r)):
        near = wrap[i:i + 2 * n + 1]
        for sign in (1, -1):
            if sign * r[i] == (sign * near).max() and (not tips or i - tips[-1][0] > 12):
                tips.append((i, sign))
    if tips[0][0] + len(r) - tips[-1][0] < 12:              # (the same one at both ends)
        tips.pop()
    tips = [t for k, t in enumerate(tips) if t[1] != tips[k - 1][1]]
    points = [c + r[i] * way[i] for i, _ in tips]
    lines = []
    for k, (i, _) in enumerate(tips):
        j = tips[(k + 1) % len(tips)][0] + (len(r) if k + 1 == len(tips) else 0)
        some = np.arange(i + (j - i) * .2, i + (j - i) * .8).astype(int) % len(r)
        edge = c + r[some, None] * way[some]
        middle = edge.mean(0)
        u = np.linalg.svd(edge - middle)[2][0]
        lines.append((middle, u if u @ (points[(k + 1) % len(points)] - points[k]) > 0 else -u))
    return lines


def around(lines, wider=0.0):
    """The corners of the shape between the lines, each moved out by so many pixels."""
    moved = [(p + wider * np.array([u[1], -u[0]]), u) for p, u in lines]
    return [cross(*moved[k - 1], *moved[k]) for k in range(len(moved))]


# ---- Fitting a large picture to the DS's ----
def place(a, m, w, h):
    """The part of a picture (premultiplied, 0 to 1) that lands in w by h; m takes a place in it to one in the picture."""
    s = max(np.hypot(m[0, 0], m[1, 0]), 1e-6)
    src, k = a, 1
    while s / k > 2:                                        # (halved until a step is a pixel or so)
        src = src[:src.shape[0] // 2 * 2, :src.shape[1] // 2 * 2]
        src = (src[::2, ::2] + src[1::2, ::2] + src[::2, 1::2] + src[1::2, 1::2]) / 4
        k *= 2
    y, x = np.mgrid[:h, :w] + .5
    u, v = ((m[i, 0] * x + m[i, 1] * y + m[i, 2]) / k - .5 for i in (0, 1))
    x0, y0 = np.floor(u).astype(int), np.floor(v).astype(int)
    fx, fy = (u - x0)[..., None], (v - y0)[..., None]

    def at(yy, xx):
        inside = (xx >= 0) & (yy >= 0) & (xx < src.shape[1]) & (yy < src.shape[0])
        return src[np.clip(yy, 0, src.shape[0] - 1), np.clip(xx, 0, src.shape[1] - 1)] * inside[..., None]
    return ((at(y0, x0) * (1 - fx) + at(y0, x0 + 1) * fx) * (1 - fy) + (at(y0 + 1, x0) * (1 - fx) + at(y0 + 1, x0 + 1) * fx) * fy)


def matrix(p):
    """p: scale across and down (picture pixels to a DS pixel), turn, and where the DS's 0, 0 is in the picture."""
    c, s = np.cos(p[2]), np.sin(p[2])
    return np.array([[p[0] * c, p[0] * s, p[3]], [-p[1] * s, p[1] * c, p[4]]])


def fit(a, want, weight, p, steps, over=2):
    """The place (matrix's five numbers) where the picture looks most like the DS's, from near it."""
    def error(p):
        m = matrix(p) @ np.diag([1 / over, 1 / over, 1])
        got = place(a, m, want.shape[1] * over, want.shape[0] * over)
        got = got.reshape(want.shape[0], over, want.shape[1], over, -1).mean((1, 3))
        return float((((got - want) ** 2).sum(-1) * weight).sum())
    p, steps = np.array(p, float), np.array(steps, float)
    k = 1                                                   # (halved once for all: place() would do it every time)
    while p[0] / over / k > 2:
        a = a[:a.shape[0] // 2 * 2, :a.shape[1] // 2 * 2]
        a = (a[::2, ::2] + a[1::2, ::2] + a[::2, 1::2] + a[1::2, 1::2]) / 4
        k *= 2
    scale = np.array([1 / k, 1 / k, 1, 1 / k, 1 / k])
    p, steps = p * scale, steps * scale
    best = error(p)
    for _ in range(60):
        moved = False
        for i in range(5):
            for sign in (1, -1):
                q = p.copy()
                q[i] += sign * steps[i]
                e = error(q)
                if e < best:
                    p, best, moved = q, e, True
                    break
        if not moved:
            steps /= 2
            if steps[3] < p[0] * .02:
                break
    return p / scale, best


def drawn(ds, new_at):
    """A large picture of the title's logo from the DS's small ones (name -> RGBA), for who has none: its letters with sharp edges,
    their outline and what is behind them, and "New" with straight edges. new_at: where that is in the whole one (y, x)."""
    def letters(a, k):
        a = a[..., :3].min(-1) * (a[..., 3] > 0)
        return crisp.channel(np.where(a < 90, 0, a), k, .8) / 255          # (the DS's outline has some lighter colors)

    whole = ds['logo'].astype(np.float32)
    light = whole[..., :3].min(-1) * (whole[..., 3] > 0) / 255
    show = whole[..., 3] / 255
    # Where the two lines are in the whole one; how wide the outline is, and how far it goes to the lower right.
    at, lines = {}, {}
    for name in ('super', 'marioBros'):
        a = ds[name].astype(np.float32)
        ys, xs = np.nonzero(a[..., :3].min(-1) * (a[..., 3] > 0) > 128)
        a = lines[name] = np.pad(a[ys.min():ys.max() + 1, xs.min():xs.max() + 1], ((1, 1), (1, 1), (0, 0)))
        want = a[..., :3].min(-1) / 255
        h, w = want.shape
        at[name] = min(((y, x) for y in range(light.shape[0] - h + 1) for x in range(light.shape[1] - w + 1)),
                       key=lambda p: float(((light[p[0]:p[0] + h, p[1]:p[1] + w] - want) ** 2).sum()))
    k = 3
    small = np.zeros((show.shape[0] * k, show.shape[1] * k), np.float32)
    for name, a in lines.items():
        part = letters(a, k)
        y, x = (v * k for v in at[name])
        small[y:y + part.shape[0], x:x + part.shape[1]] = np.maximum(small[y:y + part.shape[0], x:x + part.shape[1]], part)
    known = np.ones(show.shape, bool)                       # (not "New", nor the TM)
    known[:at['marioBros'][0] + 6, :at['super'][1] - 3] = known[:, at['marioBros'][1] + lines['marioBros'].shape[1] + 12:] = False
    best = None
    for wide in np.arange(2, 4.1, 1 / 3):
        edge = grow(small, wide * k) > .5
        behind = edge.copy()
        for far in range(1, 14 * k):
            behind[far:, far:] |= edge[:-far, :-far]
            e = float((((behind.reshape(show.shape[0], k, -1, k).mean((1, 3)) - show) ** 2) * known).sum())
            if best is None or e < best[0]:
                best = e, wide, far / k
    print('the drawn logo: an outline of %.1f pixels, %.1f to the lower right, off by %.4f' % (best[1], best[2], best[0] / known.sum()))

    k = 12
    h, w = (v * k for v in show.shape)
    white = np.zeros((h, w), np.float32)
    for name, a in lines.items():
        part = letters(a, k)
        y, x = (v * k for v in at[name])
        white[y:y + part.shape[0], x:x + part.shape[1]] = np.maximum(white[y:y + part.shape[0], x:x + part.shape[1]], part)
    r = best[1] * k
    edge = np.maximum(grow(white, r), corners(white, round(r), round(r)))
    black = edge.copy()
    step, far = 1, round(best[2] * k)                       # (twice as far each time)
    done = 0
    while done < far:
        step = min(done + 1, far - done)
        black[step:, step:] = np.maximum(black[step:, step:], black[:-step, :-step].copy())
        done += step
    full = np.pad(black, 1) > .5                            # (nothing shows through between the two lines)
    black = np.where((full | flood(~full, 0, 0))[1:-1, 1:-1], black, 1).astype(np.float32)
    color = np.repeat(white[..., None], 3, -1)

    # "New": the star's edges are straight lines; its white rim is as wide as the DS's.
    a = ds['new'].astype(np.float32)
    big = crisp.enlarge(a, k)
    solid = (big[..., 3] > 128) & (big[..., 0] > 128)       # (yellow or white, without the letters)
    star = burst(~flood(~solid, 0, 0))
    n, m = a.shape[0] * k, a.shape[1] * k
    outline, rim, yellow = (polygon(around(star, v * k), m, n) for v in (1.5, 0, -1.6))
    text = 1 - np.clip(crisp.channel(np.where(a[..., 3] > 0, a[..., 0], 255), k, .8) / 255 * 1.4 - .2, 0, 1)
    fill = a[(a[..., 0] > 200) & (a[..., 2] < 60) & (a[..., 3] > 0)]
    values, counts = np.unique(fill[:, :3], axis=0, return_counts=True)
    fill = values[np.argmax(counts)] / 255
    new = np.repeat(rim[..., None], 3, -1) * (1 - yellow[..., None]) + fill * yellow[..., None]
    new *= 1 - (text * (yellow > .5))[..., None]
    y, x = new_at
    room = max(-y, 0) * k, max(-x, 0) * k
    color, black = np.pad(color, ((room[0], 0), (room[1], 0), (0, 0))), np.pad(black, ((room[0], 0), (room[1], 0)))
    y, x = y * k + room[0], x * k + room[1]
    part = slice(y, y + n), slice(x, x + m)
    color[part] = color[part] * (1 - outline[..., None]) + new
    black[part] = np.maximum(black[part], outline)
    out = np.dstack([color, black]) * 255
    ys, xs = np.nonzero(black > .5)
    return np.clip(out[ys.min():ys.max() + 1, xs.min():xs.max() + 1], 0, 255)


class Title:
    """m: make.Maker."""

    def __init__(self, m, rom_path, logos=()):
        self.m, self.d, self.logos = m, m.d, logos
        self.code, self.lists = Code(rom_path), lists()
        self.font = self.code.text_font()

    # -- the DS's pictures of several sprites --
    def canvas(self, name, file, step):
        """The DS's picture as RGBA, and where its middle is in it."""
        parts = self.lists[name]
        x0, y0 = min(p[0] for p in parts), min(p[1] for p in parts)
        w, h = max(p[0] + p[2] for p in parts) - x0, max(p[1] + p[3] for p in parts) - y0
        out = np.zeros((h, w, 4), np.uint8)
        for x, y, pw, ph, tile, row in reversed(parts):
            px = self.m.sprite_px(file, tile * step, pw, ph, True)
            color = common.rgb(self.m.palette(LOGO_COLORS if step == 4 else FILES_COLORS, row, 16)[px])
            part = out[y - y0:y - y0 + ph, x - x0:x - x0 + pw]
            part[px > 0] = np.dstack([color, np.full(px.shape, 255)])[px > 0]
        return out, (x0, y0)

    def put(self, name, file, step, whole, colors):
        """whole, a new picture as large as the DS's, in place of its sprites."""
        parts = self.lists[name]
        x0, y0 = min(p[0] for p in parts), min(p[1] for p in parts)
        for x, y, w, h, tile, row in parts:
            px = self.m.sprite_px(file, tile * step, w, h, True)
            if not px.any():
                continue
            at = (y - y0) * S, (x - x0) * S
            self.m.sprite((file, tile * step), (w, h), ((colors, row),), lambda box: [whole[at[0]:at[0] + h * S, at[1]:at[1] + w * S]])

    # -- text in Deluxe's fonts --
    def line(self, text, font, fill, edge_color, height, low=None):
        return line(self.d.font(font), text, fill, edge_color, height, low)

    # -- the start --
    def boot(self):
        """The Nintendo logo: a background of 16 colors, whose characters are made one by one."""
        px = np.frombuffer(rom.unpack(self.code['_ZN9BootScene9logoTilesE']), np.uint8)
        px = np.stack([px & 15, px >> 4], -1).reshape(-1, 8, 8)
        colors = np.frombuffer(self.code['_ZN9BootScene11logoPaletteE'], '<u2') & 0x7FFF
        screen = np.frombuffer(rom.unpack(self.code['_ZN9BootScene10logoScreenE']), '<u2').reshape(-1, 32)[:24]
        whole = np.vstack([np.hstack([px[e & 1023] for e in row]) for row in screen])
        row = int(screen[12, 16] >> 12)
        shades = common.rgb(colors[row * 16:row * 16 + 16]).astype(np.float32)
        red, white = shades[1:][np.argmin(shades[1:, 1])], np.array([255, 255, 255], np.float32)
        cover = np.where(whole > 0, (white[1] - shades[whole][..., 1]) / (white[1] - red[1]), 0)
        ys, xs = np.nonzero(cover > .02)
        x0, y0 = xs.min() - 2, ys.min() - 2
        logo, off = nintendo.draw(cover[y0:y0 + 44, x0:x0 + 162].astype(np.float32), S)
        print('the Nintendo logo: off by %.4f a pixel' % (off / logo.size * S * S))
        new = np.zeros((192 * S, 256 * S), np.float32)
        new[y0 * S:(y0 + 44) * S, x0 * S:(x0 + 162) * S] = logo
        new = np.dstack([red * new[..., None] + white * (1 - new[..., None]), np.full(new.shape, 255)]).astype(np.float32)
        for r, k in np.ndindex(24, 32):
            part = px[screen[r, k] & 1023]
            if (part != part[0, 0]).any():
                self.m.add(int(common.char_keys(part[None])[0]), 1, 8, 8, part, colors[row * 16:row * 16 + 16],
                           [new[r * 64:r * 64 + 64, k * 64:k * 64 + 64]])
        self.m.shown.append((common.rgb(colors[row * 16 + whole[y0:y0 + 44, x0:x0 + 162]]), whole[y0:y0 + 44, x0:x0 + 162] > 0,
                             new[y0 * S:(y0 + 44) * S, x0 * S:(x0 + 162) * S], 'Nintendo'))

    # -- the title --
    def copyright(self):
        ds, _ = self.canvas('copyright', LOGO, 4)
        ys, xs = np.nonzero(ds[..., 3])
        box = xs.min(), ys.min(), xs.max() + 1 - xs.min(), ys.max() + 1 - ys.min()
        line = self.line('\u00a92006 Nintendo', 'MessageFontOutline_42', (0, 0, 0), (250, 250, 250), 97 * 2)
        self.put('copyright', LOGO, 4, self.m.fit(line, ds.shape[1::-1], box, fill=True), LOGO_COLORS)

    def places(self):
        """Where the DS's title has its pictures on the screen, one after the other."""
        return np.frombuffer(self.m.files[LOGO_LAYOUT], '<u2')[4:].reshape(-1, 4)[:, :2] & 0xFFF

    def drawn_logo(self):
        ds = {name: self.canvas(name, LOGO, 4) for name in ('logo', 'new', 'super', 'marioBros')}
        x, y = (self.places()[2] + np.array(ds['new'][1])) - (self.places()[5] + np.array(ds['logo'][1]))
        return Image.fromarray(drawn({name: a for name, (a, _) in ds.items()}, (int(y), int(x))).astype(np.uint8))

    def title_logo(self):
        """From the first of the player's pictures that is the same logo; else from the DS's own."""
        for logo in self.logos:
            try:
                return self.one_logo(logo)
            except (IndexError, ValueError, OSError) as e:
                print('logo: a picture is not used: %s' % e)
        self.one_logo(None)

    def one_logo(self, logo):
        Image.MAX_IMAGE_PIXELS = None
        a = Image.open(logo).convert('RGBA') if logo else self.drawn_logo()
        a = np.asarray(a.resize((2408, round(a.height * 2408 / a.width)), Image.BOX), np.float32) / 255
        h, w = a.shape[:2]
        # Its parts. "New" is what isn't black or white, with the white line around it; the letters are the rest of the white.
        yellow = (a[..., 0] - a[..., 2] > .3) & (a[..., 3] > .5)
        white = a[..., :3].min(-1) * a[..., 3]
        ys, xs = np.nonzero(yellow)
        star = ~flood(~flood((white > .5) | yellow, xs[0], ys[0]), 0, 0)         # (with the letters in it)
        new, spread = self.star(a, star)
        wider = np.pad(star, 4)
        wider = np.max([np.roll(wider, (y, x), (0, 1)) for y in (-4, 0, 4) for x in (-4, 0, 4)], 0)[4:-4, 4:-4]
        letters = np.where(wider, 0, white).astype(np.float32)
        rows = np.nonzero(~(letters[:, w // 2:] > .5).any(1))[0]                # (between the two lines)
        middle = int(np.median(rows[(rows > h * .35) & (rows < h * .6)]))
        upper, lower = letters.copy(), letters.copy()
        upper[middle:] = 0
        lower[:middle] = 0
        lower = self.whole_a(lower)
        a[..., :3] *= a[..., 3:]

        # The whole logo as the DS's has it: where, how large. (The TM is not in the picture; and the sprites leave out the upper
        # part of "New", which the title has as a picture of its own right behind.)
        ds, corner = self.canvas('logo', LOGO, 4)
        want = ds.astype(np.float32) / 255
        want[..., :3] *= want[..., 3:]
        weight = np.ones(ds.shape[:2])
        weight[:, self.lists['logo'][0][0] - corner[0] + 10:] = 0
        ys, xs = np.nonzero(want[..., 3] * weight)
        k = w / (xs.max() + 1 - xs.min())
        weight[:ds.shape[0] * 2 // 5, :ds.shape[1] * 2 // 5] = 0
        p, e = fit(a, want, weight, (k, k, 0, -xs.min() * k, h - (ys.max() + 1) * k), (k * .02, k * .02, .002, k, k))
        print('logo: %.2f x %.2f pixels to one of the DS\'s, turned %.2f degrees, off by %.4f' % (p[0], p[1], np.degrees(p[2]), e / weight.sum()))
        if logo and e > .06 * weight.sum():
            raise ValueError('it is another logo')
        fine = np.diag([1 / S, 1 / S, 1])
        whole = straight(place(a, matrix(p) @ fine, ds.shape[1] * S, ds.shape[0] * S))
        self.trademark(whole, ds)
        self.put('logo', LOGO, 4, whole, LOGO_COLORS)
        spots = self.places()
        at = spots[5] + np.array(corner) + (3, 0)                               # (of the DS's picture on the screen)

        # "New" where the whole logo has it, so that nothing shifts when that takes its place.
        ds, corner = self.canvas('new', LOGO, 4)
        here = spots[2] + np.array(corner) + (3, 0)
        q = matrix(p) @ np.array([[1 / S, 0, here[0] - at[0]], [0, 1 / S, here[1] - at[1]], [0, 0, 1]])
        q[:, 2] += spread
        self.put('new', LOGO, 4, straight(place(new, q, ds.shape[1] * S, ds.shape[0] * S)), LOGO_COLORS)

        # The two lines, upright and tilted, each with an outline as wide as the whole logo's.
        cut = {}
        for line, mask in (('super', upper), ('marioBros', lower)):
            ys, xs = np.nonzero(mask > .1)
            room = OUTLINE + 4
            x0, y0 = xs.min(), ys.min()
            part = np.pad(mask[y0:ys.max() + 1, x0:xs.max() + 1], room)
            cut[line] = part, np.maximum(grow(part, OUTLINE), corners(part, OUTLINE, OUTLINE))
        for name, file in (('super', LOGO), ('marioBros', LOGO), ('superTilted', TILTED), ('marioBrosTilted', TILTED)):
            mask, dark = cut[name.replace('Tilted', '')]
            ds, corner = self.canvas(name, file, 4)
            want = (ds[..., :3].min(-1) * (ds[..., 3] > 0)).astype(np.float32)[..., None] / 255
            ys, xs = np.nonzero(want[..., 0] > .5)
            sy, sx = np.nonzero(mask > .5)
            turn = 0.0
            if 'Tilted' in name:                                                # (how the line's feet climb)
                feet = [(x, ys[xs == x].max()) for x in np.unique(xs)]
                turn = float(np.arctan(np.polyfit(*zip(*feet), 1)[0]))
            m = matrix((p[0], p[1], turn, 0, 0))
            t = np.array([sx.mean(), sy.mean()]) + .5 - m[:, :2] @ (np.array([xs.mean(), ys.mean()]) + .5)
            r, e = fit(mask[..., None].copy(), want, np.ones(ds.shape[:2]), (p[0], p[1], turn, *t), (p[0] * .01, p[1] * .01, .01, p[0], p[1]))
            print('%s: %.2f x %.2f, turned %.2f degrees, off by %.4f' % (name, r[0], r[1], np.degrees(r[2]), e / ds[..., 0].size))
            self.put(name, file, 4, straight(place(np.dstack([mask, mask, mask, dark]), matrix(r) @ fine, ds.shape[1] * S, ds.shape[0] * S)), LOGO_COLORS)

    def tilted(self, name, mask, picture, k):
        """A line as the DS's hangs there: turned as much, its middle where that one's is. k: its pixels to one of the DS's."""
        ds, _ = self.canvas(name, TILTED, 4)
        want = (ds[..., :3].min(-1) > 128) & (ds[..., 3] > 0)
        ys, xs = np.nonzero(want)
        feet = [(x, ys[xs == x].max()) for x in np.unique(xs)]
        m = matrix((k, k, float(np.arctan(np.polyfit(*zip(*feet), 1)[0])), 0, 0))
        middle = lambda v: np.array([v.min() + v.max() + 1]) / 2
        sy, sx = np.nonzero(mask > .5)
        m[:, 2] = np.concatenate([middle(sx), middle(sy)]) - m[:, :2] @ np.concatenate([middle(xs), middle(ys)])
        self.put(name, TILTED, 4, straight(place(picture, m @ np.diag([1 / S, 1 / S, 1]), ds.shape[1] * S, ds.shape[0] * S)), LOGO_COLORS)

    def spot(self, name):
        """Where the title has the middle of a picture on the screen."""
        at, right = ON_SCREEN[name]
        return self.places()[at].astype(int) + (right, 0)

    def room_for(self, logo):
        """The later games' logos are laid out otherwise (SUPER is farther to the right), and only where the DS has sprites can anything
        be seen: the largest size at which all of it has room, near the DS's place. -> (what gives the matrix for a picture whose
        corner is at a place of the screen, how far the lines are from their places in the whole logo while they are alone)."""
        def room(*names):
            out = np.zeros((260, 340), bool)                    # (from 40 pixels beside the screen on)
            for name in names:
                spot = self.spot(name) + 40
                for x, y, w, h, tile, _ in self.lists[name]:
                    if self.m.sprite_px(LOGO, tile * 4, w, h, True).any():
                        out[spot[1] + y:spot[1] + y + h, spot[0] + x:spot[0] + x + w] = True
            return out

        def edge(a, off=(0, 0)):
            m = np.pad(a[..., 3] > .5, 1)
            inner = m[1:-1, 1:-1] & m[:-2, 1:-1] & m[2:, 1:-1] & m[1:-1, :-2] & m[1:-1, 2:]
            ys, xs = np.nonzero(m[1:-1, 1:-1] & ~inner)
            pick = slice(None, None, max(len(xs) // 1500, 1))
            return np.stack([xs[pick], ys[pick]], -1) + .5 + off

        def cut(points, k, at, where):
            x, y = np.floor(points.T / k + np.reshape(at, (2, 1)) + 40).astype(int)
            good = (x >= 0) & (y >= 0) & (x < where.shape[1]) & (y < where.shape[0])
            return len(x) - np.count_nonzero(where[y[good], x[good]])
        # The DS's letters: MARIO BROS. as wide as there is the size to begin with.
        ds, corner = self.canvas('logo', LOGO, 4)
        light = (ds[..., :3].min(-1) > 128) & (ds[..., 3] > 0)
        light[:, self.lists['logo'][0][0] - corner[0]:] = False                 # (the TM)
        xs, sx = np.nonzero(light[ds.shape[0] // 2:])[1], np.nonzero(logo.lower > .5)[1]
        size = (np.ptp(sx) + 1) / (np.ptp(xs) + 1)
        whole, star = edge(logo.whole), edge(logo.new, logo.new_at)
        everywhere, alone = room('logo', 'new'), room('new')
        ys, xs = np.nonzero(alone)
        found, top, left = None, ys.min() - 40, np.nonzero(everywhere)[1].min() - 40
        for small in np.arange(1, .8, -.01):                    # (as far down as it goes: the DS's is lower than most that fit)
            k = size / small
            for x, y in sorted(((x, y) for x in np.arange(0, 12, .5) for y in np.arange(0, 12, .5)), key=lambda v: v[0] - v[1]):
                at = np.array([left + x, top + y]) - np.array([whole[:, 0].min(), star[:, 1].min()]) / k
                if cut(star, k, at, alone) <= len(star) // 100 and cut(whole, k, at, everywhere) == 0:
                    found = k, at, small
                    break
            if found:
                break
        if not found:
            raise ValueError('it has no room')
        k, at, small = found
        moved = {}
        for name, line in zip(('super', 'marioBros'), logo.lines):
            points, where = edge(line), room(name)
            moved[name] = min(((x, y) for x in range(-9, 10) for y in range(-4, 5)), key=lambda d: (cut(points, k, np.add(at, d), where), abs(d[0]) + abs(d[1])))
            print('%s: %d of %d points of its edge cut off, moved by %s' % (name, cut(points, k, np.add(at, moved[name]), where), len(points), moved[name]))
        print('the game\'s logo: %.0f%% as large as the DS\'s, at %.1f, %.1f' % (small * 100, *at))

        def matrix_at(corner):
            return np.array([[k, 0, (corner[0] - at[0]) * k], [0, k, (corner[1] - at[1]) * k]])
        return matrix_at, {name: np.array(d) for name, d in moved.items()}

    def game_logo(self):
        """The logo of the game that the pack is from, as pictures of its own (make.Maker.logo)."""
        held, shown, self.m.items = self.m.items, len(self.m.shown), collections.OrderedDict()
        try:
            star = crisp.enlarge(self.canvas('new', LOGO, 4)[0].astype(np.float32), 6)
            star = ~flood(~((star[..., 3] > 128) & (star[..., 0] > 128)), 0, 0)
            logo = logos.Logo(self.d.logo(), np.array(around(burst(star))))
            place_, moved = self.room_for(logo)
            for name, picture in (('logo', logo.whole), ('new', logo.new), ('super', logo.lines[0]), ('marioBros', logo.lines[1])):
                ds, corner = self.canvas(name, LOGO, 4)
                m = place_(np.array(corner) + self.spot(name) - moved.get(name, 0)) @ np.diag([1 / S, 1 / S, 1])
                if name == 'new':
                    m[:, 2] -= logo.new_at
                whole = straight(place(picture, m, ds.shape[1] * S, ds.shape[0] * S))
                if name == 'logo':
                    ys, xs = np.nonzero(whole[..., 3] > 128)
                    self.trademark(whole, ds, (xs.max() / S + 2, ys.max() / S))
                self.put(name, LOGO, 4, whole, LOGO_COLORS)
            k = place_((0, 0))[0, 0]
            for name, mask, picture in (('superTilted', logo.upper, logo.lines[0]), ('marioBrosTilted', logo.lower, logo.lines[1])):
                self.tilted(name, mask, picture, k)
            self.m.logo = self.m.items
        except (IndexError, KeyError, ValueError, OSError) as e:
            print('the game\'s logo is not used: %s: %s' % (type(e).__name__, e))
            del self.m.shown[shown:]
        self.m.items = held

    @staticmethod
    def whole_a(lower):
        """The A of MARIO, into which "New" reaches: a letter that is the same on both sides."""
        ys, _ = np.nonzero(lower > .5)
        row = lower[ys.max() - 60] > .5                                         # (near the feet: M has three, A two)
        edges = np.nonzero(np.diff(row.astype(int)))[0] + 1
        part = lower[:, edges[6]:edges[9]]
        lower = lower.copy()
        lower[:, edges[6]:edges[9]] = np.maximum(part, part[:, ::-1])
        return lower

    @staticmethod
    def star(a, inside):
        """"New" alone, the black line all around it: in a picture that much larger on each side."""
        lines, room = burst(inside), 60
        h, w = inside.shape
        # How wide the line is: where there is nothing behind it.
        ys, xs = np.nonzero(inside)
        part = slice(0, (ys.min() + ys.max()) // 2), slice(0, (xs.min() + xs.max()) // 2)
        wide = min(np.arange(8, 40, .5), key=lambda v: float(((polygon(around(lines, v), w, h, 1) - a[..., 3])[part] ** 2).sum()))
        print('"New": %d corners, a line of %.1f pixels around it' % (len(lines), wide))
        move = lambda points: [p + room for p in points]
        dark = polygon(move(around(lines, wide)), w + 2 * room, h + 2 * room)
        light = polygon(move(around(lines)), w + 2 * room, h + 2 * room)[..., None]
        color = np.pad(np.where(inside[..., None], a[..., :3], 1), ((room, room), (room, room), (0, 0)), constant_values=1)
        return np.dstack([color * light, dark]), room

    def trademark(self, whole, ds, corner=None):
        """The TM beside the logo. (corner: where its lower left one is, if not where the DS has it.)"""
        x0 = self.lists['logo'][0][0] - min(p[0] for p in self.lists['logo']) + 8
        ys, xs = np.nonzero(ds[:, x0:, 3] * (ds[:, x0:, :3].max(-1) > 128))
        box = x0 + xs.min(), ys.min(), xs.max() + 1 - xs.min(), ys.max() + 1 - ys.min()
        if corner is not None:
            box = int(np.ceil(corner[0])), int(corner[1]) + 1 - box[3], *box[2:]
        whole[:, (box[0] - 1) * S:] = 0
        a = self.line('TM', 'MessageFontOutline_42', (0, 0, 0), (255, 255, 255), 97 * 2)
        a = self.m.fit(a, ds.shape[1::-1], box, fill=True)
        whole[:, (box[0] - 1) * S:] = a[:, (box[0] - 1) * S:]

    # -- the windows with texts over a level and the map: the pause menus, the questions --
    def dialog_lines(self, name, number):
        for file in self.m.translations(name):
            yield from enumerate(lines(self.m.files[file], number))

    def font_for(self, text, message=False):
        """Keep shared text in the same face when an accent only exists in the message font."""
        names = ('MarioFontOutline_86', 'MessageFontOutline_42')
        if message:
            names = names[::-1]
        for name in names:
            f = self.d.font(name)
            if all(ord(c) in f.map for c in text):
                return f
        return None

    def message(self, text, palette, parts, w, h, label, menu=False):
        # The DS draws centered text before splitting it into sprites. Empty
        # sprites have no key, and the pointers stay at the DS line widths.
        bar = h == 32
        px = np.zeros((h, w), np.uint8)
        for k, (t, color) in enumerate(text):
            self.font.draw(t, w, h, 8 if bar else k * 19, 11 if color == 2 else 13, px)
        # The two halves of Sì / Sí share the S. Some dialogs also
        # share a first line but need different accents on later lines.
        font = self.font_for(''.join(t for t, _ in text), message=not (bar or menu))
        if font is None:
            for x, y, pw, ph in parts:
                self.m.add_text(px[y:y + ph, x:x + pw], palette)
            return

        whole = np.zeros((h * S, w * S, 4), np.float32)
        for k, (t, color) in enumerate(text):
            if not t.strip():
                continue
            fill = (255, 255, 255) if bar else common.rgb(palette[[13 if color == 2 else 15]])[0]
            a = line(font, t, fill, (24, 24, 24), (20 if bar else 16) * S)
            ys, xs = np.nonzero(a[..., 3] > 8)
            a = a[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
            cy = 16 if bar else k * 19 + 8
            y = cy * S - a.shape[0] // 2
            if h == 96 and not px[64:].any():
                y = min(y, 64 * S - a.shape[0])
            # A line can run through two rows of sprites. Stay within the
            # populated area on both rows, including the tail of the last line.
            room = min(w - 4, self.font.width(t) + 1)
            for x, top, pw, ph in parts:
                if top * S >= y + a.shape[0] or (top + ph) * S <= y:
                    continue
                if not px[top:top + ph, x:x + pw].any():
                    room = min(room, max(2 * x - w, w - 2 * (x + pw)))
            if room * S < a.shape[1]:
                a = np.asarray(Image.fromarray(a.astype(np.uint8)).resize((room * S, a.shape[0]), Image.LANCZOS))
            x = (w * S - a.shape[1]) // 2
            whole[y:y + a.shape[0], x:x + a.shape[1]] = a

        if menu or bar:
            # Unlike the file buttons these labels are drawn only once.
            whole = shade(whole, (24, 24, 24), S)
        for x, y, pw, ph in parts:
            part = px[y:y + ph, x:x + pw]
            if part.any():
                self.m.add(common.sprite_key(part), 2, pw, ph, part, palette, [whole[y * S:(y + ph) * S, x * S:(x + pw) * S]])
        self.m.shown.append((common.rgb(palette[px]), px > 0, whole, label))

    def dialogs(self):
        """The game writes them into sprites (TextBox): 224 by 96 pixels for a text, 64 by 16 for each answer."""
        window = [(0, 0, 64, 64), (64, 0, 64, 64), (128, 0, 64, 64), (192, 0, 32, 64),
                  (0, 64, 64, 32), (64, 64, 64, 32), (128, 64, 64, 32), (192, 64, 32, 32)]
        answer = [(0, 0, 32, 16), (32, 0, 32, 16)]
        done = set()
        palette = self.m.palette('UI_O_1P_game_in_o_ud_ncl.bin', 0, 16)     # the map has the same colors
        for file, number in (('course.bmg', '5'), ('game.bmg', '20')):
            for i, text in self.dialog_lines(file, number):
                w, h, parts = (64, 16, answer) if i < 2 else (224, 96, window)
                key = w, tuple(map(tuple, text))
                if key in done or i in (2, 3, 4) or (file, i) == ('course.bmg', 5):
                    continue
                done.add(key)
                menu = i in ((13, 14) if file == 'course.bmg' else (10, 11, 12))
                self.message(text, palette, parts, w, h, '%s %d' % (file, i), menu)

    def pointers(self):
        """The player selector and the pause menu. The DS flips its pause pointer for the right side."""
        try:
            arrow = self.d.icon('PaArrowBtnR', 'ArrowLL_00')
        except (KeyError, FileNotFoundError, StopIteration):
            # Some layouts only provide one of the two icons.
            pass
        else:
            for cell, picture in ((429, arrow), (421, arrow[:, ::-1])):
                for row in (0, 1):
                    a = picture.astype(np.float32)
                    if row:
                        a[..., 1:] *= [0.1, 0.1, 1]
                    self.m.sprite((OPTIONS, cell), (16, 32), ((OPTIONS_COLORS, row),),
                                  lambda box: [self.m.fit(a, (16, 32), box, fill=True)])
        try:
            pointer = self.d.icon('Command', 'KeyArrow_00')
        except (KeyError, FileNotFoundError, StopIteration):
            return
        self.m.sprite(('UI_O_menu_common_window_o_u_ncg.bin', 0), (8, 16), (('UI_O_1P_game_in_o_ud_ncl.bin', 0),),
                      lambda box: [self.m.fit(np.rot90(pointer), (8, 16), box, fill=True)])

    def options(self):
        """OptionsMenuPictures, shared by the pause screens on the map and in a level."""
        for first, width, labels in (
                (265, 64, ('Sound', 'Son', 'Sound', 'Suono', 'Sonido')),
                (281, 112, ('Headphones', 'Ecouteurs', 'Kopfhörer', 'Cuffie', 'Auriculares')),
                (309, 112, ('Stereo', 'Stéréo', 'Stereo', 'Stereo', 'Estéreo')),
                (337, 112, ('Surround', 'Surround', 'Surround', 'Surround', 'Envolvente')),
                (365, 96, ('Controls', 'Contrôles', 'Steuerung', 'Comandi', 'Controles')),
                (389, 64, ('Dash', 'Foncer', 'Rennen', 'Scatto', 'Acelerar')),
                (405, 64, ('Jump', 'Sauter', 'Springen', 'Salto', 'Saltar')),
                (437, 48, ('OK', 'OK', 'O.K.', 'OK', 'Aceptar'))):
            for file, text in self.m.captions(OPTIONS, *labels):
                parts = [self.m.sprite_px(file, first + x // 4, min(32, width - x), 16, True) for x in range(0, width, 32)]
                self.label(parts, text, 3 if first == 437 else 2, 'option', first)

        self.option_keys()
        self.control_group()

    def control_group(self):
        # The DS flips the blue half of the controls diagram when A/B and X/Y
        # swap roles. Keep the middle join solid and antialias the diagonal.
        seen = set()
        for file in self.m.translations(OPTIONS):
            for first, size in ((152, 64), (216, 32), (232, 32)):
                px = self.m.sprite_px(file, first, size, size, True)
                key = common.sprite_key(px)
                if key in seen:
                    continue
                seen.add(key)
                y, x = (np.mgrid[:size * S, :size * S] + .5) / S
                if first == 152:
                    # The translated sheets move the diagonal one pixel to the left.
                    intercept = 32 + np.count_nonzero(px[32])
                    side = (intercept - x - y) / np.sqrt(2)
                    end = np.minimum(y - 5, 59 - y)
                    r = np.where(y < 32, 3.5, 8)
                    d = np.minimum(end, side) - np.maximum(0, r - np.abs(end - side)) ** 2 / (4 * r)
                elif first == 232:
                    d = 5 - np.hypot(np.maximum(10 - x, 0), np.maximum(10 - y, 0))
                else:
                    d = y - 5
                alpha = np.clip(d * S + .5, 0, 1)
                for row in (0, 1):
                    a = np.empty((*d.shape, 4), np.float32)
                    a[..., 3] = alpha * 255
                    palette = self.m.palette(OPTIONS_COLORS, row, 16)
                    a[..., :3] = common.rgb(palette[[12]])[0]
                    self.m.add(key, 2, size, size, px, palette, [a])

    def option_keys(self):
        # The game swaps the light and dark keys with the control scheme.
        font = self.font_for('ABXY', message=True)
        if font is None:
            return
        y, x = np.mgrid[:16 * S, :16 * S] + .5
        circle = np.clip(7.9 * S + .5 - np.hypot(x - 8 * S, y - 8 * S), 0, 1)
        for i, (c, base, ink) in enumerate((('A', 3, 4), ('B', 5, 6), ('X', 6, 5), ('Y', 4, 3))):
            px = self.m.sprite_px(OPTIONS, 248 + 4 * i, 16, 16, True)
            mask = font.cell(c)[0]
            letter = self.m.fit(np.dstack([mask] * 4) * 255, (16, 16), (4, 3.25, 8, 9.5))[..., 3:] / 255
            for row in range(4):
                palette = self.m.palette(OPTIONS_COLORS, row, 16)
                bg, fg = common.rgb(palette[[base, ink]])
                a = np.dstack([bg * (1 - letter) + fg * letter, circle * 255])
                self.m.add(common.sprite_key(px), 2, 16, 16, px, palette, [a])

    # -- the file select --
    def back(self):
        """The file select's button to the title: Deluxe's arrow for going back on the DS's plate, in the DS's colors (the second
        ones are for the moment it is pressed). The DS has it as three sprites: the arrow, the plate and its shadow."""
        n, over = 32 * S, 4                             # (drawn this much larger, for smooth edges)
        big = n * over
        y, x = np.mgrid[:big, :big].astype(np.float32) / (S * over) + .5 / (S * over)

        def smaller(a):
            return a.reshape((n, over, n, over) + a.shape[2:]).mean((1, 3))

        def plate(x0, y0, x1, y1, r):
            dx, dy = np.abs(x - (x0 + x1) / 2) - (x1 - x0) / 2 + r, np.abs(y - (y0 + y1) / 2) - (y1 - y0) / 2 + r
            return np.hypot(np.maximum(dx, 0), np.maximum(dy, 0)) + np.minimum(np.maximum(dx, dy), 0) <= r

        shape = self.m.d.icon('PaReturnBtn', 'ReturnArrow_00')[..., 3].astype(np.uint8)
        ys, xs = np.nonzero(shape > 127)
        shape = shape[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
        h = 17.4                                        # (the arrow's height without its edge)
        w = h * shape.shape[1] / shape.shape[0]
        size = tuple(int(round(v * S * over)) for v in (w, h))
        arrow = np.zeros((big, big), bool)
        left, top = (int(round((16 - v / 2) * S * over)) for v in (w, h))
        arrow[top:top + size[1], left:left + size[0]] = np.asarray(Image.fromarray(shape).resize(size, Image.LANCZOS)) > 127
        edge = grow(arrow.astype(np.float32), 1.15 * S * over) > .5
        low = int(.8 * S * over)                        # (thicker to the lower right, as the DS's)
        edge[low:, low:] |= edge[:-low, :-low]
        whole, inner = plate(2, 2, 30, 30, 2.2), plate(3, 3, 29, 29, 1.6)
        light = x + y < 32                              # which of the bevel's two sides
        rivets = [(px, py) for px in (6, 26) for py in (6, 26)]
        knob = np.any([np.hypot(x - px, y - py) <= 1.15 for px, py in rivets], 0)
        under = np.any([np.hypot(x - px - .75, y - py - .75) <= 1.2 for px, py in rivets], 0)

        for row in (0, 1):
            colors = common.rgb(self.m.palette(BACK_COLORS, row, 16)).astype(np.float32)

            def painted(parts):
                a, show = np.zeros((big, big, 3), np.float32), np.zeros((big, big), np.float32)
                for mask, color in parts:
                    a[mask], show[mask] = colors[color], 1
                a, show = smaller(a), smaller(show)
                return np.concatenate([a / np.maximum(show, 1e-3)[..., None], show[..., None] * 255], -1)
            for cell, parts in ((0, [(edge, 11), (arrow, 12)]),
                                (16, [(whole & ~light, 13), (whole & light, 15), (inner, 14), (under, 13), (knob, 15)]),
                                (32, [(whole, 1)])):
                self.m.sprite((BACK, cell), (32, 32), ((BACK_COLORS, row),), lambda box: [painted(parts)])

    def near(self):
        """The ground, bushes and fences before the castle: the same as in a level of the first world, but looked up by the character."""
        m, d = self.m, self.m.d
        chars = m.cells(NEAR % 'ncg', False)
        cells = np.frombuffer(m.files[NEAR % 'nsc'], '<u2').reshape(64, 64)
        first = 50                                          # the row that the tallest bush begins in, 6 above the ground's edge
        a = np.zeros((14 * 8 * S, 64 * 8 * S, 4), np.float32)
        tiles = ground.Tiles(d)
        for y in range(4):                                  # (the map's rows are the same four blocks, moved; the last two share characters with the first two)
            for x in range(32):
                n = (x + (0, 0, 3, 2)[y]) % 4
                a[384 + y * 128:512 + y * 128, x * 128:x * 128 + 128] = tiles.tile('1.1-1_1', 0xF3 + n if y == 0 else 0xE2 + n % 2)
        rail = fence(d)
        for x in (*range(29, 37, 4), *range(45, 57, 4)):
            a[3 * 64:6 * 64, x * 64:x * 64 + 256] = rail
        for model, high, wide, x, flip in (('M', 26, 33, 343, False), ('S', 29, 34, 477, True), ('S', 20, 26, 498, False), ('M', 34, 40, 516, False),
                                           ('M', 31, 40, 566, True), ('LL', 46, 72, 540, False)):
            b = things.bush(d, model, high, wide)
            b = b[:, ::-1] if flip else b
            for turn in (0, 512):                           # (the map goes on at its other end)
                things.put(a, b, x - turn, 48)
        for y in range(14):
            for x in range(64):
                e = int(cells[first + y, x])
                px = chars[(e & 0x3FF) - 0xC0]
                if (px == px[0, 0]).all():
                    continue
                part = a[y * 64:y * 64 + 64, x * 64:x * 64 + 64]
                key = int(common.char_keys(px[None])[0])
                m.part[key, 1] = 2                          # (levels have them too)
                m.add(key, 1, 8, 8, px, m.palette(NEAR % 'ncl', ((e >> 12) - 2) * 16, 256), [part])

    def label(self, parts, text, rows, kind=None, first=None):
        """Render the entire caption before cutting it back into the original sprites."""
        px = np.hstack(parts)
        ys, xs = np.nonzero(px)
        box = xs.min(), ys.min(), xs.max() + 1 - xs.min(), ys.max() + 1 - ys.min()
        size = px.shape[::-1]
        f = self.font_for(text)
        colors = OPTIONS_COLORS if kind == 'option' else FILES_COLORS
        # Jump is dark on a light edge. OK changes color independently.
        indices = [2, 1] if first == 405 else [1, 7] if first == 437 else [1, 2]
        seen = set()
        for row in range(rows):
            palette = self.m.palette(colors, row, 16)
            key = palette[indices].tobytes()
            if key in seen:
                continue
            seen.add(key)
            if f is None:
                for part in parts:
                    self.m.add_text(part, palette)
                continue
            edge, fill = common.rgb(palette[indices]).astype(int)
            low = (255, 176, 0) if fill[0] > 200 and fill[2] < 60 else fill * .86
            if kind == 'world':
                whole = world_label(self.m, text, size, fill, edge, low)
            elif kind in ('mini', 'versus'):
                # The first sprite is identical in several translations. Keep
                # its prefix in exactly the same place, even when the tail varies.
                if kind == 'mini':
                    spans = [('Mini', 0, 36), (text[4:], 36, 58)]
                else:
                    vs = text.split()[1]
                    spans = [('Mario', 0, 51), (vs.rstrip('.'), 55, 21)]
                    if vs.endswith('.'):
                        spans.append(('.', 77, 5))
                    spans.append(('Luigi', 83 if vs == 'vs' else 88, 45 if vs == 'vs' else 49))
                whole = fragments(f, spans, fill, edge, low, size, 0, 15)
            # These option captions also share their first sprite across languages.
            elif first == 365 and text in ('Controls', 'Contrôles', 'Controles'):
                whole = shared_line(f, text, 'Controles', size, (0, 2, 70, 11), fill, edge, low)
            elif first == 309 and text in ('Stereo', 'Stéréo'):
                whole = shared_line(f, text, 'Stereo', size, (23, 2, 66, 13), fill, edge, low)
            else:
                a = line(f, text, fill, edge, 208, low, even=True)
                x, y, w, h = box
                if kind == 'file':
                    y, h = .5, 14
                if text.isdigit():
                    h = 11 if kind == 'world_digit' else 14
                    y = 3 if kind == 'world_digit' else .5
                    w = min(size[0] - .5, h * .88)
                    x = (size[0] - w) / 2
                whole = self.m.fit(a, size, (x, y, w, min(h, 15 - y)), fill=True)
            whole = shade(whole, edge, S // 4)
            x = 0
            for part in parts:
                h, w = part.shape
                if part.any():
                    self.m.add(common.sprite_key(part), 2, w, h, part, palette, [whole[:, x * S:(x + w) * S]])
                x += w
            if row == 0:
                self.m.shown.append((common.rgb(palette[px]), px > 0, whole, text))

    def files(self):
        words = [
            (('World', 'Monde', 'Welt', 'Mondo', 'Mundo'), 135, 16),
            (('New', 'Nouveau', 'Neu', 'Nuovo', 'Nuevo'), 119, 32),
            (('File', 'Fichier', 'Datei', 'File', 'Archivo'), 95, 32),
            (('Yes', 'Oui', 'Ja', 'Sì', 'Sí'), 147, 16),
            (('No', 'Non', 'Nein', 'No', 'No'), 170, 16),
            (('Copy', 'Copier', 'Kopieren', 'Copia', 'Copiar'), 186, 32),
            (('Erase', 'Effacer', 'Löschen', 'Canc.', 'Borrar'), 202, 32),
        ]
        for labels, first, width in words:
            for file, text in self.m.captions(FILES, *labels):
                parts = [self.m.sprite_px(file, first, 32, 16, True), self.m.sprite_px(file, first + 8, width, 16, True)]
                self.label(parts, text, 13, {135: 'world', 95: 'file'}.get(first))
        for kind, count in (('world', 8), ('file', 3)):
            for i in range(1, count + 1):
                _, _, w, h, tile, _ = self.lists[kind + str(i)][0]
                self.label([self.m.sprite_px(FILES, tile, w, h, True)], str(i), 13, kind + '_digit')
        self.modes()
        palette = self.m.palette(FILES_COLORS, 0, 16)
        parts = [(x, 0, 64, 32) for x in range(0, 256, 64)]
        for file in self.m.translations('data.bmg'):
            for text in messages(self.m.files[file]):
                self.message([(text, 0)], palette, parts, 256, 32, text)

    def modes(self):
        """The two rows below the files come from the title sheet, with a pitch of 32 tiles."""
        for kind, words, first, width in (
                ('mini', ('Minigames', 'Mini-jeux', 'Minispiele', 'Minigiochi', 'Minijuegos'), 128, 96),
                ('versus', ('Mario Vs. Luigi', 'Mario vs Luigi', 'Mario vs. Luigi', 'Mario Vs Luigi', 'Mario vs. Luigi'), 78, 144)):
            for file, text in self.m.captions(MODES, *words):
                cells = self.m.cells(file, True)
                px = np.vstack([np.hstack(cells[i:i + width // 8]) for i in (first, first + 32)])
                self.label(np.split(px, range(32, width, 32), axis=1), text, 3, kind)


def fragments(f, spans, fill, edge, low, size, y, height):
    """Align the baseline of pieces shared across languages, including descenders and punctuation."""
    whole = np.zeros((size[1] * S, size[0] * S, 4), np.float32)
    reference = line(f, 'MiniLuigi', fill, edge, 208, low, even=True)
    ys = np.nonzero(reference[..., 3] > 8)[0]
    for word, x, width in spans:
        a = line(f, word, fill, edge, 208, low, even=True)
        xs = np.nonzero(a[..., 3] > 8)[1]
        a = a[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
        im = Image.fromarray(a.astype(np.uint8)).resize((width * S, height * S), Image.LANCZOS)
        whole[y * S:(y + height) * S, x * S:(x + width) * S] = im
    return whole


def shade(a, color, offset):
    """Extend the outline down and right. The DS usually draws a second, offset copy of the same sprite.
    Cover its colored interior, including at the joints between sprites, before splitting the caption."""
    out = a.copy()
    alpha = a[..., 3:] / 255
    under = np.zeros_like(alpha)
    under[offset:, offset:] = alpha[:-offset, :-offset] * (1 - alpha[offset:, offset:])
    out[..., :3] = (a[..., :3] * alpha + color * under) / np.maximum(alpha + under, 1e-6)
    out[..., 3:] = (alpha + under) * 255
    return out


def shared_line(f, word, layout, size, box, fill, edge, low):
    """Keep the same advances and crop for translations that share part of a sprite sheet."""
    a = line(f, word, fill, edge, 208, low, even=True, layout=layout)
    ref = line(f, layout, fill, edge, 208, low, even=True)
    ys, xs = np.nonzero(ref[..., 3] > 8)
    x, y, w, h = box
    # Include the space above the lowercase letters for the circumflex and acute accent.
    top = max(0, ys.min() - 16) if layout in ('Controles', 'Stereo') else ys.min()
    crop = a[top:ys.max() + 1, xs.min():xs.max() + 1]
    result = np.zeros((size[1] * S, size[0] * S, 4), np.float32)
    extra = min(y * S, round((ys.min() - top) * h * S / (ys.max() + 1 - ys.min())))
    image = Image.fromarray(crop.astype(np.uint8)).resize((w * S, h * S + extra), Image.LANCZOS)
    result[y * S - extra:(y + h) * S, x * S:(x + w) * S] = image
    return result


def world_label(m, word, size, fill, edge, low):
    """French and Italian share the left sprite. Italian and Spanish share the right one on file select."""
    f = m.d.font('MarioFontOutline_86')
    if size[0] == 48:
        box = (4, 3, 32, 11) if word == 'Welt' else (0, 3, 43, 11)
    else:
        box = (9, 1, 46, 14) if word == 'Welt' else (3, 1, 58, 14)
    if word in ('Monde', 'Mondo', 'Mundo'):
        return shared_line(f, word, 'Monde', size, box, fill, edge, low)
    return m.fit(line(f, word, fill, edge, 208, low, even=True), size, box, fill=True)


def line(f, text, fill, edge_color, height, low=None, gap=0.0, even=False, layout=None):
    """A line of text: height pixels from one line to the next; as wide as it gets. low: its color at the bottom (even: of the line, as
    Deluxe has it, not of the letters); gap: more room between two letters, in widths of the font's largest."""
    x, parts = f.w // 2, []
    for i, c in enumerate(text):
        left, _, step = f.widths[f.map[ord(c)]]
        if layout is not None:
            step = f.widths[f.map[ord(layout[i])]][2]
        parts.append((x + left, c))
        x += step + round(gap * f.w)
    light, show = np.zeros((f.h, x + f.w), np.float32), np.zeros((f.h, x + f.w), np.float32)
    for x, c in parts:
        if c != ' ':
            a = f.cell(c)
            for whole, part in zip((light, show), a):
                at = whole[:, x:x + f.w]
                np.maximum(at, part, out=at)
    k = height / f.h
    size = max(round(light.shape[1] * k), 1), max(round(height), 1)
    light, show = (np.asarray(Image.fromarray(a).resize(size, Image.LANCZOS)) for a in (light, show))
    sharp = max(k * 1.6, 1.2)
    light, show = (np.clip((a - .5) * sharp + .5, 0, 1) for a in (light, show))
    fill = np.array(fill, np.float32)
    if low is not None:
        ys = np.nonzero((light > .5).any(1))[0]
        v = np.clip((np.arange(size[1]) - ys.min()) / (ys.max() - ys.min()), 0, 1)[:, None, None] ** 1.3
        if even:
            v = np.linspace(0, 1, size[1])[:, None, None]
        fill = fill * (1 - v) + np.array(low, np.float32) * v
    light = light[..., None]
    return np.dstack([fill * light + np.array(edge_color, np.float32) * (1 - light), show * 255]).astype(np.float32)


def straight(a):
    """From colors weighed by how much shows, 0 to 1, to colors as they are, 0 to 255."""
    out = a.copy()
    out[..., :3] /= np.maximum(out[..., 3:], 1e-3)
    return np.clip(out * 255, 0, 255).astype(np.float32)


def fence(d):
    """Four planks and a rail, 32 x 24 DS pixels, that go on at both ends; of the wood of the doors in Deluxe's castle. The Wii game has one of its own."""
    if d.wii:
        return np.concatenate([np.concatenate([d.cell('Pa1_nohara', n) for n in row], 1) for row in ((0xB3, 0xB4), (0xC3, 0xC4))])[8 * S:]
    k = 4                                                   # (drawn larger, for smooth edges)
    w, h = 32 * S * k, 24 * S * k
    wood = d.wood()
    wood = np.clip((wood - wood.mean((0, 1))) * 1.5 + np.float32([226, 164, 124]), 0, 255)
    out = np.zeros((h, w, 4), np.float32)
    y, x = np.mgrid[0:h, 0:w].astype(np.float32) / (S * k)

    def plank(left, top, right, bottom, turned, part, light, corner):
        """A board with its corners cut and its edges lit from the upper left."""
        px, py = x, y
        if left < 0:
            px = (x + 4) % 32 - 4
        ends = np.minimum(px - left, right - px), np.minimum(py - top, bottom - py)
        inside = np.minimum(np.minimum(*ends), (ends[0] + py - top) / 1.414 - corner)
        along, across = ((px - left) / 32, (py - top) / 16 + part) if turned else (py / 32 + part, (px - left) / 16 + part)
        a = wood[(along * wood.shape[0]).astype(int) % wood.shape[0], (across * wood.shape[1]).astype(int) % wood.shape[1]]
        lit = np.where(inside < .9, np.where((px - left < right - px) | (py - top < 1.4), 1.22, .62), 1.0)
        near = np.clip(inside / .9, 0, 1)[..., None]
        a = a * light * (lit[..., None] * (1 - near ** 2) + near ** 2)
        a = a * np.clip(.55 + inside / .6, 0, 1)[..., None]
        show = np.clip(inside * S * k / 2, 0, 1)[..., None]
        out[..., :3] = a * show + out[..., :3] * (1 - show)
        out[..., 3:] = show * 255 + out[..., 3:] * (1 - show)
    plank(-9, 9.5, 99, 13.5, True, .1, .72, -9)
    # (the lower thirds of the second and the third are the same character)
    for left, top, right, part, light in ((1.2, 2.2, 8.6, .05, 1.0), (9.4, 1.6, 16.4, .3, .94), (17.4, 2.6, 24.4, .3, .94), (25.2, 4.2, 30.6, .75, .97)):
        plank(left, top, right, 30, False, part, light, 1.5)
    return things.resize(np.clip(out, 0, 255), 32 * S, 24 * S)


def add(m, rom_path, logos=()):
    """m: make.Maker; logos: large pictures that may be the title's logo, transparent around it."""
    t = Title(m, rom_path, logos)
    t.boot()
    t.copyright()
    t.title_logo()
    t.game_logo()
    t.dialogs()
    t.pointers()
    t.options()
    t.back()
    t.files()
    t.near()
