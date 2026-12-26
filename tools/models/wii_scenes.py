"""The backgrounds of New Super Mario Bros. Wii (Object/bgA_*.arc, bgB_*.arc) for the program's packs (make_scenes.py): each is two models, a
near one (A) and a far one (B), 720 units wide, which follow the level at a part of its speed and start over at their ends."""
import struct

import numpy as np

import bc7
import bfres
import dolphin
import scenes
import wii
import wii_light
import wii_tev

WIDE = 720                              # units until a layer starts over
HIGH, SEEN = 224.0, 252.0               # units from top to bottom on the Wii's screen, and in the program's scenes at their distance 0
DISTANCE = 714.6                        # of the program's camera (scenery.cpp)
MIDDLE = 126.0                          # as high as the camera is at a level's lower end
DEEP = .1                               # how much of a model's depth stays: enough to say what is in front


class Layer:
    def __init__(self, game, name):
        self.name = name
        self.file = wii.File(open('%s/Object/%s.arc' % (game.folder, name), 'rb').read(), game.pictures, scene=True)
        self.models = {n: m for n, m in self.file.models.items() if m.shapes}


def motion(file, kind, model):
    """A file's motion for this model, as wii.py reads it."""
    read = {'AnmTexSrt(NW4R)': wii.places_moving, 'AnmClr(NW4R)': wii.colors_moving, 'AnmChr(NW4R)': wii.bones_moving}[kind]
    for d in file.files.values():
        if d[:4] == b'bres':
            for name, at in dict(wii.group(d, struct.unpack_from('>H', d, 12)[0] + 8)).items():
                if name == kind:
                    for n, o in wii.group(d, at):
                        if n == model:
                            return read(d, o)
    return None


def smooth(curve):
    """Where something jumps a whole width to the side it goes on instead: the next copy is there."""
    if not isinstance(curve, tuple):
        return curve
    times, values, slopes = curve
    values = values.copy()
    for i in range(1, len(values)):
        if times[i] - times[i - 1] <= 3 and abs(values[i] - values[i - 1]) > WIDE * .4:
            values[i:] -= np.round((values[i] - values[i - 1]) / WIDE) * WIDE
    keep = np.ones(len(times), bool)
    for i in range(1, len(times) - 1):                      # (the keys around the jump say how steep it was)
        if times[i + 1] - times[i] <= 2 and times[i] - times[i - 1] <= 2:
            keep[i] = False
    slopes = np.where(np.abs(slopes) > 30, 0, slopes)
    if (~keep).any() or len(times) > 2:
        slopes = np.gradient(values, times) if len(np.unique(times)) == len(times) else slopes * 0
    return times[keep], values[keep], slopes[keep]


def bone_at(model, moves, t):
    """Where the model's bones are at a time of its motion."""
    world = []
    for b in model.bones:
        local, v = b.local, moves.get(b.name)
        if v:
            v = [wii.between(x, t) if isinstance(x, tuple) else x for x in v]
            size = np.linalg.norm(local[:3, :3], axis=0)
            m = local.copy()
            if any(x is not None for x in v[3:6]):
                m = bfres.matrix((1, 1, 1), bfres.euler(*np.radians([x or 0.0 for x in v[3:6]])), (0, 0, 0))
            else:
                m[:3, :3] /= np.maximum(size, 1e-9)
            m[:3, :3] *= [s if x is None else x for x, s in zip(v[:3], size)]
            m[:3, 3] = [s if x is None else x for x, s in zip(v[6:9], local[:3, 3])]
            local = m
        world.append(world[b.parent] @ local if b.parent >= 0 else local)
    return world


def build(game, layers, o, lights):
    """layers: [(name of the file, part of the level's speed)], the far one first. The same as scenes.build, and its textures."""
    textures, pictures, materials, tracks, joints, parts, corners, index = [], {}, [], [], [], [], [], []
    count = 0
    for name, speed in layers:
        layer = Layer(game, name)
        near = speed * SEEN / HIGH                          # how fast it goes by, to what is as far as the level
        far, size = DISTANCE / near, 1 / speed
        reach = max(o['x'][1], -o['x'][0]) * near + HIGH * o['wide'] / 2
        tall = o['stack'] and (o['tall'] - MIDDLE) * near + HIGH / 2
        for m_name, model in layer.models.items():
            first = len(materials)
            places = motion(layer.file, 'AnmTexSrt(NW4R)', m_name)
            colors = motion(layer.file, 'AnmClr(NW4R)', m_name)
            bones = motion(layer.file, 'AnmChr(NW4R)', m_name)
            for m in model.materials:
                d, at = layer.file.source[m_name], m.infos['at']
                own, ids, sizes = wii_tev.Settings(d, at), [-1] * 6, {}
                wraps = [(0, 0)] * 6
                for k, (picture, wrap) in enumerate(m.infos['pictures'][:6]):
                    sizes[k] = layer.file.sizes.get(picture, (64, 64))
                    if picture.startswith('lm_'):
                        key, a = picture, lights.get(picture)
                        t = wii.as_texture(key, a) if a is not None and key not in pictures else pictures.get(key)
                    else:
                        t = layer.file.textures.get(picture)
                        key = '%s/%s' % (name, picture)
                    if t is None:
                        continue
                    if key not in pictures:
                        pictures[key] = t
                        textures.append(key)
                    ids[k], wraps[k] = textures.index(key), wrap
                for k in range(8):
                    sizes.setdefault(k, (64, 64))
                v = np.zeros(scenes.NUMBERS, np.float32)
                for k in range(6):
                    sx, sy, turn, tx, ty = own.places[k]
                    v[scenes.MOVES + 5 * k:][:5] = sx, sy, np.radians(turn), tx, ty
                v[scenes.PAINT:scenes.PAINT + 28] = np.array(own.numbers()).reshape(-1)
                cut = own.cut()
                v[scenes.REF] = cut or 0
                here = len(materials)
                for k, five in (places[1].get(m.name, {}) if places else {}).items():
                    if k >= 6:
                        continue
                    for x, curve in enumerate(five):
                        turn = np.pi / 180 if x == 2 else 1
                        n = scenes.MOVES + 5 * k + x
                        if isinstance(curve, tuple):
                            y = scenes.samples(lambda t: wii.between(curve, t) * turn, places[0], 257)
                            if np.ptp(y) > 1e-6:
                                tracks.append((here, n, places[0], y.astype(np.float32)))
                                continue
                            curve = y[0] / turn
                        v[n] = curve * turn
                for color, (mask, values) in (colors[1].get(m.name, {}) if colors else {}).items():
                    if color not in wii_tev.GX_COLORS:
                        continue
                    n = scenes.PAINT + 4 * wii_tev.GX_COLORS.index(color)
                    for c in range(4):
                        y = values[:, c] / 255.0 + (int(v[n + c] * 255 + .5) & int(mask[c])) / 255.0
                        if np.ptp(y) > 1e-6:
                            step = max((len(y) - 1) // 256, 1)
                            tracks.append((here, n + c, colors[0], y[::step].astype(np.float32) if (len(y) - 1) % step == 0 else
                                           np.interp(np.linspace(0, len(y) - 1, 257), np.arange(len(y)), y).astype(np.float32)))
                        else:
                            v[n + c] = y[0]
                pics, rgb, a = own.look(sizes)
                test, write = own.depth()
                materials.append(dict(name=m.name, look=(pics, rgb, a, int(cut is not None and not own.see_through), 0), textures=ids, wraps=wraps,
                                      blend=own.blend(), write=write, test=test, face={0: 'both', 1: 'back'}.get(own.cull, 'front'), numbers=v))
            # A unit of the layer -> the program's: as large as it was, and as far away as makes it as slow.
            def put(p):
                deep = far - p[:, 2] * DEEP
                k = size * deep / far
                return np.stack([p[:, 0] * k, MIDDLE + p[:, 1] * k, DISTANCE - deep], 1)
            moving = {}
            if bones:
                moves = {n: [smooth(c) if x == 6 else c for x, c in enumerate(v)] for n, v in bones[2].items()}
                back = [np.linalg.pinv(b.world) for b in model.bones]
                units = np.diag([size, size, DEEP, 1.0])
                units[1, 3], units[2, 3] = MIDDLE, DISTANCE - far
                known = {}

                def at_(t):
                    if t not in known:
                        known[t] = [units @ w @ b @ np.linalg.inv(units) for w, b in zip(bone_at(model, moves, t), back)]
                    return known[t]
                for b in range(len(model.bones)):
                    m = scenes.samples(lambda t: at_(t)[b][:3], bones[0], 129)
                    if np.abs(m - np.eye(4)[:3]).max() > 1e-3:
                        moving[b] = len(joints), m[:, 0, 3] / size
                        joints.append((bones[0], m.astype(np.float32)))
            for s in model.shapes:
                b = int(s.joints[0, 0])
                joint, shift = moving.get(b, (-1, np.zeros(1)))
                x0, x1 = s.position[:, 0].min() + shift.min(), s.position[:, 0].max() + shift.max()
                copies = [(k * WIDE, up * o['stack'], 0) for k in range(int(np.ceil((-reach - x1) / WIDE)), int(np.floor((reach - x0) / WIDE)) + 1)
                          for up in (range(int(np.floor((tall - s.position[:, 1].min()) / o['stack'])) + 1) if tall else [0])]
                c = np.zeros((len(copies), len(s.position)), scenes.CORNER)
                for row, k in zip(c, copies):
                    row['p'] = put(s.position + k)
                    row['n'][:, :3] = np.round(s.normal * 127)
                    row['c'] = np.round(np.clip(s.color, 0, 1) * 255)
                    for t, uv in enumerate(s.uv[:3]):
                        row['uv'][:, 2 * t:2 * t + 2] = uv
                if not len(copies):
                    continue
                i = np.concatenate([np.asarray(s.index).reshape(-1) + n * len(s.position) for n in range(len(copies))])
                material = first + s.material
                clear = materials[material]['blend'] != 0
                parts.append(dict(material=material, joint=joint, joints=1, first=sum(len(x) for x in index), count=len(i),
                                  order=(clear, s.position[:, 2].mean() if clear else 0, len(parts)), layer=name))
                index.append(i + count)
                corners.append(c.reshape(-1))
                count += c.size
    names = [n for n, _ in layers]
    parts.sort(key=lambda p: (names.index(p['layer']), *p['order']))
    return dict(textures=textures, materials=materials, tracks=tracks, joints=joints, parts=parts, corners=np.concatenate(corners),
                index=np.concatenate(index).astype(np.uint32)), pictures


# The scenes: the near and the far file, the light's scene, and what is unlike COMMON. x, up, tall, lift, wide and empty are as in
# make_scenes.py. speeds: the near and the far layer's part of the level's; stack: units until a layer goes on above itself.
COMMON = dict(x=(-5400, 5400), y=MIDDLE, up=(.00335, 1.9), tall=MIDDLE + 400, lift=0.0, wide=3.6, empty=(0, 0, 0), without=(), speeds=(.25, .125), stack=0)
TOWER = dict(x=(-200, 200), up=(0, 0), tall=6000, speeds=(.75, .625), stack=768)
ROOM = dict(x=(-200, 200), up=(0, 0), tall=0)
SCENES = {
    'Hills': ('0102', '0102', 'MainScene', {}),
    'Castle hills': ('0104', '0104', 'MainScene', {}),
    'Above the hills': ('4502', '4502', 'SoraScene', dict(empty=(.45, .7, 1))),
    'Desert': ('0402', '0402', 'SabakuScene', {}),
    'Above the desert': ('4602', '4602', 'SoraScene', dict(empty=(.9, .8, .5))),
    'Snow': ('0702', '0702', 'YukiDayScene', {}),
    'Beach': ('1002', '1002', 'KaiganScene', {}),
    'Forest': ('0602', '0602', 'DaishizenScene', {}),
    'Rocks': ('0A02', '0A02', 'IwabaScene', {}),
    'Mushrooms': ('4302', '4302', 'IwabaScene', {}),
    'Clouds': ('0B02', '0B02', 'SoraScene', dict(empty=(.3, .6, .9))),
    'In the clouds': ('5202', '5202', 'SoraScene', dict(empty=(.5, .75, .95))),
    'Storm': ('5702', None, 'KumoriSoraScene', dict(empty=(.55, .6, .65))),
    'Volcano': ('0C02', '0C02', 'FireScene', {}),
    'Caves': ('0302', '0302', 'ChikaScene', {}),
    'Desert caves': ('0802', '0802', 'SabakuChikaScene', {}),
    'Ice caves': ('0902', '0902', 'KoriChikaScene', {}),
    'Lava caves': ('0D02', '0D02', 'Fire2Scene', {}),
    'Water': ('0502', '0502', 'WaterScene', {}),
    'Deep water': ('3302', '3302', 'ShinkaiScene', {}),
    'Ghost house': ('0F02', '0F02', 'ObakeScene', {}),
    'At the ghost house': ('3F02', '3F02', 'ObakeOutScene', {}),
    'Tower': ('0202', '0202', 'TorideScene', TOWER),
    'Desert tower': ('4F02', '4F02', 'TorideScene', TOWER),
    'Ice tower': ('5002', '5002', 'TorideScene', TOWER),
    'Lava tower': ('5102', '5102', 'TorideScene', TOWER),
    'Tower 1': ('2202', '2202', 'TorideScene', ROOM), 'Tower 2': ('2302', '2302', 'TorideScene', ROOM), 'Tower 3': ('2502', '2502', 'TorideScene', ROOM),
    'Tower 4': ('2602', '2602', 'TorideScene', ROOM), 'Tower 5': ('2402', '2402', 'TorideScene', ROOM), 'Tower 6': ('2702', '2702', 'TorideScene', ROOM),
    'Tower 7': ('2802', '2802', 'TorideScene', ROOM), 'Tower 8': ('2902', '2902', 'TorideScene', ROOM),
    'Castle 1': ('3402', '3402', 'ShiroScene', {}), 'Castle 2': ('4402', '4402', 'ShiroScene', {}), 'Castle 3': ('0E02', '0E02', 'ShiroScene', {}),
    'Castle 4': ('4202', '4202', 'ShiroScene', {}), 'Castle 5': ('5A02', '5A02', 'ShiroScene', {}), 'Castle 6': ('2A02', '2A02', 'ShiroScene', {}),
    'Castle 7': ('4102', '4102', 'ShiroScene', {}), 'Castle 8': ('4002', '4002', 'ShiroScene', {}),
    'Toad house': ('3D02', None, 'MainScene', {}),
    'Bowser': ('3102', '3102', 'KoopaScene', {}),
}
# Behind which levels, as make_scenes.PLACES: the DS's background, world, level (0: any), the scene.
PLACES = [
    (8, 0, 0, 'Castle hills'), (0, 0, 0, 'Hills'), (27, 0, 0, 'Hills'), (34, 0, 0, 'Hills'), (75, 0, 0, 'Hills'), (12, 1, 0, 'Hills'),
    (12, 0, 0, 'Above the hills'), (33, 0, 0, 'Above the hills'),
    *((back, world, 0, 'Castle %d' % world) for back in (1, 49) for world in range(1, 9)), (58, 0, 0, 'Castle 8'), (63, 0, 0, 'Castle 7'),
    (39, 2, 0, 'Desert tower'), (39, 5, 0, 'Ice tower'), (39, 8, 0, 'Lava tower'), (39, 0, 0, 'Tower'), (29, 0, 0, 'Tower'),
    *((back, world, 0, 'Tower %d' % world) for back in (32, 47) for world in range(1, 9)),
    (3, 8, 0, 'Lava caves'), (3, 5, 0, 'Ice caves'), (3, 0, 0, 'Caves'), (35, 2, 0, 'Desert caves'), (35, 5, 0, 'Ice caves'), (35, 0, 0, 'Caves'),
    (36, 0, 0, 'Lava caves'), (7, 0, 0, 'Lava caves'), (31, 0, 0, 'Lava caves'),
    (4, 0, 0, 'In the clouds'), (59, 0, 0, 'Above the desert'), (61, 0, 0, 'Storm'),
    (5, 4, 0, 'Deep water'), (5, 8, 0, 'Deep water'), (5, 0, 0, 'Water'),
    *((back, 0, 0, 'Desert') for back in (6, 65, 52, 2, 20, 53)), *((back, 0, 0, 'Beach') for back in (9, 10, 48, 50)),
    *((back, 0, 0, 'Forest') for back in (51, 19, 11)), *((back, 0, 0, 'Snow') for back in (17, 26, 18, 28)),
    (25, 6, 8, 'Mushrooms'), (54, 0, 0, 'Mushrooms'), (25, 0, 0, 'Rocks'), (60, 0, 0, 'Rocks'), (62, 0, 0, 'Rocks'),
    (23, 0, 0, 'Ghost house'), (40, 0, 0, 'At the ghost house'), (37, 0, 0, 'At the ghost house'),
    (38, 0, 0, 'Volcano'), (15, 0, 0, 'Volcano'), (56, 0, 0, 'Volcano'), (41, 0, 0, 'Bowser'), (45, 0, 0, 'Bowser'), (55, 0, 0, 'Bowser'),
    *((back, 0, 0, 'Toad house') for back in (42, 43, 44, 46)), (1000, 0, 0, 'Castle hills'),      # (1000: the title page, the intro)
]


def scene(game, name):
    """(what is packed of it but for the looks: make_scenes.packed's o, b, textures)"""
    near, far, light, own = SCENES[name]
    o = dict(COMMON, **own)
    lights = wii_light.pictures(game.environment(), light, ('lm_01m', 'lm_02m', 'lm_01e', 'lm_02e'))
    layers = [('bgB_' + far, o['speeds'][1])] if far else []
    return o, *build(game, layers + [('bgA_' + near, o['speeds'][0])], o, lights)


def make(files, target, say=print, textures=None):
    """files: the game's folder with Object, Env, ... in it; textures: a folder with a pack for Dolphin (dolphin.py), or None."""
    import make_scenes
    game, looks, parts = wii.Game(files, dolphin.Pack(textures)), {}, []
    names = list(dict.fromkeys(p[3] for p in PLACES))
    for n in names:
        o, b, pictures = scene(game, n)
        parts.append(make_scenes.packed(o, b, pictures, [(False, 0, 1, (0, 0, 0))] * 2, looks))
    make_scenes.write(target, names, parts, looks, PLACES, say)


if __name__ == '__main__':
    import sys
    make(*sys.argv[1:3], textures=(sys.argv[3:] or [None])[0])
