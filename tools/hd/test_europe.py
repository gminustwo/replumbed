"""Check the DS side of the HD generator with a local European ROM and no Deluxe files."""
import argparse
from pathlib import Path
import sys
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'elements'))
import make
import title


def check(path):
    if not make.rom.is_europe(path):
        raise ValueError('This check needs the European ROM (A2DP revision 0).')
    with patch.object(make, 'Deluxe', return_value=None):
        maker = make.Maker(path, None, coins=False)
    for name in ('course.bmg', 'game.bmg', 'data.bmg', title.FILES, title.MODES):
        expected = {name + '.' + suffix for suffix in ('EEN', 'EFR', 'EGE', 'EIT', 'ESP')}
        if set(maker.translations(name)) != expected:
            raise RuntimeError(f'Missing translations of {name}')

    screen = title.Title(maker, path)
    screen.boot()
    screen.dialogs()
    screen.files()

    # Each nonempty sprite in the file selection prompt must be found in the same pack.
    keys = {key[0] for key in maker.items}
    for file in maker.translations('data.bmg'):
        for text in title.messages(maker.files[file]):
            pixels = screen.font.draw(text)
            for x in range(0, 256, 64):
                part = pixels[:, x:x + 64]
                if part.any() and make.common.sprite_key(part) not in keys:
                    raise RuntimeError(f'Missing message sprite from {file}')
    print('European boot images, dialogs and file menus passed in all five languages.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('rom', type=Path)
    check(parser.parse_args().rom)
