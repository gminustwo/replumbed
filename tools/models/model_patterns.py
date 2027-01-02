"""Material changes driven by the DS texture-pattern tracks (PC_patternLook)."""
import numpy as np
from PIL import Image

import bfres
import deluxe
import rom
import scenes
import wii
import wii_scenes
import wii_tev


def blink(image, rect):
    """The HD model has no closed eye. Compress its eye patch into a lid.
    Rectangles use a 256-unit atlas, also for the smaller Deluxe textures."""
    a = image.copy()
    h, w = a.shape[:2]
    x, y, right, bottom = np.rint(np.array(rect) * [w, h, w, h] / 256).astype(int)
    patch = a[y:bottom, x:right]
    mid = len(patch) // 2
    radius = max(1, len(patch) // 14)
    closed = np.asarray(Image.fromarray(patch).resize((right - x, 2 * radius), Image.Resampling.BOX))
    patch[:mid - radius] = patch[0]
    patch[mid + radius:] = patch[-1]
    patch[mid - radius:mid + radius] = closed
    return a


def flames(image, data):
    """Fit the HD fire to the silhouette of each of the DS's eight frames.
    The two rows let the head and all trailing flames share one texture."""
    h, w = image.shape[:2]
    result = np.zeros((2 * h, 4 * w, 4), np.uint8)
    source = Image.fromarray(image)
    frames = {name.split(':')[1]: t.rgba() for name, t in rom.textures('f_body', data)}
    for i in range(8):
        mask = np.asarray(frames['f_snake.%d' % (i + 1)])[..., 3]
        y, x = np.where(mask)
        left, top = x.min() * w // mask.shape[1], y.min() * h // mask.shape[0]
        right, bottom = (x.max() + 1) * w // mask.shape[1], (y.max() + 1) * h // mask.shape[0]
        # Keep the bright centre of the replacement and use the original contour.
        cell = result[i // 4 * h:(i // 4 + 1) * h, i % 4 * w:(i % 4 + 1) * w]
        cell[top:bottom, left:right] = source.resize((right - left, bottom - top), Image.Resampling.BILINEAR)
        alpha = Image.fromarray(mask).resize((w, h), Image.Resampling.BILINEAR)
        cell[..., 3] = np.minimum(cell[..., 3], np.asarray(alpha))
    return result


def fire_tracks(file, model):
    """The second texture bends the flame. Its vertical offset travels at a
    constant speed, with a different starting point on the trailing flames."""
    tracks = {}
    if 'f_ind' not in file.textures or 'f_fire' not in file.textures:
        return tracks
    if isinstance(file, wii.File):
        move = wii_scenes.motion(file, 'AnmTexSrt(NW4R)', model.name)
        if not move:
            return tracks
        length, materials = move
        for mat in model.materials:
            if 1 not in materials.get(mat.name, {}):
                continue
            curve = materials[mat.name][1][4]
            if not isinstance(curve, tuple) or not length:
                continue
            _, values, _ = curve
            gx = wii_tev.Settings(file.source[model.name], mat.infos['at'])
            matrix = gx.indirect_matrix(0)
            w, h = file.sizes['f_fire']
            tracks[mat.name] = (matrix[0] * 255 / w, matrix[4] * 255 / h,
                                values[0], (values[-1] - values[0]) / length, False)
    elif isinstance(file, bfres.File):
        for length, materials in scenes.material_motions(file, model.name + '_fts'):
            for mat in model.materials:
                params = materials.get(mat.name, {})
                if 'texmtx1' not in params:
                    continue
                _, curves = params['texmtx1']
                curve = next((c for c in curves if c[0] == 20), None)  # vertical translation
                if curve is None or not length or 'ind_texmtx0' not in mat.params:
                    continue
                start = scenes.value(curve, 0)
                speed = (scenes.value(curve, length) - start) / length
                sx, sy = mat.params['ind_texmtx0'][:2]
                tex = file.textures['f_fire']
                tracks[mat.name] = (sx * 255 / tex.width, sy * 255 / tex.height,
                                    start, speed, mat.wraps['_a1'][1] == 1)
    # Never mix the DS fallback atlas with native layers on a single model.
    if any(m.textures.get('_a0') == 'f_fire' and m.name not in tracks for m in model.materials):
        return {}
    return tracks


def carry_tracks(game):
    """Sample the two shared player clips once per pack, in local joint space."""
    tracks = []
    for number, name in enumerate(('carry_wait', 'carry_walk'), 1):  # PCCarry
        # Use the Wii idle when both games are present. Walking belongs to the
        # selected game, and a standalone Deluxe pack can use its own idle.
        sources = [game] if not isinstance(game, wii.Alone) else []
        if game.wii and (not sources or name == 'carry_wait'):
            sources.insert(0, game.wii)
        for source in sources:
            archive, body = ('Object/P_rcha', 'Object/Mario') if source is game.wii else ('CommonAnm', 'MarioMdl')
            try:
                motion = source.model(archive).motions[name]
                base = source.model(body).models['MB_model']
                break
            except (FileNotFoundError, KeyError):
                continue
        else:
            continue  # No matching clip in either game. Leave the DS pose intact.
        end = motion.frames - int(isinstance(motion, wii.Moves) and not motion.loops)
        world = np.array([bfres.pose(base, motion, i) for i in range(end + 1)])
        local = world.copy()
        for i, bone in enumerate(base.bones):
            if bone.parent >= 0:
                local[:, i] = np.linalg.inv(world[:, bone.parent]) @ world[:, i]
        tracks.append((number, base, local))
    return tracks


def carry_poses(tracks, model, size):
    """Keep the original rotations on Luigi and both small bodies, with their own limb lengths."""
    poses = []
    bones = model.bones
    for number, base, local in tracks:
        if [b.name for b in base.bones[1:]] != [b.name for b in bones[1:]]:
            continue
        target = local.copy()
        ratio = bones[1].world[1, 3] / base.bones[1].world[1, 3]
        for i, bone in enumerate(bones):
            rest = base.bones[i].local
            target[:, i, :3, 3] = bone.local[:3, 3] + (local[:, i, :3, 3] - rest[:3, 3]) * ratio
            target[:, i, :3, :3] = local[:, i, :3, :3] @ np.linalg.inv(rest[:3, :3]) @ bone.local[:3, :3]
            if bone.parent >= 0:
                target[:, i] = target[:, bone.parent] @ target[:, i]
        skin = target @ np.linalg.inv([b.world for b in bones])
        # Keep the lower sole on the ground even when the shoes differ in size.
        soles = []
        for ankle in (4, 7):
            points = np.vstack([s.position[s.joints[:, 0] == ankle] for s in model.shapes])
            soles.append((skin[:, ankle, 1, :3] @ points.T + skin[:, ankle, 1, 3:4]).min(axis=1))
        skin[:, :, 1, 3] -= np.minimum(*soles)[:, None]
        poses.append((number, 1, 0xffffffff, skin[:, :, :3, :] * size))
    return poses


def fire_poses(file, model, size, shift):
    """Bone transforms in the same order as PCFireSnake::Motion.
    CHR0 counts samples, BFRES gives the last time for non-looping clips."""
    names = ('wait', 'R_jump', 'L_jump', 'R_jump_ed', 'L_jump_ed', 'R_jump_st', 'L_jump_st')
    if any(name not in file.motions for name in names):
        return []
    poses = []
    fitted = np.diag([size, size, size, 1.0])
    fitted[:3, 3] = shift
    rest = [np.linalg.inv(b.world) for b in model.bones]
    for number, name in enumerate(names):
        motion = file.motions[name]
        end = motion.frames - int(isinstance(motion, wii.Moves) and not motion.loops)
        frames = []
        for t in range(end + 1):
            world = bfres.pose(model, motion, t)
            frames.append([(fitted @ w @ inv)[:3] for w, inv in zip(world, rest)])
        poses.append((number, 1, 0xffffffff, np.array(frames)))
    return poses


def patterns(file, files, options):
    if options.get('squint'):
        # The DS has two closed poses. The HD eye has just the downward arc.
        a = deluxe.picture(file.textures['kuribo_eye.2']).copy()
        top, bottom = len(a) // 8, len(a) * 7 // 8
        a[top:bottom] = a[top:bottom][::-1]
        file.textures['squint'] = wii.as_texture('squint', a)
    if 'blink' in options:
        name, rect = options['blink']
        image = blink(deluxe.picture(file.textures[name]), rect)
        file.textures[name + '_closed'] = wii.as_texture(name + '_closed', image)
        return {1: {name: name + '_closed'}}
    if 'flames' in options and not options.get('fire_tracks'):
        name = options['flames']
        if name + '_frames' not in file.textures:
            image = flames(deluxe.picture(file.textures[name]), files['f_body'])
            file.textures[name + '_frames'] = wii.as_texture(name + '_frames', image)
    return options.get('looks', {})


def balloon(file, model):
    """Use the closed-mouth body when waiting and the open one when inhaling.
    Both use the same named limbs. Keep the open eyes in both poses."""
    closed = file.models['teresaB']
    ids = {b.name: i for i, b in enumerate(model.bones)}
    remap = np.array([ids.get(b.name, 0) for b in closed.bones])
    # The closed form originally brings its arms forward to cover its face.
    # Return them to the sides before the DS arm transforms take over.
    shapes = []
    arm = [i for i, b in enumerate(closed.bones) if b.name.startswith('arm_')]
    center = model.bones[ids['skl_root']].world[:3, 3]
    for s in closed.shapes:
        p = s.position - center
        blend = (np.isin(s.joints, arm) * s.weights).sum(1)
        angle = np.sign(p[:, 0]) * blend * np.radians(40)
        c, t = np.cos(angle), np.sin(angle)

        def rotate(v):
            x, y, z = v.T
            return np.column_stack((c * x + t * z, y, c * z - t * x))

        rest = rotate(p)
        rest[:, 0] *= 1 - .08 * blend
        shapes.append(s._replace(name='closed', joints=remap[s.joints], position=rest + center, normal=rotate(s.normal)))
    shapes += [s._replace(name='open') for s in model.shapes]
    return model._replace(shapes=shapes)


def wiggler_eyes(shapes):
    """The eyes are separate round meshes. Flatten only those for the blink."""
    result = []
    for shape in shapes:
        x, y = shape.uv[0].T * 256
        eye = (x > 128) & (x < 166) & (y > 50) & (y < 127)
        if not eye.any():
            result.append(shape)
            continue
        triangles = shape.index.reshape(-1, 3)
        face = eye[triangles].all(1)
        result.append(shape._replace(index=triangles[~face]))
        vertices, index = np.unique(triangles[face], return_inverse=True)
        eyes = shape._replace(name='open', index=index.reshape(-1, 3), position=shape.position[vertices],
                              normal=shape.normal[vertices], uv=[shape.uv[0][vertices]], joints=shape.joints[vertices],
                              weights=shape.weights[vertices], color=None if shape.color is None else shape.color[vertices])
        pos = eyes.position.copy()
        mid = (pos[:, 1].min() + pos[:, 1].max()) / 2
        pos[:, 1] = mid + .20 * (pos[:, 1] - mid)
        pos[:, 2] += .35
        result.extend((eyes, eyes._replace(name='closed', position=pos)))
    return result
