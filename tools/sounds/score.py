"""Plays the sequences of the three games (archives.py) into recordings. Their commands are the same on all three consoles, but for the order of the
bytes and a few that only the later ones have.

read(archive, sound) goes through the commands as the console does and gives a Score: the notes of all tracks with their recordings, how the
tracks' volume, side and pitch change, the marks for the game (variables 0 to 3, which enemies dance to) and where it repeats. render() mixes it."""
import math
import random

import numpy as np

RATE = 32000
SILENT = -90.4                                              # dB, where a note begins and is over
FOREVER = 1e12


# What a track has at its start: by command, or by a name for those that take effect otherwise.
START = {0xC0: 64, 0xC1: 127, 0xC3: 0, 0xC4: 0, 0xC5: 2, 0xC7: 1, 0xC8: 0, 0xC9: 60, 0xCA: 0, 0xCB: 16, 0xCC: 0, 0xCD: 1, 0xCE: 0, 0xCF: 0, 0xD0: -1,
         0xD1: -1, 0xD2: -1, 0xD3: -1, 0xD5: 127, 0xD8: 64, 0xDC: 64, 0xDD: 0, 0xE0: 0, 0xE3: 0, 0xB1: -1, 0xB3: 127}
SIGNED = {0xC3, 0xC4, 0xD0, 0xD1, 0xD2, 0xD3, 0xB1}
WORDS = {0xE0, 0xE1, 0xE3, 0xE4}                            # that take 16 bits
MATH = {0x80: lambda a, b: b, 0x81: lambda a, b: a + b, 0x82: lambda a, b: a - b, 0x83: lambda a, b: a * b, 0x84: lambda a, b: int(a / b) if b else a,
        0x85: lambda a, b: a << b if b >= 0 else a >> -b, 0x87: lambda a, b: a & b, 0x88: lambda a, b: a | b, 0x89: lambda a, b: a ^ b,
        0x8A: lambda a, b: a & ~b, 0x8B: lambda a, b: int(math.fmod(a, b)) if b else a}
TESTS = {0x90: lambda a, b: a == b, 0x91: lambda a, b: a >= b, 0x92: lambda a, b: a > b, 0x93: lambda a, b: a <= b, 0x94: lambda a, b: a < b, 0x95: lambda a, b: a != b}


class Note:
    """keys: (when, key, how hard, by how much it slides in semitones, how long that takes) each time it changes."""
    def __init__(self, track, when, voice, keys, shape):
        self.track, self.when, self.voice, self.keys, self.shape = track, when, voice, keys, shape
        self.until = FOREVER


class Track:
    def __init__(self, number, at, when):
        self.number, self.at, self.when, self.waits_for_note = number, at, when, False
        self.now = dict(START)
        self.program = 0
        self.stack, self.held, self.places = [], None, {}
        self.changes = {c: [(0.0, START[c])] for c in (0xC0, 0xC1, 0xC4, 0xC5, 0xCA, 0xCB, 0xCC, 0xCD, 0xD5, 0xDC, 0xDD, 0xD8)}
        self.moves = []                                     # (command, from when, until when, from, to)
        self.own = {}
        self.loop = None
        self.true = True


class Score:
    def __init__(self):
        self.notes, self.tracks, self.marks, self.loop, self.end, self.varies, self.unknown = [], [], [], None, 0.0, False, set()
        self.main = [(0.0, 127)]


def read(archive, sound, most=60.0, variables=None, seed=None, rounds=1):
    """most: seconds; what goes on for longer is cut there. variables: what the game has set, number: value (16 and up: for all sequences). rounds:
    how often what repeats is gone through."""
    data, start = archive.notes(sound)
    big, ds = archive.big, type(archive).__name__ == 'Ds'
    dice = random.Random(seed)
    score = Score()
    values = {**{i: -1 for i in range(32)}, **(variables or {})}
    tempo = [120.0]
    tick = lambda: 60.0 / (tempo[0] * base[0])
    base = [48]
    tracks = {0: Track(0, start, 0.0)}
    score.tracks = tracks
    most = most or FOREVER

    def step(t):
        """One command. False: the track is over."""
        d, p = data, t.at
        t.places.setdefault(p, t.when)
        condition = True
        if d[p] == 0xA2:
            p, condition = p + 1, t.true
        kind = None
        moving = None
        if d[p] in (0xA3, 0xA4, 0xA5) and not ds:           # (it gets there over a time)
            moving = d[p]
            p += 1
        if d[p] in (0xA0, 0xA1):
            kind = d[p]
            p += 1
        c = d[p]
        p += 1

        def small():
            nonlocal p
            p += 1
            return d[p - 1]

        def number(size, signed=False):
            nonlocal p
            p += size
            return int.from_bytes(d[p - size:p], 'big' if big else 'little', signed=signed)

        def long():
            nonlocal p
            v = 0
            while True:
                b = d[p]
                p += 1
                v = v << 7 | b & 127
                if b < 128:
                    return v

        def value(read_):
            """The command's last number: written there, by chance, or a variable's."""
            if kind == 0xA0:
                low, high = number(2, True), number(2, True)
                if low != high:
                    score.varies = True
                return (low + high) // 2 if seed is None else dice.randint(min(low, high), max(low, high))
            if kind == 0xA1:
                return get(small())
            return read_()

        def get(n):
            return t.own.get(n, -1) if n >= 32 else values.get(n, -1)

        if c < 0x80:
            hard = small()
            length = value(long)
            if condition:
                play(t, c, hard, length)
        elif c == 0x80:
            length = value(long)
            if condition:
                t.when += length * tick()
        elif c == 0x81:
            v = value(long)
            if condition:
                t.program = v & 0x7FFF
        elif c in (0x88, 0x93):
            n, to = small(), number(3)
            if condition and n not in tracks:
                tracks[n] = Track(n, to, t.when)
                fresh.append(tracks[n])
        elif c in (0x89, 0x94):
            to = number(3)
            if condition:
                if to in t.places and to <= p:
                    t.rounds = getattr(t, 'rounds', 0) + 1
                    if t.loop is None and t.when > t.places[to] + 1e-6:
                        t.loop = t.places[to], t.when
                    if t.rounds >= rounds or t.when >= most:
                        if t.held:
                            t.held.until = FOREVER
                        t.looped = True
                        return False
                t.at = to
                return True
        elif c in (0x8A, 0x95):
            to = number(3)
            if condition:
                t.stack.append(p)
                t.at = to
                return True
        elif c == 0xFD:
            if condition and t.stack:
                t.at = t.stack.pop()
                return True
        elif c == 0xFF:
            if condition:
                return False
        elif c == 0xFE:
            number(2)
        elif c == 0xD4:
            v = value(small)
            if condition:
                t.stack.append([p, v])
        elif c == 0xFC:
            if condition and t.stack and isinstance(t.stack[-1], list):
                top = t.stack[-1]
                if top[1] == 0:                             # for ever
                    if t.loop is None and t.when > t.places.get(top[0], t.when) + 1e-6:
                        t.loop = t.places[top[0]], t.when
                    t.rounds = getattr(t, 'rounds', 0) + 1
                    if t.rounds >= rounds or t.when >= most or t.when <= t.places.get(top[0], -1):
                        t.looped = True
                        return False
                    t.at = top[0]
                    return True
                top[1] -= 1
                if top[1] > 0:
                    t.at = top[0]
                    return True
                t.stack.pop()
        elif c == 0xF0 or ds and 0xB0 <= c <= 0xBD:
            what = small() if c == 0xF0 else {**{0xB0 + i: 0x80 + i for i in range(7)}, **{0xB8 + i: 0x90 + i for i in range(6)}}.get(c)
            if what is not None and 0xE0 <= what:           # a call of the game's
                number(2)
            elif what is not None and (0x80 <= what <= 0x8B or 0x90 <= what <= 0x95):
                n = small()
                v = value(lambda: number(2, True))
                if condition:
                    own = get(n)
                    if what in TESTS:
                        t.true = TESTS[what](own, v)
                    else:
                        if what == 0x86:
                            score.varies = True
                            v = 0 if seed is None else dice.randint(min(0, v), max(0, v))
                        else:
                            v = MATH[what](own, v)
                        (t.own if n >= 32 else values)[n] = v
                        if n < 4:
                            score.marks.append((t.when, n, v))
            else:
                score.unknown.add((c, what))
                value(small)
        elif 0xB0 <= c <= 0xDF or c in WORDS:
            v = value(lambda: number(2, True)) if c in WORDS else value(small)
            over = 0
            if moving == 0xA3:
                over = number(2, True)
            elif moving == 0xA4:
                low, high = number(2, True), number(2, True)
                over = (low + high) // 2 if seed is None else dice.randint(min(low, high), max(low, high))
            elif moving == 0xA5:
                over = get(small())
            if condition:
                setting(t, c, v, over)
        elif c in (0xFB, 0xFA):
            for k in (0xD0, 0xD1, 0xD2, 0xD3, 0xB1):
                t.now[k] = -1
        else:
            score.unknown.add((c, None))
            return False
        t.at = p
        return True

    def setting(t, c, v, over):
        if c == 0xB0 and not ds:
            base[0] = v or 48
        elif c == 0xE1:
            tempo[0] = max(float(v), 1.0)
        elif c == 0xC2:
            score.main.append((t.when, v))
        elif c in START:
            if c in SIGNED and v > 127:
                v -= 256
            if c == 0xC9:
                v += t.now[0xC3]
                t.now[0xCE] = 1
            before, t.now[c] = t.now[c], v
            if c in t.changes:
                if over > 0:
                    t.moves.append((c, t.when, t.when + over * tick(), before, v))
                t.changes[c].append((t.when + max(over, 0) * tick(), v))
            if c == 0xC8 and t.held:
                t.held.until = min(t.held.until, t.when)
                t.held = None
        elif c not in (0xB1, 0xB2, 0xB4, 0xB5, 0xB6, 0xC6, 0xD6, 0xD7, 0xD9, 0xDA, 0xDB, 0xDE, 0xDF, 0xE4):
            score.unknown.add((c, None))

    def play(t, key, hard, length):
        key = min(max(key + t.now[0xC3], 0), 127)
        voice = archive.voice(sound, t.program, key, hard)
        lasts = length * tick() if length > 0 else FOREVER
        slide = t.now[0xE3] / 64 + (t.now[0xC9] - key if t.now[0xCE] else 0)
        if t.now[0xCF] == 0:
            slides = lasts if lasts < FOREVER else 0
        else:
            slides = (int(t.now[0xCF] ** 2 * abs(slide)) >> 5) * (.005 if not ds else .0052)
        t.now[0xC9] = key
        if t.now[0xC8] and t.held:
            t.held.keys.append((t.when, key, hard, slide, slides))
            note = t.held
        elif voice is None:
            note = None
        else:
            shape = [own if own >= 0 else its for own, its in zip((t.now[0xD0], t.now[0xD1], t.now[0xD2], t.now[0xD3], t.now[0xB1]),
                                                               (voice.attack, voice.decay, voice.sustain, voice.release, voice.hold))]
            note = Note(t, t.when, voice, [(t.when, key, hard, slide, slides)], shape)
            score.notes.append(note)
            if t.now[0xC8]:
                t.held = note
            elif lasts < FOREVER and not voice.to_end:
                note.until = t.when + lasts
        if t.now[0xC7]:
            if lasts >= FOREVER:                            # until the note is over
                r = voice.recording if voice else None
                lasts = FOREVER if r is None or r.loop is not None else r.count / r.rate / pitch(voice, key - voice.key)
            t.when += lasts

    fresh = []
    running = [tracks[0]]
    count = 0
    while running:
        t = min(running, key=lambda t: (t.when, t.number))
        count += 1
        if t.when >= most or count > 200000 or not step(t):
            running.remove(t)
            score.end = max(score.end, min(t.when, most) if most < FOREVER or t.when < FOREVER else 0)
            if t.held and not getattr(t, 'looped', False):
                t.held.until = min(t.held.until, t.when)
        running += fresh
        fresh.clear()
    loops = [t.loop for t in tracks.values() if t.loop]
    if loops:
        score.loop = max(loops, key=lambda x: x[1] - x[0])
    score.marks.sort(key=lambda m: m[0])
    return score


def pitch(voice, semitones):
    return voice.pitch * 2.0 ** (semitones / 12)


# ---------------------------------------------------------------- how it sounds

# How fast a note gets loud, for each value from 109 on, in 256ths of the way that is left at each step of the DS's 5.2 ms.
QUICK = [0, 1, 5, 14, 26, 38, 51, 63, 73, 84, 92, 100, 109, 118, 123, 127, 132, 137, 143]


def fall(v):
    """dB a second."""
    if v >= 127:
        return FOREVER
    if v == 126:
        return 2400.0
    return (2 * v + 1) / 128 / 5 * 100 if v < 50 else 60.0 / (126 - v) / 5 * 100


def envelope(shape, times, off):
    """In dB, for times (seconds) since the note began; off: when it is let go."""
    attack, decay, sustain, release, hold = shape
    k = (QUICK[127 - attack] if attack >= 109 else 255 - attack) / 256
    if k <= 0:
        rise, out = 0.0, np.zeros(len(times))
    else:
        each = math.log(k) / .005                           # (the dB shrink to 0 by so much a second)
        rise = math.log(.1 / -SILENT) / each
        out = np.where(times < rise, SILENT * np.exp(each * np.minimum(times, rise)), 0.0)
    holds = (hold + 1) ** 2 / 4 / 1000 if hold > 0 else 0.0
    low = max(40 * math.log10(max(sustain, 1) / 127), -72.3) if sustain > 0 else -72.3
    rate = fall(decay)
    after = np.maximum(times - rise - holds, 0)
    down = np.where(after > 0, low, 0.0) if rate >= FOREVER else np.maximum(-rate * after, low)
    out = np.where(times < rise, out, down)
    if off < FOREVER:
        rate = fall(release)
        at = float(np.interp(off, times, out)) if len(times) else 0.0
        out = np.where(times < off, out, SILENT * 2 if rate >= FOREVER else at - rate * (times - off))
    return out


def curve(track, command, times):
    """What a track had set at these times."""
    changes = track.changes[command]
    if len(changes) == 1:
        return np.full(len(times), float(changes[0][1]))
    at, values = np.array([c[0] for c in changes]), np.array([c[1] for c in changes], float)
    out = values[np.maximum(np.searchsorted(at, times, 'right') - 1, 0)]
    for c, since, until, a, b in track.moves:
        if c == command and until > since:
            during = (times >= since) & (times < until)
            out[during] = a + (b - a) * (times[during] - since) / (until - since)
    return out


STEP = .001                                                 # seconds between the points of what changes


def render(score, length=None, rate=RATE, tail=2.0, even=True):
    """Two channels. length: seconds; without it until the last note is over (tail: at most so long after the last command). even: what goes from one
    side to the other stays as loud; the DS's gets quieter in the middle."""
    total = length if length is not None else score.end + tail
    out = np.zeros((2, int(total * rate) + 1))
    last = 0
    for note in score.notes:
        if note.when >= total:
            continue
        v, r = note.voice, note.voice.recording
        lasts = total - note.when
        times = np.arange(0, lasts + STEP, STEP)
        level = envelope(note.shape, times, note.until - note.when)
        gone = np.nonzero((times > min(note.until - note.when, 1e9)) & (level < SILENT + .1))[0]
        if len(gone):
            times, level = times[:gone[0] + 1], level[:gone[0] + 1]
        now = times + note.when
        t = note.track
        # how high
        keys = np.zeros(len(times))
        loud = np.zeros(len(times))
        for i, (when, key, hard, slide, slides) in enumerate(note.keys):
            here = now >= when - 1e-9
            keys[here] = key - v.key
            if slide and slides > 0:
                part = here & (now < when + slides)
                keys[part] += slide * (1 - (now[part] - when) / slides)
            loud[here] = (hard / 127) ** 2
        bend = curve(t, 0xC4, now)
        if bend.any():
            bend = np.where(bend > 127, bend - 256, bend)
            keys += bend / 128 * curve(t, 0xC5, now)
        depth = curve(t, 0xCA, now)
        wave = None
        if depth.any():
            speed = curve(t, 0xCB, now) * .390625
            delay = t.now[0xE0] * .005
            turns = np.cumsum(np.where(times >= delay, speed, 0)) * STEP
            wave = np.sin(2 * np.pi * turns) * depth / 128 * curve(t, 0xCD, now)
            kinds = curve(t, 0xCC, now)
            keys += np.where(kinds == 0, wave, 0)
            level = level + np.where(kinds == 1, wave * 6, 0)
        # how loud, and from where
        loud = loud * 10 ** (level / 20) * (curve(t, 0xC1, now) / 127) ** 2 * (curve(t, 0xD5, now) / 127) ** 2 * v.volume / 127
        mains = score.main
        if len(mains) > 1:
            at = np.array([m[0] for m in mains])
            loud *= (np.array([m[1] for m in mains], float)[np.maximum(np.searchsorted(at, now, 'right') - 1, 0)] / 127) ** 2
        loud *= curve(t, 0xDD, now) == 0
        side = np.clip((curve(t, 0xC0, now) - 64 + curve(t, 0xDC, now) - 64 + v.pan - 64) / 63, -1, 1)
        if wave is not None:
            side = np.clip(side + np.where(kinds == 2, wave, 0), -1, 1)
        # the recording's samples at the times of the new ones
        n = min(int((times[-1] if len(times) else 0) * rate) + 1, out.shape[1] - int(note.when * rate))
        if n <= 0:
            continue
        samples = np.arange(n) / rate
        speed = pitch(v, keys) * r.rate
        if np.ptp(speed) < 1e-9:
            place = samples * speed[0]
        else:
            place = np.interp(samples, times, np.concatenate([[0], np.cumsum((speed[1:] + speed[:-1]) / 2) * STEP]))
        if r.loop is not None and r.count > r.loop:
            over = place >= r.count
            place[over] = r.loop + (place[over] - r.loop) % (r.count - r.loop)
        else:
            n = int(np.searchsorted(place, r.count))
            if n == 0:
                continue
            place, samples = place[:n], samples[:n]
        loud, side = np.interp(samples, times, loud), np.interp(samples, times, side)
        channels = [pick(a, place, r.loop, speed.max() / rate) for a in r.pcm()[:2]]
        at = int(note.when * rate)
        last = max(last, at + n)
        if len(channels) == 1:                              # one channel: as loud in the middle as at the sides
            a = channels[0] * loud
            left, right = (1 - side) / 2, (1 + side) / 2
            out[0, at:at + n] += a * (np.sqrt(left) if even else left)
            out[1, at:at + n] += a * (np.sqrt(right) if even else right)
        else:                                               # two: the farther one gets quieter
            out[0, at:at + n] += channels[0] * loud * np.minimum(1 - side, 1)
            out[1, at:at + n] += channels[1] * loud * np.minimum(1 + side, 1)
    return out if length is not None else out[:, :last]


def pick(a, place, loop, fast):
    """The samples of a at these places, smoothly between them."""
    if fast > 1.02:                                         # what would be too high for the new rate goes first
        a = lower(a, fast)
    whole = place.astype('i8')
    f = place - whole
    n = len(a)
    if not f.any():
        return a[np.minimum(whole, n - 1)].astype(float)
    after = lambda k: np.minimum(whole + k, n - 1) if loop is None else np.where(whole + k < n, whole + k, np.minimum(loop + (whole + k - n), n - 1))
    p0, p1, p2, p3 = a[np.maximum(whole - 1, 0)], a[np.minimum(whole, n - 1)], a[after(1)], a[after(2)]
    return p1 + .5 * f * (p2 - p0 + f * (2 * p0 - 5 * p1 + 4 * p2 - p3 + f * (3 * (p1 - p2) + p3 - p0)))


def lower(a, fast):
    n = len(a)
    size = 1 << int(np.ceil(np.log2(n + 512)))
    f = np.fft.rfft(a, size)
    f[int(len(f) / fast):] = 0
    return np.fft.irfft(f, size)[:n]


def weighed(a, rate):
    """As ears do: what is very low or very high counts less."""
    n = a.shape[1]
    size = 1 << int(np.ceil(np.log2(max(n, 2))))
    f = np.maximum(np.fft.rfftfreq(size, 1 / rate), 1)
    weight = 12194.0 ** 2 * f ** 4 / ((f ** 2 + 20.6 ** 2) * np.sqrt((f ** 2 + 107.7 ** 2) * (f ** 2 + 737.9 ** 2)) * (f ** 2 + 12194.0 ** 2)) * 1.2589
    return np.fft.irfft(np.fft.rfft(a, size) * weight, size)[:, :n]


def loudness(a, rate=RATE):
    """Of its loudest fifth of a second, of both channels together."""
    if not a.shape[1] or not a.any():
        return 0.0
    power = np.concatenate([[0], np.cumsum((weighed(a, rate) ** 2).sum(0))])
    k = min(int(rate / 5), a.shape[1])
    return float(np.sqrt(max((power[k:] - power[:-k]).max(), 0) / int(rate / 5)))
