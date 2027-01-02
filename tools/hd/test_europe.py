"""Check the US and all five European menus, optionally using an extracted Wii or Deluxe game."""
import argparse
import hashlib
from pathlib import Path
import sys
from unittest.mock import Mock, patch

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'elements'))
import make
import make_pack
import title


def check_missing_chest(path):
    # A2DP has no treasure chest, so the generator shouldn't ask for its HD model.
    chest = next(spec for spec in make_pack.OBJECTS if 't_box' in spec[0])
    game = Mock()
    make_pack.make_replacement(make_pack.Pack(), game, make_pack.ds_models(path), chest, make_pack.IS_OBJECT)
    game.model.assert_not_called()


def check(path, source=None):
    europe = make.rom.is_europe(path)
    if europe:
        check_missing_chest(path)
    elif hashlib.sha1(path.read_bytes()).hexdigest() != make.rom.SHA1:
        raise ValueError('Expected A2DE or A2DP revision 0.')

    if source:
        maker = make.Maker(path, str(source), coins=False, sheet=False)
    else:
        # Without HD files, exercise the missing-glyph fallback on every string.
        empty = Mock()
        empty.font.return_value.map = {}
        with patch.object(make, 'opened', return_value=empty):
            maker = make.Maker(path, None, coins=False, sheet=False)
    for name in ('course.bmg', 'game.bmg', 'data.bmg', title.FILES, title.MODES, title.OPTIONS):
        expected = {name}
        if europe:
            expected = {name + '.' + suffix for suffix in ('EEN', 'EFR', 'EGE', 'EIT', 'ESP')}
        if set(maker.translations(name)) != expected:
            raise RuntimeError(f'Missing translations of {name}')

    screen = title.Title(maker, path)
    screen.boot()
    if source:
        with patch.object(maker, 'add_text', side_effect=AssertionError('Unexpected DS text fallback')):
            screen.dialogs()
            screen.files()
            screen.pointers()
            screen.options()
            maker.counters()
        check_sprites(maker)
    else:
        screen.dialogs()
        screen.files()
        screen.options()

    # Each nonempty sprite in the file selection prompt must be found in the same pack.
    keys = {key[0] for key in maker.items}
    for file in maker.translations('data.bmg'):
        for text in title.messages(maker.files[file]):
            pixels = screen.font.draw(text)
            for x in range(0, 256, 64):
                part = pixels[:, x:x + 64]
                if part.any() and make.common.sprite_key(part) not in keys:
                    raise RuntimeError(f'Missing message sprite from {file}')
    print('Menu checks passed for', 'all five European languages' if europe else 'the US ROM')


def check_sprites(maker):
    # Look up the actual DS pixels, including the shifted German coin.
    def require(file, tile, w, h):
        px = maker.sprite_px(file, tile, w, h, True)
        if make.common.sprite_key(px) not in keys:
            raise RuntimeError(f'Missing sprite {file} at {tile}')

    keys = {key[0] for key in maker.items}
    for file in maker.translations(title.FILES):
        for tile in (95, 103, 119, 127, 135, 147, 170, 186, 194, 202, 210):
            require(file, tile, 32, 16)
        for tile in (143, 155, 178):
            require(file, tile, 16, 16)
    for file in maker.translations('UI_O_1P_course_select_u_ncg.bin'):
        require(file, 128, 16, 16)
        require(file, 136, 16, 16)
        require(file, 224 if file.endswith('.EGE') else 168, 32, 32)
    for file in maker.translations('UI_O_1P_course_in_demo_o_u_ncg.bin'):
        for tile in (108, 116):
            require(file, tile, 32, 16)
    require('UI_O_menu_common_window_o_u_ncg.bin', 0, 8, 16)
    for file in maker.translations(title.OPTIONS):
        for tile, size in ((152, 64), (216, 32), (232, 32)):
            require(file, tile, size, size)
        for tile in (421, 429):
            require(file, tile, 16, 32)
        for tile in (248, 252, 256, 260):
            require(file, tile, 16, 16)
        for first, width in ((265, 64), (281, 112), (309, 112), (337, 112), (365, 96), (389, 64), (405, 64), (437, 48)):
            for x in range(0, width, 32):
                tile, w = first + x // 4, min(width - x, 32)
                if maker.sprite_px(file, tile, w, 16, True).any():
                    require(file, tile, w, 16)
    # The fork is drawn only once. The silhouette must extend down and right
    # of the yellow diamond. A symmetric outline alone has the same center.
    px = maker.sprite_px('UI_O_1P_course_select_u_ncg.bin', 128, 16, 16, True)
    variants = next(v for k, v in maker.items.items() if k[0] == make.common.sprite_key(px))
    tiles = next(iter(variants.values()))[0]
    image = tiles.reshape(2, 2, 64, 64, 4).transpose(0, 2, 1, 3, 4).reshape(128, 128, 4)
    shape = image[..., 3] > 128
    fill = shape & (image[..., 0] > 150)
    if not fill.any() or not np.all(np.argwhere(shape).mean(0) - np.argwhere(fill).mean(0) > title.S / 4):
        raise RuntimeError('Missing shadow on the world map junction')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('rom', type=Path)
    parser.add_argument('--source', type=Path, help='Wii files or Deluxe RomFS with the European fonts')
    args = parser.parse_args()
    check(args.rom, args.source)
