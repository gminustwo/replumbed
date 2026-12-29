"""A PlayStation disc's files, from an image of it (.bin with raw sectors, .iso, or the .cue beside them), and LZS, the packing that Final
Fantasy VII has its files in."""
import os
import re
import struct


class NotOne(ValueError):
    pass


def is_disc(path):
    try:
        with Disc(path):
            return True
    except NotOne:
        return False


class Disc:
    def __init__(self, path):
        if path.lower().endswith('.cue'):
            names = re.findall(r'^\s*FILE\s+"([^"]+)"', open(path, encoding='utf-8', errors='replace').read(), re.M)
            if not names:
                raise NotOne('the .cue file names no track')
            path = os.path.join(os.path.dirname(path), names[0])
        self.f = open(path, 'rb')
        head = self.f.read(16)
        raw = head[:12] == b'\0' + b'\xff' * 10 + b'\0'
        self.size, self.skip = (2352, 16 if head[15] == 1 else 24) if raw else (2048, 0)
        self.root = self.read(16, 2048)
        if self.root[1:6] != b'CD001' or not self.root[8:].startswith(b'PLAYSTATION'):
            self.f.close()
            raise NotOne('this is not the first track of a PlayStation disc')

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.f.close()

    def read(self, sector, size):
        n = (size + 2047) // 2048
        self.f.seek(sector * self.size)
        d = self.f.read(n * self.size)
        return b''.join(d[i * self.size + self.skip:i * self.size + self.skip + 2048] for i in range(n))[:size]

    def files(self):
        """{name with its folders: (sector, size)}"""
        found = {}

        def folder(sector, size, name):
            d, at = self.read(sector, size), 0
            while at < len(d):
                n = d[at]
                if not n:                               # (no entry goes over a sector's end)
                    at = (at // 2048 + 1) * 2048
                    continue
                r = d[at:at + n]
                at += n
                start, length = struct.unpack_from('<I', r, 2)[0], struct.unpack_from('<I', r, 10)[0]
                who = r[33:33 + r[32]]
                if who in (b'\0', b'\1'):
                    continue
                who = name + who.decode('latin1').split(';')[0]
                if r[25] & 2:
                    folder(start, length, who + '/')
                else:
                    found[who] = start, length
        folder(struct.unpack_from('<I', self.root, 158)[0], struct.unpack_from('<I', self.root, 166)[0], '')
        return found


def unpack(d):
    """What is packed there: its packed size first."""
    end, p, out = 4 + struct.unpack_from('<I', d, 0)[0], 4, bytearray()
    if end > len(d):
        raise ValueError('packed data is not where it should be')
    while p < end:
        flags = d[p]
        p += 1
        for bit in range(8):
            if p >= end:
                break
            if flags >> bit & 1:
                out.append(d[p])
                p += 1
                continue
            back, n = d[p] | (d[p + 1] & 0xF0) << 4, (d[p + 1] & 15) + 3
            p += 2
            back = (len(out) - 18 - back) % 4096 or 4096
            for _ in range(n):
                out.append(out[-back] if back <= len(out) else 0)
    return bytes(out)
