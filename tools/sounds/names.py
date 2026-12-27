"""Which music and which sound effects of the two newer games take the place of the DS game's.

The three games are by the same people, who kept the names of most sounds. So an effect's counterpart is the one with its name; here are those
for which another one is meant, or none. Several (in a tuple) are heard together: the DS game has the player's voice in some effects, the newer
ones have it on its own."""

# By the DS's numbers (BGM_... in Sound/SNDInternal.hpp): the name after STRM_BGM_. What isn't here has no counterpart and stays: Mega Mario, the
# opening and the credits (which go with what is seen), Mario vs. Luigi, the lava's and the wind's noise in front of a boss.
MUSIC = {
    0x01: 'TORIDE',             # towers
    0x02: 'STAR',
    0x04: 'COURSE_CLEAR',
    0x05: 'DOWN',
    0x06: 'SABAKU',             # desert
    0x07: 'SHIRO_BOSS',
    0x09: 'CHIKA',              # underground
    0x0A: 'BONUS',              # the rooms below a level
    0x0B: 'WATER',
    0x0C: 'KAZAN',              # volcano
    0x0E: 'SANBASHI',           # beach
    0x0F: 'HIKOUSEN_BOSS',      # Bowser Jr.
    0x10: 'OBAKE',              # haunted houses
    0x11: 'SHIRO',              # castles
    0x12: 'SWITCH',
    0x13: 'LAST_BOSS_CLEAR',
    0x14: 'GAMEOVER',
    0x15: 'LAST_BOSS',
    0x16: 'SHIRO_BOSS_CLEAR',
    0x18: 'ATHLETIC',
    0x19: 'MINIGAME',           # Toad houses
    0x1A: 'CHIJOU',             # overworld
    0x1B: 'TITLE',              # the title screen's menus
    0x1C: 'COURSE_CLEAR',
    0x1D: 'MINIGAME_FANFARE_GOOD',
    0x63: 'CHIJOU',
}
# The worlds' maps. The same landscapes are not the same worlds: the DS's are plains, desert, beach, forest, snow, mountains, sky and lava.
MAPS = {0x64: 1, 0x65: 2, 0x66: 3, 0x67: 4, 0x68: 5, 0x69: 6, 0x6A: 7, 0x6B: 8}
WII_MAPS = {1: 1, 2: 2, 3: 4, 4: 5, 5: 3, 6: 6, 7: 7, 8: 8}
DELUXE_MAPS = {1: 1, 2: 2, 3: 3, 4: 5, 5: 4, 6: 6, 7: 7, 8: 8}
# How loud each is on the DS, all of it (score.weighed), but for its volume in the archive: the new one gets as loud.
LEVELS = {
    0x01: 0.0522, 0x02: 0.1139, 0x04: 0.1660, 0x05: 0.0841, 0x06: 0.0619, 0x07: 0.1214, 0x09: 0.0457, 0x0A: 0.0727, 0x0B: 0.0589,
    0x0C: 0.0778, 0x0E: 0.0787, 0x0F: 0.0672, 0x10: 0.0273, 0x11: 0.0686, 0x12: 0.0699, 0x13: 0.1260, 0x14: 0.0642, 0x15: 0.0943,
    0x16: 0.1121, 0x18: 0.0987, 0x19: 0.1024, 0x1A: 0.0857, 0x1B: 0.0677, 0x1C: 0.1001, 0x1D: 0.0927, 0x63: 0.0674, 0x64: 0.0280,
    0x65: 0.0318, 0x66: 0.0371, 0x67: 0.0270, 0x68: 0.0369, 0x69: 0.0811, 0x6A: 0.0501, 0x6B: 0.0497,
}

# The names after SE_. None: the DS's stays.
EFFECTS = {
    # steps and jumps: small Mario's, large Mario's and Mini Mario's
    'PLY_JUMP': 'PLY_JUMP_S', 'PLY_JUMP_2': 'PLY_JUMP', 'PLY_JUMP_3': 'PLY_JUMP_SS',
    'PLY_FOOTNOTE_N': 'PLY_FOOTNOTE_DIRT', 'PLY_FOOTNOTE_F': 'PLY_FOOTNOTE_HASHIGO_FE', 'PLY_FOOTNOTE_SD': 'PLY_FOOTNOTE_SAND',
    'PLY_FOOTNOTE_SN': 'PLY_FOOTNOTE_SNOW', 'PLY_FOOTNOTE_MW': 'PLY_FOOTNOTE_WATER', 'PLY_LAND_WATER_M': 'PLY_LAND_WATER',
    'PLY_KABE_KICK': ('PLY_KABE_KICK', 'VOC_MA_WALL_KICK'), 'PLY_KABE_KICK_1': ('PLY_KABE_KICK', 'VOC_MA_WALL_KICK'),
    'PLY_KABE_KICK_2': ('PLY_KABE_KICK', 'VOC_MA_WALL_KICK'), 'PLY_KABE_KICK_L': ('PLY_KABE_KICK', 'VOC_LU_WALL_KICK'),
    'PLY_KABE_KICK_L_1': ('PLY_KABE_KICK', 'VOC_LU_WALL_KICK'), 'PLY_KABE_KICK_L_2': ('PLY_KABE_KICK', 'VOC_LU_WALL_KICK'),
    'PLY_CANNON_SHOT': ('PLY_CANNON_SHOT', 'VOC_MA_CANNON_SHOT'), 'PLY_CANNON_SHOT_L': ('PLY_CANNON_SHOT', 'VOC_LU_CANNON_SHOT'),
    'PLY_WDOKAN_SHOT': None,
    'PLY_BURN_DOWN': ('PLY_BURN_DOWN', 'VOC_MA_DAMAGE_FIRE'), 'PLY_BURN_DOWN_L': ('PLY_BURN_DOWN', 'VOC_LU_DAMAGE_FIRE'),
    # on the map
    'PLY_FOOTNOTE': 'PLY_FOOTNOTE_CS_DIRT', 'PLY_FOOTNOTE_SAND': 'PLY_FOOTNOTE_CS_SAND', 'PLY_FOOTNOTE_SNOW': 'PLY_FOOTNOTE_CS_SNOW',
    'PLY_MAP_JUMP': 'PLY_CS_JUMP', 'PLY_ARRIVE_POINT': 'PLY_CS_LAND_POINT',
    # voices
    'VOC_MA_JUMP_03': 'VOC_MA_JUMP_3RD', 'VOC_LU_JUMP_03': 'VOC_LU_JUMP_3RD', 'VOC_MA_WIN': 'VOC_MA_CLEAR_NORMAL', 'VOC_LU_WIN': 'VOC_LU_CLEAR_NORMAL',
    'VOC_MA_THROW': 'VOC_MA_NAGERU', 'VOC_LU_THROW': 'VOC_LU_NAGERU', 'VOC_MA_THROW_1': 'VOC_MA_NAGERU', 'VOC_LU_THROW_1': 'VOC_LU_NAGERU',
    'VOC_MA_CLIMB': 'VOC_MA_CLIFF_UP', 'VOC_LU_CLIMB': 'VOC_LU_CLIFF_UP', 'VOC_BIRI': 'VOC_MA_DAMAGE_ELEC', 'VOC_BIRI_L': 'VOC_LU_DAMAGE_ELEC',
    'VOC_BAKU_EATEN': 'VOC_MA_DAMAGE_EATEN', 'VOC_BAKU_EATEN_L': 'VOC_LU_DAMAGE_EATEN', 'VOC_MAP_P_HELP': 'VOC_PCH_HELP',
    'EMY_KPJR_DAMAGE_V': 'VOC_JR_DAMAGE_S', 'EMY_KPJR_CRY_V': 'VOC_JR_DAMAGE_L_LAST', 'EMY_KPJR_CHARGE_V': 'VOC_JR_CHARGE', 'EMY_KPJR_LAUGH': 'VOC_JR_PROV1',
    # enemies
    **{'EMY_KAME_HIT_%d' % i: 'EMY_DOWN_COMBO_%d' % i for i in range(1, 8)},
    'EMY_PAKKUN_MOUTH_2': 'EMY_BIG_PAKKUN_MOUTH', 'EMY_PAKKUN_DAMAGE': 'EMY_BIG_PAKKUN_DAMAGE_1', 'EMY_HAMMER': 'EMY_HAMMER_BROS_HAMMER',
    'EMY_BOOMERANG': 'EMY_BOOMERANG_BROS_BOOMERANG', 'EMY_BOSS_FUMARE': 'BOSS_CMN_STOMPED', 'EMY_BOSS_DAMAGE': 'BOSS_CMN_DAMAGE_DEF',
    # things
    'OBJ_KPDOOR_OPEN': 'OBJ_KDOOR_OPEN', 'OBJ_KPDOOR_MOVE': 'OBJ_KDOOR_MOVE', 'OBJ_KPDOOR_CLOSE': 'OBJ_KDOOR_CLOSE', 'OBJ_KEY_APP': 'OBJ_BROOM_KEY_APP',
    'OBJ_GOAL_HANABI': 'OBJ_GOAL_FIREWORKS', 'OBJ_LIFT_TENBIN': 'OBJ_LIFT_TENBIN_MOVE', 'OBJ_YOKO_KINO_EXPAND': 'OBJ_KINOKO_YOKO_LONGER',
    'OBJ_YOKO_KINO_CONST': 'OBJ_KINOKO_YOKO_SHORTER',
    # menus
    'SYS_FILE_SELECTED': 'SYS_GAME_START', 'SYS_FILE_COPYING': 'SYS_FS_PROCESSING', 'SYS_FILE_COPY_END': 'SYS_FS_FINISHED',
    'SYS_FILE_DELETING': 'SYS_FS_PROCESSING', 'SYS_FILE_DELETE_END': 'SYS_FS_FINISHED',
}
# One sound on the DS, that a number from the game changes: each number's.
CHOSEN = {'OBJ_GET_RED_COIN': ['OBJ_GET_RED_COIN'] + ['OBJ_GET_RED_COIN_%d' % i for i in range(2, 8)] + ['OBJ_GET_RED_COIN_COMPLETE']}
