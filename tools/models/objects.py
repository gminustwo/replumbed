"""Which model of New Super Mario Bros. U Deluxe stands in for which of the DS game's objects: as MODELS in enemies.py, but these go with the coins, blocks and HUD
(tools/elements), not with the enemies. More options: turned: Deluxe's model is turned around its height by so many degrees first; sharper: textures that the first
picture of a loop in the common tileset takes the place of, which has more pixels; red: another one from it, with the yellow made red. one: textures that a material
draws over another, put on it for good: new name, lower, upper; looks may name them. cube: the front of a block that all six of its sides get."""

RED = {v: {'goal_flag.0': 'goal_flag.1', 'goal_pole.0': 'goal_pole.1'} for v in range(4)}
FLAG = ' '.join('%s=@%s' % (n, n) for n in ('skl_root', 'flag_start', 'flag01', 'flag02', 'flag03'))

OBJECTS = [
    # star coins, and those that were collected before
    (['coin'], 'star_coin', 'star_coinA', 'coin_model=star_coinA_model', {'scale': 0.8}),
    (['blie_coin'], 'star_coin', 'star_coinB', 'blue_coin_model=star_coinB_model', {'scale': 0.8}),
    (['pata_block'], 'obj_block', 'pata_block', 'block=skl_root', {'scale': 1.0, 'cube': 'polygon0', 'sharper': {'pata_block': 'hatena_anime_L'}, 'red': {'pata_block.red': 'pata_block'}, 'looks': {1: {'pata_block': 'pata_block.red'}}}),
    # the goal's flag, and it with its pole; the red ones are of the secret exits
    (['obj_goal_flag'], 'goal_set', 'goal_flag', FLAG, {'scale': 1.3, 'turned': 180, 'hide': ['polygon0']}),
    (['obj_goal_flagR'], 'goal_set', 'goal_flag', FLAG, {'scale': 1.3, 'turned': 180, 'hide': ['polygon0'], 'looks': RED}),
    (['all_goal_flag'], 'goal_set', 'goal_flag', 'goal_post=all_root', {'scale': 1.0, 'turned': -90}),
    (['all_goal_flagR'], 'goal_set', 'goal_flag', 'goal_post=all_root', {'scale': 1.0, 'turned': -90, 'looks': RED}),
    # the one on the castle: Mario's or Luigi's
    (['s_flag'], 'middle_flag', 'middle_flag', 'all_loot=skl_root pole=flag_pole00 flag1=flag_start flag2=flag01',
     {'scale': 0.834, 'turned': 90, 'one': [('cloth.%d' % n, 'middle_flag_base.%d' % n, 'middle_flag.%d' % n) for n in (0, 1, 2)],
      'looks': {v: {'cloth.0': 'cloth.%d' % n, 'middle_flag_base.0': 'middle_flag_base.%d' % n} for v, n in ((0, 1), (1, 2))}}),
    (['barrel'], 'block_taru', 'block_taru', 'barrel_model_fix=block_taru_model', {'scale': 2.0}),
]
