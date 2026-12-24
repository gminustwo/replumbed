"""The lettering of the program's own menus (pc/frontend/ui.cpp): Deluxe's MarioFontSolid in two sizes. It stands at the end of the
pack, after what the renderer reads:

    the block (zstd), its offset (u64) and size (u64), "NSMBFNT1"
    in it: u32 fonts; each: u16 height of a line, u16 pictures' width, u16 their height, u16 characters;
           each character: u16 code, u16 x, u16 y, u16 width, i16 empty on its left, u16 to the next one;
           the picture with all of them, 8 bits a pixel
"""
import struct

import numpy as np
import zstandard

FONTS = 'MarioFontSolid_42', 'MarioFontSolid_86'
CODES = [*range(0x20, 0x7F), *range(0xA0, 0x100), 0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026]
ACROSS = 16


def block(d):
    """d: deluxe.Deluxe."""
    out = struct.pack('<I', len(FONTS))
    for name in FONTS:
        f = d.font(name)
        codes = [c for c in CODES if c in f.map]
        cw, ch = f.w + 2, f.h + 2
        sheet = np.zeros((-(-len(codes) // ACROSS) * ch, ACROSS * cw), np.uint8)
        table = b''
        for i, c in enumerate(codes):
            left, wide, step = f.widths[f.map[c]]
            wide = min(wide, f.w) if c != 32 else 0
            x, y = i % ACROSS * cw, i // ACROSS * ch
            if wide:
                sheet[y:y + f.h, x:x + wide] = np.round(f.raw(chr(c))[:, :wide] * 255)
            table += struct.pack('<4HhH', c, x, y, wide, left, step)
        out += struct.pack('<4H', f.h, sheet.shape[1], sheet.shape[0], len(codes)) + table + sheet.tobytes()
    return zstandard.ZstdCompressor(level=19).compress(out)


def append(o, d):
    """At the end of a pack that is being written."""
    b = block(d)
    at = o.tell()
    o.write(b + struct.pack('<QQ', at, len(b)) + b'NSMBFNT1')
