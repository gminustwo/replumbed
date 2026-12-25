#!/usr/bin/env python3
"""Makes a character for the PC build out of the player's own files:
make_character.py NSMB.nds SOURCE OUT
SOURCE: a .glb model with bones (gltf.py): beside NAME.glb, NAME_fire.glb is how it looks with the Fire Flower, NAME_star.glb while invincible,
NAME_shell.glb with the blue shell. Or the first track of a Sonic R disc (Sega Saturn; .bin, .iso or .cue): Sonic, and Super Sonic with the
Fire Flower. OUT: a .nsmbcharacter file, or the folder it goes into by the character's name."""
import os
import sys

sys.path[:0] = [os.path.dirname(os.path.abspath(__file__))]
import figure  # noqa: E402
import gltf  # noqa: E402
import sonicr  # noqa: E402

LOOKS = {figure.FIRE: '_fire', figure.SHELL: '_shell', figure.STAR: '_star'}
KIND = '.nsmbcharacter'


def make(rom, source, out, ending=''):
    """The character's name. ending: after the file's name."""
    name, kind = os.path.splitext(source)
    if kind.lower() in ('.glb', '.vrm'):
        looks = {figure.NORMAL: gltf.read(source)}
        looks.update({v: gltf.read(name + after + kind) for v, after in LOOKS.items() if os.path.exists(name + after + kind)})
        name = os.path.basename(name)
    else:
        game, name = sonicr.Game(source), 'Sonic'
        looks = {figure.NORMAL: sonicr.make(game, 'Sonic'), figure.FIRE: sonicr.make(game, 'Super Sonic')}
    figure.make(rom, (out if out.endswith(KIND) else os.path.join(out, name + KIND)) + ending, looks)
    return name


if __name__ == '__main__':
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    make(*sys.argv[1:])
