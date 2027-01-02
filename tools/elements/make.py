"""The elements pack: New Super Mario Bros. U Deluxe's coins, blocks, items and HUD in place of the DS game's pictures of them.

    python tools/elements/make.py ROM ROMFS PACK.nsmbhd [SHEET.png] [--logo LOGO.png] [--wii-textures FOLDER]

ROM is the player's own New Super Mario Bros., ROMFS the extracted files of the player's own New Super Mario Bros. U Deluxe.
SHEET shows each picture of the DS's beside its new one. LOGO is a large picture of New Super Mario Bros.' logo, transparent around
it, for the title; without one that keeps the DS's. FOLDER has a texture pack of New Super Mario Bros. Wii for Dolphin: what it has
larger than Deluxe is from there (dolphin.py).

TABLES (below) say which picture of which of the ROM's files is what; the program finds them by their contents, as it does a
texture pack's (pc/render/hdtex.cpp, which describes the file). A picture 8 DS pixels wide becomes 64 pixels wide.

A level's HUD is put together from a sheet of its own (hud.py). Elsewhere Deluxe's digits have to fit in the DS's place. title.py has
the pictures from the start to the file select, menu.py the lettering of the program's own menus. ground.py has the levels' ground,
stones and plants, which are looked up by whole blocks, not by characters.
"""
import collections
import hashlib
import os
import struct
import sys

import numpy as np
import zstandard
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, '..', 'textures'), os.path.join(HERE, '..', 'models')]
import common
import flats
import ground
import ground_things
import hud
import make_pack
import menu
import nsbmd
import pipes
import places
import rom
import sprites
import title
from deluxe import opened
from workers import Pool

S = 8                                   # new pixels to a DS pixel
HUD_SHEET = 1                           # pc/render/hdtex.cpp: kHudKey
COIN, QUESTION, BRICK, PLAYER = 1, 2, 3, 4  # the loops: pc/render/capture.h, Frame::loops; PLAYER: Mario's picture, Luigi's
COIN_FRAMES = 32
LOGO = 3                                # the part of the pack that the title's logo of the game it is from is (0: blocks, 1: the HUD, 2: the ground)

GAME = 'UI_O_1P_game_in_o_ud_ncl.bin'
SELECT = 'UI_O_1P_course_select_o_ud_ncl.bin'
INTRO = 'd_2d_UI_O_1P_course_in_demo_o_u_ncl.bin'
BLOCKS = 'd_2d_A_J_jyotyu%s_ncl.bin'
THEMES = ('', '_B', '_R', '_W')         # the blocks' palettes: the common one, underground's blue, the desert's, gray


# ---- Pictures (RGBA, float, 0 to 255) ----
def resize(a, w, h):
    """With the colors weighed by how much each pixel shows."""
    a = np.asarray(a, np.float32)
    show = a[..., 3:] / 255
    parts = np.concatenate([a[..., :3] * show, a[..., 3:]], -1)
    how = Image.LANCZOS if w > a.shape[1] or h > a.shape[0] else Image.BOX if w * 4 <= a.shape[1] else Image.LANCZOS
    out = np.stack([np.asarray(Image.fromarray(parts[..., c]).resize((w, h), how)) for c in range(4)], -1)
    out[..., :3] /= np.maximum(out[..., 3:] / 255, 1e-3)
    return np.clip(out, 0, 255)


def smooth(a):
    """A picture of the DS's S times as large, with its steps rounded off (each doubling fills a corner that two sides agree on)."""
    a = np.asarray(a, np.float32)
    for _ in range(3):
        p = np.pad(a, ((1, 1), (1, 1), (0, 0)), 'edge')
        up, down, left, right = p[:-2, 1:-1], p[2:, 1:-1], p[1:-1, :-2], p[1:-1, 2:]
        same = lambda x, y: (np.abs(x - y).sum(-1, keepdims=True) < 60)
        mix = lambda x, y, u, v: np.where(same(x, y) & ~same(x, u) & ~same(y, v), x, a)
        a = np.stack([np.stack([mix(left, up, down, right), mix(up, right, left, down)], 2),
                      np.stack([mix(down, left, right, up), mix(right, down, up, left)], 2)], 1).reshape(a.shape[0] * 2, a.shape[1] * 2, 4)
    h, w = a.shape[:2]
    return resize(resize(a, w // 4, h // 4), w, h)


def seen(a, least=8):
    """Without the empty rows and columns around it."""
    ys, xs = np.nonzero(np.asarray(a)[..., 3] > least)
    return a[ys.min():ys.max() + 1, xs.min():xs.max() + 1]


def over(canvas, a, x, y):
    """a on the canvas."""
    h, w = a.shape[:2]
    x0, y0, x1, y1 = max(x, 0), max(y, 0), min(x + w, canvas.shape[1]), min(y + h, canvas.shape[0])
    if x0 >= x1 or y0 >= y1:
        return
    a, b = a[y0 - y:y1 - y, x0 - x:x1 - x].astype(np.float32), canvas[y0:y1, x0:x1]
    p, q = a[..., 3:] / 255, b[..., 3:] / 255
    show = p + q * (1 - p)
    b[..., :3] = (a[..., :3] * p + b[..., :3] * q * (1 - p)) / np.maximum(show, 1e-6)
    b[..., 3:] = show * 255


def bleed(a):
    """What does not show gets the color of what is nearest, so that no other mixes in at the edges."""
    if a[..., 3].min() > 8:
        return np.clip(a.astype(np.float32) + .5, 0, 255).astype(np.uint8)
    a = a.astype(np.float32)
    color, weight = a[..., :3] * (a[..., 3:] / 255), a[..., 3:] / 255
    levels = [(color, weight)]
    while min(levels[-1][0].shape[:2]) > 1:
        c, w = levels[-1]
        h2, w2 = c.shape[0] // 2, c.shape[1] // 2
        levels.append(tuple(x[:h2 * 2, :w2 * 2].reshape(h2, 2, w2, 2, -1).sum((1, 3)) for x in (c, w)))
    fill = None
    for c, w in reversed(levels):
        here = c / np.maximum(w, 1e-6)
        if fill is None:
            fill = here
        else:
            up = fill.repeat(2, 0).repeat(2, 1)
            up = np.pad(up, ((0, c.shape[0] - up.shape[0]), (0, c.shape[1] - up.shape[1]), (0, 0)), mode='edge')
            fill = np.where(w > 1e-3, here, up)
    out = a.copy()
    out[..., :3] = np.where(a[..., 3:] > 8, a[..., :3], fill)
    return np.clip(out + .5, 0, 255).astype(np.uint8)


def gray(a, light=1.0):
    a = np.asarray(a, np.float32).copy()
    a[..., :3] = np.clip((a[..., :3] @ [.3, .59, .11])[..., None] * light, 0, 255)
    return a


def coin(job):
    """Some of a coin's pictures: half a turn, after which it looks the same."""
    romfs, textures, model, frames = job
    d = opened(romfs, textures)
    return [d.draw('obj_coin', model, (128, 128), 8.7, (0, 0, 0), turn=-np.pi * i / COIN_FRAMES, hollow=.45).astype(np.float32) for i in frames]


class Unseen(list):
    """What the sheet would have, when nobody wants the sheet: it is 1 GB."""
    def append(self, what):
        pass


class Maker:
    def __init__(self, rom_path, romfs, coins=True, textures=None, sheet=True):
        self.europe = rom.is_europe(rom_path)
        self.localized = collections.defaultdict(list)
        self.text_sprites = set()
        if coins:
            with Pool(8) as ex:
                parts = list(ex.map(coin, [(romfs, textures, m, range(i, i + 8)) for m in ('obj_coin', 'obj_coin_red') for i in range(0, COIN_FRAMES, 8)]))
            self.coins = sum(parts[:4], []), sum(parts[4:], [])
        self.files = {}
        self.ground = []                                    # what ground.py made of each tileset
        tilesets = {n for f in ground.files().values() for n in f if n} | {n + e for n in flats.table() for e in ('.nsbtx', '.nsbmd')}
        for path, data in rom.files(rom_path):
            name = os.path.basename(path)
            stem, _, suffix = name.rpartition('.')
            translated = self.europe and suffix in ('EEN', 'EFR', 'EGE', 'EIT', 'ESP')
            if translated:
                name = stem
            if name in tilesets or name.endswith(('ncg.bin', 'ncl.bin', 'tikei_demo_castle_nsc.bin', 'PA_A_J_jyotyu.bin', 'title_logo_u.bncl', 'data.bmg', 'game.bmg', 'course.bmg', '.spa')) or name.startswith('I_hatena_') and name.endswith('.nsbmd') \
                    or name.startswith(('I_dokan', 'I_mamedokan', 'I_do_kanagu', 'I_do_hahen')) and name.endswith('.nsbtx'):
                decoded = rom.unpack(data[4:] if data[:4] == b'LZ77' else data)
                if translated:
                    variant = name + '.' + suffix
                    self.localized[name].append(variant)
                    self.files[variant] = decoded
                # The shared pictures in these sheets can still be addressed by their US names.
                if not translated or suffix == 'EEN':
                    self.files[name] = decoded
        self.d = opened(romfs, textures)
        self.items = collections.OrderedDict()              # (key, kind, w, h, loop) -> [(colors, its pictures)]
        self.logo = collections.OrderedDict()               # (the same for the title with the logo of the game that the pack is from)
        self.part = {}                                      # (key, kind) -> 1: of the HUD, the title and the menus, 2: of the ground
        self.cut = {}
        self.shown = [] if sheet else Unseen()              # for the sheet
        self.warnings, self.blocks_ = [], {}

    # -- the DS's --
    def translations(self, name):
        return self.localized.get(name, (name,))

    def captions(self, name, english, french, german, italian, spanish):
        """For text baked into a sprite. BMG messages already contain the actual strings."""
        words = dict(EEN=english, EFR=french, EGE=german, EIT=italian, ESP=spanish)
        for file in self.translations(name):
            yield file, english if file == name else words[file.rsplit('.', 1)[-1]]

    def add_text(self, px, palette):
        """Keep the original lettering where an English replacement would change the translation."""
        if not px.any():
            return
        h, w = px.shape
        # Many languages share a sprite, and many palette rows use the same text colors.
        key = common.sprite_key(px)
        variant = key, w, h, palette[np.unique(px)].tobytes()
        if variant in self.text_sprites:
            return
        self.text_sprites.add(variant)
        rgba = np.dstack([common.rgb(palette[px]), np.where(px > 0, 255, 0)])
        self.add(key, 2, w, h, px, palette, [smooth(rgba)])

    def cells(self, name, four):
        a = np.frombuffer(self.files[name], np.uint8)
        if four:
            a = np.stack([a & 15, a >> 4], -1).reshape(-1)
        return a[:len(a) // 64 * 64].reshape(-1, 8, 8)

    def sprite_px(self, name, first, w, h, four):
        n = w * h // 64
        return self.cells(name, four)[first:first + n].reshape(h // 8, w // 8, 8, 8).transpose(0, 2, 1, 3).reshape(h, w)

    def palette(self, name, row, n):
        p = np.frombuffer(self.files[name][:len(self.files[name]) // 2 * 2], '<u2') & 0x7FFF
        p = p[row * 16:row * 16 + n]
        return np.concatenate([p, np.zeros(n - len(p), p.dtype)])

    def add(self, key, kind, w, h, px, palette, frames, loop=0):
        """A picture in one coloring: frames are RGBA pictures of S times its size."""
        numbers = np.unique(px)
        numbers = numbers[numbers > 0].astype(np.uint16)
        colors = palette[numbers].astype(np.uint16)
        tiles = []
        for f in frames:
            if len(frames) == 1 or id(f) not in self.cut:
                t = bleed(f)
                assert t.shape == (h * S, w * S, 4), (t.shape, w, h)
                t = t.reshape(h // 8, 64, w // 8, 64, 4).transpose(0, 2, 1, 3, 4).reshape(-1, 64, 4)
                if len(frames) > 1:
                    self.cut[id(f)] = f, t                  # (coins and blocks are in many places)
            else:
                t = self.cut[id(f)][1]
            tiles.append(t)
        variants = self.items.setdefault((key, kind, w, h, loop, len(frames), numbers.tobytes()), {})
        variants.setdefault(colors.tobytes(), tiles)

    def sprite(self, at, size, palettes, make, four=True, loop=0):
        """at: (file, first cell); palettes: (file, row), ...; make(box): its pictures, for the part of it that the DS's fills
        (x, y, width, height in DS pixels)."""
        px = self.sprite_px(at[0], at[1], size[0], size[1], four)
        if at[0] in self.localized:
            # A longer German caption moves the shared sprites that follow it.
            # They keep their pixel keys, so never register the unrelated tiles
            # at the English offset as an alternative spelling.
            def translated(file):
                cell = at[1]
                if file == 'UI_O_1P_course_select_u_ncg.bin.EGE':
                    if cell == 168:
                        cell = 224
                    elif cell >= 232:
                        cell += 8
                elif file == 'UI_O_1P_game_in_u_ncg.bin.EGE' and cell >= 304:
                    cell += 4
                return self.sprite_px(file, cell, *size, four)
            images = [translated(file) for file in self.translations(at[0])]
            if any(not np.array_equal(image, px) for image in images):
                for image in images:
                    for file, row in palettes:
                        self.add_text(image, self.palette(file, row, 16 if four else 256))
                return
        assert px.any(), at
        ys, xs = np.nonzero(px)
        box = (xs.min(), ys.min(), xs.max() + 1 - xs.min(), ys.max() + 1 - ys.min())
        key = common.sprite_key(px)
        frames = make(box)
        for p in palettes:
            pal = self.palette(p[0], p[1], 16 if four else 256)
            self.add(key, 2, size[0], size[1], px, pal, frames, loop)
        pal = self.palette(palettes[0][0], palettes[0][1], 16 if four else 256)
        self.shown.append((common.rgb(pal[px]), px > 0, frames[0], '%s %d' % (at[0].replace('_ncg.bin', '')[-12:], at[1])))

    # -- a picture put where the DS's is --
    def fit(self, a, size, box, grow=1.0, low=False, fill=False):
        """a as large as fits in the box (fill: just as large), in the middle of it (low: standing on its lower edge)."""
        a = seen(a)
        canvas = np.zeros((size[1] * S, size[0] * S, 4), np.float32)
        x, y, w, h = (v * S for v in box)
        ah, aw = a.shape[:2]
        k = min(w / aw, h / ah) * grow
        tw, th = (w, h) if fill else (aw * k, ah * k)
        tw, th = max(int(tw + .5), 1), max(int(th + .5), 1)
        px = int(round(x + (w - tw) / 2))
        py = int(round(y + h - th)) if low else int(round(y + (h - th) / 2))
        px, py = (min(max(p, 0), max(n - t, 0)) for p, n, t in ((px, size[0] * S, tw), (py, size[1] * S, th)))
        over(canvas, resize(a, tw, th), px, py)
        return canvas

    def letters(self, text, size, font='MarioNumberFont', height=12.2, tint=None, slant=0.0, gap=-1.0, middle=None, widest=None, outline=True):
        """Text in one of Deluxe's fonts, height DS pixels high (an ordinary letter with its outline): in the middle."""
        f = self.d.font(font)
        k = height * S / 84
        line = []
        for c in text:
            if c == ' ':
                line.append(None)
                continue
            light, show = f.glyph(c)
            light = light ** .6                             # (Deluxe's HUD shows them this bright)
            a = np.concatenate([light, show[..., None]], -1) * 255
            if tint:
                top, low = (np.array(t, np.float32) for t in tint)
                v = np.linspace(0, 1, a.shape[0])[:, None, None] ** 1.3
                a[..., :3] = light ** .6 * (top * (1 - v) + low * v)
            if not outline:
                a[..., 3] *= np.clip(light.max(-1) * 1.4, 0, 1)
                a[..., :3] = np.array(tint[0], np.float32)
            # (what sits on the line and what hangs in the middle: as the font has them)
            line.append((a, f.top(c)))
        width = sum((a[0].shape[1] if a else 30) + gap * 84 / 12 for a in line) - gap * 84 / 12
        squeeze = 1
        room = (widest or size[0]) * S
        if width * k * squeeze > room:
            squeeze = room / (width * k)
        canvas = np.zeros((size[1] * S, size[0] * S, 4), np.float32)
        x = (size[0] * S - width * k * squeeze) / 2
        center = (middle if middle is not None else size[1] / 2) * S
        for a in line:
            if a:
                g, top = a
                w, h = max(int(g.shape[1] * k * squeeze + .5), 1), max(int(g.shape[0] * k + .5), 1)
                y = center + (top + g.shape[0] / 2 - 55) * k if len(text) > 1 else center + (g.shape[0] / 2 - g.shape[0] / 2)
                y -= (x + w / 2 - size[0] * S / 2) * slant
                over(canvas, resize(g, w, h), int(round(x)), int(round(y - h / 2)))
                x += w + gap * 84 / 12 * k * squeeze
            else:
                x += (30 + gap * 7) * k * squeeze
        return canvas

    # ---- What is what ----
    def blocks(self):
        d = self.d
        names = {'': 'Pa0_jyotyu', '_B': 'Pa0_jyotyu_chika', '_R': 'Pa0_jyotyu_yougan', '_W': 'Pa0_jyotyu'}

        def loop(theme, name):
            return [gray(f, 1.1) if theme == '_W' else f for f in d.loop(names[theme], name)]

        def cut(theme, what):
            a = d.common(names[theme], what)
            return gray(a, 1.15) if theme == '_W' else a

        def big(a):
            return resize(a, 128, 128)
        self.question = {t: loop(t, 'hatena_anime_L') for t in THEMES}
        large = self.question['']                           # (for where they are seen from nearer)
        for t in ('', '_B', '_R'):
            own = d.pictures.question(t, 256, self.question[t][0])
            if own:
                self.question[t], large = [big(a) for a in own], own if t == '' else large
        if d.pictures.question('', 256, large[0]):
            self.question['_W'] = [gray(a, 1.1) for a in self.question['']]
        self.brick = {t: loop(t, 'block_anime_L') for t in THEMES}
        self.used = {t: cut(t, 'used') for t in THEMES}
        self.piece = {t: {**{n: cut(t, n + ' piece') for n in ('brick', 'used', 'wood', 'question', 'stone')}, 'red': d.common(names[''], 'red piece')} for t in THEMES}
        self.coin, self.red_coin = self.coins
        rings = d.loop('Pa0_jyotyu', 'tuka_coin_anime')

        def ring(i, color=None):
            a = seen(rings[i].copy())
            if color:
                a[..., :3] = a[..., :3] / 255 * color
            return self.fit(a, (16, 16), (1, 1, 14, 14))

        # The terrain's: the blocks of 16x16 by their numbers, for each palette.
        chars, moving = self.cells('d_2d_A_J_jyotyu_ncg.bin', False), self.cells('d_2d_TEN_A_J_jyotyu_ncg.bin', False)
        panels = np.frombuffer(self.files['d_2d_PA_A_J_jyotyu.bin'], '<u2').reshape(-1, 4)
        for t in THEMES:
            shade = (lambda a: gray(a, 1.1)) if t == '_W' else (lambda a: a)
            for number, frames, how in ((0x18, [self.used[t]], 0), (0x19, [big(cut(t, 'wood'))], 0), (0x1B, [big(cut(t, 'stone'))], 0),
                                        (0x1C, [shade(sprites.donut(None, d, None))], 0), (0x2A, [big(cut(t, 'steel'))], 0), (0x2B, [big(cut('', 'red'))], 0),
                                        (0x1A, [np.vstack([resize(cut(t, 'half'), 128, 64), np.zeros((64, 128, 4), np.float32)])], 0),
                                        (0x30, self.question[t], QUESTION), (0x31, self.question[t], QUESTION), (0x50, self.brick[t], BRICK), (0x22, self.coin, COIN), (0x29, self.coin, COIN),
                                        (0x68, self.coin, COIN), (0x2D, self.red_coin, COIN), (0x1D, [ring(4)], 0),
                                        (0x26, [ring(2, (255, 200, 60))], 0), (0x27, [ring(2, (255, 90, 60))], 0)):
                self.block(panels[number], chars, t, frames, how, '%02X%s' % (number, t))
            # Doors: one that opens, one that doesn't. The climbing vine.
            door = resize(ground_things.THINGS['door'](d), 256, 384)
            for first, a in ((0x3A, door), (0x60, gray(door, .8))):
                for i in range(6):
                    self.block(panels[first + i], chars, t, [shade(a[i // 2 * 128:i // 2 * 128 + 128, i % 2 * 128:i % 2 * 128 + 128])], 0, 'door%d.%d%s' % (first, i, t))
            vine = d.draw('tarzantsuta', 'tarzantsuta', (128, 128), 8, (0, -56, 0)).astype(np.float32)
            for number, a in ((0x16, vine), (0x17, vine[:, ::-1])):
                self.block(panels[number], chars, t, [shade(a)], 0, 'vine%02X%s' % (number, t))
            # The goal's pole, in the middle of a block or between two, and what it stands in.
            for top, numbers in ((True, (0x14, 0x33, 0x34)), (False, (0x15, 0x35, 0x36))):
                pole = shade(d.draw('goal_set', 'goal_flag', (256, 128), 8, (0, 20, 0), only='goal_pole.0').astype(np.float32))
                if top:                                     # (the lower half is the same as further down: the ball has to fit above it)
                    pole[:64] = shade(d.draw('goal_set', 'goal_flag', (256, 128), 5.2, (0, 74.1 - 64 / 5.2, 0), only='goal_pole.0').astype(np.float32))[:64]
                for number, x in zip(numbers, (64, 0, 128)):
                    self.block(panels[number], chars, t, [pole[:, x:x + 128]], 0, 'pole%02X%s' % (number, t))
            base = shade(d.draw('goal_set', 'baseA', (256, 128), 8, (0, 8, 0)).astype(np.float32))
            for number, x in ((0x37, 0), (0x38, 128)):
                self.block(panels[number], chars, t, [base[:, x:x + 128]], 0, 'pole%02X%s' % (number, t))
            # (the same in the frames that the game copies over them, 8 characters wide)
            for row, frames, how, line in ((0, self.coin, COIN, 0), (0, self.red_coin, COIN, 1), (2, self.brick[t], BRICK, 0), (4, self.question[t], QUESTION, 0)):
                for k in range(4):
                    e = [(row + r) * 8 + k * 2 + c for r in (0, 1) for c in (0, 1)]
                    self.block(np.array(e), moving, t, frames, how, 'ten%d.%d%s' % (row, k, t), line)
            for k, i in enumerate((4, 3, 2, 2, 1, 0)):
                self.block(np.array([48 + k * 2, 49 + k * 2, 60 + k * 2, 61 + k * 2]), moving, t, [ring(i)], 0, 'ring%d%s' % (k, t), 0)

        # The same as objects.
        for t in THEMES:
            p = ((BLOCKS % t, 0),)
            whole = lambda frames: lambda box: frames
            for cell in (0, 4, 8, 12):
                self.sprite(('A_block_ncg.bin', cell), (16, 16), p, whole(self.question[t]), False, QUESTION)
            for cell in (20, 64, 68, 72, 76):
                self.sprite(('A_block_ncg.bin', cell), (16, 16), p, whole(self.brick[t]), False, BRICK)
            self.sprite(('A_block_ncg.bin', 16), (16, 16), p, whole([self.used[t]]), False)
            for cell in (84, 88, 92, 96):
                self.sprite(('A_block_ncg.bin', cell), (16, 16), p, whole(self.coin), False, COIN)
                self.sprite(('A_block_ncg.bin', cell), (16, 16), ((BLOCKS % t, 16),), whole(self.red_coin), False, COIN)
            for cell, what in ((0, 'brick'), (4, 'used'), (8, 'wood'), (12, 'question'), (20, 'red'), (24, 'used'), (28, 'stone')):
                self.sprite(('A_block_hahen_ncg.bin', cell), (16, 16), p, lambda box: [self.fit(self.piece[t][what], (16, 16), box, grow=1.15)], False)
        for cell in (0, 8, 12, 16):
            self.sprite(('I_minigame_block_ncg.bin', cell), (16, 16), ((BLOCKS % '', 0),), lambda box: self.question[''], False, QUESTION)
        self.sprite(('I_minigame_block_ncg.bin', 4), (16, 16), ((BLOCKS % '', 0),), lambda box: [self.used['']], False)
        world = (('I_enemy_B_ncl.bin', 48),)
        for cell in (272, 336, 400, 464):
            self.sprite(('W_kinoko_ncg.bin', cell), (64, 64), world, lambda box: [self.fit(f, (64, 64), box, fill=True) for f in large], False, QUESTION)
        self.sprite(('W_kinoko_ncg.bin', 208), (64, 64), world, lambda box: [self.fit(self.used[''], (64, 64), box, fill=True)], False)

        # The same as flat 3D models.
        for name, frames, how in (('I_hatena_block', [self.used['']], 0), ('I_hatena_normal', large, QUESTION),
                                  ('I_hatena_normal2', large, QUESTION), ('I_hatena_pata', [make_pack.red(f) for f in large], QUESTION)):
            self.texture(name, frames, how)

    def texture(self, name, frames, loop):
        """The texture of a 3D model of one 16x16 square."""
        (param, data, colors), = nsbmd.textures(self.files[name + '.nsbmd'])
        self.square(name, param, data, colors, [resize(f, 256, 256) for f in frames], loop)

    def square(self, name, param, data, colors, frames, loop=0):
        """A texture of the DS's 3D: frames of 256x256."""
        w, h = 8 << (param >> 20 & 7), 8 << (param >> 23 & 7)
        px = np.frombuffer(data, np.uint8)
        if param >> 26 & 7 == 3:
            px = np.stack([px & 15, px >> 4], -1).reshape(-1)
        numbers = np.unique(px)
        if param >> 29 & 1:
            numbers = numbers[numbers > 0]
        variants = self.items.setdefault((common.texture_key(param, data, b''), 3, w, h, loop, len(frames), numbers.astype(np.uint16).tobytes()), {})
        variants[(colors[numbers] & 0x7FFF).astype(np.uint16).tobytes()] = [bleed(f) for f in frames]
        self.shown.append((common.rgb(colors[px.reshape(h, w)]), np.isin(px, numbers).reshape(h, w), resize(frames[0], w * S, h * S), name))

    def flat(self, name, param, data, more, colors, picture, loop):
        """A texture of any of the DS's formats; its new picture is a square of 256, 512, 1024 or 2048."""
        t = common.Texture(param, data, more, colors)
        numbers = t.numbers.astype(np.uint16)
        self.items.setdefault((t.key, 3, t.w, t.h, loop, 1, numbers.tobytes()), {})[t.colors.astype(np.uint16).tobytes()] = [bleed(picture)]
        self.shown.append((t.color, t.alpha > 0, resize(picture, t.w * S, t.h * S), name))

    def block(self, entries, chars, theme, frames, loop, name, line=None):
        """A 16x16 block of four characters."""
        assert all(f.shape == (128, 128, 4) for f in frames), name
        for q, e in enumerate(entries):
            e = int(e)
            px = chars[e & 0x3FF]
            if (px == px[0, 0]).all():
                if px[0, 0]:
                    self.warnings.append('%s: a character of one color stays' % name)
                continue
            row = min(e >> 12, 1) if line is None else line
            pal = self.palette(BLOCKS % theme, row * 16, 256)
            part = [f[q // 2 * 64:q // 2 * 64 + 64, q % 2 * 64:q % 2 * 64 + 64] for f in frames]
            if e & 0x400:
                part = [p[:, ::-1] for p in part]
            if e & 0x800:
                part = [p[::-1] for p in part]
            self.add(int(common.char_keys(px[None])[0]), 1, 8, 8, px, pal, part, loop)

    def things(self):
        """Items, switches, points."""
        d = self.d
        stock = {k: d.icon('PaItemStockBtnDL', k + '_00').astype(np.float32) for k in ('Kinoko', 'MameKinoko', 'FireFlower', 'Star')}
        stock['1UP'] = d.icon('ResultMiniGame', '1UPKinoko_00').astype(np.float32)
        put = lambda a, size, **k: lambda box: [self.fit(a, size, box, **k)]
        every = lambda row: tuple((BLOCKS % t, row) for t in THEMES)
        big, small = (32, 32), (16, 16)
        self.sprite(('I_item_ncg.bin', 0), big, every(0), put(stock['Kinoko'], big, low=True, grow=1.06), False)
        self.sprite(('I_item_ncg.bin', 0), big, every(16), put(stock['1UP'], big, low=True, grow=1.06), False)
        self.sprite(('I_item_ncg.bin', 16), small, every(16), put(stock['Star'], small, low=True), False)
        self.sprite(('I_item_ncg.bin', 20), small, every(16), put(stock['FireFlower'], small, low=True), False)
        self.sprite(('I_item_ncg.bin', 56), small, every(16), put(stock['MameKinoko'], small, low=True), False)
        self.sprite(('I_mark_star_ncg.bin', 0), small, every(16), put(d.icon('ChallengeSelectWindow', 'StarIcon_01'), small), False)
        world = (('I_enemy_B_ncl.bin', 48),)
        for cell, what, size in ((0, 'Kinoko', big), (80, 'FireFlower', big), (112, 'MameKinoko', big)):
            self.sprite(('W_kinoko_ncg.bin', cell), size, world, put(stock[what], size, low=True), False)
        # The one in store.
        for cell, what, size, row in ((136, 'Kinoko', (64, 64), 9), (200, 'FireFlower', (64, 64), 10), (392, 'MameKinoko', big, 12)):
            self.sprite(('UI_O_1P_game_in_d_ncg.bin', cell), size, ((GAME, row),), put(stock[what], size))

        course_select = 'UI_O_1P_course_select_u_ncg.bin'
        for cell, what, size, row in ((272, 'Kinoko', big, 13), (288, 'FireFlower', big, 11), (336, 'MameKinoko', small, 12)):
            self.sprite((course_select, cell), size, ((SELECT, row),), put(stock[what], size))
        for cell, row in ((304, 12), (320, 13)):            # (the blue shell and the mega mushroom, which Deluxe doesn't have)
            px, pal = self.sprite_px(course_select, cell, 32, 32, True), self.palette(SELECT, row, 16)
            own = smooth(np.dstack([common.rgb(pal[px]), np.where(px > 0, 255, 0)]))
            self.sprite((course_select, cell), big, ((SELECT, row),), lambda box: [own])

        # The switches, standing, half down and down.
        red = (('I_enemy_B_ncl.bin', 32),)
        for first, model in ((0, 'switch_P'), (14, 'switch_bikkuri'), (28, 'switch_hatena')):
            whole = d.draw('switch', model, (160, 176), 8, (0, 10, 0)).astype(np.float32)
            self.sprite(('I_switch_ncg.bin', first), (16, 32), red, put(whole, (16, 32), fill=True), False)
            self.sprite(('I_switch_ncg.bin', first + 8), (16, 16), red, put(whole, (16, 16), fill=True), False)
            self.sprite(('I_switch_ncg.bin', first + 12), (16, 8), red, put(whole, (16, 8), fill=True), False)

        # Points.
        gold = ((255, 250, 200), (255, 190, 0))
        for i, text in enumerate(('100', '200', '400', '800', '1000', '2000', '4000', '8000')):
            thousand = i > 3
            self.sprite(('I_score_l_ncg.bin', i * 4), small, ((GAME, 2 if thousand else 0),),
                        lambda box: [self.letters(text, small, height=8.6, tint=gold if thousand else None, gap=-1.6, middle=box[1] + box[3] / 2)])
        self.sprite(('OBJ_O_redcoin_number_ncg.bin', 0), small, ((GAME, 1),), self.digit('1', small, ((255, 120, 60), (255, 40, 10))))
        for i in range(1, 8):
            self.sprite(('OBJ_O_redcoin_number_ncg.bin', i * 4), small, ((GAME, 1),), self.digit(str(i + 1), small, ((255, 120, 60), (255, 40, 10))))

        # Deluxe's layouts (PointGet, PaCourseClear) have the fonts, the colors, from the top to the bottom, and the shadows. It
        # clears "courses": the names are the DS's, in the colors that Deluxe has for the two players.
        yellow, mario, luigi, black = (255, 220, 50), (255, 0, 0), (0, 230, 30), (0, 0, 0)
        one = [self.message('1UP', 'MarioFontOutline_86', yellow if low is mario else (255, 255, 0), low, black, (0, 2 / 52)) for low in (mario, luigi)]
        self.sprite(('I_score_l_ncg.bin', 32), (32, 16), ((GAME, 1),), lambda box: [self.fit(a, (32, 16), (0, 0, 32, 16)) for a in one], loop=PLAYER)

    def clear(self, caption, mario_file, luigi_file):
        """Align both players' endings: some translations share the last two sprites during the blue and white flashes."""
        players = (('Mario', mario_file, 1, (255, 80, 0)), ('Luigi', luigi_file, 3, (0, 230, 30)))
        font = 'MarioFontOutline_160'
        words = []
        for name, file, row, end in players:
            text = caption.format(name)
            if any(ord(c) not in self.d.font(font).map for c in text):
                for i, w in enumerate((64, 64, 64, 32)):
                    for p in (row, 14, 15):
                        self.add_text(self.sprite_px(file, i * 32, w, 32, True), self.palette(GAME, p, 16))
                continue
            for p, top, low, edge in ((row, (255, 255, 0), end, (0, 0, 0)), (14, (0, 49, 123), None, (0, 49, 123)),
                                      (15, (255, 255, 255), None, (198, 132, 0))):
                words.append((file, p, self.message(text, font, top, low, edge, (4 / 125, 5 / 125), -4 / 110)))
        if not words:
            return
        widest = max(a.shape[1] for _, _, a in words)
        words = [(name, p, np.pad(a, ((0, 0), (widest - a.shape[1], 0), (0, 0)))) for name, p, a in words]
        ys, xs = np.nonzero(np.max([a[..., 3] for _, _, a in words], 0) > 8)
        shorter = max(np.nonzero(a[..., 3].max(0) > 8)[0].min() for _, _, a in words) - xs.min()    # (so the two are as far from the middle)
        for file, p, a in words:
            a = a[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
            k = min(32 * S / a.shape[0], 208 * S / a.shape[1])
            a, whole = resize(a, round(a.shape[1] * k), round(a.shape[0] * k)), np.zeros((32 * S, 224 * S, 4), np.float32)
            over(whole, a, int(whole.shape[1] - a.shape[1] - shorter * k / 2) // 2, (whole.shape[0] - a.shape[0]) // 2)
            self.wide([(file, i * 32, w, 32, i * 64, 0) for i, w in enumerate((64, 64, 64, 32))], (224, 32),
                      ((GAME, p),), lambda: whole)

    def message(self, text, font, top, low, edge, shadow, gap=0.0):
        """A line of text as Deluxe's layouts have it. shadow: how far to the right and down, gap: more room between two letters; in heights
        and widths of a line's letter."""
        a = title.line(self.d.font(font), text, top, edge, 64 * S, low, gap, True)
        x, y = (int(round(v * a.shape[0])) for v in shadow)
        a = np.pad(a, ((0, y), (0, x), (0, 0)))
        out = np.roll(a, (y, x), (0, 1)) * [0, 0, 0, 1] + np.array([*edge, 0], np.float32)
        over(out, a, 0, 0)
        return out.astype(np.float32)

    def digit(self, c, size, tint=None, height=12.6):
        return lambda box: [self.letters(c, size, tint=tint, height=height, middle=box[1] + box[3] / 2, widest=size[0] - .2)]

    def counters(self):
        """The numbers and the text of the map, the intro and the DS's own HUD."""
        d = self.d
        UP, DOWN, MAP, DEMO = ('UI_O_1P_%s_ncg.bin' % n for n in ('game_in_u', 'game_in_d', 'course_select_u', 'course_in_demo_o_u'))
        white, yellow = ((GAME, 0),), ((255, 250, 60), (255, 176, 0))
        slim = (8, 16)
        for i, c in enumerate('0123456789'):
            for at in ((UP, i * 4), (DOWN, i * 2), (DEMO, i * 4), (MAP, i * 4), (UP, 304 + i * 4 if i < 9 else 272)):
                # (the map has them in white and in yellow)
                p = white if at[0] != MAP else ((SELECT, 0),)
                self.sprite(at, slim, p, self.digit(c, slim))
        for at in ((DOWN, 20), (DEMO, 40), (MAP, 112)):
            self.sprite(at, slim, white, self.digit('2', slim))
        for at, p in (((UP, 40), white), ((UP, 276), white), ((DOWN, 114), white), ((MAP, 232), white), ((DEMO, 164), white)):
            self.sprite(at, (16, 16), p, lambda box: [self.letters('\u00d7', (16, 16), height=12.6, middle=box[1] + box[3] / 2)])
        # The map, the level card and the lower screen use the same lettering.
        # Most characters are drawn twice, one DS pixel apart. The junction
        # marker is drawn once, with its shadow baked into the original tile.
        font = d.font('MarioFontOutline_86')
        size, black = (16, 16), (0, 0, 0)
        grey = common.rgb(self.palette(INTRO, 1, 16)[[1]])[0]

        def marker(c, box, edge=black, single=False):
            face = font if ord(c) in font.map else d.font('MarioNumberFont')
            a = title.line(face, c, yellow[0], edge, 208, yellow[1], even=True)
            return title.shade(self.fit(a, size, box, fill=True), edge, S if single else S // 4)

        def put(at, palette, a):
            self.sprite(at, size, (palette,), lambda box: [a])

        for i, c in enumerate('12345678ABC'):
            box = (3, .5, 9.5, 14) if c == '1' else (1, .5, 13.5, 14)
            demo = 48 + i * 4 if i < 8 else 200 + (i - 8) * 4
            down = 26 + i * 4 if i < 8 else 476 + (i - 8) * 4
            put((DEMO, demo), (INTRO, 1), marker(c, box, grey))
            a = marker(c, box)
            put((MAP, 40 + i * 4), (SELECT, 1), a)
            put((DOWN, down), (GAME, 6), a)

        dash_box = (2.5, 5, 10.5, 5.5)
        dash = marker('-', dash_box)
        put((MAP, 132), (SELECT, 1), dash)
        put((DOWN, 94), (GAME, 1), dash)
        for name, cell, palette in ((MAP, 136, SELECT), (DOWN, 98, GAME)):
            for file, word in self.captions(name, 'World', 'Monde', 'Welt', 'Mondo', 'Mundo'):
                put((file, cell), (palette, 1), marker(word[0], (.25, .75, 15, 13.5)))

        diamond = '◆' if ord('◆') in font.map else '.'  # Wii's period is a diamond.
        put((MAP, 128), (SELECT, 3), marker(diamond, (3.5, 4, 8, 8), single=True))

        # The card gives the word and dash their own shadow palette.
        def silhouette(a):
            result = a.copy()
            result[..., :3] = grey
            return result

        dash = marker('-', dash_box, grey)
        put((DEMO, 104), (INTRO, 0), dash)
        put((DEMO, 104), (INTRO, 1), silhouette(dash))
        for file, word in self.captions(DEMO, 'World', 'Monde', 'Welt', 'Mondo', 'Mundo'):
            a = title.shade(title.world_label(self, word, (64, 16), yellow[0], grey, yellow[1]), grey, S // 4)
            parts = [(file, 108, 32, 16, 0, 0), (file, 116, 32, 16, 32, 0)]
            self.wide(parts, (64, 16), ((INTRO, 0),), lambda: a)
            self.wide(parts, (64, 16), ((INTRO, 1),), lambda: silhouette(a))

        for file, word in self.captions(DOWN, 'SCORE', 'SCORE', 'PUNKTE', 'PUNTI', 'PUNTOS'):
            self.wide([(file, 102, 32, 16, 0, 0), (file, 110, 16, 16, 32, 0)], (48, 16), white,
                      lambda: self.letters(word, (48, 16), 'MarioFontOutline_86', height=14.5, slant=.12, middle=8, widest=46))
        no_item = common.rgb(self.palette(GAME, 0, 16)[[int(np.bincount(self.sprite_px(DOWN, 408, 32, 8, True).ravel())[1:].argmax()) + 1]])[0]
        for file, word in self.captions(DOWN, 'No Item', 'Vide', 'Nichts', 'Vuoto', 'Nada'):
            self.wide([(file, 408, 32, 8, 0, 0), (file, 412, 16, 8, 32, 0)], (48, 8), white,
                      lambda: self.letters(word, (48, 8), 'MarioFontOutline_86', tint=(no_item, no_item), height=10, middle=4, widest=47, outline=False))
        mario, luigi = (d.icon('PaZanki_03', 'CharaIconS%s_00' % n) for n in ('Mario', 'Luigi'))
        face = lambda at, a, p: self.wide([(at[0], at[1], 16, 16, 0, 0), (at[0], at[2], 8, 16, 16, 0), (at[0], at[3], 16, 8, 0, 16), (at[0], at[4], 8, 8, 16, 16)],
                                          (24, 24), (p,), lambda: self.fit(a, (24, 24), (0, 0, 24, 24)))
        face((DEMO, 168, 172, 176, 180), mario, (SELECT, 9))
        face((DOWN, 118, 122, 124, 126), mario, (GAME, 7))
        face((DOWN, 127, 131, 133, 135), luigi, (GAME, 7))

        icon = lambda a, size, grow=1.0: lambda box: [self.fit(a, size, box, grow)]
        self.sprite((UP, 44), (16, 16), ((GAME, 3),), icon(d.icon('ChallengeGameScene', 'CoinIcon_00'), (16, 16), 1.08))
        self.sprite((UP, 48), (16, 16), ((GAME, 6),), icon(d.icon('GameScene', 'Timer_00'), (16, 16), 1.08))
        star = d.icon('CourseSelectScene', 'StarCoinIcon_00')
        self.sprite((DOWN, 436), (32, 32), ((GAME, 5),), icon(star, (32, 32)))
        self.sprite((MAP, 168), (32, 32), ((SELECT, 2),), icon(star, (32, 32)))
        self.sprite((MAP, 164), (16, 16), ((SELECT, 2),), icon(star, (16, 16), 1.35))
        self.sprite((MAP, 352), (16, 16), ((SELECT, 2),), icon(d.icon('GameScene', 'StarCoinBase_64x64'), (16, 16), 1.35))
        # Stage-clear text belongs to the HUD even when HD items are disabled.
        captions = ('{} Clear', '{} a terminé', '{} - Geschafft!', 'Bravo {}!', '¡Bien, {}!')
        for file, caption in self.captions('A_text_marioclear_ncg.bin', *captions):
            self.clear(caption, file, file.replace('marioclear', 'luigiclear'))

        # Deluxe has nothing behind its text.
        blank = lambda box: [np.zeros((16 * S, 32 * S, 4), np.float32)]
        for name, first, last, p in ((MAP, 140, 156, (SELECT, 3)), (DEMO, 124, 156, (INTRO, 0))):
            for cell in range(first, last + 1, 8):
                self.sprite((name, cell), (32, 16), (p,), blank)

    def places(self, signs):
        """The signs in "World 1-": on the map, on a level's start card and on its own lower screen."""
        size = (16, 16)
        MAP, DEMO, DOWN = ('UI_O_1P_%s_ncg.bin' % n for n in ('course_select_u', 'course_in_demo_o_u', 'game_in_d'))

        # Some are drawn twice, a pixel further the second time: that is their shadow. Others have a black one of their own. Each
        # has half a pixel of shadow in itself, so that nothing light of the second one shows beside the first.
        pictures, half = {}, S // 2
        for name, a in signs.items():
            a = self.fit(a, size, (0, 0, 15.5, 15.5))
            black = np.pad(a * [0, 0, 0, 1], ((half, 0), (half, 0), (0, 0)))[:-half, :-half].astype(np.float32)
            over(black, a, 0, 0)
            pictures[name] = black

        def sign(at, name, palette):
            self.sprite(at, size, (palette,), lambda box: [pictures[name]])

        def shadow(at, name, palette):
            self.sprite(at, size, (palette,), lambda box: [pictures[name] * [0, 0, 0, 1]])

        for cell, name in ((84, 'pipe'), (88, 'house'), (96, 'ghost'), (100, 'cannon'), (108, 'tower'), (116, 'castle'), (340, 'arrow')):
            sign((MAP, cell), name, (SELECT, 3))
        sign((MAP, 120), 'bowser', (SELECT, 0))
        for cell, name, row in ((92, 'house', 3), (104, 'cannon', 3), (124, 'bowser', 0)):
            shadow((MAP, cell), name, (SELECT, row))
        for cell, name in ((44, 'tower'), (84, 'pipe'), (88, 'house'), (92, 'ghost'), (96, 'cannon'), (100, 'castle')):
            sign((DEMO, cell), name, (INTRO, 0))
        sign((DEMO, 80), 'bowser', (INTRO, 3))
        for cell, name in ((80, 'bowser'), (88, 'house'), (92, 'ghost'), (96, 'cannon'), (100, 'castle')):
            shadow((DEMO, cell), name, (INTRO, 1))
        for cell, name in ((22, 'tower'), (58, 'bowser'), (66, 'pipe'), (70, 'house'), (78, 'ghost'), (82, 'cannon'), (90, 'castle')):
            sign((DOWN, cell), name, (GAME, 8))
        for cell, name in ((62, 'bowser'), (74, 'house'), (86, 'cannon')):
            shadow((DOWN, cell), name, (GAME, 8))

    def wide(self, parts, size, palettes, make):
        """A picture of several sprites: (file, cell, w, h, x, y), ..."""
        whole = make()
        for name, cell, w, h, x, y in parts:
            self.sprite((name, cell), (w, h), palettes, lambda box: [whole[y * S:(y + h) * S, x * S:(x + w) * S]])

    def hud(self):
        """The sheet that the program puts a level's HUD together from."""
        sheet = hud.sheet(self.d)
        self.items[HUD_SHEET, 4, sheet.shape[1], sheet.shape[0], 0, 1, b''] = {b'': [sheet]}

    # -- the levels' ground --
    def grounds(self, romfs):
        """A job for ground.make for each tileset."""
        return [(romfs, self.d.pictures.folder, name, tuple(f and self.files[f] for f in files), self.files['d_2d_A_J_jyotyu_ncg.bin']) for name, files in ground.files().items()]

    def add_ground(self, parts):
        """Tilesets with the same blocks have the same keys: one item with the colors of each."""
        self.ground = parts
        blocks, first = {}, 0
        for name, _, looks, items in parts:
            for key, numbers, colors, look in items:
                blocks.setdefault((key, numbers), {}).setdefault(colors, first + look)
            first += len(looks)
        self.blocks_ = blocks

    # ---- The file ----
    def write(self, path):
        z = zstandard.ZstdCompressor(level=12)
        pictures, groups, same = [], {}, {}
        index, looks = bytearray(), bytearray()

        def name(t):                                        # (what it holds itself would be as much again)
            return hashlib.sha256(t.tobytes()).digest()

        def put(t, r):
            """A picture of tiles, once."""
            if r not in same:
                if t[..., 3].any():
                    d = t.copy()
                    d[:, 1:] -= t[:, :-1]
                    d = z.compress(d.tobytes())
                    same[r] = (o.tell(), len(d))
                    o.write(d)
                else:
                    same[r] = (0, 0)
            pictures.append(same[r])
        with open(path + '.part', 'wb') as o:
            o.write(b'NSMBHD04' + bytes(16))
            for (key, kind, w, h, loop, frames, numbers), variants, part in [(k, v, self.part.get(k[:2], 0)) for k, v in self.items.items()] + [(k, v, LOGO) for k, v in self.logo.items()]:
                size = next(iter(variants.values()))[0].shape[1] if kind == 3 else 256
                index += struct.pack('<QBBHHHHBB', key, kind | part << 4, size.bit_length() - 9, w, h, len(numbers) // 2, len(variants), loop, frames) + numbers
                for colors, tiles in variants.items():
                    raw = tuple(name(t) for t in tiles)
                    if raw not in groups:
                        groups[raw] = len(pictures)
                        for t, r in zip(tiles, raw):
                            put(t, r)
                    index += colors + struct.pack('<I', groups[raw])
            single, count = {}, 0
            for _, tiles, own, _ in self.ground:
                number = []
                for t in tiles:
                    r = name(t)
                    if r not in single:
                        single[r] = len(pictures)
                        put(t, r)
                    number.append(single[r])
                for top, wide, high, main, other, under, things in own:
                    cells = [number[n] if n >= 0 else 0xFFFFFFFF for n in main + other + under]
                    looks += struct.pack('<BBBB', top, wide, high, bool(under)) + struct.pack('<%dI' % len(cells), *cells) + bytes(things)
                    count += 1
            for (key, numbers), variants in self.blocks_.items():
                index += struct.pack('<QBBHHHHBB', key, 5, 0, 16, 16, len(numbers) // 2, len(variants), 0, 1) + numbers
                for colors, look in variants.items():
                    index += colors + struct.pack('<I', look)
            head = struct.pack('<I', len(pictures)) + b''.join(struct.pack('<QI', *p) for p in pictures) + struct.pack('<I', count) + bytes(looks) + \
                struct.pack('<I', len(self.items) + len(self.logo) + len(self.blocks_))
            at, index = o.tell(), z.compress(head + bytes(index))
            o.write(index)
            if self.logo:
                o.write(b'NSMBLOGO')                    # (so that the menu knows without reading the index)
            menu.append(o, self.d)
            o.seek(8)
            o.write(struct.pack('<QQ', at, len(index)))
        os.replace(path + '.part', path)
        print('%d pictures of the DS\'s in %d colorings, %d of its blocks, %d new ones (%d of them blocks), %.1f MB' %
              (len(self.items), sum(len(v) for v in self.items.values()), len(self.blocks_), len(pictures), len(single), os.path.getsize(path) / 1e6))
        for w in sorted(set(self.warnings)):
            print(w)

    def sheet(self, path):
        im = Image.new('RGB', (2040, 4000), (90, 90, 130))
        d, x, y, row = ImageDraw.Draw(im), 0, 0, 0
        for ds, show, new, name in self.shown:
            h, w = show.shape
            k = 4 if w <= 32 else 2
            if x + w * k * 2 + 6 > 2040:
                x, y, row = 0, y + row + 14, 0
            a = Image.fromarray(np.dstack([ds, np.where(show, 255, 0).astype(np.uint8)]), 'RGBA').resize((w * k, h * k), 0)
            b = Image.fromarray(new.astype(np.uint8), 'RGBA').resize((w * k, h * k), Image.BOX)
            im.paste(a, (x, y + 11), a)
            im.paste(b, (x + w * k + 2, y + 11), b)
            d.text((x, y), name[-(w * k * 2 // 6):], fill=(255, 255, 0))
            x, row = x + w * k * 2 + 10, max(row, h * k)
        im.crop((0, 0, 2040, min(y + row + 14, 4000))).save(path)


def start(rom_path, romfs, logos, textures, sheet):
    """The pictures up to the file select: they need nothing of the others, so they are made beside them."""
    m = Maker(rom_path, romfs, False, textures, sheet)
    title.add(m, rom_path, logos)
    return m.items, list(m.shown), m.warnings, m.part, m.logo


def taken(future):
    """What a list that another process has made holds, one after the other, and none is kept."""
    parts = future.result()[::-1]
    future.result().clear()
    while parts:
        yield parts.pop()


def make(rom_path, romfs, target, logos=(), sheet=None, said=lambda part: None, textures=None):
    """said: hears of each part that is ready. textures: a folder with a pack for Dolphin, or None."""
    with Pool(3) as ex, Pool(min(os.cpu_count() or 4, 8)) as more:
        others = ex.submit(start, rom_path, romfs, logos, textures, sheet is not None)
        signs = ex.submit(places.make, romfs, textures)
        m = Maker(rom_path, romfs, textures=textures, sheet=sheet is not None)
        grounds = [more.submit(ground.make, job) for job in m.grounds(romfs)]
        flat_ones = {k: v for k, v in m.files.items() if k.endswith(('.nsbtx', '.nsbmd', '.spa'))}
        pipe, flat = ex.submit(pipes.make, flat_ones, romfs, textures), more.submit(flats.make, flat_ones, romfs, textures)
        said('coins')
        m.blocks()
        said('blocks')
        m.things()
        sprites.make(m)
        said('things')
        in_levels = {k[:2] for k in m.items}
        m.counters()
        said('counters')
        m.places(signs.result())
        said('signs')
        m.hud()
        said('hud')
        m.part = {k[:2]: 1 for k in m.items if k[:2] not in in_levels}
        m.cut.clear()                                       # (380 MB, and what follows is not in it)
        for name, param, data, colors, picture in taken(pipe):
            m.square(name, param, data, colors, [picture])
        said('pipes')
        for texture in taken(flat):
            m.flat(*texture)
        said('flats')
        m.add_ground([g.result() for g in grounds])
        said('ground')
        items, shown, warnings, parts, m.logo = others.result()
        said('title')
    for key, variants in items.items():
        if key not in m.items:
            m.part[key[:2]] = parts.get(key[:2], 1)
        have = m.items.setdefault(key, {})
        have.update((c, v) for c, v in variants.items() if c not in have)
    m.shown += shown
    m.warnings += warnings
    m.write(target)
    if sheet:
        m.sheet(sheet)
    said('elements')


def main():
    args, more = sys.argv[1:], {'--logo': [], '--wii-textures': []}
    for option, values in more.items():
        if option in args:
            i = args.index(option)
            values.append(args[i + 1])
            del args[i:i + 2]
    if len(args) < 3:
        sys.exit(__doc__)
    make(args[0], args[1], args[2], more['--logo'], args[3] if len(args) > 3 else None, textures=(more['--wii-textures'] or [None])[0])


if __name__ == '__main__':
    main()
