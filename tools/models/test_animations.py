"""Check HD character bindings in memory using a local DS ROM and Wii files or Deluxe RomFS."""
import argparse
import struct
from unittest.mock import Mock, patch

import numpy as np

import make_pack as maker

# Weighted parts that used to move with a different joint or not move at all.
JOINTS = {
    'koopa_jr': {'shell', 'mask', 'yodarekake'},
    'koopajr_demo': {'shell', 'mask', 'yodarekake'},
    'peach': {'skirt_end', 'skirt2'},
    'net_nokonoko': {'arm_l2', 'arm_r2', 'wrist_l1', 'wrist_r1', 'leg_l2', 'leg_r2', 'ankle_l1', 'ankle_r1', 'mouth_1'},
    'gabon': {'lip_m', 'lip_h', 'lip_l', 'arm_L', 'arm_R', 'leg_L', 'leg_R'},
}
LOOKS = {'kuribo': 4, 'jugem_body': 2, 't_head': 2, 'balloon_teresa': 2}
FLAMES = {'f_snake', 'f_body'}
PLAYERS = {'mario_model_LZ:mario_model', 'mario_model_LZ:small_model', 'mario_model_mg/7',
           'luigi_model_LZ:luigi_model', 'luigi_model_LZ:s_luigi_model', 'mario_model_mg/6'}


def check_sleeves(model, bones, shapes, vertices, indices):
    """The sleeve must not twist with the glove during goal_puton_cap."""
    original, _, _ = maker.mesh(shapes)
    faces = indices.reshape(-1, 3)
    owner = original['j'][:, 0]
    by_joint = {model.joints[b[1]].name: i for i, b in enumerate(bones) if b[1] >= 0}
    for side in ('l', 'r'):
        arm, wrist = by_joint['arm_' + side + '2'], by_joint['wrist_' + side + '1']
        hand = np.unique(faces[(owner[faces] == wrist).all(1)])
        if not len(hand) or any(not np.array_equal(vertices[field][hand], original[field][hand]) for field in ('p', 'j', 'w')):
            raise ValueError(f'{model.name} lost its {side} glove binding')
        seam = faces[(owner[faces] == arm).any(1) & (owner[faces] == wrist).any(1)]
        if not len(seam) or not np.all(vertices['j'][seam, 0] == arm) or not np.all(vertices['w'][seam, 0] == 255):
            raise ValueError(f'{model.name} still twists its {side} sleeve')
        cuff = vertices['p'][seam[owner[seam] == wrist]]
        pivot = bones[wrist][4]
        axis = pivot - bones[arm][4]
        if not np.all((cuff - pivot) @ axis > 0) or not np.isfinite(cuff).all():
            raise ValueError(f'{model.name} has an open {side} sleeve')


def check_bib(model, bones, ranges, vertices, indices):
    """Check all three states on the drawn triangles, including the knot behind the neck."""
    down, up = (next(i for i, j in enumerate(model.joints) if j.name == n) for n in ('yodarekake', 'mask'))
    gates = np.array([j if follows != -1 else -1 for _, j, _, follows, *_ in bones])
    controls = gates[vertices['j']]
    weights = vertices['w']
    faces = indices.reshape(-1, 3)
    for hidden in ([down], [up], [down, up]):
        masked = np.isin(controls, hidden)
        off = (masked & (weights > 0)).any(1)
        if np.any(off[:, None] & (weights > 0) & ~masked) or not np.array_equal(off[faces].any(1), off[faces].all(1)):
            raise ValueError(f'{model.name} has a partly hidden triangle')
    # Both packs have the same 45 triangles in the knot. Each copy must
    # disappear with the corresponding front, leaving no permanent third copy.
    def triangles(start, count):
        ids = indices[start:start + count].reshape(-1, 3)
        return vertices['p'][ids], controls[ids[:, 0], weights[ids[:, 0]].argmax(1)]
    (_, a, n), (_, b, k) = ranges[-2:]
    first, first_gate = triangles(a, n)
    second, second_gate = triangles(b, k)
    if len(first) != 45 or not np.array_equal(first, second) or not np.all(first_gate == down) or not np.all(second_gate == up):
        raise ValueError(f'{model.name} does not hide the entire knot')
    knot = {t.tobytes() for t in first}
    if any(t.tobytes() in knot for t in vertices['p'][faces[:a // 3]]):
        raise ValueError(f'{model.name} has a visible copy of the knot on the body')


def check(rom, source, wii):
    files = maker.ds_models(rom)
    pictures = maker.dolphin.Pack()
    game = maker.wii.Alone(source, pictures) if wii else maker.wiiu.opened(source, pictures)
    if not wii:
        missing = Mock()
        missing.model.side_effect = FileNotFoundError('Object/P_rcha')
        with patch.object(game, 'wii', missing):
            fallback = maker.model_patterns.carry_tracks(game)
        if [number for number, _, _ in fallback] != [1, 2]:
            raise ValueError('An incomplete Wii source must not drop the Deluxe idle')
    pack = maker.Pack(small=wii)
    players = {key.split(':')[-1]: key for key in PLAYERS}
    wanted = set(JOINTS) | set(LOOKS) | FLAMES | PLAYERS
    checked = set()
    write = maker.pack_model

    def inspect(name, bones, joints, materials, shapes, ranges, vertices, indices, motions):
        key = players.get(name, name)
        file, _, part = key.partition(':')
        model = next(m for m in maker.nsbmd.read(files[file]) if not part or m.name == part)
        if name in players:
            check_sleeves(model, bones, shapes, vertices, indices)
            if part and not isinstance(game, maker.wiiu.Game):
                if [n for n, *_ in motions] != [1, 2]:
                    raise ValueError(f'{name} should have only carry_wait and carry_walk')
                for number, _, _, poses in motions:
                    if poses.shape[1:] != (17, 3, 4) or not np.isfinite(poses).all() or np.ptp(poses[:, 11, 1, 3]) < .01:
                        raise ValueError(f'Invalid or frozen carry motion {number} for {name}')
        weights = vertices['w']
        if not np.all(weights.sum(1) == 255) or vertices['j'].max() >= len(bones):
            raise ValueError(f'{name} has invalid weights or bone indices')
        used = np.unique(vertices['j'][weights > 0])
        bound = {model.joints[bones[i][1]].name for i in used if bones[i][1] >= 0}
        missing = JOINTS.get(name, set()) - bound
        if missing:
            raise ValueError(f'{name} has no vertices for {sorted(missing)}')

        if name in ('koopa_jr', 'koopajr_demo'):
            check_bib(model, bones, ranges, vertices, indices)

        if name == 'gabon':
            # The actor places the snowball from the original joint matrices.
            # An inherited hip offset would move the mouth and hands away from it.
            for _, joint, before, _, pivot, linear, place in bones:
                if joint < 0:
                    continue
                rest = model.joints[joint].rest[:3, 3]
                centered = np.allclose(pivot, rest) and np.allclose(place, rest)
                if before != -2 or not centered or not np.allclose(linear, np.eye(3)):
                    raise ValueError(f'{name} has a misplaced {model.joints[joint].name} pivot')
            if abs(vertices['p'][:, 1].min()) > .1:
                raise ValueError(f'{name} is off the ground in the bind pose')

            # Each side of the opening needs a hinge shared with the inner mouth.
            bones_by_name = {model.joints[b[1]].name: i for i, b in enumerate(bones) if b[1] >= 0}

            def uses(joint):
                return ((vertices['j'] == bones_by_name[joint]) & (weights > 0)).any(1)

            for jaw in ('lip_h', 'lip_l'):
                x = vertices['p'][uses(jaw) & uses('lip_m'), 0]
                if not (np.any(x < 0) and np.any(x > 0)):
                    raise ValueError(f'{name} has no hinge on both sides of {jaw}')

        # Use the material numbers that the triangles actually draw, including
        # shapes that only appear for one of the expressions (-2 means hidden).
        active = [struct.unpack('<4i2I4fI4i', materials[k]) for k, _, count in ranges if count]
        if name in LOOKS:
            variants = {tuple(m[11 + i] for m in active) for i in range(LOOKS[name])}
            if len(variants) != LOOKS[name]:
                raise ValueError(f'{name} is missing an expression')
        if name in FLAMES and isinstance(game, maker.wiiu.Game):
            if not any(m[10] & maker.FRAMES for m in active):
                raise ValueError(f'{name} is missing its flame frames')
        elif name in FLAMES:
            layers = [m for m in active if m[10] & maker.FIRE]
            rates = [60] if wii else [90, 180] if name == 'f_snake' else [90]
            if len(layers) != len(rates) or not np.allclose([m[9] for m in layers], [1 / t for t in rates]):
                raise ValueError(f'{name} is missing its animated fire layers')
            for m in layers:
                if bool(m[10] & maker.GX_INDIRECT) != wii:
                    raise ValueError(f'{name} has the wrong displacement channels')
                if m[0] < 0 or m[1] < 0 or m[0] == m[1] or m[7] <= 0 or m[8] != (-.5 if name == 'f_body' else 0):
                    raise ValueError(f'{name} has no displacement texture or the wrong phase')
            if name == 'f_snake':
                if [n for n, *_ in motions] != list(range(7)):
                    raise ValueError('Missing Fire Snake motion')
                for number, _, _, poses in motions:
                    # The animation stretches X and Y, but leaves the root depth unchanged.
                    if not np.allclose(poses[:, 0, 2, 2], bones[0][5][2, 2], atol=1e-5):
                        raise ValueError('Fire Snake should keep the scale of its fitted model')
                    if not np.isfinite(poses).all() or np.ptp(poses[:, :, 1, 3]) < .1:
                        raise ValueError(f'Invalid or frozen Fire Snake motion {number}')
                right, left = (motions[i][3] for i in (1, 2))
                if not right[10, 1, 0, 1] < 0 < left[10, 1, 0, 1]:
                    raise ValueError('Fire Snake should lean away from its jump direction')
        checked.add(key)
        return write(name, bones, joints, materials, shapes, ranges, vertices, indices, motions)

    with patch.object(maker, 'pack_model', inspect):
        for spec in maker.MODELS + sum(maker.PEOPLE, []):
            if wanted.intersection(spec[0]):
                maker.make_replacement(pack, game, files, maker.wii_names.changed(spec, False) if wii else spec)
    if wanted != checked:
        raise ValueError(f'Missing models: {sorted(wanted - checked)}')
    print(f'Checked {len(checked)} animated models.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('rom')
    parser.add_argument('source', help='Deluxe RomFS or the Wii files directory')
    parser.add_argument('--wii', action='store_true', help='Use the Wii models')
    args = parser.parse_args()
    check(args.rom, args.source, args.wii)
