"""New Super Mario Bros. U out of an archive as it was downloaded: a .zip or a .7z with a .wua or the game's "content" folder in it. Nothing but
Python is needed for it (not every system has a tool for .7z)."""
import contextlib
import lzma
import os
import struct
import zipfile
import zlib

STEP = 1 << 20
MOST = 32 << 30                                             # bytes: of what is unpacked
FIRST = 'Common/actor/cobPack.szs'                          # (by which the game's folder is known)
NOT_NEEDED = ('Movie/', 'movie/')


class _Header:
    """What is at the end of a .7z: numbers whose first byte says how many more there are."""

    def __init__(self, d):
        self.d, self.at = d, 0

    def take(self, n):
        if n < 0 or self.at + n > len(self.d):
            raise ValueError('a damaged .7z file')
        self.at += n
        return self.d[self.at - n:self.at]

    def byte(self):
        return self.take(1)[0]

    def number(self):
        first, mask, value = self.byte(), 0x80, 0
        for i in range(8):
            if not first & mask:
                return value | (first & (mask - 1)) << 8 * i
            value |= self.byte() << 8 * i
            mask >>= 1
        return value

    def count(self):
        n = self.number()
        if n > 1 << 20:
            raise ValueError('a damaged .7z file')
        return n

    def bits(self, n):
        d = self.take((n + 7) // 8)
        return [bool(d[i // 8] >> 7 - i % 8 & 1) for i in range(n)]

    def sums(self, n):
        known = [True] * n if self.byte() else self.bits(n)
        return [struct.unpack('<I', self.take(4))[0] if k else None for k in known]

    def expect(self, kind):
        if self.byte() != kind:
            raise ValueError('a .7z file of an unknown kind')

    def streams(self):
        """The packed streams' places, and of each folder (what is packed as one): its coders, its size and the sizes and sums in it."""
        start, sizes, folders, inside = 0, [], [], None
        while (kind := self.byte()) != 0:
            if kind == 6:
                start, n = self.number(), self.count()
                while (part := self.byte()) != 0:
                    if part == 9:
                        sizes = [self.number() for _ in range(n)]
                    elif part == 10:
                        self.sums(n)
                    else:
                        raise ValueError('a .7z file of an unknown kind')
            elif kind == 7:
                self.expect(11)
                n = self.count()
                self.expect(0)
                folders = [self.folder() for _ in range(n)]
                self.expect(12)
                for f in folders:
                    f['size'] = [self.number() for _ in f['coders']][f['last']]
                while (part := self.byte()) != 0:
                    if part != 10:
                        raise ValueError('a .7z file of an unknown kind')
                    for f, s in zip(folders, self.sums(n)):
                        f['sum'] = s
            elif kind == 8:
                inside = [1] * len(folders)
                part = self.byte()
                if part == 13:
                    inside = [self.count() for _ in folders]
                    part = self.byte()
                for f, n in zip(folders, inside):
                    first = [self.number() for _ in range(n - 1)] if part == 9 else []
                    f['files'] = [[s, None] for s in first + [f['size'] - sum(first)]][:n]
                if part == 9:
                    part = self.byte()
                for f in folders:
                    if len(f['files']) == 1 and f['sum'] is not None:
                        f['files'][0][1] = f['sum']
                while part != 0:
                    if part == 10:
                        open_ = [x for f in folders for x in f['files'] if x[1] is None]
                        for x, s in zip(open_, self.sums(len(open_))):
                            x[1] = s
                    else:
                        raise ValueError('a .7z file of an unknown kind')
                    part = self.byte()
            else:
                raise ValueError('a .7z file of an unknown kind')
        at = 32 + start
        for f, size in zip(folders, sizes):                 # (one stream each: folder())
            f['at'], f['packed'] = at, size
            at += size
            f.setdefault('files', [[f['size'], f['sum']]])
        return folders

    def folder(self):
        coders = []
        for _ in range(self.count()):
            flags = self.byte()
            method = self.take(flags & 15)
            if flags & 0x10 and (self.number(), self.number()) != (1, 1):
                raise ValueError('a .7z file packed in a way that is not known here: unpack it first')
            coders.append((method, self.take(self.number()) if flags & 0x20 else b''))
        pairs = [(self.number(), self.number()) for _ in range(len(coders) - 1)]
        # From what is read to what comes out: the coder whose input no other one gives is the first
        order = [i for i in range(len(coders)) if i not in [p[0] for p in pairs]][:1]
        while len(order) < len(coders):
            order += [i for i, o in pairs if o == order[-1]][:1] or [None]
        if None in order:
            raise ValueError('a damaged .7z file')
        return {'coders': [coders[i] for i in order], 'last': order[-1], 'sum': None}


def _filters(coders):
    """lzma's names for them, in its order (what was packed last comes last)."""
    out = []
    for method, more in reversed(coders):
        if method == b'\x21' and len(more) == 1 and more[0] <= 40:
            out.append({'id': lzma.FILTER_LZMA2, 'dict_size': 0xFFFFFFFF if more[0] == 40 else (2 | more[0] & 1) << more[0] // 2 + 11})
        elif method == b'\x03\x01\x01' and len(more) == 5:
            p, size = struct.unpack('<BI', more)
            out.append({'id': lzma.FILTER_LZMA1, 'dict_size': max(size, 4096), 'lc': p % 9, 'lp': p // 9 % 5, 'pb': p // 45})
        elif method == b'\x03' and len(more) == 1:
            out.append({'id': lzma.FILTER_DELTA, 'dist': more[0] + 1})
        elif method in (b'\x03\x03\x01\x03', b'\x04'):
            out.append({'id': lzma.FILTER_X86})
        elif method == b'\x06\xf1\x07\x01':
            raise ValueError('the archive has a password: unpack it first')
        elif method != b'\0':
            raise ValueError('the .7z is packed in a way that is not known here: unpack it first')
    return out


def _unpacked(f, folder):
    """What a folder has, piece by piece."""
    f.seek(folder['at'])
    left, more, filters = folder['packed'], folder['size'], _filters(folder['coders'])
    d = lzma.LZMADecompressor(lzma.FORMAT_RAW, filters=filters) if filters else None
    while more > 0:
        part = b''
        if d is None or d.needs_input:
            part = f.read(min(STEP, left))
            left -= len(part)
        if d is not None:
            part, got = d.decompress(part, STEP), len(part)
            if not part and not got and (d.needs_input or d.eof):
                raise ValueError('a damaged .7z file')
        elif not part:
            raise ValueError('a damaged .7z file')
        part = part[:more]
        more -= len(part)
        if part:
            yield part


def _seven(f):
    """A .7z's files: [(name, size, sum, the folder it is in)], as they come in each folder."""
    f.seek(0)
    head = f.read(32)
    at, size, _ = struct.unpack_from('<QQI', head, 12)
    f.seek(32 + at)
    if head[:6] != b"7z\xbc\xaf\x27\x1c" or size > 1 << 28:
        raise ValueError('not a .7z file')
    h = _Header(f.read(size))
    if len(h.d) < size or not size:
        raise ValueError('the .7z file is not complete')
    kind = h.byte()
    while kind == 0x17:                                     # (it is packed itself)
        folder = h.streams()[0]
        if folder['size'] > 1 << 28:
            raise ValueError('a damaged .7z file')
        h = _Header(b''.join(_unpacked(f, folder)))
        kind = h.byte()
    folders, names, empty = [], [], None
    while (kind := h.byte()) != 0:
        if kind == 4:
            folders = h.streams()
        elif kind == 5:
            n = h.count()
            while (part := h.byte()) != 0:
                d = _Header(h.take(h.number()))
                if part == 14:
                    empty = d.bits(n)
                elif part == 17:
                    d.expect(0)
                    names = d.d[1:].decode('utf-16le', 'replace').split('\0')[:n]
        else:
            raise ValueError('a .7z file of an unknown kind')
    names = [n for i, n in enumerate(names) if not (empty and empty[i])]
    inside = [(size, s, folder) for folder in folders for size, s in folder['files']]
    return [(n.replace('\\', '/'), *x) for n, x in zip(names, inside)]


def _wanted(names):
    """Which of an archive's files are the game: {name: where it goes}, and what the game is then."""
    for n in names:
        if n.lower().endswith('.wua'):
            return {n: 'game.wua'}, 'game.wua'
    for n in names:
        if n == FIRST or n.endswith('/' + FIRST):
            top, out = n[:-len(FIRST)], {}
            for name in names:
                own = name[len(top):]
                if name.startswith(top) and own and not own.startswith(NOT_NEEDED) and not any(p in ('', '.', '..') or ':' in p for p in own.split('/')):
                    out[name] = 'content/' + own
            return out, 'content'
    raise ValueError('New Super Mario Bros. U is not in the archive')


def is_archive(path):
    return os.path.isfile(path) and path.lower().endswith(('.zip', '.7z'))


def unpack(path, folder):
    """The game in it goes into the folder: the path to it."""
    try:
        return _unpack(path, folder)
    except (lzma.LZMAError, zlib.error, zipfile.BadZipFile, EOFError, StopIteration, struct.error) as e:
        raise ValueError('the archive is damaged (%s)' % e) from e


def _unpack(path, folder):
    def target(name):
        to = os.path.join(folder, *name.split('/'))
        os.makedirs(os.path.dirname(to), exist_ok=True)
        return open(to, 'wb')
    with open(path, 'rb') as f:
        if f.read(4) == b'PK\3\4':
            with zipfile.ZipFile(f) as z:
                files = {i.filename: i for i in z.infolist() if not i.is_dir()}
                wanted, game = _wanted(list(files))
                if any(files[n].flag_bits & 1 for n in wanted):
                    raise ValueError('the archive has a password: unpack it first')
                if sum(files[n].file_size for n in wanted) > MOST:
                    raise ValueError('a damaged .zip file')
                for n, to in wanted.items():
                    with z.open(files[n]) as from_, target(to) as out:
                        while part := from_.read(STEP):
                            out.write(part)
            return os.path.join(folder, game)
        files = _seven(f)
        wanted, game = _wanted([x[0] for x in files])
        if sum(size for n, size, *_ in files if n in wanted) > MOST:
            raise ValueError('a damaged .7z file')
        i = 0
        while i < len(files):
            packed = files[i][3]
            own = [x for x in files[i:] if x[3] is packed]
            i += len(own)
            last = max((k for k, x in enumerate(own) if x[0] in wanted), default=-1)
            pieces, rest = _unpacked(f, packed), b''
            for name, size, sum_, _ in own[:last + 1]:
                now = 0
                with target(wanted[name]) if name in wanted else contextlib.nullcontext() as out:
                    while size:
                        part = rest or next(pieces)
                        part, rest = part[:size], part[size:]
                        size -= len(part)
                        if out:
                            out.write(part)
                            now = zlib.crc32(part, now)
                if out and sum_ is not None and now != sum_:
                    raise ValueError('the archive is damaged')
    return os.path.join(folder, game)
