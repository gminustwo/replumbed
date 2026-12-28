"""Final Fantasy VII's Cloud as he walks through its places and over its world (PlayStation, USA), as a figure, from the player's own disc.

FIELD/CLOUD.BCX has him: bones, each as far from its parent as it is long; a part for most of them, of faces with a color at each corner, that
turns as a whole; and motions, of which the first is how he stands. His eyes and mouth are among everyone's pictures in FIELD/FIELD.TDB.
ENEMY6/FAN2.SND is the fanfare after a battle that was won (akao.py)."""
import struct
from collections import namedtuple

import numpy as np

import akao
import figure
import psx

NAME = 'Cloud'
MODEL, FACES = 'FIELD/CLOUD.BCX', 'FIELD/FIELD.TDB'
FANFARE, LISTED, SAMPLES = 'ENEMY6/FAN2.SND', 'SOUND/INSTR.DAT', 'SOUND/INSTR.ALL'
LONG, FADE = 30, 3                                      # seconds of it: it goes on for as long as what was won is shown
EYE, MOUTH, PALETTE = 0, 5, 0                           # of the pictures: his with open eyes, and with his mouth closed
ACROSS = 32                                             # of a picture
FINE = 8                                                # how much larger the pictures are made
# His bones by their numbers. (The others have no part.)
BONES = {1: 'hips', 2: 'spine', 3: 'head', 6: 'arm_l', 7: 'forearm_l', 8: 'hand_l', 11: 'arm_r', 12: 'forearm_r', 13: 'hand_r',
         15: 'leg_l', 16: 'shin_l', 17: 'foot_l', 19: 'leg_r', 20: 'shin_r', 21: 'foot_r'}
CREASE = 30                                             # degrees: he keeps his edges, but for those that hardly are any

Part = namedtuple('Part', 'bone corners colors places picture')     # of each face: 3 corners, their colors, where in the picture, which (-1: none)


def turn(x, y, z):
    """In 256ths of a full turn."""
    (a, b, c), (o, p, q) = np.cos(np.array([x, y, z]) * np.pi / 128), np.sin(np.array([x, y, z]) * np.pi / 128)
    return np.array([[b, 0, p], [0, 1, 0], [-p, 0, b]]) @ [[1, 0, 0], [0, a, -o], [0, o, a]] @ np.array([[c, -q, 0], [q, c, 0], [0, 0, 1]])


class Model:
    """parts, and at rest (as the first motion has it) each bone's place and turn."""
    def __init__(self, d):
        self.d = d
        head = struct.unpack_from('<I', d, 4)[0]
        _, _, bones, parts, motions = struct.unpack_from('<5B', d, head)
        first_part, first_motion = struct.unpack_from('<HH', d, head + 24)
        skeleton = struct.unpack_from('<I', d, head + 28)[0] & 0xFFFFFF
        if bones != 22 or not parts or not motions:
            raise ValueError('this disc has another Cloud than expected')
        self.bones = [struct.unpack_from('<hBB', d, skeleton + 4 * i) for i in range(bones)]
        self.parts = [self.part(skeleton + first_part + 32 * i) for i in range(parts)]
        self.place, self.turn = self.pose(skeleton + first_motion)

    def pose(self, motion):
        d, places, turns = self.d, [], []
        moves = struct.unpack_from('<H', d, motion + 8)[0]
        data = struct.unpack_from('<I', d, motion + 12)[0] & 0xFFFFFF
        for i, (length, parent, _) in enumerate(self.bones):
            flags, *angles, x, y, z, _ = struct.unpack_from('<8B', d, data + 4 + 8 * i)
            if flags:
                raise ValueError('this disc has another Cloud than expected')
            at = np.array([struct.unpack_from('<h', d, data + moves + 2 * n)[0] if n != 255 else 0 for n in (x, y, z)], float)
            at += [0, 0, length]
            up, there = (turns[parent], places[parent]) if parent != 255 else (np.eye(3), np.zeros(3))
            places.append(there + up @ at)
            turns.append(up @ turn(*angles))
        return np.array(places), np.array(turns)

    def part(self, at):
        d = self.d
        _, bone, corners, _, quads_t, faces_t, quads_g, faces_g, faces_m, quads_m, faces_c, quads_c = struct.unpack_from('<12B', d, at)
        first, places, flags, controls = struct.unpack_from('<4H', d, at + 14)
        start = struct.unpack_from('<I', d, at + 24)[0] & 0xFFFFFF
        v = np.frombuffer(d, '<i2', corners * 4, start + 4).reshape(-1, 4)[:, :3].astype(float)
        if quads_g or faces_g or faces_m or quads_m:
            raise ValueError('this disc has another Cloud than expected')
        faces, colors, uv, which, p, seen = [], [], [], [], start + first, 0
        for count, n, pictured in ((quads_t, 4, True), (faces_t, 3, True), (faces_c, 3, False), (quads_c, 4, False)):
            for _ in range(count):
                index = list(d[p:p + 4])[:n]
                c = np.frombuffer(d, 'u1', 4 * n, p + 4).reshape(n, 4)[:, :3] / 255
                p += 4 + 4 * n
                t = np.zeros((n, 2))
                if pictured:
                    t = np.array([struct.unpack_from('<2B', d, start + places + 2 * k) for k in d[p:p + n]], float)
                    p += 4
                for k in ((0, 1, 2), (2, 1, 3))[:n - 2]:
                    k = list(k)
                    faces.append(v[[index[i] for i in k]])
                    colors.append(c[k])
                    uv.append(t[k])
                    which.append((MOUTH if t[:, 1].min() >= 128 else EYE) if pictured else -1)
        return Part(bone, np.array(faces), np.array(colors), np.array(uv), np.array(which))


def picture(d, number, behind):
    """One of the pictures, larger, on a color: RGBA."""
    _, _, first, colors = struct.unpack_from('<4I', d, 0)
    b = np.frombuffer(d, 'u1', ACROSS * ACROSS // 2, first + number * ACROSS * ACROSS // 2)
    c = np.frombuffer(d, '<u2', 16, colors + 32 * PALETTE)
    c = np.where(c[:, None] > 0, np.stack([c & 31, c >> 5 & 31, c >> 10 & 31], -1) / 31, behind)
    c = np.round(np.concatenate([c, np.ones((16, 1))], 1) * 255).astype(np.uint8)
    return c[figure.finer(np.stack([b & 15, b >> 4], 1).reshape(ACROSS, ACROSS), FINE)]


def toward(a, b):
    """The shortest turn from one direction to another."""
    a, b = a / np.linalg.norm(a), b / np.linalg.norm(b)
    v, c = np.cross(a, b), a @ b
    k = np.array([[0, -v[2], v[1]], [v[2], 0, -v[0]], [-v[1], v[0], 0]])
    return np.eye(3) + k + k @ k / (1 + c)


def normals(corners):
    """At the faces' corners (n x 3 x 3): the same for all that meet there with less than CREASE between them."""
    n = np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0])
    unit = n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
    _, where = np.unique(np.round(corners.reshape(-1, 3), 2), axis=0, return_inverse=True)
    where, out = where.reshape(-1, 3), np.zeros_like(corners)
    for i, j in np.ndindex(where.shape):
        near = (where == where[i, j]).any(1) & (unit @ unit[i] >= np.cos(np.radians(CREASE)))
        out[i, j] = n[near].sum(0) if near.any() else n[i]
    return out / np.maximum(np.linalg.norm(out, axis=2, keepdims=True), 1e-9)


class Game:
    def __init__(self, path):
        with psx.Disc(path) as disc:
            files = disc.files()
            if any(name not in files for name in (MODEL, FACES)):
                raise ValueError('this disc is not Final Fantasy VII')
            self.model, self.faces = (psx.unpack(disc.read(*files[name])) for name in (MODEL, FACES))
            self.fanfare = [disc.read(*files[name]) for name in (FANFARE, LISTED, SAMPLES)] if FANFARE in files else None

    def clear(self):
        """For tune.pack."""
        return akao.play(*self.fanfare, LONG, FADE) if self.fanfare else None


def make(game):
    """Cloud as a Figure."""
    model = Model(game.model)
    lengths = [length for length, _, _ in model.bones]
    axes = np.diag([1.0, -1, -1])                       # (his y goes down, and he looks along -z)
    own, place = [axes @ t for t in model.turn], [axes @ p for p in model.place]
    along = np.array([0, 0, 1.0])                       # (each bone goes on from its parent's place that way)
    # He stands leaning back a little, with his feet apart and his arms down: upright here, his arms out and his legs straight.
    lean, neck = own[1] @ own[2].T, place[2]
    own[2] = own[3] = own[1]
    place[3] = neck + own[1] @ along * lengths[3]
    for first, out in ((6, 1), (11, -1), (15, 0), (19, 0)):
        if out:
            place[first] = neck + lean @ (place[first] - neck)
        for i in range(first, first + 3):
            if i > first:
                place[i] = place[i - 1] + own[i - 1] @ along * lengths[i]
            if out or i < first + 2:
                own[i] = toward(-own[i] @ along, np.array([out, 0 if out else -1, 0.0])) @ own[i]
    parts = {p.bone: p for p in model.parts}
    for i in (17, 21):                                  # (his toes: what is farthest from the ankle)
        toes = parts[i].corners.reshape(-1, 3) @ own[i].T * [1, 0, 1]
        toes = toes[np.linalg.norm(toes, axis=1).argsort()[-6:]].mean(0)
        own[i] = toward(toes, along) @ own[i]

    joints = {name: place[i] for i, name in BONES.items()}
    joints = {name: joints[name] for name in figure.BONES}
    names = list(joints)
    corners, colors, uv, which, bones = [], [], [], [], []
    for p in model.parts:
        # What lies right behind a picture goes into it.
        kept, seen = np.ones(len(p.corners), bool), p.picture >= 0
        near = [{tuple(c) for c in np.concatenate([p.corners[i], p.corners[j]])} for i in np.nonzero(seen)[0] for j in np.nonzero(seen)[0]
                if len({tuple(c) for c in np.concatenate([p.corners[i], p.corners[j]])}) <= 4]
        for i in np.nonzero(~seen)[0]:
            kept[i] = not any(all(tuple(c) in quad for c in p.corners[i]) for quad in near)
        if seen.any():
            skin = p.colors[~kept].reshape(-1, 3).mean(0)
        corners.append((p.corners[kept] @ own[p.bone].T + place[p.bone])[:, ::-1])
        colors.append(p.colors[kept][:, ::-1])
        uv.append(p.places[kept][:, ::-1])
        which.append(p.picture[kept])
        bones += [names.index(BONES[p.bone])] * kept.sum()
    corners, colors, uv, which = (np.concatenate(a) for a in (corners, colors, uv, which))
    colors[which >= 0] = 1
    uv = (uv - uv.min(1, keepdims=True) // ACROSS * ACROSS + .5) / ACROSS
    shading = np.concatenate([normals(corners[np.array(bones) == b]) for b in sorted(set(bones), key=bones.index)])
    index = np.arange(3 * len(corners)).reshape(-1, 3)
    pictures = [EYE, MOUTH]
    shapes = [(-1, False, index[which < 0])] + [(i, False, index[which == number]) for i, number in enumerate(pictures)]
    low = corners[..., 1].min()
    weights = np.tile([1.0, 0, 0, 0], (len(index) * 3, 1))
    owners = np.zeros((len(index) * 3, 4), int)
    owners[:, 0] = np.repeat(bones, 3)
    return figure.Figure({b: p - [0, low, 0] for b, p in joints.items()}, corners.reshape(-1, 3) - [0, low, 0], shading.reshape(-1, 3),
                         uv.reshape(-1, 2), colors.reshape(-1, 3), owners, weights, [picture(game.faces, i, skin) for i in pictures], shapes, True)
