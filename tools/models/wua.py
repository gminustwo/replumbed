"""Wii U games in Cemu's archive format, .wua (ZArchive): blocks of 64 KB packed with zstd, and a tree of names."""
import struct

import zstandard

BLOCK = 65536
MAGIC, VERSION = 0x169F52D6, 0x61BF3A01
OPEN = []                                                   # the files, to close them before one of them is deleted


class Archive:
    """f: the open file."""

    def __init__(self, f):
        self.f = f
        OPEN.append(f)
        f.seek(0, 2)
        size = f.tell()
        if size < 144:
            raise ValueError('not a .wua file')
        f.seek(size - 144)
        foot = f.read(144)
        whole, version, magic = struct.unpack_from('>QII', foot, 128)
        if magic != MAGIC or version != VERSION or whole != size:
            raise ValueError('not a .wua file, or not all of it')
        self.data, records, names, tree = (struct.unpack_from('>QQ', foot, 16 * i) for i in range(4))
        for at, n in (records, names, tree):
            if at + n > size or n > 1 << 28:
                raise ValueError('a damaged .wua file')
        self.records, self.names, tree = (self._read(*x) for x in (records, names, tree))
        self.unpack, self.last = zstandard.ZstdDecompressor(), (None, b'')
        self.files = {}                                     # path -> (where in the unpacked data, size)
        self._folder(tree, 0, '', 0)

    def _read(self, at, n):
        self.f.seek(at)
        return self.f.read(n)

    def _name(self, at):
        n = self.names[at]
        at += 1
        if n & 0x80:
            n = n & 0x7F | self.names[at] << 7
            at += 1
        return self.names[at:at + n].decode('utf-8', 'replace')

    def _folder(self, tree, node, path, deep):
        _, first, count, _ = struct.unpack_from('>4I', tree, node * 16)
        if deep > 32 or (first + count) * 16 > len(tree):
            raise ValueError('a damaged .wua file')
        for i in range(first, first + count):
            name, low, size, high = struct.unpack_from('>4I', tree, i * 16)
            here = path + self._name(name & 0x7FFFFFFF)
            if name >> 31:
                self.files[here] = low | (high & 0xFFFF) << 32, size | (high >> 16) << 32
            else:
                self._folder(tree, i, here + '/', deep + 1)

    def _block(self, i):
        if self.last[0] != i:
            at, *sizes = struct.unpack_from('>Q16H', self.records, i // 16 * 40)
            at += sum(sizes[:i % 16]) + i % 16              # (each is one less than it is)
            size = sizes[i % 16] + 1
            d = self._read(self.data[0] + at, size)
            self.last = i, d if size == BLOCK else self.unpack.decompress(d, max_output_size=BLOCK)
        return self.last[1]

    def read(self, path):
        at, size = self.files[path]
        out = bytearray()
        while len(out) < size:
            part = self._block(at // BLOCK)[at % BLOCK:at % BLOCK + size - len(out)]
            if not part:
                raise ValueError('a damaged .wua file')
            out += part
            at += len(part)
        return bytes(out)
