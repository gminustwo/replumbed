"""Mario, Luigi, Peach, Bowser and Bowser Jr.: which of New Super Mario Bros. U Deluxe's models stands in for which of the DS's, as in
enemies.py. The player switches each of them on and off by itself."""

# Of the DS's names, 'file:model' is one of several in a file. More options:
# head: this model of the file too, on that bone and so much larger (some of the DS's have the two in one). limbs: what else is turned at first as arms are.
# turn, at: how the root is turned, and where it is. cut: what the materials' pictures don't show isn't there (or 1: all of them). eyes: a picture of eyes, and those for the DS's four: open, half open, closed, and
# those of a shout. shown: the DS's joint that a shape is seen with. thicker: how much the parts of these bones are.
FIRE = {1: {'player_body.0': 'player_body.1', 'player_head.0': 'player_head.1'}}        # (the variants: PC_playerLook)
EYES = {'player_eye.0': ('player_eye.0', 'player_eye.1', 'player_eye.2', 'player_eye.4')}
ARMS = ('arm_l1', 'arm_l2', 'arm_r1', 'arm_r2')
SLEEVES = {'arm_l1': 1.9, 'arm_r1': 1.9, 'arm_l2': 1.3, 'arm_r2': 1.3, 'leg_l1': 1.3, 'leg_r1': 1.3}    # (Luigi's fill the holes of the DS's shell)
HURT = {v: {**FIRE.get(v, {}), 'player_eye.0': 'player_eye.5'} for v in range(4)}


def heads(file, large, small, hat, hair, sizes, models):
    """models: (the DS's large one, its small one, whether they wear the cap, whether they are hurt), each with its joint. hair: what the cap covers."""
    out = []
    for *both, cap, hurt in models:
        for (ds, joint), model, size in zip(both, (large, small), sizes):
            options = {'scale': size, **({'looks': HURT} if hurt else {'looks': FIRE, 'eyes': EYES}), 'hide': [hair if cap else hat]}
            out.append(([ds], file, model, joint + '=player_head', options))
    return out


# Nothing of the two has a counterpart for the blue shell, nor for Dry Bowser: those stay the DS's.
MARIO = [
    (['mario_model_LZ:mario_model'], 'MarioMdl', 'MB_model', '', {'scale': .555, 'still': ARMS, 'looks': FIRE}),
    (['mario_model_LZ:small_model'], 'MarioMdl', 'SMB_model', '', {'scale': 1.0, 'still': ARMS, 'looks': FIRE}),
    *heads('MarioMdl', 'MH_model', 'SMH_model', 'polygon3', 'polygon0', (.555, 1.0), [
        (('mario_head_cap_LZ:mario_head_cap', 'mario_head'), ('mario_head_cap_LZ:small_head_cap', 'mario_head'), True, False),
        (('mario_head_nocap_LZ:mario_head_nocap', 'mario_head_n'), ('mario_head_nocap_LZ:small_head_nocap', 'mario_head_n'), False, False),
        (('mario_deadhead_LZ:m_dead_head', 'mario_head'), ('mario_deadhead_LZ:s_m_dead_head', 's_m_dead_head'), True, True)]),
    (['mario_deadhead_n_LZ:m_dead_head_n'], 'MarioMdl', 'MH_model', 'mario_head_n=player_head', {'scale': .555, 'looks': HURT, 'hide': ['polygon3']}),
    (['cap_model_LZ:mario_cap'], 'MarioMdl', 'MC_model', '',
     {'scale': .805, 'looks': FIRE, 'turn': ((.215, -.312, -.925), (.873, .487, .038), (.439, -.816, .377)), 'at': (-5.3, 1.7, 3.3)}),
    (['mario_model_mg/7'], 'MarioMdl', 'MB_model', '', {'scale': .555, 'still': ARMS, 'head': ('MH_model', 'face_1', 1), 'hide': ['head polygon0']}),
]
LUIGI = [
    (['luigi_model_LZ:luigi_model'], 'LuigiMdl', 'LB_model', '', {'scale': .5, 'still': ARMS, 'looks': FIRE, 'thicker': SLEEVES}),
    (['luigi_model_LZ:s_luigi_model'], 'LuigiMdl', 'SLB_model', '', {'scale': 1.0, 'still': ARMS, 'looks': FIRE}),
    *heads('LuigiMdl', 'LH_model', 'SLH_model', 'polygon2', 'polygon3', (.6, 1.0), [
        (('luigi_head_cap_LZ:luigi_head_cap', 'l_head_model'), ('luigi_head_cap_LZ:s_luigi_head_c', 'l_head_model'), True, False),
        (('luigi_head_nocap_LZ:luigi_head_nocap', 'luigi_head'), ('luigi_head_nocap_LZ:s_luigi_head_noc', 'luigi_head_n'), False, False),
        (('luigi_deadhead_LZ:l_dead_head', 'l_head_dead'), ('luigi_deadhead_LZ:s_l_dead_head', 's_l_dead_head'), True, True)]),
    (['luigi_deadhead_n_LZ:l_dead_head_n'], 'LuigiMdl', 'LH_model', 'l_head_dead_n=player_head', {'scale': .6, 'looks': HURT, 'hide': ['polygon2']}),
    (['luigi_cap_LZ:luigi_cap'], 'LuigiMdl', 'LC_model', '',
     {'scale': .811, 'looks': FIRE, 'turn': ((.487, -.267, -.832), (.839, .408, .36), (.244, -.873, .422)), 'at': (-3.6, 1.9, 4.5)}),
    (['mario_model_mg/6'], 'LuigiMdl', 'LB_model', '', {'scale': .5, 'still': ARMS, 'thicker': SLEEVES, 'head': ('LH_model', 'face_1', 1.2), 'hide': ['head polygon3']}),
]
PEACH = [
    # (her forearms are longer than the DS's and her upper arms shorter: with both at the DS's own joints, her hands are where the DS's are)
    (['peach'], 'peach', 'peach', 'spin=spine arm_l2=@arm_l2 wrist_l1=@wrist_l1 arm_r2=@arm_r2 wrist_r1=@wrist_r1', {}),
    (['cursor_peach'], 'peach', 'peach', 'spin=spine hair=hair_1', {}),
]
BOWSER = [
    (['koopa_new', 'end_kp'], 'koopa_model', 'koopa', 'skl_root=Hip1 leg_l1=LegL1 leg_l2=LegL2 ankle_l1=FootL1 leg_r1=LegR1 leg_r2=LegR2 ankle_r1=FootR1 '
     'spin=Spine arm_l1=ArmL1 arm_l2=ArmL2 wrist_l1=WristL arm_r1=ArmR1 arm_r2=ArmR2 wrist_r1=WristR face_1=Face mouth_1=Mouth1 tail_1=Tail1 tail_2=Tail2',
     {'limbs': ('leg', 'tail'), 'cut': ('mat_eyeA',)}),
]
BOWSER_JR = [
    (['koopa_jr', 'koopajr_demo'], 'koopaJr', 'koopaJr', 'armL=arm_l1 handL=arm_l2 armR=arm_r1 handR=arm_r2 head=face_1 mouse=mouth_1 legL1=leg_l1 legL2=leg_l2 '
     'footL=ankle_l1 legR1=leg_r1 legR2=leg_r2 footR=ankle_r1', {
         'split_bib': True, 'shown': {'polygon3': 'yodarekake', 'polygon4': 'mask', 'knot_down': 'yodarekake', 'knot_up': 'mask'}}),
    (['cursor_koopa_jr'], 'koopaJr', 'koopaJr', 'armL=arm_l1 armL2=arm_l2 armR=arm_r1 armR2=arm_r2 head=face_1 legL=leg_l1 footL=leg_l2 legR=leg_r1 footR=leg_r2',
     {'hide': ['polygon4']}),
]
PEOPLE = [MARIO, LUIGI, PEACH, BOWSER, BOWSER_JR]               # (in the order of render::Person, pc/render/models.h)
