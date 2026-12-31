"""The music that a character clears a level to, in place of Mario's.

In the character's file it is a sound pack of its own (tools/sounds/make_sounds.py), with nothing but that: the program plays it as it does the
others' music, whichever pack is chosen for the rest."""
import io
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
if not getattr(sys, 'frozen', False):
    sys.path[:0] = [os.path.join(HERE, '..', 'sounds')]
import archives  # noqa: E402
import make_sounds  # noqa: E402
import names  # noqa: E402
import voice  # noqa: E402

# By the DS's numbers: at the flagpole, there with fireworks, and after the boss of a tower or a castle. (Not after the last one: that goes with
# what is seen.)
FLAGPOLE = 0x04
NUMBERS = FLAGPOLE, 0x1C, 0x16
SILENT = .003                                           # what is no louder at its start and its end is left out
LONGEST = 60                                            # seconds


def beside(path):
    """That beside a model NAME.glb: NAME_clear.wav."""
    path = os.path.splitext(path)[0] + '_clear.wav'
    return [voice.read(path, both=True)] if os.path.exists(path) else []


def pack(rom, music):
    """For the character's file: music: a list of (2 x samples, rate), which are heard in turn, one for each level that is cleared. Each is as
    loud as Mario's at the flagpole, wherever it is heard."""
    ds, out = archives.Ds(rom), make_sounds.Pack()
    for a, rate in music:
        heard = np.nonzero(np.abs(a).max(0) > SILENT)[0]
        if not len(heard):
            continue
        a = a[:, heard[0]:min(heard[-1] + 1, heard[0] + LONGEST * rate)]
        recording = archives.Recording(rate, None, list(a), a.shape[1])
        gain, number = names.LEVELS[FLAGPOLE] / max(make_sounds.level(recording), 1e-6), out.copy(recording)
        for n in NUMBERS:                               # (the game plays each with its own volume, which is squared)
            same = (ds.music[FLAGPOLE].volume / ds.music[n].volume) ** 2
            out.music.append([n, number, -1, 0, gain * same, *(0.0, 0.0, 0, 0) * 2])
    if not out.music:
        return b''
    whole = io.BytesIO()
    out.write_to(whole)
    return whole.getvalue()
