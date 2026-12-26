"""What is unlike in New Super Mario Bros. Wii when its models take the place of New Super Mario Bros. U Deluxe's (enemies.py, objects.py, characters.py)."""


def wood(blocks):
    """A beam of the Wii's wooden half pipes, of so many blocks."""
    return [('lift_han_wood_' + n, (16 * i - 8 * blocks + 8, 0, 0), 1, 0) for i, n in enumerate(['L'] + ['M'] * (blocks - 2) + ['R'])]


def beam(blocks):
    return {'file': 'lift_han_wood', 'model': 'lift_han_wood_M', 'parts': wood(blocks)}


def spokes(long):
    """Three of them, from the middle out."""
    turned = ((90, 0, 1), (210, -.866, -.5), (330, .866, -.5))
    return {'file': 'lift_han_wood', 'model': 'lift_han_wood_M', 'parts': [('lift_han_wood_M', (long / 2 * x, long / 2 * y, 0), (long / 16, .3, .2), a) for a, x, y in turned]
            + [('lift_han_wood_' + n, (x, 0, 4), (.35, .7, .3), 0) for n, x in (('L', -2.8), ('R', 2.8))]}


# By the DS's name: other options (None: without that one), or None: the Wii has nothing for it and the DS's own stays.
CHANGES = {
    'bombhei': {'joints': ''},
    'sanbo_body': {'joints': 'needle=sanbo_orange_model'},
    'choropu': {'hide': ['polygon0', 'polygon3']},
    'moray': None, 'moray_big': None,
    'pata_block': {'sharper': None},
    'obj_goal_flag': {'hide': ['polygon1']}, 'obj_goal_flagR': {'hide': ['polygon1']},
    's_flag': {'one': None, 'looks': {v: {'middle_flag.0': 'middle_flag.%d' % (v + 1)} for v in (0, 1)}},
    'W_tobira': {'scale': (1.0, 1.0, .5)},
    'W_tobira_o': {'joints': 'joint1=obj_obake_door joint2=obake_doorA', 'scale': (1.0, 1.0, .5), 'bent': {'obake_doorA': ('y', 180)}},
    'W_tobira_b': {'scale': (1.0, .81, .5)}, 'W_tobira_k': {'scale': (1.0, 1.08, .5)},
    'fire_cannon': {'joints': 'fire_cannon=fire_cannon_model'},
    'W_yougan': {'joints': 'polySurface1=kazan_rock_model'},
    'W_maruta': {'scale': (.836, 1.0, 1.0)},
    'r_lift_S': {**beam(4), 'joints': 'r_lift_S1=skl_root_M'}, 'r_lift_L': {**beam(8), 'joints': 'pPlane1=skl_root_M'}, 'seesaw': {**beam(16), 'joints': 'seesaw1=skl_root_M'},
    'kuruma3_L': {**spokes(48), 'joints': 'kuruma3_L=skl_root_M'}, 'kuruma3_S': {**spokes(40), 'joints': 'polySurface1=skl_root_M'},
    'swing': {'file': 'lift_buranko', 'model': 'lift_buranko', 'joints': 'swing=buranko_model', 'parts': None},
    'savage_lift': {'file': 'lift_huriko', 'model': 'lift_huriko_L', 'joints': 'savage_lift=lift_huriko_L', 'parts': None, 'scale': (1.0, 1.15, 1.0), 'up': 8},
    'rect_lift': {'file': 'box_iron', 'model': 'box_iron_2X4', 'joints': 'rect_lift=box_iron_2X4_model', 'scale': (1.0, 1.0, .5)},
    'square_lift': {'file': 'box_iron', 'model': 'box_iron_4X4', 'joints': 'square_lift1=box_iron_4X4_model', 'scale': (.75, .75, .3)},
    'W_rift': {'file': 'lift_guraYuka', 'model': 'lift_guraYuka_A', 'joints': 'riht=lift_guraYuka_A', 'scale': (.98, 1.0, .5), 'up': 16},
    'I_yukidama': None,
}


def changed(spec, picture):
    """A line of the tables for the Wii's files; None: there is none."""
    if picture:
        return CHANGES.get(spec[0], spec)
    names, file, model, joints, options = spec
    own = next((CHANGES[n] for n in names if n in CHANGES), {})
    if own is None:
        return None
    if file == 'cobKinokoRed':                          # (its mushroom is smaller, next to what it stands on, and both are lower)
        plank = 'kinoko__mtKinokoRed' in options['hide']
        size, up = options['scale'], options['up']
        own = {'hide': ['polygon0'], 'up': up + 19 * size} if plank else {'hide': ['polygon1'], 'scale': 2.5 * size, 'up': up + 5 * size + 45 * 2.5 * size}
    options = {k: v for k, v in {**options, **own}.items() if v is not None}
    return names, options.pop('file', file), options.pop('model', model), options.pop('joints', joints), options
