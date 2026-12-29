"""The sound archives of the three games: New Super Mario Bros. for the DS (SDAT), New Super Mario Bros. Wii (.brsar with its .brstm files) and
New Super Mario Bros. U Deluxe (.bfsar).

All three are of the same family. A sound has a name and is a sequence (notes for up to 16 tracks: score.py), a wave sound (one recording) or a
stream (a long recording in a file of its own). A bank says which recording an instrument has for a note."""
import mmap
import os
import struct
import sys

import numpy as np

sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'characters'))
import voice  # noqa: E402  (the DS's ADPCM)
if not getattr(sys, 'frozen', False):
    sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'models'))
import wiiu  # noqa: E402

SEQUENCE, STREAM, WAVE = 'sequence', 'stream', 'wave'


class Dsp:
    """Recordings as both newer consoles have them: 14 samples in 8 bytes. data: a channel's frames, coefs: its 16 numbers. It can be copied as it
    is, or decoded."""
    def __init__(self, data, coefs, count):
        self.data, self.coefs, self.count = data, tuple(coefs), count

    def pcm(self):
        return decode_dsp([self])[0]


def decode_dsp(channels):
    """Several at once, which numpy likes better: every sample needs the two before it."""
    out = [np.zeros(c.count, 'f4') for c in channels]
    frames = [(c.count + 13) // 14 for c in channels]
    most = max(frames, default=0)
    if not most:
        return out
    # A whole recording is one long chain. The frames are gone through in order, all channels side by side.
    n = len(channels)
    d = np.zeros((n, most, 8), 'u1')
    for i, c in enumerate(channels):
        a = np.frombuffer(c.data, 'u1', min(len(c.data), frames[i] * 8))
        d[i].reshape(-1)[:len(a)] = a
    head = d[:, :, 0]
    nibbles = np.empty((n, most, 14), 'i4')
    nibbles[:, :, 0::2], nibbles[:, :, 1::2] = d[:, :, 1:] >> 4, d[:, :, 1:] & 15
    nibbles[nibbles > 7] -= 16
    scaled = (nibbles << (head & 15).astype('i4')[:, :, None]) << 11
    table = np.array([c.coefs for c in channels], 'i4').reshape(n, 8, 2)
    which = np.minimum(head >> 4, 7)
    pick = np.arange(n)
    if n == 1:                                              # (plain numbers are faster for one)
        res, y1, y2 = [], 0, 0
        put = res.append
        for frame, w in zip(scaled[0].tolist(), which[0].tolist()):
            c1, c2 = table[0, w].tolist()
            for s in frame:
                v = (s + 1024 + c1 * y1 + c2 * y2) >> 11
                v = -32768 if v < -32768 else 32767 if v > 32767 else v
                y2, y1 = y1, v
                put(v)
        out[0][:] = np.array(res[:channels[0].count], 'f4') / 32768
        return out
    done = np.empty((most * 14, n), 'i4')
    y1 = y2 = np.zeros(n, 'i8')
    first, second = (table[pick[:, None], which, k].T.astype('i8') for k in (0, 1))
    scaled = np.moveaxis(scaled, 0, 2).reshape(most, 14, n).astype('i8') + 1024
    for f in range(most):
        c1, c2, now = first[f], second[f], scaled[f]
        for k in range(14):
            v = (now[k] + c1 * y1 + c2 * y2) >> 11
            np.minimum(np.maximum(v, -32768, out=v), 32767, out=v)
            y2, y1 = y1, v
            done[f * 14 + k] = v
    for i, c in enumerate(channels):
        out[i][:] = done[:c.count, i] / 32768.0
    return out


class Recording:
    """channels: Dsp or numpy arrays of -1 to 1. loop: the sample it goes back to at its end, or None."""
    def __init__(self, rate, loop, channels, count):
        self.rate, self.loop, self.channels, self.count = rate, loop, channels, count
        self.decoded = None

    def pcm(self):
        if self.decoded is None:
            self.decoded = [c.pcm() if isinstance(c, Dsp) else c for c in self.channels]
        return self.decoded


class Voice:
    """What a bank has for a note, or a wave sound's one note."""
    def __init__(self, recording, key=60, volume=127, pan=64, pitch=1.0, attack=127, decay=127, sustain=127, hold=0, release=127, to_end=False):
        self.recording, self.key, self.volume, self.pan, self.pitch = recording, key, volume, pan, pitch
        self.attack, self.decay, self.sustain, self.hold, self.release, self.to_end = attack, decay, sustain, hold, release, to_end


class Sound:
    def __init__(self, name, kind, volume, **more):
        self.name, self.kind, self.volume = name, kind, volume
        self.__dict__.update(more)


class Lazy(dict):
    def __init__(self, make):
        self.make = make

    def __missing__(self, key):
        self[key] = v = self.make(*key) if isinstance(key, tuple) else self.make(key)
        return v


def nibbles_to_samples(n):
    return n // 16 * 14 + max(n % 16 - 2, 0)


# ---------------------------------------------------------------- the Wii's

class Wii:
    big = True

    def __init__(self, folder):
        self.folder = os.path.join(folder, 'Sound')
        with open(os.path.join(self.folder, 'wii_mj2d_sound.brsar'), 'rb') as f:
            self.d = d = f.read()
        if d[:4] != b'RSAR':
            raise ValueError('the Wii game has other sounds than expected')
        symb, _, info, _ = struct.unpack_from('>4I', d, 16)
        self.base = info + 8
        names = symb + 8 + self.u32(symb + 8)
        self.names = [self.text(symb + 8 + self.u32(names + 4 + 4 * i)) for i in range(self.u32(names))]
        self.places, self.banks_at, _, self.files, self.groups = (self.table(self.ref(self.base + 8 * i)) for i in range(5))
        self.voices, self.recordings = Lazy(self._voice), Lazy(self._recording)
        self.sounds = {}
        for o in self.places:
            name, file, _, _, _, volume, _, kind = struct.unpack_from('>IIIIIBBB', d, o)
            detail = self.ref(o + 24)
            if name >= len(self.names) or kind not in (1, 2, 3):
                continue
            s = Sound(self.names[name], {1: SEQUENCE, 2: STREAM, 3: WAVE}[kind], volume, file=file)
            if kind == 1:
                s.start, s.bank, s.tracks = struct.unpack_from('>3I', d, detail)
            elif kind == 3:
                s.index, = struct.unpack_from('>I', d, detail)
            self.sounds[s.name] = s

    def u32(self, o):
        return struct.unpack_from('>I', self.d, o)[0]

    def text(self, o):
        return self.d[o:self.d.index(b'\0', o)].decode('latin1')

    def ref(self, o):
        return self.base + self.u32(o + 4)

    def table(self, o):
        return [self.ref(o + 4 + 8 * i) for i in range(self.u32(o))]

    def file(self, number):
        """Where a file is, and where its recordings are."""
        group, item = struct.unpack_from('>II', self.d, self.ref(self.ref(self.files[number] + 0x14) + 4))
        g = self.groups[group]
        offset, _, waves = struct.unpack_from('>3I', self.d, g + 0x10)
        i = struct.unpack_from('>4I', self.d, self.ref(self.ref(g + 0x20) + 4 + 8 * item))
        return offset + i[1], waves + i[3]

    def notes(self, sound):
        """A sequence's commands, and where they begin."""
        at, _ = self.file(sound.file)
        data = at + self.u32(at + 16)
        begin = data + self.u32(data + 8)
        return memoryview(self.d)[begin:at + self.u32(at + 8)], sound.start

    def _voice(self, bank, program, key, _velocity):
        at, waves = self.file(self.u32(self.banks_at[bank] + 4))
        base = at + self.u32(at + 16) + 8
        if program >= self.u32(base):
            return None
        o = base + 4 + 8 * program
        for _ in range(3):                                  # the instrument, by the note, by how hard it is played
            kind, at = self.d[o + 1], base + self.u32(o + 4)
            if kind == 1:
                break
            value = key
            if kind == 2:
                n = self.d[at]
                k = next((k for k in range(n) if value <= self.d[at + 1 + k]), None)
                if k is None:
                    return None
                o = at + (1 + n + 3) // 4 * 4 + 8 * k
            elif kind == 3:
                low, high = self.d[at], self.d[at + 1]
                if not low <= value <= high:
                    return None
                o = at + 4 + 8 * (value - low)
            else:
                return None
            key = _velocity
        else:
            return None
        d = self.d
        wave = self.u32(at)
        attack, decay, sustain, release, hold, _, off = struct.unpack_from('7B', d, at + 4)
        own, volume, pan = d[at + 12], d[at + 13], d[at + 14]
        pitch, = struct.unpack_from('>f', d, at + 16)
        return Voice(self.recordings[waves, wave], own, volume, pan, pitch, attack, decay, sustain, hold, release, off == 1)

    def voice(self, sound, program, key, velocity):
        return self.voices[sound.bank, program, key, velocity]

    def _recording(self, archive, number):
        d, u = self.d, self.u32
        if d[archive:archive + 4] != b'RWAR':
            raise ValueError('the Wii game has other recordings than expected')
        table, data = archive + u(archive + 16) + 8, archive + u(archive + 24)
        w = data + u(table + 4 + 12 * number + 4)
        info, block = w + u(w + 16) + 8, w + u(w + 24) + 8
        codec, loops, channels, high, rate, _, first, last, places, _ = struct.unpack_from('>4BHHIIII', d, info)
        rate += high << 16
        out = []
        for c in range(channels):
            i = info + u(info + places + 4 * c)
            start, adpcm = block + u(i), info + u(i + 4)
            if codec == 2:
                count = nibbles_to_samples(last)
                out.append(Dsp(d[start:start + (count + 13) // 14 * 8], struct.unpack_from('>16h', d, adpcm), count))
            else:
                count = last
                out.append(np.frombuffer(d, 'i1' if codec == 0 else '>i2', count, start).astype('f4') / (128 if codec == 0 else 32768))
        return Recording(rate, (nibbles_to_samples(first) if codec == 2 else first) if loops else None, out, count)

    def stream(self, sound):
        """A stream's recording: two channels for each of its parts."""
        name = self.text(self.ref(self.files[sound.file] + 0xC))
        with open(os.path.join(self.folder, *name.split('/')), 'rb') as f:
            d = f.read()
        if d[:4] != b'RSTM':
            raise ValueError('%s is another kind of file than expected' % name)
        u = lambda o: struct.unpack_from('>I', d, o)[0]
        head = u(16) + 8
        info, table = head + u(head + 4), head + u(head + 20)
        codec, loops, channels, _, rate, _, first, count, start, blocks, size, _, last, _, padded = struct.unpack_from('>4BHH8II', d, info)[:15]
        if codec != 2:
            raise ValueError('%s has another kind of sound than expected' % name)
        out = []
        for c in range(channels):
            coefs = struct.unpack_from('>16h', d, head + u(head + u(table + 4 + 8 * c + 4) + 4))
            parts = [d[start + b * size * channels + c * size:][:size] for b in range(blocks - 1)]
            at = start + (blocks - 1) * size * channels + c * padded
            out.append(Dsp(b''.join(parts) + d[at:at + last], coefs, count))
        return Recording(rate, first if loops else None, out, count)


# ---------------------------------------------------------------- the Switch's

class Switch:
    big, order = False, '<'

    def __init__(self, folder):
        d = self.d = self.opened(folder)
        if d[:4] != b'FSAR':
            raise ValueError('the game has other sounds than expected')
        blocks = self.blocks(0)
        text = blocks[0x2000] + 8
        text += self.ref(text)[1]
        self.names = []
        for i in range(self.u32(text)):
            _, o, size = self.unpack_from('HxxII', d, text + 4 + 12 * i)
            self.names.append(d[text + o:text + o + size].rstrip(b'\0').decode())
        info, self.data = blocks[0x2001] + 8, blocks[0x2002] + 8
        tables = [self.table(info + self.ref(info + 8 * i)[1]) for i in range(7)]
        self.banks_at, self.wave_archives, self.files = tables[2], tables[3], tables[6]
        self.voices, self.recordings = Lazy(self._voice), Lazy(self._recording)
        self.sounds = {}
        for o in tables[0]:
            file, _, volume = self.unpack_from('IIB', d, o)
            kind, detail = self.ref(o + 12)
            flags, name = self.unpack_from('II', d, o + 20)
            if not flags & 1:
                continue
            detail += o
            s = Sound(self.names[name], {0x2201: STREAM, 0x2202: WAVE, 0x2203: SEQUENCE}[kind], volume, file=file)
            if s.kind == SEQUENCE:
                s.banks = [b & 0xFFFFFF for b in self.numbers(detail + self.ref(detail)[1])]
                s.tracks, more = self.unpack_from('II', d, detail + 8)
                s.start = self.u32(detail + 16) if more & 1 else 0
            elif s.kind == WAVE:
                s.index = self.u32(detail)
            self.sounds[s.name] = s

    def opened(self, folder):
        self.f = open(os.path.join(folder, 'Sound', 'Sound.bfsar'), 'rb')
        return mmap.mmap(self.f.fileno(), 0, access=mmap.ACCESS_READ)

    def unpack_from(self, form, d, o):
        return struct.unpack_from(self.order + form, d, o)

    def u32(self, o):
        return self.unpack_from('I', self.d, o)[0]

    def ref(self, o):
        return self.unpack_from('HxxI', self.d, o)

    def table(self, o):
        return [o + self.ref(o + 4 + 8 * i)[1] for i in range(self.u32(o))]

    def numbers(self, o):
        n = self.u32(o)
        return self.unpack_from('%dI' % n, self.d, o + 4)

    def blocks(self, at):
        n, = self.unpack_from('H', self.d, at + 16)
        return {kind: at + o for kind, o in (self.unpack_from('HxxI', self.d, at + 20 + 12 * i) for i in range(n))}

    def file(self, number):
        o = self.files[number]
        _, offset, size = self.unpack_from('HxxII', self.d, o + self.ref(o)[1])
        return self.data + offset, size

    def options(self, o):
        """Values of which only those are there that have their bit set."""
        flags, out = self.u32(o), {}
        for bit in range(32):
            if flags >> bit & 1:
                o += 4
                out[bit] = o
        return {bit: self.u32(p) for bit, p in out.items()}, out

    def envelope(self, o, more):
        if 9 not in more:
            return 127, 127, 127, 0, 127
        o += more[9]
        return self.unpack_from('5B', self.d, o + self.ref(o)[1])

    def number(self, places, bit, other):
        return self.unpack_from('f', self.d, places[bit])[0] if bit in places else other

    def notes(self, sound):
        at, size = self.file(sound.file)
        begin = self.blocks(at)[0x5000] + 8
        return self.d[begin:at + size], sound.start

    def _bank(self, bank):
        at, _ = self.file(self.u32(self.banks_at[bank]))
        info = self.blocks(at)[0x5800] + 8
        waves = info + self.ref(info)[1]
        return [self.unpack_from('II', self.d, waves + 4 + 8 * i) for i in range(self.u32(waves))], info + self.ref(info + 8)[1]

    def _voice(self, bank, program, key, velocity):
        waves, table = self._bank(bank)
        if program >= self.u32(table) or self.ref(table + 4 + 8 * program)[0] == 0:
            return None
        o = table + self.ref(table + 4 + 8 * program)[1]    # the instrument
        for value in (key, velocity):
            kind, place = self.ref(o)
            if kind == 0:
                return None
            o += place
            if kind == 0x6000:                              # one for all
                o += self.ref(o)[1]
            elif kind == 0x6001:                            # up to which each goes
                n = self.u32(o)
                k = next((k for k in range(n) if value <= self.d[o + 4 + k]), None)
                if k is None:
                    return None
                o += self.ref(o + 4 + (n + 3) // 4 * 4 + 8 * k)[1]
            elif kind == 0x6002:                            # one for each
                low, high = self.d[o], self.d[o + 1]
                if not low <= value <= high:
                    return None
                o += self.ref(o + 4 + 8 * (value - low))[1]
            else:
                return None
        more, places = self.options(o + 4)
        attack, decay, sustain, hold, release = self.envelope(o, more)
        if self.u32(o) >= len(waves):
            return None
        archive, number = waves[self.u32(o)]
        return Voice(self.recordings[archive & 0xFFFFFF, number], more.get(0, 60) & 127, more.get(1, 127) & 255, more.get(2, 64) & 127,
                     self.number(places, 3, 1.0), attack, decay, sustain, hold, release, bool(more.get(4, 0) & 255))

    def voice(self, sound, program, key, velocity):
        return self.voices[sound.banks[0], program, key, velocity]

    def wave(self, sound):
        """A wave sound's one note."""
        at, _ = self.file(sound.file)
        info = self.blocks(at)[0x6800] + 8
        waves, table = info + self.ref(info)[1], info + self.ref(info + 8)[1]
        w = table + self.ref(table + 4 + 8 * sound.index)[1]
        all_, places = self.options(w + self.ref(w)[1])
        first = w + self.ref(w + 16)[1]
        n = first + self.ref(first + 4)[1]
        more, own = self.options(n + 4)
        attack, decay, sustain, hold, release = self.envelope(n, more) if 9 in more else self.envelope(w + self.ref(w)[1], all_)
        archive, number = self.unpack_from('II', self.d, waves + 4 + 8 * self.u32(n))
        pan = (all_.get(0, 64) & 127) + (more.get(2, 64) & 127) - 64
        return Voice(self.recordings[archive & 0xFFFFFF, number], more.get(0, 60) & 127, more.get(1, 127) & 255, pan,
                     self.number(places, 1, 1.0) * self.number(own, 3, 1.0), attack, decay, sustain, hold, release)

    def _recording(self, archive, number):
        d = self.d
        at, _ = self.file(self.u32(self.wave_archives[archive]))
        blocks = self.blocks(at)
        _, o, _ = self.unpack_from('HxxII', d, blocks[0x6800] + 12 + 12 * number)
        w = blocks[0x6801] + 8 + o
        if d[w:w + 4] != b'FWAV':
            raise ValueError('the game has other recordings than expected')
        blocks = self.blocks(w)
        info, data = blocks[0x7000] + 8, blocks[0x7001] + 8
        codec, loops, rate, first, count, _ = self.unpack_from('BBxxIIII', d, info)
        out = []
        for i in self.table(info + 20):
            start = data + self.ref(i)[1]
            if codec == 2:
                coefs = self.unpack_from('16h', d, i + self.ref(i + 8)[1])
                out.append(Dsp(d[start:start + (count + 13) // 14 * 8], coefs, count))
            elif codec in (0, 1):
                size = (1, 2)[codec] * count
                out.append(np.frombuffer(d[start:start + size], ('i1', self.order + 'i2')[codec]).astype('f4') / (128, 32768)[codec])
            else:
                raise ValueError('the game has other recordings than expected')
        return Recording(rate, first if loops else None, out, count)


class WiiU(Switch):
    """The same the other way round. folder: what wiiu.Files opens."""
    big, order = True, '>'

    def __init__(self, folder):
        self.grouped = Lazy(self._group)
        super().__init__(folder)

    def opened(self, folder):
        return wiiu.Files(folder).read(wiiu.SOUNDS)

    def file(self, number):
        """(some are only in a group's file, which has several)"""
        o = self.files[number]
        o += self.ref(o)[1]
        _, offset, size = self.unpack_from('HxxII', self.d, o)
        if offset != 0xFFFFFFFF:
            return self.data + offset, size
        for group in self.numbers(o + self.ref(o + 12)[1]):
            found = self.grouped[group & 0xFFFFFF].get(number)
            if found:
                return found
        raise ValueError('the game has other sounds than expected')

    def _group(self, number):
        """file -> (where, size)"""
        info = self.blocks(0)[0x2001] + 8
        at, _ = self.file(self.u32(self.table(info + self.ref(info + 8 * 4)[1])[number]))
        blocks, out = self.blocks(at), {}
        for o in self.table(blocks[0x7800] + 8):
            kind, start = self.ref(o + 4)
            if start != 0xFFFFFFFF:
                out[self.u32(o)] = blocks[0x7801] + 8 + start, self.u32(o + 12)
        return out


# ---------------------------------------------------------------- the DS's

class Ds:
    """The game's own. A sound effect's number: (its group's, its own); music has the numbers of BGM_... in Sound/SNDInternal.hpp."""
    big = False

    def __init__(self, rom):
        self.archive = voice.Archive(rom)
        self.d, self.at = self.archive.d, self.archive.at
        info = self.at + self.u32(self.at + 24)
        self.info, self.fat = info, self.at + self.u32(self.at + 32)
        self.symbols = self.at + self.u32(self.at + 16)
        self.voices, self.recordings = Lazy(self._voice), Lazy(self._recording)
        self.music, self.effects = {}, {}
        for i, o in enumerate(self.entries(0)):
            if o:
                file, _, bank, volume = struct.unpack_from('<HHHB', self.d, o)
                self.music[i] = Sound(self.name(0, i), SEQUENCE, volume, file=file, bank=bank, start=0, tracks=1)
        for g, o in enumerate(self.entries(1)):
            if not o:
                continue
            file = self.file(self.u32(o) & 0xFFFF)
            for i in range(self.u32(file + 0x1C)):
                start, bank, volume = struct.unpack_from('<IHB', self.d, file + 0x20 + 12 * i)
                if start != 0xFFFFFFFF:
                    self.effects[g, i] = Sound(self.name(1, g, i), SEQUENCE, volume, file=self.u32(o) & 0xFFFF, bank=bank, start=start, tracks=1)

    def u32(self, o):
        return struct.unpack_from('<I', self.d, o)[0]

    def entries(self, kind):
        t = self.info + self.u32(self.info + 8 + 4 * kind)
        return [self.info + p if p else 0 for p in struct.unpack_from('<%dI' % self.u32(t), self.d, t + 4)]

    def name(self, kind, i, j=None):
        s = self.symbols
        t = s + self.u32(s + 8 + 4 * kind)
        if kind == 1:
            t, i = s + self.u32(t + 4 + 8 * i + 4), j
        o = s + self.u32(t + 4 + 4 * i)
        return self.d[o:self.d.index(b'\0', o)].decode('latin1')

    def file(self, number):
        return self.at + self.u32(self.fat + 12 + 16 * number)

    def notes(self, sound):
        at = self.file(sound.file)
        begin = at + self.u32(at + 0x18)
        return memoryview(self.d)[begin:at + self.u32(at + 8)], sound.start

    def _voice(self, bank, program, key, _velocity):
        d = self.d
        o = self.entries(2)[bank]
        file, _, *archives = struct.unpack_from('<6H', d, o)
        at = self.file(file)
        if program >= self.u32(at + 0x38):
            return None
        entry = self.u32(at + 0x3C + 4 * program)
        kind, p = entry & 255, at + (entry >> 8)
        if kind == 16:
            low, high = d[p], d[p + 1]
            if not low <= key <= high:
                return None
            p += 2 + 12 * (key - low)
            kind, p = d[p], p + 2
        elif kind == 17:
            k = next((k for k in range(8) if key <= d[p + k]), None)
            if k is None:
                return None
            p += 8 + 12 * k
            kind, p = d[p], p + 2
        if kind not in (1, 2, 3):
            return None
        wave, archive, own, attack, decay, sustain, release, pan = struct.unpack_from('<HH6B', d, p)
        if kind == 1:
            r = self.recordings[archives[archive], wave]
        else:                                               # the sound chip's own tones: a square, noise
            r = tone(wave) if kind == 2 else hiss()
        return Voice(r, own, 127, pan, 1.0, attack, decay, sustain, 0, release if release != 255 else 0, release == 255)

    def voice(self, sound, program, key, velocity):
        return self.voices[sound.bank, program, key, velocity]

    def _recording(self, archive, number):
        kind, rate, data = self.archive.sample(archive, number)
        d, at = self.d, self.at
        entry = self.entries(3)[archive]
        file = self.file(struct.unpack_from('<H', d, entry)[0])
        _, loops, _, _, start, _ = struct.unpack_from('<BBHHHI', d, file + self.u32(file + 0x3C + 4 * number))
        a = voice.decode(kind, data).astype('f4')
        first = start * 4 // (1, 2)[kind] if kind < 2 else max(start * 8 - 8, 0)
        return Recording(rate, first if loops else None, [a], len(a))


def tone(duty):
    a = np.full(8, -1.0, 'f4')
    a[7 - duty % 8:] = 1
    return Recording(round(261.6256 * 64), 0, [np.repeat(a, 8)], 64)


def hiss():
    a, x = np.empty(32768, 'f4'), 0x7FFF                    # (as the chip makes it)
    for i in range(len(a)):
        low = x & 1
        x = x >> 1 ^ (0x6000 if low else 0)
        a[i] = -1 if low else 1
    return Recording(round(261.6256 * 8), 0, [a], len(a))
