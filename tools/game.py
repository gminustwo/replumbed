"""The game's ARM9 code: modules (main program, autoload blocks, overlays), functions and names.

  game.py update    find the functions again and write config/functions.tsv
  game.py import F  take names and addresses from an NSMB-Code-Reference symbols9.x into config/symbols.txt
"""
import bisect
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
from discover import find_code, sections_from_rom  # noqa: E402
from ndsrom import Rom  # noqa: E402

ROM = os.path.join(ROOT, 'orig', 'baserom.nds')
FUNCTIONS = os.path.join(ROOT, 'config', 'functions.tsv')
SYMBOLS = os.path.join(ROOT, 'config', 'symbols.txt')      # names from the modding community's reference
NAMES = os.path.join(ROOT, 'config', 'names.txt')          # names given here
MODULE = {'auto_02043380': 'arm9b'}                        # the autoload block after the main program


class Function:
    __slots__ = ('module', 'addr', 'size', 'thumb', 'names')

    def __init__(self, module, addr, size, thumb):
        self.module, self.addr, self.size, self.thumb, self.names = module, addr, size, thumb, []

    @property
    def name(self):
        if self.names:
            return self.names[0]
        return f'fn_{self.addr:08X}' if not self.module.startswith('ov') else f'fn_{self.module}_{self.addr:08X}'


class Game:
    def __init__(self, functions=True):
        self.rom = Rom(ROM)
        self.sections = {MODULE.get(s.name, s.name): s for s in sections_from_rom(self.rom)}
        self.bss = {MODULE.get(f'auto_{a.ram:08X}', ''): 0 for a in self.rom.autoloads}
        self.overlays = {f'ov{o.id:03d}': o for o in self.rom.overlays}
        self.symbols = []           # (module or '', address, name)
        for path in (NAMES, SYMBOLS):
            if os.path.exists(path):
                for line in open(path, encoding='utf-8'):
                    p = line.split('#')[0].split()
                    if len(p) == 3:
                        self.symbols.append((p[0].replace('-', ''), int(p[1], 16), p[2]))
        self.by_name = {}
        for m, a, n in self.symbols:
            self.by_name.setdefault(n, (m, a))
        self.functions, self.at = [], {}
        if functions:
            for line in open(FUNCTIONS, encoding='utf-8'):
                m, a, size, mode = line.split()
                self.functions.append(Function(m, int(a, 16), int(size), mode == 'T'))
            self.at = {(f.module, f.addr): f for f in self.functions}
            for m, a, n in self.symbols:
                f = self.at.get((m, a & ~1))
                if f:
                    f.names.append(n)
        self.label = {}
        for m, a, n in self.symbols:
            self.label.setdefault((m, a), n)
        self._starts = {}
        for f in self.functions:
            self._starts.setdefault(f.module, []).append(f.addr)

    def owner(self, addr, module=None):
        """The module an address seen from a module's code is in: itself, what is always loaded, or ov000/ov010."""
        fixed = ['main', 'itcm', 'arm9b']
        order = ([module] if module else []) + fixed + (['ov010'] if module and module > 'ov010' else []) + ['ov000']
        for m in order:
            if m in self.sections and self.sections[m].contains(addr):
                return m
        return None

    def function_at(self, module, addr):
        starts = self._starts.get(module, [])
        i = bisect.bisect_right(starts, addr) - 1
        if i >= 0:
            f = self.at[(module, starts[i])]
            if addr < f.addr + f.size:
                return f
        return None

    def name_of(self, addr, module=None):
        """A readable name for an address used by a module's code."""
        m = self.owner(addr, module)
        for key in ((m, addr), (m, addr & ~1), (module, addr), ('', addr)):
            if key in self.label:
                return self.label[key]
        if m:
            f = self.at.get((m, addr & ~1))
            if f:
                return f.name
        return None

    def code(self, f):
        s = self.sections[f.module]
        return s.image[f.addr - s.base:f.addr - s.base + f.size]

    def modules_for(self, module):
        """What is in memory while a module's code runs."""
        base = ['main', 'itcm', 'arm9b']
        if not module.startswith('ov'):
            return base
        out = base[:]
        mine = self.sections[module]
        for m in ('ov000', 'ov010'):
            s = self.sections[m]
            if m != module and (module > m) and (s.end <= mine.base or s.base >= mine.end):
                out.append(m)
        return out + [module]


def is_data(name):
    """Whether a C++ name is a variable's or a table's."""
    if name.startswith(('_ZTV', '_ZTI', '_ZTS')):
        return True
    if not name.startswith('_ZN'):
        return False
    i = 3
    while m := re.match(r'\d+', name[i:]):
        i += m.end() + int(m.group())
    return name[i:] == 'E'


def update():
    g = Game(functions=False)
    data = {}                       # where a module's data starts at the latest
    code = {(m, a) for m, a, n in g.symbols if n[0] == '_' and not is_data(n)}
    for m, a, n in g.symbols:
        if is_data(n) and (m, a) not in code and m != 'itcm':
            data[m] = min(data.get(m, a), a)
    secs = {MODULE.get(s.name, s.name): s for s in find_code(g.rom)}
    n = 0
    with open(FUNCTIONS, 'w', encoding='utf-8', newline='\n') as out:
        for m, s in secs.items():
            starts = {a: t for a, t in s.entries if a in s.code}
            for sm, a, _ in g.symbols:
                if sm == m and (a & ~1) in s.code and (a & ~1) not in starts:
                    starts[a & ~1] = s.code[a & ~1]
            used = sorted(set(s.code) | set(s.data))
            first, late = data.get(m, 1 << 32), {}
            if m in g.overlays:             # static initializers are after the constants
                a, b = g.overlays[m].sinit
                late = {s.u32(x): 0 for x in range(a, b, 4) if s.contains(x, 4) and s.u32(x)}
                more = [a for a in late if a >= first]
                while more:
                    a = more.pop()
                    end = min([x for x in starts if x > a] + [s.end])
                    for x in range(a, end, 4):
                        w = s.u32(x)
                        t = x + 8 + ((w & 0xFFFFFF) - ((w & 0x800000) << 1)) * 4
                        if w >> 24 == 0xEB and t >= first and t in starts and t not in late:
                            late[t] = 0
                            more.append(t)
                for a in late:
                    starts.setdefault(a, 0)
            order = sorted(a for a in starts if a < first or a in late)
            order = [a for a in order if not (a - 4 in starts and s.u32(a - 4) == 0xE92D000F)]    # push {r0-r3}: one with ... or objects
            for i, a in enumerate(order):
                end = order[i + 1] if i + 1 < len(order) else s.end
                if a < first:
                    end = min(end, first)
                elif i + 1 == len(order):       # the last one ends with its constants
                    x = a
                    while s.u32(x) & 0x0FFF8000 != 0x08BD8000 and s.u32(x) != 0xE12FFF1E and x < end - 4:
                        x += 4
                    pool = [y + 8 + (s.u32(y) & 0xFFF) for y in range(a, x, 4) if s.u32(y) & 0x0F7F0000 == 0x051F0000]
                    end = max([x] + pool) + 4
                last = used[bisect.bisect_left(used, end) - 1]
                size = last - a + (4 if last in s.data or not s.code[last] else 2)
                out.write(f'{m}\t{a:08X}\t{min(size, end - a)}\t{"T" if starts[a] else "A"}\n')
                n += 1
    print(f'{n} functions')


def take(path):
    g = Game(functions=False)
    section, values, out = 'arm9', {}, {}
    for line in open(path, encoding='utf-8'):
        m = re.match(r'/\* (arm9\w*) \*/', line)
        if m:
            section = m.group(1)
        m = re.match(r'\s*([\w$.]+)\s*=\s*([\w$.]+)\s*(?:\+\s*(\d+))?\s*;', line)
        if not m:
            continue
        name, v = m.group(1), m.group(2)
        addr = int(v, 16) if v.lower().startswith('0x') else values.get(v)
        if addr is None:
            continue
        addr += int(m.group(3) or 0)
        values[name] = addr
        ov = re.match(r'arm9_ov(\d+)', section)
        mod = f'ov{int(ov.group(1)):03d}' if ov else ''
        if mod and not (g.overlays[mod].ram <= addr < g.overlays[mod].ram + g.overlays[mod].size + g.overlays[mod].bss):
            mod = ''
        if not mod:
            mod = g.owner(addr) or ''
            if mod.startswith('ov'):
                mod = mod if section == f'arm9_ov{int(mod[2:])}' else ''
        out.setdefault((mod or '-', addr, name))
    with open(SYMBOLS, 'w', encoding='utf-8', newline='\n') as f:
        f.write('# Names and addresses from the NSMB modding community: github.com/MammaMiaTeam/NSMB-Code-Reference\n')
        for mod, addr, name in sorted(out, key=lambda t: (t[0], t[1])):
            f.write(f'{mod} {addr:08X} {name}\n')
    print(f'{len(out)} names')


if __name__ == '__main__':
    if sys.argv[1:2] == ['update']:
        update()
    elif sys.argv[1:2] == ['import']:
        take(sys.argv[2])
    else:
        print(__doc__)
