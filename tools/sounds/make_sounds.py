"""Makes a sound pack, user/sounds/NAME.nsmbsounds: the music and the sound effects of New Super Mario Bros. Wii or New Super Mario Bros. U Deluxe for
those of the DS game that have a counterpart there (names.py).

    make_sounds.py ROM (--deluxe ROMFS | --wii FILES) OUT

Music is a copy of the recordings as they are in the game. Effects are played into recordings here (score.py). Each is as loud as what it takes the
place of. What the newer games still have of the DS game's own is left out: it would sound the same.

The file (pc/frontend/sounds.cpp reads it), all little endian:
    "NSMBSND1", how many recordings, pieces of music, effects, beats (4 bytes each)
    recordings: where, bytes, samples a second, samples, where it goes back to at the end (-1: it ends), channels, kind (0: 16 bits, 1: DSP ADPCM,
                one channel after the other), 2 x 16 coefficients
    music:      number, recording, the one for when time runs out (-1: none), 0, how loud; for both: from when to when the beats repeat (seconds), the first
                beat, how many. Number 0xFFFF is the DS's own music of World 1-1: the menu plays it for who chooses that.
    effects:    group, number in it, the first recording, how many, flags (1: the game says which one, 2: the player's voice), how loud. Group 0xFFFF has
                the DS's own ticking of a switch and its last ticks (0 and 1), for the same.
    beats:      seconds from the start: enemies dance to them
"""
import io
import math
import os
import shutil
import struct
import sys
import tempfile

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
if not getattr(sys, 'frozen', False):
    sys.path[:0] = [HERE, os.path.join(HERE, '..', 'characters')]
import archives  # noqa: E402
import names  # noqa: E402
import score  # noqa: E402
import voice  # noqa: E402
from archives import wiiu  # noqa: E402

CHOSEN, OWN_VOICE = 1, 2
VARIANTS = 4                                                # of what has something left to chance
MOST = 8.0                                                  # seconds of an effect
OVERWORLD, DS_OVERWORLD = 0x1A, 0xFFFF                      # World 1-1's music, and the number that the DS's own has in the pack
TICKS, DS_TICKS = ((0, 16), (0, 17)), 0xFFFF                # and the ticking while a switch's time runs out, with the group that it has there


def one_note(v):
    """A wave sound, as a score."""
    s = score.Score()
    t = score.Track(0, 0, 0.0)
    n = score.Note(t, 0.0, v, [(0.0, v.key, 127, 0, 0)], [v.attack, v.decay, v.sustain, v.release, v.hold])
    s.notes, s.tracks, s.end = [n], {0: t}, 0.0
    return s


def ends(s):
    return not s.loop and not any(n.until >= score.FOREVER and n.voice.recording.loop is not None for n in s.notes)


def play(archive, sound, rate, seed=None):
    """(two channels, where it repeats from or None, whether it is different each time)"""
    if sound.kind == archives.WAVE:
        s = one_note(archive.wave(sound))
    else:
        s = score.read(archive, sound, most=MOST, seed=seed)
    if not s.notes:
        return np.zeros((2, 0)), None, False
    if ends(s):
        a = score.render(s, rate=rate, tail=MOST)
        loud = np.nonzero(np.abs(a).max(0) > 10 ** (-66 / 20))[0]
        return a[:, :loud[-1] + 1 if len(loud) else 0], None, s.varies
    if s.loop:
        since, takes = s.loop[0], s.loop[1] - s.loop[0]
        k = max(1, math.ceil((3.0 if s.varies else 1.0) / takes))
        s = score.read(archive, sound, most=since + takes * (2 * k + 2), seed=seed, rounds=2 * k + 1)
    else:                                                   # one note, whose recording repeats
        n = next(n for n in s.notes if n.until >= score.FOREVER and n.voice.recording.loop is not None)
        r, speed = n.voice.recording, score.pitch(n.voice, n.keys[-1][1] - n.voice.key) * n.voice.recording.rate
        takes = (r.count - r.loop) / speed
        since, k = max(n.when + r.count / speed - takes, .3), max(1, math.ceil(1.5 / takes))
    first, last = round((since + takes * k) * rate), round((since + takes * 2 * k) * rate)
    a = score.render(s, length=(last + 1) / rate, rate=rate)[:, :last]
    fade = min(rate // 50, first, (last - first) // 2)      # its end goes over into where it repeats from
    w = np.linspace(0, 1, fade)
    a[:, last - fade:] = a[:, last - fade:] * (1 - w) + a[:, first - fade:first] * w
    return a, first, s.varies


def together(parts):
    """Several (channels, repeats from) at once."""
    if len(parts) == 1:
        return parts[0]
    a = np.zeros((2, max(p[0].shape[1] for p in parts)))
    for p, _ in parts:
        a[:, :p.shape[1]] += p
    return a, None


def alike(a, b):
    """1: the same."""
    a, b = a.sum(0), b.sum(0)
    if not a.any() or not b.any():
        return 0.0
    n = 1 << int(np.ceil(np.log2(len(a) + len(b))))
    c = np.fft.irfft(np.fft.rfft(a, n) * np.conj(np.fft.rfft(b, n)))
    return np.abs(c).max() / math.sqrt((a * a).sum() * (b * b).sum())


def music_of_ds(ds, number):
    """A piece of the DS's music, which is a sequence, as (two channels at score.RATE, where it repeats from)."""
    since, until = score.read(ds, ds.music[number], most=400).loop
    more = 1.0                                              # (it repeats from a little later on: what still sounds at the end is there too then)
    a = score.render(score.read(ds, ds.music[number], most=until + more + 1, rounds=2), length=until + more, even=False)
    first, last = round((since + more) * score.RATE), round((until + more) * score.RATE)
    a, fade = a[:, :last], score.RATE // 50
    w = np.linspace(0, 1, fade)
    a[:, last - fade:] = a[:, last - fade:] * (1 - w) + a[:, first - fade:first] * w
    return a, first


def level(r, how_many=64):
    """How loud a piece of music is: from parts of half a second all over it, decoded side by side."""
    n = min(r.rate // 28, r.count // 14 // how_many)
    parts = []
    for c in r.channels[:2]:
        for i in range(how_many):
            at = (r.count // 14 - n) * i // (how_many - 1)
            parts.append(archives.Dsp(c.data[at * 8:(at + n) * 8], c.coefs, n * 14) if isinstance(c, archives.Dsp) else c[at * 14:(at + n) * 14])
    if isinstance(parts[0], archives.Dsp):
        parts = archives.decode_dsp(parts)
    a = score.weighed(np.array(parts)[:, min(280, n):], r.rate)     # (it doesn't start in the middle right away)
    return math.sqrt((a * a).mean() * min(len(r.channels), 2))


class Pack:
    def __init__(self, folder=None):
        """folder: where the sounds wait in a file of their own until all are there (200 MB: much for a phone's memory). None: in memory."""
        self.recordings, self.music, self.effects, self.beats, self.known, self.size = [], [], [], [], {}, 0
        self.data = tempfile.TemporaryFile(dir=folder) if folder else io.BytesIO()

    def add(self, rate, count, loop, channels, kind, coefs, data):
        coefs = [c for channel in coefs for c in channel]
        self.recordings.append((self.size, len(data), rate, count, -1 if loop is None else loop, channels, kind, *(coefs + [0] * (32 - len(coefs)))))
        data += b'\0' * (-len(data) % 16)
        self.data.write(data)
        self.size += len(data)
        return len(self.recordings) - 1

    def copy(self, r):
        """Music, as it is: each recording once."""
        two = r.channels[:2]
        if isinstance(two[0], archives.Dsp):
            size = (r.count + 13) // 14 * 8
            kind, coefs, data = 1, [c.coefs for c in two], b''.join(bytes(c.data[:size]).ljust(size, b'\0') for c in two)
        else:
            kind, coefs, data = 0, [], b''.join((np.asarray(c) * 32767).astype('<i2').tobytes() for c in two)
        key = r.rate, r.loop, len(data), hash(data)
        if key not in self.known:
            self.known[key] = self.add(r.rate, r.count, r.loop, len(two), kind, coefs, data)
        return self.known[key]

    def store(self, a, rate, loop):
        """An effect (at most 1), with all 16 bits used."""
        a = np.round(a * .98 * 32767).astype('<i2')
        one = np.abs(a[0].astype(int) - a[1]).max() < 130   # (both sides the same)
        self.add(rate, a.shape[1], loop, 1 if one else 2, 0, [], b''.join(c.tobytes() for c in (a[:1] if one else a)))

    def head(self):
        """What the file has before the sounds."""
        tables = [b'NSMBSND1' + struct.pack('<4I', len(self.recordings), len(self.music), len(self.effects), len(self.beats))]
        start = 24 + 88 * len(self.recordings) + 44 * len(self.music) + 14 * len(self.effects) + 4 * len(self.beats)
        start += -start % 16
        tables += [struct.pack('<IIIIiHH32h', start + r[0], *r[1:]) for r in self.recordings]
        tables += [struct.pack('<HhhHfffIIffII', *m) for m in self.music]
        tables += [struct.pack('<HHHHHf', *e) for e in self.effects]
        tables.append(struct.pack('<%df' % len(self.beats), *self.beats))
        head = b''.join(tables)
        return head + b'\0' * (start - len(head))

    def write_to(self, f):
        f.write(self.head())
        self.data.seek(0)
        shutil.copyfileobj(self.data, f, 1 << 20)

    def write(self, path):
        with open(path + '.new', 'wb') as f:
            self.write_to(f)
        self.data.close()
        os.replace(path + '.new', path)


class Songs:
    """The music of one of the two games: recording(name) and beats(name) for a name after STRM_BGM_."""
    def __init__(self, archive):
        self.a = archive
        self.wii = isinstance(archive, archives.Wii)
        self.read = {}

    def score(self, name):
        if name not in self.read:
            self.read[name] = score.read(self.a, self.a.sounds[name], most=400)
        return self.read[name]

    def map(self, world, fast=''):
        if self.wii:
            return None if fast else ('STRM_BGM_SELECT_W%d' % names.WII_MAPS[world], 0)
        world = names.DELUXE_MAPS[world]
        return None if fast else ('WSD_BGM_SELECT_W8', 0) if world == 8 else ('SEQ_BGM_MAP', world)

    def find(self, number, fast=''):
        if number in names.MAPS:
            return self.map(names.MAPS[number], fast)
        name = 'STRM_BGM_' + names.MUSIC[number] + fast
        return (name, 0) if name in self.a.sounds else None

    def recording(self, which):
        name, track = which
        sound = self.a.sounds[name]
        if sound.kind == archives.STREAM:
            return self.a.stream(sound)
        if sound.kind == archives.WAVE:
            return self.a.wave(sound).recording
        # (Deluxe's sequences start several recordings: the music, Yoshi's drums, the baby Yoshis. One that is almost silent keeps its place.)
        heard = [n for n in self.score(name).notes if n.keys[0][2] > 1 and n.when < .01]
        return next(n for n in heard if not track or n.track.number == track).voice.recording

    def beats(self, which):
        """When enemies dance, and from when to when that repeats: the game's own marks."""
        name = which[0]
        short = name.replace('STRM_BGM_', '').replace('WSD_BGM_', '')
        for sequence in (name, 'SEQ_BGM_%s_V' % short, 'SEQ_BGM_%s_FAST_V' % short.replace('_FAST', '').replace('SHIRO', 'SHIORO')):
            if '_FAST' in sequence and '_FAST' not in name:
                continue
            if sequence in self.a.sounds and self.a.sounds[sequence].kind == archives.SEQUENCE:
                s = self.score(sequence)
                times = sorted({round(t, 3) for t, n, v in s.marks if n == 0 and v > 0})
                if times and s.loop:
                    return times, s.loop
        return [], (0.0, 0.0)


def there(files, of_wii):
    """Whether the folder has that game's sounds."""
    if not of_wii and wiiu.there(files):
        return wiiu.Files(files).has(wiiu.SOUNDS)
    return os.path.exists(os.path.join(files, 'Sound', 'wii_mj2d_sound.brsar' if of_wii else 'Sound.bfsar'))


def make(rom, files, out, of_wii):
    ds = archives.Ds(rom)
    game = (archives.Wii if of_wii else archives.WiiU if wiiu.there(files) else archives.Switch)(files)
    rate = 32000 if of_wii else 48000
    pack, songs = Pack(os.path.dirname(os.path.abspath(out))), Songs(game)

    for number in sorted([*names.MUSIC, *names.MAPS]):
        which, fast = songs.find(number), songs.find(number, '_FAST')
        if not which or number not in ds.music:
            print('sounds: music %#x: the DS\'s' % number)
            continue
        r = songs.recording(which)
        gain = names.LEVELS[number] / max(level(r), 1e-6)
        entry = [number, pack.copy(r), -1, 0, gain]
        for w in (which, fast):
            times, repeats = songs.beats(w) if w else ([], (0.0, 0.0))
            if w is fast and fast:
                entry[2] = pack.copy(songs.recording(fast))
            entry += [*repeats, len(pack.beats), len(times)]
            pack.beats += times
        pack.music.append(entry)
        print('sounds: music %#x %s: %s, %.1f s, x%.2f, %d beats%s' % (number, ds.music[number].name, which[0], r.count / r.rate, gain, entry[8], ', and a fast one' if fast else ''))

    for kept in (songs.read, game.voices, game.recordings):     # (the music's: the effects have others)
        kept.clear()

    a, loop = music_of_ds(ds, OVERWORLD)
    most = np.abs(a).max()
    gain = names.LEVELS[OVERWORLD] * most / .98 / math.sqrt((score.weighed(a, score.RATE) ** 2).mean() * 2)
    pack.music.append([DS_OVERWORLD, len(pack.recordings), -1, 0, gain, *(0.0, 0.0, 0, 0) * 2])
    pack.store(a / most, score.RATE, loop)
    print('sounds: the DS\'s %s, %.1f s, x%.2f' % (ds.music[OVERWORLD].name, a.shape[1] / score.RATE, gain))

    his = {id(ds.recordings[sample]) for slot in voice.SLOTS.values() for sample in slot}
    same = without = 0
    for (group, index), sound in ds.effects.items():
        short = sound.name[3:]
        others = names.CHOSEN.get(short) or [names.EFFECTS.get(short, short)]
        others = [(o,) if isinstance(o, str) else o for o in others if o]
        if not others or not all('SE_' + name in game.sounds for o in others for name in o):
            without += 1
            continue
        own = score.read(ds, sound, most=4)
        old = score.render(own, tail=MOST if ends(own) else 0, length=None if ends(own) else 4, even=False)
        aim = score.loudness(old)
        if not aim:
            continue
        kinds, flags = [], CHOSEN if len(others) > 1 else 0
        for o in others:
            for seed in range(VARIANTS):
                parts, by_chance = [], False
                for name in o:
                    other = game.sounds['SE_' + name]
                    a, loop, varies = play(game, other, rate, seed)
                    parts.append((a * other.volume / 127, loop))
                    by_chance |= varies
                a, loop = together(parts)
                if a.shape[1] and a.any():
                    kinds.append((a, loop))
                if not by_chance or flags:
                    break
        if not kinds or flags and len(kinds) != len(others):
            without += 1
            continue
        if not flags and rate == score.RATE and alike(old, kinds[0][0]) > .9 or \
                rate != score.RATE and alike(old, play(game, game.sounds['SE_' + others[0][0]], score.RATE, 0)[0]) > .9:
            same += 1
            continue
        gain = aim / max(np.mean([score.loudness(a, rate) for a, _ in kinds]), 1e-6)
        if any(id(n.voice.recording) in his for n in own.notes):
            flags |= OWN_VOICE
        # (all of them with the same factor, so that they stay as loud as each other)
        most = max(np.abs(a).max() for a, _ in kinds)
        pack.effects.append((group, index, len(pack.recordings), len(kinds), flags, gain * most / .98))
        for a, loop in kinds:
            pack.store(a / most, rate, loop)
    for i, tick in enumerate(TICKS):
        a = score.render(score.read(ds, ds.effects[tick]), tail=MOST, even=False)
        most = np.abs(a).max()
        pack.effects.append((DS_TICKS, i, len(pack.recordings), 1, 0, most / .98))
        pack.store(a / most, score.RATE, None)
        print('sounds: the DS\'s %s, %.1f s' % (ds.effects[tick].name, a.shape[1] / score.RATE))
    pack.write(out)
    print('sounds: %d pieces of music, %d effects (%d more are the DS\'s own there too, %d have no counterpart), %.0f MB' %
          (len(pack.music) - 1, len(pack.effects) - len(TICKS), same, without, pack.size / 1e6))


if __name__ == '__main__':
    if len(sys.argv) != 5 or sys.argv[2] not in ('--deluxe', '--wii'):
        sys.exit(__doc__)
    make(sys.argv[1], sys.argv[3], sys.argv[4], sys.argv[2] == '--wii')
