"""New Super Mario Bros. U's pictures (Wii U), for who has that game and not New Super Mario Bros. U Deluxe: the same questions as
deluxe.Deluxe. Deluxe was made from this game: the models, blocks and most effects are the same (models/wiiu.py), but the menus' pictures are
smaller here, so they are enlarged with sharper edges than a smooth picture has, and there are fewer fonts (wiiu_fonts.py).
"""
import struct

import numpy as np

import bfres
import deluxe
import dolphin
import gx2
import wiiu
from wii_source import larger

# The menus' pictures: Deluxe's name: the layout here, the picture, how much more room Deluxe has around it
ICONS = {'CoinIcon_00': ('Game', 'Coin40x40^l', 1), 'StarCoinIcon_00': ('CourseSelect', 'StarCoin_64x64^l', .9), 'StarCoinBase_64x64': ('Game', 'StarCoinBase_64x64^t', 1),
         'TimerIcon_34x34': ('Game', 'TimerIcon_34x34^k', 1), 'Timer_00': ('Game', 'TimerIcon_34x34^k', 1.16), 'CharaIconSMario_00': ('Common', 'MarioIcon_80x80^l', 1.07),
         'CharaIconSLuigi_00': ('Common', 'LuijiIcon_80x80^l', 1.02), 'Kinoko_00': ('Common', 'Kinoko_00^l', 1.11), 'MameKinoko_00': ('Common', 'MameKinoko_00^l', 1.11),
         'FireFlower_00': ('Common', 'FireFlower_00^l', 1.11), 'Star_00': ('Common', 'Star_00^l', 1.14), 'StarIcon_01': ('Common', 'Star_00^l', 1.05),
         '1UPKinoko_00': ('Game', '1UPKinoko_00^q', 1.11), 'Koopa_00': ('Game', 'Koopa_00^q', 1.02), 'MiddleFlagMario_00': ('CourseSelect', 'MiddleFlagMario_00^q', 1.09),
         'MiddleFlagLuigi_00': ('CourseSelect', 'MiddleFlagLuigi_00^q', 1.09), 'ReturnArrow_00': ('Common', 'ReturnArrow_00^t', 1)}
LARGE = 210
# What a layout's picture is as a texture: its format there, where its channels are
FORMS = {'L8': ('R8', (2, 2, 2, 1)), 'A8': ('R8', (1, 1, 1, 2)), 'LA8': ('RG8', (2, 2, 2, 3)), 'BC4L': ('BC4', (2, 2, 2, 1)), 'BC4A': ('BC4', (1, 1, 1, 2)),
         'BC5': ('BC5', (2, 2, 2, 3))}
# Deluxe's pictures of effects by name: which emitter of which set shows the same one here, where they have no names
EFFECTS = {'rp_waterdrop_ia00': ('RP_Bakubaku_bubble', 0), 'rp_hitmark_ia00': ('RP_Birikyu_Elec', 2), 'rp_smokemild_ia00': ('RP_Block_break', 0),
           'rp_rocksmall_ia00': ('RP_Block_break', 2), 'rp_hitmarkhalf10': ('RP_BossCannon_Shoot', 1), 'rp_ring_q_00': ('RP_Bunbun_ScaleUp', 0),
           'temp_rp_sandbasic_ia00': ('RP_Cmn_DashSand', 0), 'rp_hitmark_q_ia02': ('RP_Cmn_Explosion', 0), 'rp_feather_ia00': ('RP_Cmn_FeatherFall', 0),
           'rp_fireballchip00': ('RP_Cmn_Fireball', 0), 'rp_fireballcore00': ('RP_Cmn_Fireball', 1), 'rp_starplane_h_ia01': ('RP_CSelect_ShootingStar', 1),
           'temp_yoganrock': ('RP_FPillar_Bottom', 0), 'rp_gabonballa': ('RP_Gabon_BallA_Break', 0), 'rp_gabonballb': ('RP_Gabon_BallB_Break', 0),
           'rp_petal_h_ia': ('RP_Hana_Petal', 0), 'rp_spinring_q00': ('RP_Prop_Fall', 0), 'rp_blurtex01': ('RP_Crasher_PunchSwing', 0)}
# Their formats -> GX2's
EFFECT_FORMS = {2: 0x1A, 3: 0x31, 7: 0x33, 9: 0x34, 11: 0x35, 13: 0x01, 14: 0x07}


class WiiU(deluxe.Deluxe):
    def __init__(self, source, textures=None):
        self.romfs, self.pictures, self.cache = source, dolphin.Pack(textures), {}
        self.game = wiiu.Game(source, self.pictures)

    def read(self, path):
        return self.game.read(path)

    # -- the menus --
    def picture(self, layout, name):
        w, h, form, d = gx2.bflim(self.game.pack('Common/layout/%s.szs' % layout)['lyt_root/timg/%s.bflim' % name])
        form, channels = FORMS.get(form, (form, (2, 3, 4, 5)))
        return deluxe.picture(bfres.Texture(name, w, h, form, True, channels, [d]))

    def logo(self):
        return self.picture('Title', 'wiiMario_Title_logo_00^l')

    def icon(self, layout, name):
        if ('icon', name) not in self.cache:
            place, picture, room = ICONS[name]
            a = self.picture(place, picture).astype(np.float32)
            if name == 'ReturnArrow_00':                    # (without its edge)
                a[..., 3] *= a[..., 0] / 255
            h, w = a.shape[:2]
            if room < 1:
                y, x = round(h * (1 - room) / 2), round(w * (1 - room) / 2)
                a = a[y:h - y, x:w - x]
            else:
                y, x = round(h * (room - 1) / 2), round(w * (room - 1) / 2)
                a = np.pad(a, ((y, y), (x, x), (0, 0)))
            k = LARGE / max(a.shape[:2])
            self.cache['icon', name] = np.round(larger(a, round(a.shape[1] * k), round(a.shape[0] * k))).astype(np.uint8)
        return self.cache['icon', name]

    # -- the effects --
    def effects(self):
        """Deluxe's names -> textures."""
        d, out = self.read(wiiu.EFFECTS), {}
        u = lambda o: struct.unpack_from('>I', d, o)[0]
        if d[:4] != b'SPBD':
            raise ValueError('the game has other effects than expected')
        names, pictures, sets = u(16), u(20), {}
        for o in range(0x48, 0x48 + 0x1C * u(8), 0x1C):
            name = d[names + u(o):d.index(b'\0', names + u(o))].decode('latin1')
            sets[name] = [u(u(o + 12) + 8 * i) for i in range(u(o + 8))]
        for name, (set_, i) in EFFECTS.items():
            o = sets[set_][i] + 0x40
            w, h, mode, swizzle, _, pitch, _, _, channels = struct.unpack_from('>HH7I', d, o)
            _, form, size, at = struct.unpack_from('>4I', d, o + 0x64)
            kind = EFFECT_FORMS[form]
            form, edge, each = gx2.FORMATS[kind]
            blocks = gx2.untiled(d[pictures + at:pictures + at + size], w, h, edge, each, mode, pitch, swizzle)
            channels = tuple((2, 3, 4, 5)[c] if c < 4 else c - 4 for c in channels.to_bytes(4, 'big'))
            out[name] = bfres.Texture(name, w, h, form, False, channels, [blocks])
        out['rps_hitmark_ia00'] = out['rp_hitmark_ia00']                    # (which only Deluxe has: a smaller one of the same)
        return out
