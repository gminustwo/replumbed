"""Final Fantasy VII's music (PlayStation) played into a recording, from the player's own disc: sequences of notes (AKAO) for the
instruments of SOUND/INSTR.ALL, which SOUND/INSTR.DAT lists, as the game's program has the console's sound chip play them."""
import struct

import numpy as np

RATE = 44100
LENGTHS = (192, 96, 48, 24, 12, 6, 3, 32, 16, 8, 4)     # of notes, in ticks
STEPS = 33868800 / 8 / 0x43D1                           # how often a second the program sees to its music
TIMER = STEPS / 65536                                   # ticks a second for each 1 of the tempo
GATE = 2                                                # ticks that a note is let go of before its end
WAVE = 39                                               # steps of one wave of the vibrato, the only kind that this plays (6)
FILTERS = ((0, 0), (60, 0), (115, -52), (98, -55), (122, -60))
# How many bytes follow a command. (0x9A to 0xFF; those that aren't here are none of this game's music.)
FOLLOW = {**dict.fromkeys((0xA0, 0xA6, 0xA7, 0xB3, 0xB6, 0xBA, 0xBE, *range(0xC2, 0xC9), 0xCA, 0xCC, 0xCD, 0xD0, 0xD1, 0xDB, 0xED), 0),
          **dict.fromkeys((0xA1, 0xA2, 0xA3, 0xA5, 0xA8, 0xAA, 0xAD, 0xAE, 0xAF, 0xB1, 0xB2, 0xB5, 0xB7, 0xB9, 0xBB, 0xBD, 0xBF, 0xC0, 0xC1, 0xC9, 0xD8, 0xD9,
                           0xDC, 0xF2), 1),
          **dict.fromkeys((0xA9, 0xAB, 0xB0, 0xBC, 0xE8, 0xEA, 0xEC, 0xEE, 0xFD, 0xFE), 2), **dict.fromkeys((0xB4, 0xB8, 0xE9, 0xEB, 0xF0, 0xF1), 3)}
# Those that would be heard and that this doesn't play.
OTHERS = 0xA2, 0xB8, 0xB9, 0xBC, 0xBD, 0xC4, 0xC6, 0xD8, 0xD9, 0xDC, 0xE9, 0xEB
# The chip's echo: its "studio, medium" room, which this music asks for (its number for it is 3).
ROOMS = {3: (0x00B1, 0x007F, 0x70F0, 0x4FA8, 0xBCE0, 0x4510, 0xBEF0, 0xB4C0, 0x5280, 0x4EC0, 0x0904, 0x076B, 0x0824, 0x065F, 0x07A2, 0x0616, 0x076C, 0x05ED,
             0x05EC, 0x042E, 0x050F, 0x0305, 0x0462, 0x02B7, 0x042F, 0x0265, 0x0264, 0x01B2, 0x0100, 0x0080, 0x8000, 0x8000)}


class Instrument:
    def __init__(self, listed, samples, number):
        e = listed[64 * number:64 * number + 64]
        start, loop = struct.unpack_from('<2I', e)
        self.shape = list(e[8:16])                      # attack, decay, sustain (level, rate), release; how the attack, sustain and release go
        self.pitches = struct.unpack_from('<12I', e, 16)
        # (The file says first where the chip's memory has its samples, and how long they are.)
        out, p, a, b, more = [], 16 + start - struct.unpack_from('<I', samples)[0], 0.0, 0.0, True
        while more:
            how, flags = samples[p], samples[p + 1]
            k, m = FILTERS[min(how >> 4, 4)]
            for i in range(28):
                n = samples[p + 2 + i // 2] >> (i & 1) * 4 & 15
                v = (n - 16 if n > 7 else n) * (1 << max(12 - (how & 15), 0)) + (a * k + b * m) / 64
                a, b = min(max(v, -32768), 32767), a
                out.append(a)
            p, more = p + 16, not flags & 1
        self.loop = (loop - start) // 16 * 28 if flags & 2 else None
        self.data = np.array(out) / 32768

    def at(self, place):
        """What the sample has at these places, between two as smooth as the chip makes it."""
        whole = np.floor(place).astype(int)
        t, out = place - whole, 0
        for i, w in enumerate(((1 - t) ** 3, 3 * t ** 3 - 6 * t * t + 4, -3 * t ** 3 + 3 * t * t + 3 * t + 1, t ** 3)):
            k, n = whole + i - 1, len(self.data)
            if self.loop is None:
                v = np.where((k >= 0) & (k < n), self.data[np.clip(k, 0, n - 1)], 0)
            else:
                v = np.where(k < 0, 0, self.data[np.where(k < n, np.maximum(k, 0), self.loop + (k - self.loop) % (n - self.loop))])
            out = out + w * v
        return out / 6


def slope(level, rate, up, curved, most, aim):
    """How the chip's envelope goes from level to aim, for at most so many samples."""
    out, shift = [], rate >> 2
    while len(out) < most and (level < aim if up else level > aim):
        step, wait = (7 - (rate & 3) if up else -8 + (rate & 3)) << max(0, 11 - shift), 1 << max(0, shift - 11)
        if curved and up and level > 0x6000:
            wait *= 4
        if curved and not up:
            step = min(step * level >> 15, -1)
        if wait > most:
            break
        out += [level] * wait
        level = min(max(level + step, 0), 0x7FFF)
    return out[:most], level


def envelope(shape, held, whole):
    attack, decay, stays, rate, release, a, s, r = shape
    out, level = slope(0, attack, True, a == 5, held, 0x7FFF)
    part, level = slope(level, decay << 2, False, True, held - len(out), min((stays + 1) * 0x800, 0x7FFF))
    out += part
    part, level = slope(level, rate, s in (1, 5), s in (5, 7), held - len(out), 0x7FFF if s in (1, 5) else 0)
    out += part
    out += [level] * (held - len(out))
    part, _ = slope(level, release << 2, False, r == 7, whole - held, 0)
    out += part
    return np.array(out + [0] * (whole - len(out))) / 0x7FFF


class Voice:
    """One key: from when to when it is held, and its notes: (when, key) with no new start between them."""
    def __init__(self, track, tick, key):
        self.tick, self.notes, self.end = tick, [(tick, key)], tick
        self.instrument, self.shape, self.echo, self.sway = track['instrument'], track['shape'], track['echo'], track['sway']
        self.gain = self.pan = None                     # (a drum's own)


def read(d, until):
    """A sequence's tracks up to a tick: each one's voices, how loud all of it is, how loud it is then, and where between left and right
    (for line). And its tempo, which echo it has, and how much of it."""
    if d[:4] != b'AKAO':
        raise ValueError('this is not a piece of its music')
    room, tempo, depth, tracks = struct.unpack_from('<H', d, 8)[0], 0x6000, 0, []
    for i in range(bin(struct.unpack_from('<I', d, 16)[0]).count('1')):
        p = 0x14 + 2 * i
        p += 2 + struct.unpack_from('<H', d, p)[0]
        t = dict(instrument=0, shape={}, echo=False, sway=None)
        voices, whole, loud, pans, loops, tick, octave, moved = [], [(0, 127, 0)], [(0, 127, 0)], [(0, 64, 0)], [], 0, 4, 0
        slur, full, drums, now, joined = False, False, None, None, False    # (joined: the next note goes on from this one)
        while tick < until:
            o, p = d[p], p + 1
            if o < 0x9A:
                n = LENGTHS[o % 11]
                if o < 0x84 and drums is not None:
                    which, key, much, pan = struct.unpack_from('<BBHB', d, drums + 5 * (o // 11))
                    now = Voice({**t, 'instrument': which}, tick, key)
                    now.gain, now.pan = much / 128, pan
                    voices.append(now)
                elif o < 0x84:
                    key = octave * 12 + o // 11 + moved
                    if now is not None and joined:
                        now.notes.append((tick, key))
                    else:
                        now = Voice(t, tick, key)
                        voices.append(now)
                tick += n
                if o >= 0x8F:                           # (a rest ends these too)
                    slur = full = False
                    if now is not None:
                        now.end = min(now.end, tick - n - GATE)
                    now = None
                elif now is not None:
                    now.end = tick if slur or full else tick - GATE
                joined = slur
                continue
            if o not in FOLLOW or o in OTHERS:
                raise ValueError('this music has something that is not known here (%#x)' % o)
            a, p = d[p:p + FOLLOW[o]], p + FOLLOW[o]
            word = struct.unpack_from('<h', a, len(a) - 2)[0] if len(a) > 1 else 0
            if o == 0xA0:
                break
            elif o in (0xA1, 0xF2):
                t['instrument'], t['shape'], drums = a[0], {}, None
            elif o == 0xA3:
                whole.append((tick, a[0], 0))
            elif o == 0xA5:
                octave = a[0]
            elif o in (0xA6, 0xA7):
                octave += 1 if o == 0xA6 else -1
            elif o in (0xA8, 0xA9):
                loud.append((tick, a[-1], a[0] if o == 0xA9 else 0))
            elif o in (0xAA, 0xAB):
                pans.append((tick, a[-1], a[0] if o == 0xAB else 0))
            elif o in (0xAD, 0xAE, 0xAF, 0xB1, 0xB2, 0xB7, 0xBB, 0xBF):
                t['shape'] = {**t['shape'], {0xAD: 0, 0xAE: 1, 0xAF: 2, 0xB1: 3, 0xB2: 4, 0xB7: 5, 0xBB: 6, 0xBF: 7}[o]: a[0]}
            elif o == 0xB0:
                t['shape'] = {**t['shape'], 1: a[0], 2: a[1]}
            elif o == 0xB3:
                t['shape'] = {}
            elif o == 0xB4:
                if a[2] != 6:
                    raise ValueError('this music has another vibrato than is known here (%d)' % a[2])
                t['sway'] = a[0], a[1] or 256, 0        # after how many ticks, steps for each of the wave's, how far
            elif o == 0xB5 and t['sway']:
                t['sway'] = *t['sway'][:2], (a[0] & 127) / 128 * (1 if a[0] & 128 else 15 / 256)
            elif o == 0xB6:
                t['sway'] = None
            elif o in (0xC0, 0xC1):
                moved = (moved if o == 0xC1 else 0) + (a[0] ^ 128) - 128
            elif o in (0xC2, 0xC3):
                t['echo'] = o == 0xC2
            elif o == 0xC8:
                loops.append([p, 1])
            elif o in (0xC9, 0xCA):
                if o == 0xCA or loops[-1][1] < a[0]:
                    loops[-1][1] += 1
                    p = loops[-1][0]
                else:
                    loops.pop()
            elif o in (0xF0, 0xF1):
                if loops[-1][1] == a[0]:
                    p += word
                    if o == 0xF1:
                        loops.pop()
            elif o in (0xCC, 0xD0):
                slur, full = o == 0xCC, o == 0xD0
            elif o in (0xCD, 0xD1):                     # (that is so for the note before it already)
                if now is not None and (slur or full):
                    now.end = tick - GATE
                slur = full = joined = False
            elif o == 0xE8:
                tempo = word & 0xFFFF
            elif o == 0xEA:
                depth = word
            elif o == 0xEC:
                drums = p + word
            elif o == 0xED:
                drums = None
            elif o == 0xEE:
                p += word
        tracks.append((voices, whole, loud, pans))
    return tracks, tempo, room, depth


def sway(v, t, ticks):
    """How much higher its vibrato has a voice at these ticks: it starts anew with each note, and gets stronger over four waves."""
    out = np.zeros(len(t))
    if not v.sway or not v.sway[2]:
        return out
    wait, each, far = v.sway
    starts = [x for x, _ in v.notes]
    for start, end in zip(starts, starts[1:] + [np.inf]):
        mine = (t >= start + wait) & (t < end)
        step = np.floor((t[mine] - start - wait) / ticks * STEPS / each)
        w = np.sin(2 * np.pi * (step % WAVE) / WAVE) * np.minimum(step // WAVE + 1, 4) / 4
        out[mine] = far * np.where(w > 0, w, w / 2)     # (twice as far up as down)
    return out


def line(points, ticks):
    """Its value at each of these ticks: points: (tick, value, over how many ticks it gets there)."""
    x, y = [0.0], [float(points[0][1])]
    for tick, value, over in points[1:]:
        before = np.interp(tick, x, y)
        while x and x[-1] >= tick:
            x.pop(), y.pop()
        x += [tick, tick + max(over, 1e-3)]
        y += [before, value]
    return np.interp(ticks, x, y)


def echo(a, room, depth):
    """The chip's echo of what it is given (2 x samples), at half its rate as there."""
    r = ROOMS[room]
    near, far = r[0] * 4, r[1] * 4
    keep, c1, c2, c3, c4, wall, pass1, pass2 = ((x ^ 0x8000) / 32768 - 1 for x in r[2:10])
    at = [x * 4 for x in r[10:30]]
    into = [(x ^ 0x8000) / 32768 - 1 for x in r[30:32]]
    n = a.shape[1] // 2
    given = [list((a[side, :2 * n:2] + a[side, 1:2 * n:2]) / 2 * into[side]) for side in (0, 1)]
    size = max(at) + 1
    room, out = [0.0] * size, [[], []]
    for i in range(n):
        for side in (0, 1):
            x = given[side][i]
            # (what comes back from its own wall, and from the other side's)
            for to, back in ((at[side], at[6 + side]), (at[8 + side], at[14 + (1 - side)])):
                old = room[(i + to - 1) % size]
                room[(i + to) % size] = (x + room[(i + back) % size] * wall - old) * keep + old
            y = c1 * room[(i + at[2 + side]) % size] + c2 * room[(i + at[4 + side]) % size] + c3 * room[(i + at[10 + side]) % size] + \
                c4 * room[(i + at[12 + side]) % size]
            for to, back, much in ((at[16 + side], near, pass1), (at[18 + side], far, pass2)):
                old = room[(i + to - back) % size]
                y -= much * old
                room[(i + to) % size] = y
                y = y * much + old
            out[side].append(y * depth / 32768)
    x = np.arange(a.shape[1]) / 2
    return np.array([np.interp(x, np.arange(n), o) for o in out])


def play(d, listed, samples, seconds, fades):
    """A sequence as (2 x samples, its rate), at most 1: so long, and softer in the last seconds."""
    tempo = read(d, 1)[1]
    ticks = tempo * TIMER                               # a second
    tracks, _, room, depth = read(d, int(seconds * ticks) + 1)
    n, instruments = int(seconds * RATE), {}
    dry, wet = np.zeros((2, n)), np.zeros((2, n))
    for voices, whole, loud, pans in tracks:
        for v in voices:
            if v.instrument not in instruments:
                instruments[v.instrument] = Instrument(listed, samples, v.instrument)
            sound = instruments[v.instrument]
            first, last = round(v.tick / ticks * RATE), round(v.end / ticks * RATE)
            shape = [v.shape.get(i, x) for i, x in enumerate(sound.shape)]
            level = envelope(shape, last - first, last - first + RATE)
            level = level[:min(np.nonzero(level)[0][-1] + 1, n - first)] if level.any() and first < n else level[:0]
            if not len(level):
                continue
            t = (first + np.arange(len(level))) / RATE * ticks
            keys = np.array([k for _, k in v.notes])[np.searchsorted([x for x, _ in v.notes], t + 1e-6, 'right') - 1]
            speed = np.array(sound.pitches)[keys % 12] * 2.0 ** (keys // 12 - 6) / 4096 * (1 + sway(v, t, ticks))
            a = sound.at(np.concatenate([[0], np.cumsum(speed)[:-1]])) * level
            when = np.arange(int(t[0]), t[-1] + 2)
            a = a * np.interp(t, when, line(whole, when)) * (np.interp(t, when, line(loud, when)) if v.gain is None else v.gain) / 128 ** 2
            side = ((np.interp(t, when, line(pans, when)) if v.pan is None else v.pan) + .5) / 128
            a = np.stack([a * (1 - side), a * side])
            dry[:, first:first + len(level)] += a
            if v.echo:
                wet[:, first:first + len(level)] += a
    out = dry + echo(wet, room, depth)
    fade = int(fades * RATE)
    out[:, n - fade:] *= np.linspace(1, 0, fade)
    return out * .98 / np.abs(out).max(), RATE
