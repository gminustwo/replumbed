"""Which of New Super Mario Bros. Wii's tiles stand for which blocks of the DS's tilesets: ground_themes.py for who takes the ground from
that game. The sheets are its tilesets (nohara is Pa1_nohara), each 16 rows of 16 tiles here; most have the same tiles at the same numbers.
"""
import numpy as np

import ground_themes
from ground import tone
from ground_themes import BEACH, CLIFF, LAVA, NAMES

SIDES = '''
        ul: a.00
        ur: a.01
        top: a.02-07
        left: a.10 / a.20 / a.30 / a.40
        right: a.11 / a.21 / a.31 / a.41
        bottom: a.22-27
        ll: a.50
        lr: a.51
        in_ur: a.32
        in_ul: a.33
        in_lr: a.42
        in_ll: a.43
        '''
PLAIN = '''
        fill: a.12-17''' + SIDES
STEEP = '''
        {up}: a.60
        {under_up}: a.70
        {down}: a.61
        {under_down}: a.71
        '''
SLOPES = STEEP.format(up='11E', under_up='12E', down='11F', under_down='12F')
ICE = '''
        {fill}: k.12-17
        {top}: k.02-07
        {ul}: k.00
        {ur}: k.01
        {left}: k.10 / k.20 / k.30 / k.40
        {right}: k.11 / k.21 / k.31 / k.41
        {bottom}: k.22-27
        {ll}: k.50
        {lr}: k.51
        {up}: k.60
        {under_up}: k.70
        {down}: k.61
        {under_down}: k.71
        {in_ul}: k.33
        {in_ur}: k.32
        {in_ll}: k.43
        {in_lr}: k.42
        '''
SHORE = PLAIN + '''
        114-118 120-124 126 127 130-137 160-163: a.22-27
        119 125 128 138: a.51
        129-12A 139-13A = a.62-63 a.62-63
        12B-12C 13B-13C = a.64-65 a.64-65
        12E 13E: a.72
        12F 13F: a.75
        149 14A 15F 14D = a.08-0B
        159 15A 14B 14C = a.18-1B
        14E: a.18
        140: a.4A
        143: a.4B
        142 146 164: a.28-2A
        141: a.2B
        145: a.0F
        155: a.1F
        147 157 = a.2F a.3F
        165: a.5F
        167: a.4F
        150-151 = a.5A-5B
        15B-15E = y.A0-A3
        16B-16E = y.B0-B3
        17B-17E = y.C0-C3
        169-16A = y.D1-D2
        170-177 = y.E4-E5 y.E4-E5 y.E4-E5 y.E6-E7
        180-187 = y.F4-F5 y.F4-F5 y.F4-F5 y.F6-F7
        '''
PALE = PLAIN + SLOPES + '        13F: a.02-07\n'
CLIMB = STEEP.format(up='127 132', under_up='137 139 142', down='128 133', under_down='138 13A 143')
HEATH = STEEP.format(up='127 132', under_up='137 13A 142', down='128 133', under_down='138 139 143')
CASTLE = '''
        12B-12D: a.12-17
        128-12A: a.02-07
        161: a.33
        162: a.32
        163: a.43
        164: a.42
        165-167: a.22-27
        100-101 140-141 = a.18-19 a.18-19
        102-103 150-151 = a.28-29 a.28-29
        104-105 = a.08-09
        108 109 = a.1A a.2A
        10A 10C 10D: a.0A
        110-113 = a.52-55
        114-117 = k.19-1A k.29-2A
        118-119 = k.18 k.28
        11A-11B = k.09-0A
        11C 139: k.08
        195-197 = ice_floor[0-2,0]
        193-194 1A3-1A4 = a.18-19 a.28-29
        126: a.34
        127: a.35
        13A: a.45
        13B: a.44
        12E: t.26
        17A-17C 18A-18C 17D-17F = gate[0-2,0] gate[0-2,1] gate[0-2,2]
        14E-14F 15E-15F 16E-16F = door[0-1,0] door[0-1,1] door[0-1,2]
        '''
CASTLES = '''
        168 1A6: a.12-17
        1A5 1C0: a.0A
        1A7-1AA = a.52-55
        174-176 184-186 177-179 187-189 = last_gate[0-2,0] last_gate[0-2,1] last_gate[0-2,2] last_gate[0-2,3]
        191-192 1A1-1A2 = a.18-19 a.28-29
        190 1A0 = a.1A a.2A
        370-374: a.0A
        375 377 376 378: a.1A
        385 387 386 388: a.2A
        '''
TOWER = '''
        100 110 = a.9B a.AB
        101: a.28
        102-103 = a.A2-A3
        104-105 114-115 = a.62-63 a.72-73
        111: a.36
        112: a.46
        106-107 116-117 = a.64-65 a.74-75
        126-127 136-137 = a.64-65 a.74-75
        12A-12B 13A-13B = a.64-65 a.74-75
        14A-14B 15A-15B = a.64-65 a.74-75
        140-141 150-151 = a.64-65 a.74-75
        12C-12D 13C-13D = a.E2-E3 a.F2-F3
        14C-14D 15C-15D = a.E2-E3 a.F2-F3
        142-143 152-153 = a.E2-E3 a.F2-F3
        109 11B 162: a.E1
        10B 128: a.47
        10C: a.BB
        118-119 138-139 121-122 = a.D2-D3 a.D2-D3 a.D2-D3
        154-155 = a.D2-D3
        120 130 = a.CB a.DB
        146 156 = a.CB a.DB
        160-161 170-171 = a.90-91 a.A0-A1
        123: a.17
        133: a.16
        124: a.06
        134: a.07
        113: a.26
        18A-18C 19A-19C 18D-18F = gate[0-2,0] gate[0-2,1] gate[0-2,2]
        '''

THEMES = {
    'I_M_nohara': dict(names=NAMES, sheets='a=nohara', blocks=PLAIN + SLOPES + '''
        316: a.12-17
        124 134 = a.11 a.21
        125 135 = a.10 a.20
        ur 137: a.01
        136: a.00
        126: a.32
        127: a.33
        13D: a.02-07
        120-123 = a.62-65
        130-133 = a.72-75
        12B-12C 13B-13C = a.B3-B4 a.C3-C4
        150-153 = bush_wide[1-4,0]
        154-159 = bush_wide[0-5,1]
        15A-15F = bush_wide[0-5,2]
        307-30A = bush_high[0-1,0] bush_high[0-1,1]
        30B-30E = bush_low[0-1,0] bush_low[0-1,1]
        160-161 170-171 = pink[0-1,0] pink[0-1,1]
        162-163 172-173 = white[0-1,0] white[0-1,1]
        164-165 174-175 = blue[0-1,0] blue[0-1,1]
        '''),
    'I_M_chika': dict(names=dict(NAMES, right='10C-10F', ur='10B', in_ul='11A', in_ur='11B'), sheets='a=chika k=korichika', blocks='''
        fill: a.12-17 / a.13-17 a.12 @ 12x12 1,1=a.A0-A1/a.B0-B1 8,2=a.C0-C1/a.D0-D1 4,5=a.A2-A3/a.B2-B3 9,8=a.C2-C3/a.D2-D3''' + SIDES + STEEP.format(up='120', under_up='121', down='123', under_down='122') + '''
        124 125 126 127 = a.90 a.80 a.81 a.91
        12A: a.02-07
        12B-12E = a.34-37
        140-145 = cap[0-5,0]
        150-155 = cap[0-5,1]
        180-185 = cap_green[0-5,0]
        190-195 = cap_green[0-5,1]
        319-31A 317-318 = stem[0-1,0] stem[0-1,1]
        1A0: k.08
        ''' + ICE.format(fill='1A1 1C0', top='1A7 1A8 1AF', ul='1A9', ur='1AA', left='1A3', right='1A5 1A6', bottom='1D2 1D3', ll='1D0', lr='1D1',
                          up='1AB', under_up='1BB', down='1F2', under_down='1F3', in_ul='1AE', in_ur='1AD', in_ll='1D4', in_lr='1D5')),
    'I_M_chika3': dict(names=ground_themes.THEMES['I_M_chika3']['names'], sheets='a=chika',
                       blocks=PLAIN + STEEP.format(up='150', under_up='151', down='152', under_down='153')),
    'I_M_setsugen': dict(names=NAMES, sheets='a=setsugen k=korichika', blocks=PLAIN + SLOPES + '''
        13D 132-134: a.02-07
        127 137: a.10 / a.20
        128 138: a.42
        122: snow[6,0]
        120 130 131 121 = snow[1,0] snow[0,0] snow[2,0] snow[0,0]
        126 136 135 125 = snow[4,0] snow[3,0] snow[5,0] snow[3,0]
        12B-12C 13B-13C = a.EB-EC a.FB-FC
        1BC-1BF = a.F2-F5
        140: k.08
        1F0-1F1 = tubes[3-4,0]
        189-18A 199-19B = a.9D treetop[0,0] a.AD-AF
        1A3 1B3: a.DE
        1A9 1AA 1B9-1BA = a.BD a.CE a.CD-CE
        1A4-1A5 1A7-1A8 = a.DB-DC a.AB-AC
        1B4-1B5 1B6-1B7 = a.BB-BC a.CB-CC
        1B0-1B2 = a.FD-FF
        ''' + ICE.format(fill='141 142 160-163', top='147 148 14F', ul='149', ur='14A', left='143 144 150', right='145 146 151', bottom='172 173', ll='170',
                          lr='171', up='14B', under_up='15B', down='14C', under_down='15C', in_ul='14D', in_ur='14E', in_ll='174', in_lr='175')),
    'W_M_jungle': dict(names=dict(NAMES, fill='100-102'), sheets='a=daishizen', blocks='''
        fill 120-123 132 133 143 146 148 149 158 160-163 170-173 180-183 190-193: a.12-17 / a.13-17 a.12 @ 12x12 1,1=a.36-37/a.46-47 7,3=a.56-57/a.66-67 3,7=a.36-37/a.46-47 9,9=a.56-57/a.66-67 _ a.D7-DC a.12-17''' + SIDES.replace('top: a.02-07', '''top 13D 150-153: ^ a.02 a.03 a.04 a.05 a.06 a.07 a.02 a.03 a.04 a.05 a.06 a.07''') + '''
        164 174 = a.10 a.20
        11E 124-126: a.60
        12E 134-136: a.70
        11F 127-129: a.61
        12F 137-139: a.71
        '''),
    'W_M_kaigan': dict(names=BEACH, sheets='a=kaigan y=sabaku', blocks=SHORE),
    'W_M_suichu': dict(names=dict(NAMES, in_ul='11A', in_ur='11B'), sheets='a=suichu', blocks=PLAIN + '''
        165 175 = a.10 a.20
        166 176 = a.11 a.21
        14A 134 135 141 143 157 158 160 173 174: a.02-07
        120 121 140 155: a.22-27
        145: a.50
        170 171 172 = a.28 a.29 a.2A
        161 162 = a.18 a.19
        150 151 152 = a.0A a.08 a.09
        138-139 148-149 13A-13B = a.60-61 a.70-71 a.70-71
        153-154 163-164 = coral[0-1,0] coral[0-1,1]
        142 156: a.12-17
        124-129 130-133: a.12-17!
        12A-12C: a.11! / a.21! / a.31! / a.41!
        12D-12F: a.10! / a.20! / a.30! / a.40!
        '''),
    'I_M_sabaku': dict(names=dict(NAMES, in_ur='11C', in_ul='11D', in_lr='11A', in_ll='11B', ll='119', lr='118'), sheets='a=sabaku', blocks=PLAIN + '''
        138: a.02-07
        120-122 123-125 126-128 = a.34-36 a.44-46 a.54-56
        139-13A 149-14A = a.47-48 a.57-58
        12B-12C = a.37-38
        129-12A = a.49 a.59
        12D: a.39
        150-152 153-155 156-158 = a.08-0A a.18-1A a.28-2A
        133-136 = a.62-65
        143: a.72
        146: a.75
        190-193 1A0-1A3 1B0-1B3 = a.A0-A3 a.B0-B3 a.C0-C3
        194-195 = a.D1-D2
        1C0-1C7 1D0-1D7 = a.E0-E7 a.F0-F7
        160-162 170-172 180-182 = gate[0-2,0] gate[0-2,1] gate[0-2,2]
        ''' + STEEP.format(up='132', under_up='142', down='137', under_down='147')),
    'I_M_kinoko': dict(names=NAMES, sheets='a=nohara2 n=nohara', blocks=PALE + ground_themes.THEMES['I_M_kinoko']['blocks'].split(ground_themes.BLUE)[1] + '''
        12C-12D 13C-13D = n.B3-B4 n.C3-C4
        '''),
    'I_M_kumo': dict(names=ground_themes.THEMES['I_M_kumo']['names'], sheets='a=nohara2',
                     blocks=PALE + '        1D0-1D1 1E0-1E1 = wood[0-1,0] wood[0-1,1]\n'),
    'W_M_kazangake2': dict(names=CLIFF, sheets='a=gake', blocks=PLAIN + '''
        155 165: a.12-17
        145: a.02-07
        175: a.22-27
        147 148 = a.00 a.01
        14E: a.1A-1F!+a.00
        14F: a.1A-1F!+a.01
        142 143 152 153 141 151 144 154 139 149 14A 14C 14D: a.1A-1F!
        12D: a.18! / a.28! / a.38! / a.48!
        12E: a.19! / a.29! / a.39! / a.49!
        138: a.58!
        13A: a.59!
        13B 13C 13D 13E 14B 159 15A 15C 15D: a.0A-0F!
        15E: a.1C!+a.10 / a.1C!+a.20 / a.1C!+a.30 / a.1C!+a.40
        15F: a.1D!+a.11 / a.1D!+a.21 / a.1D!+a.31 / a.1D!+a.41
        16E: a.1C!+a.50
        16F: a.1D!+a.51
        127 128 129 146 12C: a.1A-1F!+a.22-27
        '''),
    'W_M_kazan': dict(names=NAMES, sheets='a=koopa_out', blocks=PLAIN + CLIMB + '''
        129: a.02-07
        120-123 = a.34 a.37 a.35 a.36
        '''),
    'I_M_koopa_heigen': dict(names=NAMES, sheets='a=koopa_out', tones=dict(a=(.6, .74, (1, .8, 1.12))), blocks=PLAIN + HEATH + '        129: a.02-07\n'),
    'I_M_koopa_iwa': dict(names=NAMES, sheets='a=koopa_out', blocks=PLAIN + CLIMB + '        129: a.02-07\n'),
    'W_M_yougan': dict(names=LAVA, sheets='a=gake_yougan', blocks=PLAIN + '        129: a.02-07\n'),
    'W_M_yougantate': dict(names=LAVA, sheets='a=gake_yougan', blocks=PLAIN + '''
        12D: a.02-07
        11E 12E 11F 12F = lava_steep[0,0] lava_steep[0,1] lava_steep[1,0] lava_steep[1,1]
        '''),
    'I_M_yakata': dict(sheets='a=shiro k=korichika t=toride', blocks=CASTLE + CASTLES),
    'I_M_toride': dict(sheets='a=toride', blocks=TOWER),
    'S_M_obakeyasiki': dict(sheets='a=obake', blocks='''
        1C2: a.31-36 / a.41-46 / a.51-56 / a.61-66 / a.71-76 / a.81-86
        1B2: a.21-26
        1D2: a.91-96
        1C0 1B0: a.30 / a.40 / a.50 / a.60 / a.70 / a.80
        1C4 1D4: a.37 / a.47 / a.57 / a.67 / a.77 / a.87
        1B1: a.20
        1B3: a.27
        1D0: a.90
        1E4: a.97
        144: a.08
        145: a.09-0E
        146: a.0F
        154: a.08+a.2A
        156: a.09+a.2A
        164: a.3A
        174: a.3A%a.4A
        147: a.00
        148 157 167: a.01-06
        149: a.07
        158-159 168-169 178-179 188-189 = a.28-29 a.38-39 a.48-49 a.58-59
        140-143 155 166 175 190 1A0: a.88-89
        191 1A1 = a.2B a.3B
        14A-14B 16A-16B = stairs[0-1,0] stairs[2-3,0]
        184-186 194-196 = stairs[4-6,0] stairs[7-9,0]
        '''),
    'S_M_obake_soto': dict(names=NAMES, sheets='a=obake_soto', blocks='''
        fill: a.1A-1F
        top: a.0A-0F
        bottom: a.2A-2F
        left: a.4E / a.5E / a.6E / a.7E
        right: a.4F / a.5F / a.6F / a.7F
        ul: a.3E
        ur: a.3F
        ll: a.8E
        lr: a.8F
        in_ul: a.3B
        in_ur: a.3A
        in_ll: a.4B
        in_lr: a.4A
        350-357 358-35F 360-367 368-36F = house[0-7,0] house[0-7,1] house[0-7,2] house[0-7,3]
        300-307 308-30F 310-317 318-31F = house[0-7,4] house[0-7,5] house[0-7,6] house[0-7,7]
        320-327 328-32F 330-337 338-33F = house[0-7,8] house[0-7,9] house[0-7,10] house[0-7,11]
        '''),
    'I_S_nohara': dict(sheets='a=toride', blocks=ground_themes.THEMES['I_S_nohara']['blocks'].split('5CD-5CF')[0] + '''5CD-5CF 5DD-5DF = a.19-1B a.29-2B
        5ED-5EF = a.A4-A6
        '''),
    'W_M_dokansoto': dict(sheets='a=shiro d=dokan_naibu', blocks='''
        110-113 = a.52-55
        106 107 10B: d.15-1A
        104-105 108 109 10A 10C-10D = gold[0-1,0] gold[2,0] gold[3,0] gold[4,0] gold[5-6,0]
        '''),
}
for _name in ('I_M_mame_bonus', 'W_M_kinokoA', 'W_M_kinokoB', 'W_M_kinokoC', 'W_M_kinokoD'):
    THEMES[_name] = ground_themes.THEMES[_name]
for _name, _of, _more in (
        ('I_M_setsugen2', 'I_M_setsugen', ''), ('W_M_kaigan2', 'W_M_kaigan', ''), ('W_M_kaigan3', 'W_M_kaigan', ''),
        ('I_M_yakata_boss', 'I_M_yakata', '''
        160: girder[0,0]
        168 16A: a.0A
        16C 16D: ice_floor[1,0]
        '''), ('I_M_yakata_nise', 'I_M_yakata', '        168 169: a.12-17\n'),
        ('I_M_koopa_boss', 'I_M_yakata', '''
        160 170-172: girder[0,0]
        10C-10D = a.12-13
        '''),
        ('I_M_toride_boss', 'I_M_toride', '''
        1C5-1C6 1D5-1D6 = k.19-1A k.29-2A
        1C9-1CA = k.09-0A
        1C8 1D8 = k.18 k.28
        1C7: k.08
        1B0-1B1 = a.A2-A3
        1C0-1C2 = a.D4-D6
        1D0: a.E1
        1C3-1C4 1D3-1D4 = b.28-29 b.38-39
        1D1-1D2 = b.38-39
        1E0-1E3: a.BB
        1E8-1E9 = a.D2-D3
        '''), ('I_M_sabaku_boss', 'I_M_toride', '''
        180-183: s.12-17
        184-187: s.02-07
        1B0-1B2 = a.D2-D3 a.E1
        1C0: a.28
        1CA 1CD = halves[0-1,0]
        ''')):
    THEMES[_name] = dict(THEMES[_of], blocks=THEMES[_of]['blocks'].replace(CASTLES, '') + _more)
THEMES['I_M_toride_boss']['sheets'] = 'a=toride k=korichika b=obake'
THEMES['I_M_sabaku_boss']['sheets'] = 'a=toride_sabaku s=sabaku'
for _theme in THEMES.values():                      # (a tileset nohara is Pa1_nohara, which is what ground.Tiles makes of 1.nohara)
    _theme['sheets'] = ' '.join('%s=1.%s' % tuple(s.split('=')) if '=1.' not in s else s for s in _theme['sheets'].split())


# ---- What isn't one of its tiles, in place of ground_things.py's ----
def things():
    import ground_things as g
    T = g.T

    def coral(d):
        """The coral of one block as one of two."""
        return g.resize(np.concatenate([d.cell('Pa1_suichu', 0x1B), d.cell('Pa1_suichu', 0x1C)], 1), 2 * T, 2 * T)

    def ice_floor(d):
        """The ice of two blocks as one of three."""
        a = np.concatenate([d.cell('Pa1_korichika', n) for n in (0x09, 0x0A)], 1)
        return np.concatenate([a[:, :T], a[:, T // 2:T + T // 2], a[:, T:]], 1)

    def stairs(d):
        """The steps of its ghost houses, of the planks that its floors are made of."""
        left, middle, right = (d.cell('Pa1_obake', n)[:T // 2] for n in (0x08, 0x0B, 0x0F))
        h, out = T // 2, g.canvas(10, 1)
        short = np.concatenate([left[:, :h], right[:, h:]], 1)
        long = np.concatenate([left[:, :h], middle[:, :h], right[:, h:]], 1)
        for x, y, a in ((h, h, short), (T, 0, short), (2 * T, 0, short), (2 * T + h, h, short),
                        (4 * T + h, h, long), (5 * T + h, 0, long), (7 * T, 0, long), (8 * T, h, long)):
            out[y:y + h, x:x + a.shape[1]] = a
        return out

    def house(d):
        """The front of its ghost houses: eight blocks of its wall, windows, and the door where the DS's is."""
        out = np.concatenate([np.concatenate([d.cell('Pa1_obake_soto', y * 16 + x) for x in (0, 1, 2, 3, 4, 7, 8, 9)], 1) for y in range(4, 16)])
        window = np.concatenate([np.concatenate([d.cell('Pa1_obake_soto', y * 16 + x) for x in range(10, 14)], 1) for y in range(7, 11)])
        g.put(out, window, 64, 96)
        g.solid(d, 'obj_door_obake', 'obj_obake_door')
        g.put(out, g.front(d, 'obj_door_obake', 'obj_obake_door', 2, 3), 48, 192)
        return out

    def gold(d):
        """Stones of its towers in yellow, as ground_things.gold has them."""
        gild = lambda a: np.concatenate([tone(a[..., :3], 0, .9, (1.12, .92, .36)), a[..., 3:]], -1)
        cell = lambda n: d.cell('Pa1_toride', n)
        out = g.canvas(7, 1)
        out[:, :2 * T] = np.concatenate([cell(0xA2), cell(0xA3)], 1)
        out[:, 2 * T:3 * T], out[:, 3 * T:4 * T], out[:, 4 * T:5 * T] = cell(0x9B), cell(0xAB), cell(0x28)
        half = g.resize(out[:, :2 * T], T, T // 2)
        out[:T // 2, 5 * T:7 * T] = np.concatenate([half, half], 1)
        out[T // 2:, 5 * T:7 * T] = np.roll(np.concatenate([half, half], 1), T // 2, 1)
        return gild(out)

    def belt(d):
        """The conveyor's steps below each other: its left end, its middle, its right end."""
        parts = [d.moving('Pa1_toride', 'belt_conveyor_%s_anime' % p) for p in 'LMR']
        return np.concatenate([np.concatenate([p[i % len(p)] for p in parts], 1) for i in range(8)])

    def treetop(d):
        """The top of a snowy tree without the branch that goes on to the right of it."""
        a = d.cell('Pa1_setsugen', 0x9E)
        a[:, T // 2:, 3] = 0
        return a

    def halves(d):
        """A stone in the right half of a block, and one in the lower half."""
        a, out = d.cell('Pa1_toride_sabaku', 0xE1), g.canvas(2, 1)
        out[:, T // 2:T], out[T // 2:, T:] = g.resize(a, T // 2, T), g.resize(a, T, T // 2)
        return out

    gate = 'obj_door_torideboss', 'obj_door_torideboss'
    return dict(g.THINGS, treetop=treetop, halves=halves, gate=g.door(*gate, 3, 3), last_gate=g.door(*gate, 3, 4), coral=coral, ice_floor=ice_floor, stairs=stairs, house=house, gold=gold, belt=belt,
                snow=lambda d: g.snow_sides(d, ('Pa1_setsugen', 0x13), ('Pa1_setsugen', 0x04)),
                lava_steep=g.slopes('Pa1_gake_yougan', (2, 3, 4), (0x12,), 1, .56))
