"""Compile the decompiled units and check every function against the game's.

  check.py                     all units, in parallel
  check.py Math                units whose path contains the text
  check.py Math --fn lerp      only functions whose name contains the text
  check.py Math --diff lerp    also write both versions' instructions to build/diff/

The game's version and ours run on the same made-up memory (tools/engine) and everything they do is compared: what comes
back, every changed word outside the stack, the writes to hardware in order, and the calls made with their arguments.
Each function gets one grade:
  equivalent  no difference in any run, calls to other functions running the game's code
  mocked      the same, but only with the calls to other functions logged and answered with made-up results
  partial     no difference found, but the runs reached less than 3/4 of the game's instructions
  untested    can't be run (the reason follows)
  data        a table or constant with the game's bytes
  WRONG       a run differed: ours is not what the game does
These are strong evidence, not proof.
"""
import argparse
import concurrent.futures as cf
import ctypes
import functools
import json
import os
import re
import struct
import struct
import subprocess
import sys
import time
import traceback

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import capstone  # noqa: E402

from game import ROOT, Game  # noqa: E402

CLANG = os.environ.get('CLANG', 'C:/msys64/ucrt64/bin/clang.exe')
FLAGS = ('--target=armv5te-none-eabi -mcpu=arm946e-s -marm -mfloat-abi=soft -O2 -std=gnu++98 -ffreestanding -fno-builtin '
         '-fno-exceptions -fno-rtti -fsigned-char -fshort-wchar -fno-strict-aliasing -ffunction-sections -fdata-sections '
         '-finline-hint-functions -fno-strict-bool=nonzero -fwrapv -fwrapv-pointer -fno-delete-null-pointer-checks -fno-threadsafe-statics -fno-use-cxa-atexit -Wall -Wextra -Wno-unused-parameter '
         '-Wno-long-long -Wno-c++11-long-long').split()
SRC = os.path.join(ROOT, 'src')
OBJ = os.path.join(ROOT, 'build', 'obj')
OURS, OURS_SIZE = 0x02600000, 0x100000
HEAP, STUBS, STACK, STACK_SIZE = 0x10000000, 0x0C000000, 0x0E000000, 0x40000
STATUS = ['ok', 'too long', 'bad address', 'bad instruction', 'bad call', 'unset stack', 'too deep']
RUNS = 160
# What clang calls its helpers, and the game's functions that do the same.
HELPERS = {'__aeabi_idiv': '_s32_div_f', '__aeabi_idivmod': '_s32_div_f', '__aeabi_uidiv': '_u32_div_f',
           '__aeabi_uidivmod': '_u32_div_f', '__aeabi_ldivmod': None, '__aeabi_uldivmod': None}


class Result(ctypes.Structure):
    _fields_ = [(n, ctypes.c_uint32) for n in 'status badAddr badPc r0 r1 calls io writes'.split()]


@functools.lru_cache(None)
def engine():
    e = ctypes.CDLL(os.path.join(ROOT, 'build', 'engine.dll'))
    for n in ('calls', 'ios', 'writes'):
        getattr(e, n).restype = ctypes.POINTER(ctypes.c_uint32)
    return e


@functools.lru_cache(None)
def the_game():
    return Game()


def find_name(name):
    """(module, address) of a name; a constructor or destructor also by its other form (whole object, base)."""
    names = the_game().by_name
    if name in names or not re.search(r'[CD][12]E', name):
        return names.get(name)
    return names.get(re.sub(r'([CD])([12])E', lambda m: f'{m.group(1)}{3 - int(m.group(2))}E', name, count=1))


# ---------------------------------------------------------------- our object

class Obj:
    """A relocatable ARM object, placed at OURS with everything that has an address in the game taken from there."""

    def __init__(self, path, module):
        self.game, self.module, self.missing = the_game(), module, set()
        d = self.d = open(path, 'rb').read()
        shoff, = struct.unpack_from('<I', d, 0x20)
        n, strndx = struct.unpack_from('<HH', d, 0x30)
        self.sec = [dict(zip('n type flags addr off size link info align ent'.split(),
                             struct.unpack_from('<10I', d, shoff + 40 * i))) for i in range(n)]
        self.sym, rel = [], []
        at = OURS
        for s in self.sec:
            if s['flags'] & 2:
                at = (at + max(s['align'], 1) - 1) & -max(s['align'], 1)
                s['addr'] = at
                at += s['size']
            if s['type'] == 2:
                strs = self.sec[s['link']]['off']
                for o in range(s['off'], s['off'] + s['size'], 16):
                    nm, val, size, info, _, shndx = struct.unpack_from('<IIIBBH', d, o)
                    self.sym.append((self.cstr(strs + nm), info, shndx, val, size))
            elif s['type'] == 9:
                rel.append(s)
        self.veneers = (at + 3) & ~3
        self.veneer_at = {}
        self.image = bytearray(OURS_SIZE)
        for s in self.sec:
            if s['flags'] & 2 and s['type'] != 8:
                self.image[s['addr'] - OURS:s['addr'] - OURS + s['size']] = d[s['off']:s['off'] + s['size']]
        for r in rel:
            t = self.sec[r['info']]
            if t['flags'] & 2:
                for o in range(r['off'], r['off'] + r['size'], 8):
                    off, info = struct.unpack_from('<II', d, o)
                    sym = self.sym[info >> 8]
                    own = re.fullmatch(r'\.text\.(.*)D0Ev', self.cstr(self.sec[strndx]['off'] + t['n']))
                    # The game's deleting destructors have the destructor inside, clang's may call it.
                    own = own and sym[2] and re.fullmatch(re.escape(own.group(1)) + 'D[12]Ev', sym[0])
                    self.relocate(t['addr'] + off, info & 0xFF, sym, own)
        self.end = self.veneers

    def cstr(self, o):
        return self.d[o:self.d.index(b'\0', o)].decode()

    def address(self, sym):
        """Where a symbol is: in the game if it has an address there, else in our object. Thumb code has bit 0 set."""
        name, info, shndx, val, _ = sym
        if info & 15 == 3 or name.startswith('.') or name.startswith('$'):
            return self.sec[shndx]['addr'] + val
        a = self.game_address(HELPERS.get(name) or name)
        if a is not None:
            return a
        if name == '__cxa_pure_virtual':
            return 0
        if shndx and shndx < 0xFF00:
            return self.sec[shndx]['addr'] + val
        self.missing.add(name)
        return 0

    def game_address(self, name):
        m = re.fullmatch(r'(?:_Z\d+)?(?:fn|lbl)_(?:(ov\d{3})_)?([0-9A-F]{8})(?:v|[A-Z].*|\w)?', name)
        key = (m.group(1) or '', int(m.group(2), 16)) if m else find_name(name)
        if key is None:
            return None
        mod, a = key
        f = self.game.at.get((mod or self.game.owner(a, self.module), a & ~1))
        return a | 1 if f and f.thumb else a

    def relocate(self, at, kind, sym, own=False):
        o = at - OURS
        w, = struct.unpack_from('<I', self.image, o)
        s = self.sec[sym[2]]['addr'] + sym[3] if own else self.address(sym)
        if kind in (2, 38):                             # ABS32, TARGET1
            w = (w + s) & 0xFFFFFFFF
        elif kind in (3, 42):                           # REL32, PREL31
            w = (w + s - at) & 0xFFFFFFFF
        elif kind in (28, 29, 1):                       # CALL, JUMP24, PC24
            if s & 1 and kind == 29 or s & 1 and w >> 28 != 14:
                s = self.veneer(s)
            t = (s & ~1) - at - 8 + (((w & 0xFFFFFF) ^ 0x800000) - 0x800000) * 4 + 8
            if s & 1:
                w = 0xFA000000 | (t >> 1 & 1) << 24 | (t >> 2 & 0xFFFFFF)
            else:
                w = w & 0xFF000000 | (t >> 2 & 0xFFFFFF)
        elif kind != 40:                                # V4BX
            raise ValueError(f'relocation {kind} for {sym[0]}')
        struct.pack_into('<I', self.image, o, w)

    def veneer(self, target):
        if target not in self.veneer_at:
            a = self.veneer_at[target] = self.veneers
            struct.pack_into('<II', self.image, a - OURS, 0xE51FF004, target)      # ldr pc, [pc, #-4]
            self.veneers += 8
        return self.veneer_at[target]

    def functions(self):
        return {n: (self.sec[x]['addr'] + v, size) for n, info, x, v, size in self.sym
                if info & 15 == 2 and x and info >> 4 in (1, 2)}


# ---------------------------------------------------------------- what clang knows

def signatures(path):
    """{mangled name: (return type, [parameter types], has this)} of every function defined or declared."""
    r = subprocess.run([CLANG, *FLAGS, '-w', '-I', os.path.join(ROOT, 'include'), '-fsyntax-only', '-Xclang', '-ast-dump=json', path],
                       capture_output=True, text=True, encoding='utf-8')
    out, enums, typedefs = {}, set(), {}

    def walk(n):
        k = n.get('kind', '')
        if k == 'TypedefDecl':
            typedefs[n['name']] = n['type'].get('desugaredQualType') or n['type']['qualType']
        if k == 'EnumDecl':
            enums.add(n.get('name'))
        if k in ('FunctionDecl', 'CXXMethodDecl', 'CXXConstructorDecl', 'CXXDestructorDecl') and 'mangledName' in n:
            q = n['type'].get('desugaredQualType') or n['type']['qualType']
            ps = [p['type'].get('desugaredQualType') or p['type']['qualType'] for p in n.get('inner', []) if p.get('kind') == 'ParmVarDecl']
            this = k != 'FunctionDecl' and n.get('storageClass') != 'static'
            ret = 'this' if k in ('CXXConstructorDecl', 'CXXDestructorDecl') else q[:q.index('(')].strip()
            names = [n['mangledName']]
            if k == 'CXXConstructorDecl':
                names += [re.sub(r'C[12]E', c, n['mangledName'], count=1) for c in ('C1E', 'C2E')]
            if k == 'CXXDestructorDecl':
                names += [re.sub(r'D[012]E', c, n['mangledName'], count=1) for c in ('D0E', 'D1E', 'D2E')]
            for name in names:
                this = this and out.get(name, (0, 0, True))[2]          # the definition of a static one doesn't say so
                out[name] = (ret if not (name.endswith('D0Ev')) else 'void', ps, this)
        for c in n.get('inner', []):
            if isinstance(c, dict):
                walk(c)
    walk(json.loads(r.stdout))

    def real(t):
        while plain(t) in typedefs and typedefs[plain(t)] != t:
            t = typedefs[plain(t)]
        return t
    return {n: (real(ret), [real(p) for p in ps], this) for n, (ret, ps, this) in out.items()}, enums


SCALAR = {'bool': (1, 0), 'char': (1, 1), 'signed char': (1, 1), 'unsigned char': (1, 0), 'short': (2, 1),
          'unsigned short': (2, 0), 'int': (4, 1), 'unsigned int': (4, 0), 'long': (4, 1), 'unsigned long': (4, 0),
          'long long': (8, 1), 'unsigned long long': (8, 0)}


def plain(t):
    return re.sub(r'\b(const|volatile|struct|class|union|enum)\b', '', t).strip()


def mix(a, b):
    h = (a * 0x9E3779B97F4A7C15 ^ b * 0xC2B2AE3D27D4EB4F) & (1 << 64) - 1
    h ^= h >> 29
    h = h * 0xBF58476D1CE4E5B9 & (1 << 64) - 1
    return (h ^ h >> 32) & 0xFFFFFFFF


def by_memory(ret, enums):
    """Whether a function returns an object, written where a hidden first argument says."""
    t = plain(ret)
    return not (t in SCALAR or t in ('void', 'this') or t[-1] in '*&' or t in enums or t.split('::')[-1] in enums)


EDGES = [0, 0, 1, 1, -1, 2, 3, 4, 5, 7, 8, 16, 31, 100, 0x800, 0x1000, -0x1000, 0x2000, 0x1800, 0x7FFF, -0x8000, 0x10000,
         0x100000, -0x100000, 0x7FFFFFFF, -0x80000000]


def arguments(sig, enums, seed):
    """Argument words for one run."""
    ret, params, this = sig
    out, pointers = [], []

    def pointer(i, null):
        h = mix(i, seed)
        if null and h % 12 == 0:
            return 0
        if pointers and h % 12 == 1:
            return pointers[h >> 8 & 0xFF if (h >> 8 & 0xFF) < len(pointers) else 0]
        p = HEAP + (mix(i + 50, seed) & 0x00FFFFF0)
        pointers.append(p)
        return p
    if by_memory(ret, enums):
        out.append(pointer(99, False))
    if this:
        out.append(pointer(0, False))
    for i, t in enumerate(params, 1):
        t = plain(t)
        if t.endswith('&'):
            out.append(pointer(i, False))
        elif '::*)' in t:                               # a member function: a virtual one or not
            h = mix(i + 100, seed)
            out += [h % 20 * 4, 1] if h & 0x100 else [STUBS + (h >> 12 << 2 & 0xFFC), 0]
        elif t.endswith('*') or '(*)' in t:
            out.append(pointer(i, True))
        elif t in SCALAR or t in enums or t.split('::')[-1] in enums:
            size, signed = SCALAR.get(t, (4, 0))
            h, v = mix(i + 100, seed), mix(i + 200, seed)
            if t == 'bool':
                out.append(h & 1)
                continue
            if t not in SCALAR:
                out.append(h % 8)
                continue
            x = EDGES[v % len(EDGES)] if h % 4 < 2 else (v >> (h >> 4 & 31)) * (-1 if h >> 9 & 1 else 1)
            if h % 16 == 3 and i > 1 and out:
                x = out[-1]                             # equal to its neighbor
            if size == 8:
                x = x * (mix(i + 300, seed) >> 8) if h & 0x800 else x
                out += [x & 0xFFFFFFFF, x >> 32 & 0xFFFFFFFF]
                continue
            x &= (1 << size * 8) - 1
            if signed and x >> (size * 8 - 1):
                x -= 1 << size * 8
            out.append(x & 0xFFFFFFFF)
        else:
            raise ValueError(f'parameter type {t}')
    return out


# ---------------------------------------------------------------- which registers a function reads

MD_ARM = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_ARM)
MD_THUMB = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)
MD_ARM.detail = MD_THUMB.detail = True
REGS = {getattr(capstone.arm, f'ARM_REG_R{i}'): i for i in range(4)}


@functools.lru_cache(None)
def used_args(module, addr, depth=3):
    """How many of r0-r3 a function of the game reads before setting them."""
    game = the_game()
    f = game.at.get((module, addr & ~1))
    if not f:
        return None
    s = game.sections[module]
    seen, work, live = {}, [(f.addr, 0)], 0
    when, held, pool = None, 0, {}                      # set under a condition that still holds; constants
    md = MD_THUMB if f.thumb else MD_ARM
    while work:
        a, done = work.pop()
        while f.addr <= a < f.addr + f.size:
            if a in seen and seen[a] & done == seen[a]:
                break
            seen[a] = done & seen.get(a, 15)
            ins = next(md.disasm(s.image[a - s.base:a - s.base + 4], a, 1), None)
            if ins is None:
                break
            rd, wr = ins.regs_access()
            always = ins.cc in (capstone.arm.ARM_CC_AL, capstone.arm.ARM_CC_INVALID)
            text = ins.mnemonic + ' ' + ins.op_str
            reads = 0
            for r in rd:
                if r in REGS:
                    reads |= 1 << REGS[r]
            saves = re.match(r'(push|stmdb sp!)', text)
            if ins.cc != when:
                when, held = ins.cc, 0
            if not (saves and reads != 15):
                live |= reads & ~done & ~held
            lit = re.match(r'ldr (\w+), \[pc, #(0x[0-9a-f]+|\d+)\]', text) or re.match(r'ldr (\w+), \[pc\]()', text)
            if lit:
                at = (a + (4 if f.thumb else 8) & ~3) + int(lit.group(2) or '0', 0)
                pool[lit.group(1)] = s.u32(at) if s.contains(at, 4) else 0
            tail = re.match(r'bx (\w+)', text)
            if tail and tail.group(1) in pool and depth:
                mod = game.owner(pool[tail.group(1)] & ~1, module)
                live |= ((1 << (mod and used_args(mod, pool[tail.group(1)], depth - 1) or 0)) - 1) & ~done
            m = re.match(r'(blx?|b)(\w\w)? #(0x[0-9a-f]+)', text)
            target = int(m.group(3), 16) if m else None
            if m and (m.group(1) != 'b' or not f.addr <= target < f.addr + f.size):
                mod = game.owner(target, module)
                n = used_args(mod, target, depth - 1) if mod and depth else 0
                live |= ((1 << (n or 0)) - 1) & ~done
                if m.group(1) == 'b':
                    if always:
                        break
                else:
                    done = 15
            elif m:
                work.append((target, done))
                if always:
                    break
            elif always and re.match(r'(bx |pop.*pc|ldm.*pc|ldr pc|mov pc|add pc)', text) or (f.thumb and re.match(r'(bx|pop.*pc)', text)):
                break
            elif text.startswith('blx'):
                done = 15
            for r in wr:
                if r in REGS:
                    held |= 1 << REGS[r]
                    if always:
                        done |= 1 << REGS[r]
            if re.match(r'(cmp|cmn|tst|teq|bl)', text) or ins.update_flags:
                when = None
            a += ins.size
    return live.bit_length()


# ---------------------------------------------------------------- comparing

def word(v):
    return 'stack' if STACK <= v < STACK + STACK_SIZE else v


class Did:
    """Everything a run did."""

    def __init__(self, e, r):
        self.status, self.bad, self.pc, self.r0, self.r1 = r.status, r.badAddr, r.badPc, r.r0, r.r1
        c, i, w = e.calls(), e.ios(), e.writes()
        self.calls = [tuple(c[k * 6 + j] for j in range(6)) for k in range(r.calls)]
        self.io = [tuple(i[k * 3 + j] for j in range(3)) for k in range(r.io)]
        self.writes = {w[k * 3]: (w[k * 3 + 1], w[k * 3 + 2]) for k in range(r.writes)}


def argument_words(sig, enums):
    """How many words of arguments a function takes, or None when that isn't clear."""
    ret, params, this = sig
    n = this + by_memory(ret, enums)
    for t in map(plain, params):
        if t[-1:] in ('*', '&') or '(*)' in t or t in enums or t.split('::')[-1] in enums:
            n += 1
        elif '::*)' in t:
            n += 2
        elif t in SCALAR:
            n += 2 if SCALAR[t][0] == 8 else 1
        else:
            return None
    return n


KINDS = {'long long': 6, 'unsigned long long': 6, 'bool': 1, 'unsigned char': 2, 'signed char': 3, 'char': 3, 'unsigned short': 4, 'short': 5}


def unset(v):
    """Whether the game's value is what a register held that nothing set (see the engine): made-up data led where the game never goes."""
    return 0x5AFE0004 <= v < 0x5AFE000D


def compare(game, module, ret, a, b, name='', takes={}, lo=0, hi=0):
    """The first difference between the game's run and ours, or None."""
    if b.status:
        return f'ours stopped: {STATUS[b.status]} {b.bad:#x} at {b.pc:#x}'
    for k, (x, y) in enumerate(zip(a.calls, b.calls)):
        if x[0] & ~1 != y[0] & ~1:
            return f'call {k}: the game calls {game.name_of(x[0] & ~1, module) or hex(x[0])}, ours {game.name_of(y[0] & ~1, module) or hex(y[0])}'
        mod = game.owner(x[0] & ~1, module)
        n = takes.get(x[0] & ~1)
        if n is None:
            n = used_args(mod, x[0] & ~1) if mod else None
        n = n if n is None else min(n, 4)
        for j in range((x[1] != x[0] and x[1] != x[0] & ~1) if n is None else n):       # r0 may still hold the address
            if word(x[1 + j]) != word(y[1 + j]) and not x[5] >> j & 1 and not unset(x[1 + j]):          # nobody set that register: not an argument
                return f'call {k} ({game.name_of(x[0] & ~1, module) or hex(x[0])}): argument {j} is {x[1 + j]:#x} in the game, {y[1 + j]:#x} in ours'
    if len(a.calls) != len(b.calls):
        return f'the game makes {len(a.calls)} calls, ours {len(b.calls)}'
    if a.io != b.io:
        k = next((k for k, (x, y) in enumerate(zip(a.io, b.io)) if x != y), min(len(a.io), len(b.io)))
        return f'hardware write {k}: {[tuple(map(hex, x)) for x in a.io[k:k + 1]]} in the game, {[tuple(map(hex, x)) for x in b.io[k:k + 1]]} in ours'
    for addr in sorted(set(a.writes) | set(b.writes)):
        x = a.writes.get(addr) or (b.writes[addr][1],) * 2
        y = b.writes.get(addr) or (a.writes[addr][1],) * 2
        if word(x[0]) != word(y[0]) and not unset(x[0]):
            if lo <= x[0] < hi and OURS <= y[0] < OURS + 0x200000:
                continue            # a return address that a callee keeps
            if re.search(r'D[012]Ev$', name) and (game.name_of(x[0] - 8, module) or '').startswith('_ZTV'):
                continue            # an empty destructor: clang doesn't set the table of an object that ends
            return f'memory at {addr:#x}: {x[0]:#x} in the game, {y[0]:#x} in ours'
    if ret == 'void':
        return None
    t = plain(ret)
    size, _ = SCALAR.get(t, (4, 0))
    mask = 0xFFFFFFFF
    if t == 'bool' and bool(a.r0 & 0xFF) == bool(b.r0 & 0xFF):
        return None                 # ours makes any set byte 1
    if word(a.r0 & mask) != word(b.r0 & mask) and not unset(a.r0) or (size == 8 and a.r1 != b.r1):
        return f'returns {a.r0:#x} in the game, {b.r0:#x} in ours'
    return None


def load_world(module, obj, sigs=None, enums=()):
    """Puts a module, what it runs with and our code in memory; returns how many words the known functions take."""
    e, game = engine(), the_game()
    e.clearImage()
    starts = [f.addr for m in game.modules_for(module) for f in game.functions if f.module == m]
    e.functionStarts((ctypes.c_uint32 * len(starts))(*starts), len(starts))
    changed = game.changed()
    e.writable((ctypes.c_uint32 * len(changed))(*changed), len(changed))
    e.resultKind(0, 0)
    takes = {}
    for name, sig in (sigs or {}).items():
        f = target_of(name, module)
        if f and f.module in game.modules_for(module):
            takes[f.addr] = argument_words(sig, enums)
            if plain(sig[0]) in KINDS:
                e.resultKind(f.addr, KINDS[plain(sig[0])])
    for m in game.modules_for(module):
        s = game.sections[m]
        e.load(s.base, bytes(s.image), len(s.image))
    these = [a & ~1 for m, a, n in game.symbols if re.search(r'[CD][12]E', n)]
    e.returnsThis((ctypes.c_uint32 * len(these))(*these), len(these))
    size = (obj.veneers - OURS + 0x7F) & ~0x7F
    e.load(OURS, bytes(obj.image[:size]), size)
    return takes


def test(f, entry, sig, enums, obj, runs=RUNS, name='', takes={}, limit=0):
    """(grade, note, coverage) of one function."""
    # What a call through a pointer returns is made up. When the code reads it as a bool or another narrow type,
    # only values of that type tell anything: those are tried when full words don't give the same result.
    first = None
    for kind, what in enumerate(('', 'bool', 'u8', 's8', 'u16', 's16')):
        engine().stubKind(kind)
        grade, note, reached = test_with(f, entry, sig, enums, obj, runs, name, takes, limit)
        if grade != 'WRONG':
            return grade, note + (f', calls through pointers return {what}' if kind else ''), reached
        first = first or (grade, note, reached)
        if not engine().stubCalled():
            break
    engine().stubKind(0)
    return first


def test_with(f, entry, sig, enums, obj, runs, name, takes, limit):
    e, game = engine(), the_game()
    start = f.addr | f.thumb
    cover = (ctypes.c_uint8 * (f.size // 2 + 1))()
    good = {0: 0, 1: 0}
    ret = 'void' if by_memory(sig[0], enums) else sig[0]
    why, forever = {}, 0
    end = obj.veneers
    e.function(f.addr, f.addr + f.size)
    for mock in (0, 1):
        bad, until = 0, time.monotonic() + limit
        if mock and good[0] >= runs // 2 and re.search(r'D[012]Ev$', name):
            break                       # clang leaves out calls to empty destructors
        for n in range(runs):
            if limit and time.monotonic() > until:
                break                               # fewer runs: the note says how many
            seed = n * 2 + mock + 1
            args = arguments(sig, enums, seed)
            words = (ctypes.c_uint32 * max(len(args), 1))(*args)
            r = Result()
            e.run(start, words, len(args), seed, mock, 1, f.addr, f.addr + f.size, OURS, end, 20000, cover, ctypes.byref(r))
            if r.status == 1 and mock:              # it may be meant to go on forever: what it calls tells
                a = Did(e, r)
                e.run(entry, words, len(args), seed, mock, 0, f.addr, f.addr + f.size, OURS, end, 20000, None, ctypes.byref(r))
                b = Did(e, r)
                n = min(len(a.calls), len(b.calls))
                if b.status == 1 and n >= 8:
                    m = min(len(a.io), len(b.io))
                    a.calls, b.calls, a.io, b.io, a.writes, b.writes, b.status = a.calls[:n], b.calls[:n], a.io[:m], b.io[:m], {}, {}, 0
                    diff = compare(game, f.module, 'void', a, b, name, takes)
                    if diff:
                        return 'WRONG', f'mocked run {seed} ({", ".join(hex(x) for x in args)}): {diff}', 0
                    forever += 1
                    good[mock] += 1
                    continue
                r.status = 1
            if r.status:
                why[STATUS[r.status]] = why.get(STATUS[r.status], 0) + 1
                bad += 1
                if bad >= max(24, runs // 4) and not good[mock]:
                    break                   # it never gets anywhere in this mode
                continue
            a = Did(e, r)
            e.run(entry, words, len(args), seed, mock, 0, f.addr, f.addr + f.size, OURS, end, 80000, None, ctypes.byref(r))
            diff = compare(game, f.module, ret, a, Did(e, r), name, takes, f.addr, f.addr + f.size)
            if diff:
                return 'WRONG', f'{"mocked " if mock else ""}run {seed} ({", ".join(hex(x) for x in args)}): {diff}', 0
            good[mock] += 1
    code = [a for a in range(0, f.size, 2 if f.thumb else 4) if not is_pool(f, f.addr + a)]
    until = time.monotonic() + (limit or 4)
    first = int(sig[2]) + by_memory(sig[0], enums)
    objects = (1 << first) - 1
    if all(argument_words(('void', [t], False), enums) == 1 for t in sig[1]):
        objects |= sum(1 << (first + i) for i, t in enumerate(sig[1]) if plain(t).endswith('&'))
    left = ctypes.c_uint32(3000)
    for k in range(0 if f.thumb else 16):               # worlds made for the branches that chance didn't reach
        mock, n = 1 - k % 2, k // 2
        if not good[mock] or mock and re.search(r'D[012]Ev$', name):
            continue
        seed = n * 2 + mock + 1
        args = arguments(sig, enums, seed)
        words = (ctypes.c_uint32 * max(len(args), 1))(*args)
        e.steerBegin(k == 0, objects)
        r = Result()
        while time.monotonic() < until and e.steer(start, words, len(args), seed, mock, f.addr, f.addr + f.size, OURS, end, 20000, cover,
                                                   ctypes.byref(left), ctypes.byref(r)):
            a = Did(e, r)
            e.run(entry, words, len(args), seed, mock, 0, f.addr, f.addr + f.size, OURS, end, 80000, None, ctypes.byref(r))
            diff = compare(game, f.module, ret, a, Did(e, r), name, takes, f.addr, f.addr + f.size)
            if diff:
                return 'WRONG', f'steered {"mocked " if mock else ""}run {seed} ({", ".join(hex(x) for x in args)}): {diff}', 0
            good[mock] += 1
    reached = sum(1 for a in code if cover[a // 2]) / max(len(code), 1)
    if not sum(good.values()):
        return 'untested', f'the game never finished: {why}', reached
    note = f'{good[0]}+{good[1]} runs, {reached:.0%} reached' + (f', {forever} without an end' if forever else '')
    if reached < 0.75:
        return 'partial', note, reached
    return ('equivalent' if good[0] >= runs // 8 else 'mocked'), note, reached


@functools.lru_cache(None)
def pools(module, addr):
    from brief import words
    game = the_game()
    return {a for a, text, _ in words(game, game.at[(module, addr)]) if text.startswith('.word')}


def is_pool(f, a):
    return (a & ~3) in pools(f.module, f.addr)


def compile_unit(path):
    obj = os.path.join(OBJ, os.path.relpath(path, SRC))[:-4] + '.o'
    os.makedirs(os.path.dirname(obj), exist_ok=True)
    r = subprocess.run([CLANG, *FLAGS, '-I', os.path.join(ROOT, 'include'), '-c', path, '-o', obj], capture_output=True, text=True)
    return obj, r.returncode, r.stderr


def target_of(name, module):
    """The game's function a function of ours stands for."""
    game = the_game()
    m = re.search(r'fn_(?:(ov\d{3})_)?([0-9A-F]{8})', name)
    key = (m.group(1) or '', int(m.group(2), 16)) if m else game.by_name.get(name)
    if key is None:
        return None
    mod = key[0] or game.owner(key[1], module)
    return game.at.get((mod, key[1] & ~1))


def unit(path, only=None, diff=None):
    """[(name, function or None, grade, note)] of one unit."""
    try:
        obj, code, err = compile_unit(path)
        if code:
            return [(os.path.basename(path), None, 'WRONG', 'does not compile:\n' + err)]
        game = the_game()
        module = None
        for line in open(path, encoding='utf-8'):
            m = re.match(r'// (ov\d{3})\b', line)
            if m:
                module = m.group(1)
                break
        o = Obj(obj, module)
        sigs, enums = signatures(path)
        out = [('warning', None, '', err)] if err.strip() else []
        loaded = None
        for name, (entry, size) in o.functions().items():
            f = target_of(name, module)
            if f is None or (only and only not in name):
                continue
            if loaded != f.module:
                loaded, takes = f.module, load_world(f.module, o, sigs, enums)
            if name not in sigs:
                out.append((name, f, 'untested', 'no signature'))
                continue
            try:
                if o.image[entry - OURS:entry - OURS + 4] == b'\xfe\xde\xff\xe7':
                    raise ValueError('the deleting destructor of an abstract class, which clang leaves out')
                grade, note, _ = test(f, entry, sigs[name], enums, o, name=name, takes=takes)
            except ValueError as x:
                grade, note = 'untested', str(x)
            out.append((name, f, grade, note))
            if diff and diff in name:
                write_diff(name, f, o, entry, size)
        if not only:
            out += check_data(o, module)
        if o.missing:
            out.append((os.path.basename(path), None, 'WRONG', 'no such name: ' + ', '.join(sorted(o.missing))))
        return out
    except Exception:
        return [(os.path.basename(path), None, 'WRONG', traceback.format_exc())]


def write_diff(name, f, o, entry, size):
    from brief import words
    d = os.path.join(ROOT, 'build', 'diff')
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, name[:120] + '.txt'), 'w', encoding='utf-8') as out:
        out.write('THE GAME\n')
        out.writelines(f'{a:08X}  {t:<38} {n}\n' for a, t, n in words(the_game(), f))
        out.write('\nOURS\n')
        for i in MD_ARM.disasm(bytes(o.image[entry - OURS:entry - OURS + size]), entry):
            out.write(f'{i.address:08X}  {i.mnemonic} {i.op_str}\n')


def same_destructor(a, b, module):
    """Whether two table entries are the two forms (whole object, base) of one destructor: clang uses one for both."""
    game = the_game()
    at, to = (int.from_bytes(x, 'little') for x in (a, b))
    a, b = (game.name_of(x, module) or '' for x in (at, to))
    if re.search('D[12]Ev$', a) and a[:-3] == b[:-3] and re.search('D[12]Ev$', b):
        return True
    f = game.at.get((game.owner(to, module), to))
    if f and f.size <= 48 and re.search('D[12]Ev$', a) and re.search('D[12]Ev$', b):       # an empty one that only calls its base's
        s = game.sections[f.module]
        return any(w >> 24 == 0xEB and (f.addr + 4 * i + 8 + ((w << 8 & 0xFFFFFFFF ^ 0x80000000) - 0x80000000 >> 6)) & 0xFFFFFFFF == at
                   for i, w in enumerate(struct.unpack_from(f'<{f.size // 4}I', s.image, f.addr - s.base)))
    return False


def check_data(o, module):
    """Tables and constants of ours that have an address in the game: the bytes must be the game's."""
    game, out = the_game(), []
    for name, info, x, val, size in o.sym:
        if info & 15 != 1 or not size or not 0 < x < 0xFF00 or o.sec[x]['type'] == 8 or name not in game.by_name:
            continue
        addr = game.by_name[name][1]
        m = game.owner(addr, module)
        if not m or not game.sections[m].contains(addr, size):
            continue
        at = o.sec[x]['addr'] + val - OURS
        theirs = game.sections[m].image[addr - game.sections[m].base:][:size]
        ours = bytes(o.image[at:at + size])
        k = next((k for k in range(0, size, 4) if ours[k:k + 4] != theirs[k:k + 4] and
                  any(theirs[k:k + 4]) and not same_destructor(ours[k:k + 4], theirs[k:k + 4], module)), None)
        out.append((name, None, 'data' if k is None else 'WRONG',
                    f'{size} bytes the same' if k is None else f'differs from the game at +{k:#x}'))
    return out


def units(text=''):
    out = []
    for d, _, names in os.walk(SRC):
        out += [os.path.join(d, n) for n in names if n.endswith('.cpp')]
    return sorted(p for p in out if text.lower() in os.path.relpath(p, SRC).replace('\\', '/').lower())


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('unit', nargs='?', default='')
    p.add_argument('--fn')
    p.add_argument('--diff')
    p.add_argument('--jobs', type=int, default=8)
    p.add_argument('--quiet', action='store_true', help='only what is wrong, and the totals')
    a = p.parse_args()
    paths = units(a.unit)
    grades, sizes, rows = {}, {}, []
    with cf.ProcessPoolExecutor(min(a.jobs, max(len(paths), 1))) as pool:
        for path, res in zip(paths, pool.map(unit, paths, [a.fn or a.diff] * len(paths), [a.diff] * len(paths))):
            print(os.path.relpath(path, SRC).replace('\\', '/'))
            for name, f, grade, note in res:
                if name == 'warning':
                    print(note)
                    continue
                if f:
                    rows.append((f.module, f.addr, f.size, grade))
                grades[grade] = grades.get(grade, 0) + 1
                sizes[grade] = sizes.get(grade, 0) + (f.size if f else 0)
                if not a.quiet or grade in ('WRONG', 'untested'):
                    print(f'  {grade:<11}{name:<60} {note}')
    print(', '.join(f'{n} {g} ({sizes[g]} bytes)' for g, n in sorted(grades.items())))
    if not (a.unit or a.fn or a.diff):
        with open(os.path.join(ROOT, 'config', 'progress.tsv'), 'w', encoding='utf-8', newline='\n') as out:
            for m, addr, size, g in sorted(set(rows)):
                out.write(f'{m}\t{addr:08X}\t{size}\t{g}\n')
    return 1 if grades.get('WRONG') else 0


if __name__ == '__main__':
    sys.exit(main())
