"""Adapt HD meshes to the joints and range of motion of the DS models."""
import numpy as np


def connected(positions, indices, start):
    """The surface containing a vertex, across UV seams and split normals."""
    _, ids = np.unique(positions.round(3), axis=0, return_inverse=True)
    ids = ids.ravel()
    triangles = ids[indices].reshape(-1, 3)
    seen = np.zeros(len(positions), bool)
    seen[ids[start]] = True
    while True:
        count = seen.sum()
        seen[triangles[seen[triangles].any(1)]] = True
        if seen.sum() == count:
            return seen[ids]


def split_bib(model, shapes):
    """The knot is part of the body mesh. It belongs to both positions of the bib."""
    names = {b.name: i for i, b in enumerate(model.bones)}
    if 'mask_back1' not in names or 'spine' not in names:
        return
    for i, shape in enumerate(shapes):
        if not np.any((shape.joints == names['mask_back1']) & (shape.weights > 0)):
            continue
        # The ties and the small loop between them are separate islands. Only
        # the shell also uses just the spine, so seed it at its rearmost point.
        body = ((shape.weights > 0) & ~np.isin(shape.joints, [names['spine'], names['mask_back1']])).any(1)
        body[shape.position[:, 2].argmin()] = True
        body = connected(shape.position, shape.index, body)
        keep = body[shape.index[:, 0]]
        if keep.all() or not keep.any():
            continue
        shapes[i] = shape._replace(index=shape.index[keep])
        used, index = np.unique(shape.index[~keep], return_inverse=True)
        knot = shape._replace(position=shape.position[used], normal=shape.normal[used], uv=[uv[used] for uv in shape.uv],
                              color=None if shape.color is None else shape.color[used], joints=shape.joints[used],
                              weights=shape.weights[used], index=index.reshape(-1, 3))
        # The two visibility tracks are mutually exclusive. When both are
        # hidden the whole knot goes away, including its spine-bound center.
        shapes.extend([knot._replace(name='knot_down'), knot._replace(name='knot_up')])
        return


def snow_spike(ds, bones, hd, mesh, inside, split):
    """Fit the two HD meshes to the DS joints that also drive the snowball."""
    pos, ids = mesh['p'], mesh['j'][:, 0]
    original = pos.copy()
    x, y, z = original.T
    lower, upper = hd['mouth_lower'], hd['mouth_upper']
    root, spine = hd['skl_root'], hd['spine']
    lip = bones[lower][4]
    hinge = bones[inside][6]

    # The HD root is at the hips. Using it to place the DS shoulders and
    # mouth puts the ball behind the head when Spike tips backwards.
    # Work in DS bind space so shared vertices have a single rest position.
    pos *= (1.15, 1.05, 1.13)
    pos[:, 1] -= 1
    pos[ids == hd['shell'], 2] -= .8
    split(hd['shell'], upper, (y - 11) / 40)
    split(hd['stomach'], lower, (y - 5) / 8)

    # The HD rim joins the jaws at the sides. Fold these corners and the
    # lining around lip_m, leaving the tips free to open independently.
    lining = (ids == hd['face']) & (y < lip[1]) & (z > lip[2] + 3)
    throat = (ids == spine) & (z > 3.5) & (y > 15)
    corners = np.isin(ids, (lower, upper)) & (abs(x) > 4.5) & (z < 9) & (y > 16)
    fold = lining | throat | corners
    pos[fold, 1] = hinge[1] + .75 * (y[fold] - 16)
    pos[fold, 2] = hinge[2] + .8 * (z[fold] - 5)
    pos[(ids == lower) & ~corners, 1] += .4
    pos[(ids == upper) & ~corners, 1] -= .4
    split(hd['face'], inside, lining)
    split(spine, inside, throat * .82)
    split(spine, upper, (~throat & (abs(x) < 7.5)) * (y - 12) / 9)
    for jaw in (lower, upper):
        split(jaw, inside, corners * .9)

    for side, sign in (('l', 1), ('r', -1)):
        # Include the ring on the torso so the shoulder doesn't stretch
        # into a thin strip as the arm swings over the head.
        arm = hd['arm_' + side + '1']
        pivot, shoulder = bones[arm][4], bones[arm][6]
        sleeve = (ids == spine) & (sign * x > 7.5)
        limb = np.isin(ids, (arm, hd['arm_' + side + '2'], hd['wrist_' + side + '1']))
        vertices = limb | sleeve
        offsets = original[vertices] - pivot
        pos[vertices] = shoulder + offsets * (1.38, 1.45, 1.45)
        split(spine, arm, sleeve * .75)

        # Match the length and height of the DS soles. Blend the upper leg
        # into the hips so it can fold under the body during the follow-through.
        thigh, shin = hd['leg_' + side + '1'], hd['leg_' + side + '2']
        leg = np.isin(ids, (thigh, shin))
        foot = ids == hd['ankle_' + side + '1']
        pos[leg] = original[leg] * (1.23, 1.13, .75) + (0, .92, .45)
        pos[foot] = original[foot] * (1.23, 1.45, 1.23) + (0, .16, 1.1)
        split(thigh, root, (y - 2.8) / 2.5)
        split(shin, root, (y - 2) / 4)

    for i, (parent, joint, _, follow, *_) in enumerate(bones):
        if joint >= 0:
            rest = ds.joints[joint].rest[:3, 3]
            bones[i] = (parent, joint, -2, follow, rest, np.eye(3), rest)


def player_sleeves(mesh, indices, hd, bones):
    """Keep the sleeves on the forearms when a DS animation rolls the wrists."""
    faces = indices.reshape(-1, 3)
    owner = mesh['j'][:, 0]
    for side in ('l', 'r'):
        arm, wrist = hd['arm_' + side + '2'], hd['wrist_' + side + '1']
        # Only the sleeve's last row shares triangles with the forearm.
        # The glove is a separate surface and still turns with the hand.
        forearm = faces[(owner[faces] == arm).any(1)]
        ring = np.unique(forearm[owner[forearm] == wrist])
        if not len(ring):
            continue
        owner[ring] = arm

        # Tuck the sleeve inside the glove. Limit its radius on the shorter
        # arms so it won't poke through the palm when climbing a vine.
        pivot = bones[wrist][4]
        axis = pivot - bones[arm][4]
        length = np.linalg.norm(axis)
        axis = axis / length
        offset = mesh['p'][ring] - pivot
        radial = offset - np.outer(offset @ axis, axis)
        radii = np.linalg.norm(radial, axis=1)
        radius = min(.60 * length, .78 * np.median(radii))
        mesh['p'][ring] = pivot + radius * (radial / radii[:, None] + .48 * axis)


def articulated(name, ds, model, bones, mesh, indices):
    """Split weights in the bind pose. The pack still uses ordinary DS-driven bones."""
    player = name in ('mario_model', 'small_model', 'luigi_model', 's_luigi_model', 'mario_model_mg/6', 'mario_model_mg/7')
    if not player and name not in ('koopa_jr', 'koopajr_demo', 'peach', 'net_nokonoko', 'gabon'):
        return mesh
    mesh = mesh.copy()                        # several replacements can share the input
    hd = {b.name: i for i, b in enumerate(model.bones)}
    if player:
        player_sleeves(mesh, indices, hd, bones)
        return mesh
    pos, ids, weights = mesh['p'], mesh['j'], mesh['w']
    joints = {j.name: i for i, j in enumerate(ds.joints)}

    def segment(parent, target):
        # Put the pivot at the DS joint in the coordinate system of its HD parent.
        # With no animation both transforms coincide, even on a turned arm.
        joint = joints[target]
        _, before, _, _, pivot, linear, _ = bones[parent]
        place = ds.joints[joint].rest[:3, 3]
        center = pivot + np.linalg.solve(linear, place - ds.joints[before].rest[:3, 3])
        bones.append((parent, joint, before, -1, center, linear, place))
        return len(bones) - 1

    def split(parent, child, fraction):
        # The affected meshes have at most two influences before the split.
        rows, slots = np.nonzero((ids == parent) & (weights > 0))
        part = np.rint(weights[rows, slots] * np.clip(fraction[rows], 0, 1)).astype(np.uint8)
        free = np.argmin(weights[rows], axis=1)
        if weights[rows, free].any():
            raise ValueError('No free vertex weight in ' + name)
        weights[rows, slots] -= part
        ids[rows, free], weights[rows, free] = child, part

    if name in ('koopa_jr', 'koopajr_demo'):
        # The rearmost point is on the shell. The belly stays on the spine.
        shell = connected(pos, indices, pos[:, 2].argmin())
        ids[shell] = (segment(hd['skl_root'], 'shell'), 0, 0, 0)
        weights[shell] = (255, 0, 0, 0)
    elif name == 'peach':
        skirt = hd['skirt_2']
        hem = segment(skirt, 'skirt_end')
        top, bottom = bones[skirt][4][1], bones[hem][4][1]
        split(skirt, hem, (top - pos[:, 1]) / (top - bottom))
    elif name == 'gabon':
        inside = segment(hd['skl_root'], 'lip_m')
        snow_spike(ds, bones, hd, mesh, inside, split)
    else:
        for side in ('l', 'r'):
            arm, leg = hd['arm_' + side], hd['leg_' + side]
            elbow = segment(arm, 'arm_' + side + '2')
            wrist = segment(elbow, 'wrist_' + side + '1')
            knee = segment(leg, 'leg_' + side + '2')
            for parent, joint in ((arm, elbow), (elbow, wrist), (leg, knee)):
                start, end = bones[parent][4], bones[joint][4]
                axis = end - start
                distance = (pos - end) @ axis / (axis @ axis)
                split(parent, joint, .5 + 2 * distance)
            # Ankles already use the full DS chain. Anchor at the DS pivot
            # instead of hanging the foot from the unbent thigh.
            foot = hd['foot_' + side]
            bones[foot] = (-1, bones[foot][1], -2, *bones[foot][3:])
        head = hd['head']
        jaw = segment(head, 'mouth_1')
        split(head, jaw, np.clip((23 - pos[:, 1]) / 2, 0, 1) * np.clip((pos[:, 2] - 3) / 2, 0, 1))
    return mesh
