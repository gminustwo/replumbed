"""New Super Mario Bros. Wii's pictures, for who has that game and not New Super Mario Bros. U Deluxe, or wants its look: the same
questions as deluxe.Deluxe, answered from the Wii game's extracted files (the folder with Object, Stage and Layout in it).

Its blocks are 24 pixels large, its letters about 30 and most of its menus' pictures 48 to 64, so they are enlarged here, with sharper
edges than a smooth picture has. What a texture pack for Dolphin has larger is taken from that.
"""
import os
import struct

import numpy as np
from PIL import Image, ImageFilter

import crisp
import deluxe
import dolphin
import wii
import wii_tev

T = 128                                         # new pixels to a block

# The letters: Deluxe's font, the Wii's, how much larger, the room of one (width, height), how far right and down in it, how much nearer
# the next one is, whether they are without their outlines
FONTS = {'MarioFontOutline_86': ('marioFont', 1.7, 102, 107, 0, 2, 2.5, False), 'MarioFontOutline_160': ('marioFont', 3.2, 192, 204, 0, 3, 6, False),
         'MarioFontSolid_86': ('marioFont', 2.05, 90, 104, -8, -8, 12.5, True), 'MarioFontSolid_42': ('marioFont', 1.0, 48, 55, -4, -2, 3.5, True),
         'MarioNumberFont': ('numberFont', 2.23, 92, 104, None, 3, 0, False), 'MessageFontOutline_42': ('MessageFont', 3.0, 84, 97, 0, 5, 2, False)}
# The menus' pictures: (Deluxe's layout, its picture): the Wii's
ICONS = {'ArrowLL_00': 'modelPlayArrow/im_richArrow_01', 'KeyArrow_00': 'fukidashiInfo/im_arrow_01',
         'CoinIcon_00': 'gameScene/im_coin_01', 'StarCoinIcon_00': 'gameScene/im_collectionCoin_01', 'StarCoinBase_64x64': 'gameScene/im_collectionOff_00',
         'TimerIcon_34x34': 'gameScene/im_timer_00', 'Timer_00': 'gameScene/im_timer_00', 'CharaIconSMario_00': 'gameScene/im_marioIcon_01',
         'CharaIconSLuigi_00': 'gameScene/im_luijiIcon_01', 'Kinoko_00': 'stockItem/im_kinoko_02', 'MameKinoko_00': 'stockItem/im_mameKinoko_02',
         'FireFlower_00': 'stockItem/im_fireFlower_02', 'Star_00': 'stockItem/im_star_02', 'StarIcon_01': 'stockItem/im_star_02'}
SIGNS = {'castle': '.', 'tower': '/', 'ghost': '0', 'cannon': '1', 'house': '3', 'arrow': '4', 'bowser': '='}
# Models that only Deluxe has: which of the Wii's shows the same thing
MODELS = {('lift_han_hikousen', 'lift_han_hikousen_M'): ('lift_han_wood', 'lift_han_wood_M'),
          ('lift_han_rotate_light', 'lift_han_rotate_light_M'): ('boss_koopa_lift', 'boss_koopa_lift_M'),
          **{('lift_zen_toride_iron', 'lift_zen_toride_' + p): ('lift_zen_toride', 'lift_zen_toride_' + p) for p in ('L1', 'R2')},
          **{('lift_kinoko_shiso', 'lift_kinoko_shiso_' + p): ('lift_kinoko_yoko', 'lift_kinoko_yoko_' + p) for p in 'LMR'}}
TEXTURES = {'obj_hana_kogen': 'obj_hana', 'obj_kusa_daishizen': 'obj_kusa'}
PICTURES = {'obj_hana_kogen01': 'obj_hana02', 'obj_hana_kogen02': 'obj_hana01', 'obj_hana_kogen03': 'obj_hana03', 'obj_hana_kogen_kuki': 'obj_hana_kuki',
            'WaterHalf01': 'wmy_waterhalf01', 'obj_wakame_tex': 'obj_wakame', **{'obj_kusa_dai0%d' % i: 'obj_kusa0%d' % i for i in range(1, 6)}}
# The common blocks and their pieces, by their numbers in the tileset (deluxe.COMMON), and what Deluxe's numbers stand for here
COMMON = {'used': 0x32, 'wood': 0x33, 'stone': 0x34, 'steel': 0x36, 'red': 0x37, 'half': 0x39, 'brick piece': 0x41, 'used piece': 0x47, 'wood piece': 0x4A,
          'question piece': 0x43, 'red piece': 0x50, 'stone piece': 0x4D}
CELLS = {('Pa0_jyotyu', 0xD0): ('Pa0_jyotyu', 0x37), ('Pa1_2-1_1', 5): ('Pa1_sabaku', 0x14), ('Pa1_2-1_1', 0x15): ('Pa1_sabaku', 0x04),
         **{('Pa1_1-1_1', n): ('Pa1_nohara', to) for n, to in ((0xF3, 2), (0xF4, 3), (0xF5, 4), (0xF6, 5), (0xE2, 0x13), (0xE3, 0x14))}}
LOOPS = {'hatena_anime_L': 'hatena_anime', 'block_anime_L': 'block_anime', 'tuka_coin_anime': 'tuka_coin_anime'}
# Deluxe's pictures of effects: the Wii's, beside each other where Deluxe has several in one, a - before what is mirrored, a | before what is
# upside down, and which part
EFFECTS = {'rp_fireballcore00': ('wmy_firebar02',), 'rp_blurtex01': ('|wmy_petal01',), 'rp_waterdrop_ia00': ('wmy_water01',), 'temp_yoganrock': ('wmy_eggpiece02', 'wmy_piece01'),
           'rp_rocksmall_ia00': ('wmy_piece01', 'wmy_piece03'), 'rp_feather_ia00': ('wmy_feather01',), 'rp_hitmark_ia00': ('wmy_hitmark01',),
           'rp_hitmark_q_ia02': ('wmy_light01', (0, 0, .5, .5)), 'rp_starplane_h_ia01': ('wmy_star02', (0, 0, .5, 1)), 'rp_hitmarkhalf10': ('wmy_hitmark01', (0, 0, 1, .5)),
           'rp_petal_h_ia': ('wmy_sphere01', (0, 0, .5, 1)), 'rp_spinring_q00': ('wmy_spinring03', (0, 0, .5, .5)), 'rp_smokemild_ia00': ('wmy_smoke02', '-wmy_smoke02'),
           'rp_fireballchip00': ('wmy_fire01',), 'rp_ring_q_00': ('wmy_ring02',), 'temp_rp_sandbasic_ia00': ('wmy_sandsmoke01',),
           'rps_hitmark_ia00': ('-wmy_wallkick01', 'wmy_wallkick01'), 'rp_gabonballa': ('wmy_piece01',), 'rp_gabonballb': ('wmy_piece03',)}


def larger(a, w, h):
    """A small picture (RGBA, 0 to 255) in the size w x h: half as smooth as it can be, half with edges as sharp as if it was drawn so."""
    a = np.asarray(a, np.float32)
    k = max(int(np.ceil(max(w / a.shape[1], h / a.shape[0]))), 1)
    if k == 1:
        return dolphin.resized(a, w, h)
    parts = np.concatenate([a[..., :3] * a[..., 3:] / 255, a[..., 3:]], -1)
    soft = np.stack([np.asarray(Image.fromarray(np.pad(parts[..., c], 2, 'edge')).resize((w, h), Image.BICUBIC, box=(2, 2, 2 + a.shape[1], 2 + a.shape[0])))
                     for c in range(4)], -1)
    sharp = dolphin.resized(crisp.enlarge(a, k, .6), w, h)
    sharp = np.concatenate([sharp[..., :3] * sharp[..., 3:] / 255, sharp[..., 3:]], -1)
    out = np.clip(soft, 0, 255) * .45 + sharp * .55
    out[..., :3] /= np.maximum(out[..., 3:] / 255, 1e-3)
    return np.clip(out, 0, 255)


class Letters:
    """One of the Wii's fonts in the place of one of Deluxe's: its letters as large and at the same height."""

    def __init__(self, font, k, w, h, x, y, nearer, solid):
        self.font, self.k, self.w, self.h, self.x, self.y, self.solid, self.map, self.mask, self.cells = font, k, w, h, x, y, solid, font.map, solid, {}
        self.widths = {}
        for n, (left, wide, step) in font.widths.items():
            if x is None:                               # (digits, in the middle of their room: what comes next begins where Deluxe's does)
                self.widths[n] = (-14, w, 64)
            elif solid:
                self.widths[n] = (round(left * k) + 1, round((wide - 8) * k) if wide > 8 else 0, round(step * k - nearer))
            else:
                self.widths[n] = (round(left * k), round(wide * k), round(step * k - nearer))

    def menu_accents(self):
        """Complete the European menu alphabet with marks from this same Wii font."""
        self.map = self.map.copy()
        for letter, base, donor in (('ö', 'o', 'ü'), ('ô', 'o', '^'), ('ù', 'u', 'è')):
            if ord(letter) in self.map or any(ord(c) not in self.map for c in (base, donor)):
                continue
            body = self.picture(base).copy()
            mark = self.picture(donor)
            # Take only the inner shape of the accent, above the lowercase
            # body. The standalone circumflex needs to be reduced to fit.
            if donor == '^':
                mark = dolphin.resized(mark * 255, self.w // 2, self.h // 2) / 255
            else:
                mark = mark[:self.top(base) + 6]
            ink = mark[..., :3].max(-1) * mark[..., 3]
            ys, xs = np.nonzero(ink > .5)
            if not len(xs):
                continue
            ink = ink[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
            y, x = np.nonzero(body[..., 3] > .5)
            left = min(self.w - ink.shape[1], max(0, (x.min() + x.max() + 1 - ink.shape[1]) // 2))
            top = max(0, y.min() + 3 - ink.shape[0])
            mask = np.zeros(body.shape[:2], np.float32)
            mask[top:top + ink.shape[0], left:left + ink.shape[1]] = ink
            edge = np.asarray(Image.fromarray((mask * 255).astype(np.uint8)).filter(ImageFilter.MaxFilter(13))) / 255
            body[..., :3] = np.maximum(body[..., :3] * body[..., 3:], mask[..., None])
            body[..., 3] = np.maximum(body[..., 3], edge)
            self.map[ord(letter)] = self.map[ord(base)]
            self.cells[letter] = body

    def picture(self, c):
        """A letter with its room, in pixels of Deluxe's font: light and how much it shows, 0 to 1."""
        if c not in self.cells:
            f, w, h = self.font, round(self.font.w * self.k), round(self.font.h * self.k)
            a = larger(f.place(c) * 255, w, h) / 255
            left, wide, _ = f.widths.get(f.map[ord(c)], (0, f.w, 0))
            x = round(self.w / 2 - wide * self.k / 2) if self.x is None else self.x
            out = np.zeros((self.h, self.w, 4), np.float32)
            u0, v0, u1, v1 = max(x, 0), max(self.y, 0), min(x + w, self.w), min(self.y + h, self.h)
            out[v0:v1, u0:u1] = a[v0 - self.y:v1 - self.y, u0 - x:u1 - x]
            self.cells[c] = out
        return self.cells[c]

    def cell(self, c, whole=False):
        a = self.picture(c)
        light = a[..., :3].max(-1)
        if self.solid:
            show = np.clip((light * a[..., 3] - .5) * 3 + .5, 0, 1)
            return show if whole else (show, show)
        return light, a[..., 3]

    def raw(self, c):
        return self.cell(c, True) if self.solid else self.picture(c)[..., 3]

    def glyph(self, c):
        light, show = self.cell(c)
        ys, xs = np.nonzero(show > .02)
        light = np.repeat(light[..., None], 3, -1)
        return light[ys.min():ys.max() + 1, xs.min():xs.max() + 1], show[ys.min():ys.max() + 1, xs.min():xs.max() + 1]

    def top(self, c):
        """How far down in its room a letter begins."""
        return np.nonzero(self.cell(c)[1] > .02)[0].min()


class Wii(deluxe.Deluxe):
    wii = True

    def __init__(self, folder, textures=None):
        self.romfs, self.pictures, self.cache = folder, dolphin.Pack(textures), {}
        self.game = wii.Alone(folder, self.pictures)
        self.files = {}

    def read(self, path):
        with open(os.path.join(self.romfs, path), 'rb') as f:
            return f.read()

    # -- the menus --
    def logo(self):
        """The title's, RGBA: in the folder of the game's region."""
        for region in ('US', 'EU', 'JP', 'KR', 'TW', ''):
            path = os.path.join(self.romfs, region, 'Layout', 'openingTitle', 'openingTitle.arc')
            if os.path.isfile(path):
                for name, d in wii.archive(self.read(path)).items():
                    if name.endswith('.tpl') and 'logo' in name.lower():
                        return np.asarray(wii.tpl(d))
        raise KeyError('no logo')

    def icon(self, layout, name):
        if name == '1UPKinoko_00':                      # (the common one, turned green)
            a = self.icon(layout, 'Kinoko_00')
            r, g, b = a[..., 0], a[..., 1], a[..., 2]
            red = np.clip((r - np.maximum(g, b) * 1.25 - 20) / 40, 0, 1)[..., None]
            out = a.copy()
            out[..., :3] = a[..., :3] * (1 - red) + np.stack([g * .8 + r * .06, r * .86, g * .6 + r * .04], -1) * red
            return np.clip(out, 0, 255)
        if name.startswith('MiddleFlag'):
            return self.flag('Luigi' in name)
        if name == 'Koopa_00':
            return self.emblem()
        if name == 'ReturnArrow_00':
            return self.back()
        place, picture = ICONS[name].split('/')
        if place not in self.files:
            self.files[place] = wii.archive(self.read('Layout/%s/%s.arc' % (place, place)))
        d = next(d for n, d in self.files[place].items() if n.endswith('/%s.tpl' % picture))
        a = np.asarray(wii.tpl(d, self.pictures), np.float32)
        h, w = a.shape[:2]
        n = max(h, w)
        a = np.pad(a, (((n - h) // 2, n - h - (n - h) // 2), ((n - w) // 2, n - w - (n - w) // 2), (0, 0)))
        return larger(a, 210, 210)

    def flag(self, luigi):
        """The flag in the middle of a level, with whose sign is on it."""
        a = dolphin.resized(self.texture('middle_flag', 'middle_flag.%d' % (1 + luigi)), 420, 420)
        y, x = np.mgrid[0:420, 0:420] + .5
        a = a[:, (np.clip((x[0] - 200) * 1.36 + 210, 0, 419)).astype(int)]
        a = a[(np.clip((y[:, 0] - 210) * 1.36 + 210, 0, 419)).astype(int)]
        inside = np.minimum.reduce([x - 8, y - 70, 350 - y, (400 - x) + np.maximum(0, 46 - np.abs(y - 210)) * -.7])
        a[..., :3] *= np.clip((inside - 9) / 3, 0, 1)[..., None]
        a[..., 3] = np.clip(inside / 2 + .5, 0, 1) * 255
        return dolphin.resized(a, 210, 210)

    def emblem(self):
        """Bowser's sign on a dark disc."""
        a, n = dolphin.resized(self.texture('middle_flag', 'middle_flag.0'), 330, 330), 420
        y, x = np.mgrid[0:n, 0:n] + .5
        r = np.hypot(x - n / 2, y - n / 2)
        out = np.zeros((n, n, 4), np.float32)
        out[..., :3] = np.where((r > 172) & (r < 196), 1, 0)[..., None] * np.float32([214, 24, 16]) + np.where(r <= 172, 1, 0)[..., None] * np.float32([40, 26, 30])
        out[..., 3] = np.clip((208 - r) / 2 + .5, 0, 1) * 255
        b, show = out[45:375, 45:375], a[..., 3:] / 255
        b[..., :3] = b[..., :3] * (1 - show) + a[..., :3] * show
        return dolphin.resized(out, 210, 210)

    def back(self):
        """An arrow that goes back: only its shape counts."""
        y, x = (np.mgrid[0:512, 0:512] + .5) / 512
        ring = np.abs(np.hypot(x - .56, y - .58) - .25) < .075
        ring &= ~((x < .56) & (y < .58)) & ~((x < .5) & (y > .58))
        line = (np.abs(y - .33) < .075) & (x > .3) & (x < .57) | (np.abs(y - .83) < .075) & (x > .24) & (x < .57)
        head = (x > .08) & (x < .36) & (np.abs(y - .33) < (x - .08) * .8)
        a = np.zeros((512, 512, 4), np.float32)
        a[..., 3] = (ring | line | head) * 255
        return dolphin.resized(a, 128, 128)

    def font(self, name):
        if name not in self.cache:
            which, *how = FONTS[name]
            self.cache[name] = Letters(self.game.wii.font(which), *how)
            if name == 'MarioFontOutline_86':
                self.cache[name].menu_accents()
        return self.cache[name]

    def sign(self, name, size=256):
        """A place's sign on the map, from the font of pictures."""
        if name == 'pipe':
            import pipes
            import places
            a = np.concatenate([pipes.draw(self, 'obj_dokan_' + part, 0, pipes.UP, (34, high), (0, up), 2) for part, high, up in (('A', 16, 8), ('B', 11, 0))])
            return places.outlined(dolphin.resized(a, 272, 216), 14)
        return larger(self.game.wii.font('PictureFont').place(SIGNS[name]) * 255, size, size)

    def signs(self):
        return {name: self.sign(name) for name in [*SIGNS, 'pipe']}

    # -- the blocks --
    def cell(self, sheet, n):
        """A block of a tileset, with its colors as they are at its edges."""
        sheet, n = CELLS.get((sheet, n), (sheet, n))
        key = 'cell', sheet, n
        if key not in self.cache:
            if ('sheet', sheet) not in self.cache:
                self.cache['sheet', sheet] = self.game.wii.tiles(sheet, self.pictures)
            whole = self.cache['sheet', sheet]
            k = whole.shape[0] // 8
            self.cache[key] = self.inner(whole[n // 32 * k:n // 32 * k + k, n % 32 * k:n % 32 * k + k])
        return self.cache[key].copy()

    def inner(self, a):
        """A block with its edges repeated around it: the block, 128 x 128."""
        n = round(T * 32 / 24)
        return larger(a, n, n)[(n - T) // 2:(n - T) // 2 + T, (n - T) // 2:(n - T) // 2 + T]

    def common(self, sheet, what):
        a = self.cell(sheet, COMMON[what])
        return a[:T // 2] if what == 'half' else a

    def loop(self, sheet, name):
        out = self.moving(sheet, LOOPS[name])
        return [a.copy() for a in (out if name != 'tuka_coin_anime' else [out[i % len(out)] for i in range(8)])]

    def moving(self, sheet, name):
        """The steps of a block that moves."""
        key = 'moving', sheet, name
        if key not in self.cache:
            files = wii.archive(self.read('Stage/Texture/%s.arc' % sheet))
            d, n = files['BG_tex/%s.bin' % name], wii.size_of(32, 32, 5)
            out = []
            for i in range(len(d) // n):
                own = self.pictures.get(dolphin.hashed(d[i * n:i * n + n]))
                out.append(self.inner(own if own is not None else wii.picture(d[i * n:], 32, 32, 5)))
            self.cache[key] = out
        return self.cache[key]

    # -- the models --
    def drawn(self, file, model, size, scale, center, turn, tip, over, hollow, only):
        self.parts(file, model)
        return super().drawn(file, model, size, scale, center, turn, tip, over, hollow, only)

    def parts(self, file, model):
        """The model for deluxe.Deluxe.drawn: where a material shows all of a picture, how much that shows counts for nothing."""
        key = 'model', file, model
        if key in self.cache:
            return self.cache[key]
        own = MODELS.get((file, model), (file, model))
        f = self.game.model(own[0])
        m, parts = f.models[own[1]], []
        for s in m.shapes:
            material = m.materials[s.material]
            t = material.textures.get('_a0')
            a = deluxe.picture(f.textures[t]).astype(np.float32) if t in f.textures else None
            how = wii_tev.Settings(f.source[own[1]], material.infos['at']) if own[1] in f.source and 'at' in material.infos else None
            if a is not None and how and how.cut() is None and not how.blend():
                a[..., 3] = 255
            parts.append((t, s.position, s.normal, s.uv[0] if s.uv else np.zeros((len(s.position), 2)), a, s.index.reshape(-1, 3), material.wraps.get('_a0', (0, 0))))
        self.cache[key] = parts
        return parts

    def shapes(self, file, model):
        own = MODELS.get((file, model), (file, model))
        return self.game.model(own[0]).models[own[1]].shapes

    def texture(self, file, name):
        """A model's picture; the names of Deluxe's that the Wii's has under others."""
        return deluxe.picture(self.game.model(TEXTURES.get(file, file)).textures[PICTURES.get(name, name)]).astype(np.float32)

    def wood(self):
        import flats
        return flats.planks(512, 512, (190, 140, 100), 1)[..., :3]

    # -- the effects --
    def effects(self):
        """All pictures of the Wii's effects: {name: (its own data, as it is in memory; its picture)}."""
        if 'effect pictures' not in self.cache:
            d = self.read('Effect/effect_wnmario.breft')
            at = struct.unpack_from('>H', d, 12)[0] + 8
            at += struct.unpack_from('>I', d, at)[0]
            out, q = {}, at + 8
            for _ in range(struct.unpack_from('>H', d, at + 4)[0]):
                n, = struct.unpack_from('>H', d, q)
                name, o = d[q + 2:q + 2 + n].rstrip(b'\0').decode(), at + struct.unpack_from('>I', d, q + 2 + n)[0]
                q += 10 + n
                w, h, _, form = struct.unpack_from('>HHIB', d, o + 4)
                if form in (3, 5):
                    raw = d[o + 0x40:o + 0x40 + wii.size_of(w, h, form)]
                    out[name] = raw, wii.picture(raw, w, h, form)
            self.cache['effect pictures'] = out
        return self.cache['effect pictures']

    def effect(self, name):
        """The one that is like one of Deluxe's."""
        *names, box = EFFECTS[name] if isinstance(EFFECTS[name][-1], tuple) else (*EFFECTS[name], (0, 0, 1, 1))
        out = []
        for n in names:
            raw, a = self.effects()[n.lstrip('-|')]
            own = self.pictures.get(dolphin.hashed(raw))
            a = own if own is not None else larger(a, a.shape[1] * 4, a.shape[0] * 4)
            a = dolphin.resized(a, 256, 256)
            out.append(a[:, ::-1] if n[0] == '-' else a[::-1] if n[0] == '|' else a)
        if name == 'rp_smokemild_ia00':                 # (Deluxe has four in one picture, two rows of two)
            out = [np.concatenate([a, a]) for a in out]
        a = np.concatenate(out, 1).astype(np.float32)
        if name == 'rp_feather_ia00':                   # (the effect's color makes it light there)
            a[..., :3] = 120 + a[..., :3] * .53
        h, w = a.shape[:2]
        return a[int(box[1] * h):int(box[3] * h), int(box[0] * w):int(box[2] * w)]

    def get(self, name):
        """As dolphin.Pack's: the texture pack's picture of this hash, or this game's own effect."""
        if 'hashes' not in self.cache:
            self.cache['hashes'] = {dolphin.hashed(raw): a for raw, a in self.effects().values()}
        own = self.pictures.get(name)
        a = self.cache['hashes'].get(name)
        return own if own is not None else a if a is None else larger(a, a.shape[1] * 4, a.shape[0] * 4)

    def all(self, names):
        found = [self.get(n) for n in names]
        return None if any(a is None for a in found) else found
