"""Turns the game's LLVM code from "x32" (x86-64 with 32-bit pointers) into arm64 code with 32-bit pointers, for build.py.

An arm64 program can't have the DS's addresses: macOS keeps the first 4 GB of every program empty, and Android's own runtime is there. So
the DS's memory is somewhere else, at a multiple of 4 GB that x28 holds while the game runs, and what the game has as a pointer stays the DS's
address: every access adds x28 to it. The layout of the structures is x32's, so the front end is the same for both.

The compiler's 32-bit mode for arm64 believes that addresses fit into 32 bits, which those of the stack, of variables and of functions
don't here. Nothing may come of that: an access takes only the lower half (the "uxtw" below), pointers in memory are 32 bits, and where one
becomes a number, a piece of assembly hides from the compiler where it is from.
"""
import re

TRIPLE = 'aarch64-unknown-linux-gnu_ilp32'
LAYOUT = 'e-m:e-p:32:32-p270:32:32-p271:32:32-p272:64:64-i8:8:32-i16:16:32-i64:64-i128:128-n32:64-S128-Fn32'
# x18 is the system's. x24 to x27 are free so that what a thread keeps fits where the DS has r1 to r12 (pc/game/ContextArm64.S).
FEATURES = ','.join(f'+reserve-x{n}' for n in (18, 24, 25, 26, 27, 28))
WIDE = 'ptr addrspace(272)'
ADDRESS = 'asm "add ${0:x}, x28, ${1:w}, uxtw", "=r,r"'
HIDE = 'asm "", "=r,0"'

NAME = r'[%@](?:"[^"]*"|[-\w.$]+)'
GEP = re.compile(r'^\s*(%[-\w.$]+) = getelementptr (?:inbounds |nusw |nuw )*i8, ptr (%[-\w.$]+), i32 (\d+)$')
FUNCTION_ATTRIBUTES = re.compile(r'memory\([^)]*\)|\b(?:nofree|norecurse|nosync|willreturn|speculatable|nocallback|mustprogress|noredzone|'
                                 r'null_pointer_is_valid|nocreateundeforpoison)\b|allocsize\(\d+\)|"(?:target-cpu|target-features|tune-cpu|'
                                 r'min-legal-vector-width|no-trapping-math|stack-protector-buffer-size)"="[^"]*"')
PARAMETER_ATTRIBUTES = re.compile(r' (?:noalias|nofree|readonly|readnone|writeonly|writable|nonnull|dead_on_unwind|returned|'
                                  r'captures\((?:[^()]|\([^()]*\))*\)|initializes\((?:[^()]|\([^()]*\))*\)|dead_on_return(?:\(\d+\))?|'
                                  r'dereferenceable(?:_or_null)?\(\d+\)|range\((?:[^()]|\([^()]*\))*\))(?=[ ,)])')
KEPT = 'nounwind "no-builtins" "no-jump-tables"="false"'


def split(text):
    """At the commas that are in no bracket."""
    parts, depth, quoted, start = [], 0, False, 0
    for i, c in enumerate(text):
        if c == '"':
            quoted = not quoted
        elif quoted:
            continue
        elif c in '([{<':
            depth += 1
        elif c in ')]}>':
            depth -= 1
        elif c == ',' and depth == 0:
            parts.append(text[start:i].strip())
            start = i + 1
    parts.append(text[start:].strip())
    return parts


def closing(text, at):
    """Where the bracket at this place is closed."""
    depth, quoted = 0, False
    for i in range(at, len(text)):
        c = text[i]
        if c == '"':
            quoted = not quoted
        elif not quoted:
            depth += (c in '([{') - (c in ')]}')
            if depth == 0:
                return i
    raise ValueError(text)


def value_of(operand):
    """The value of "ptr noundef align 4 %5"."""
    m = re.search(r'(' + NAME + r'|null|inttoptr \(.*\)|getelementptr .*\(.*\))$', operand)
    if not m:
        raise ValueError(operand)
    return m[1]


class Function:
    def __init__(self, unit, fields):
        self.unit, self.fields, self.out, self.count, self.used = unit, fields, [], 0, set()

    def name(self):
        self.count += 1
        return f'%pc.w{self.count}'

    def number(self, pointer, indent):
        """The lower half of a pointer."""
        m = re.fullmatch(r'inttoptr \(i32 (-?\d+) to ptr\)', pointer)
        if m:
            return m[1]
        if pointer == 'null':
            return '0'
        n = self.name()
        self.out.append(f'{indent}{n} = ptrtoint ptr {pointer} to i32')
        return n

    def wide(self, pointer, indent, offset=0):
        """The same place as an address of this computer's."""
        if pointer in self.fields and offset + self.fields[pointer][1] < 4096:
            pointer, more = self.fields[pointer]
            offset += more
        number = self.number(pointer, indent)
        a, p = self.name(), self.name()
        self.out.append(f'{indent}{a} = call i64 {ADDRESS}(i32 {number}) #9000')
        self.out.append(f'{indent}{p} = inttoptr i64 {a} to {WIDE}')
        return self.at(p, offset, indent)

    def at(self, wide, offset, indent):
        if not offset:
            return wide
        q = self.name()
        self.out.append(f'{indent}{q} = getelementptr i8, {WIDE} {wide}, i64 {offset}')
        return q

    def pieces(self, size):
        at = 0
        while at < size:
            n = next(n for n in (8, 4, 2, 1) if n <= size - at)
            yield at, n
            at += n

    def line(self, line):
        indent = line[:len(line) - len(line.lstrip())]
        text = line.strip()
        m = re.match(r'(?:(%\S+) = )?(?:tail |musttail |notail )?(\w+) ?(.*)$', text)
        if not m:
            return self.out.append(line)
        result, what, rest = m.groups()
        if what == 'load':
            parts = split(rest)
            pointer = parts[1][4:]
            align = next((', ' + p for p in parts[2:] if p.startswith('align ')), '')
            if not parts[1].startswith('ptr ') or 'volatile' in parts[0]:
                raise SystemExit(f'{self.unit}: an unknown load: {text}')
            p = self.wide(pointer, indent)
            return self.out.append(f'{indent}{result} = load {parts[0]}, {WIDE} {p}{align}')
        if what == 'store':
            parts = split(rest)
            align = next((', ' + p for p in parts[2:] if p.startswith('align ')), '')
            if not parts[1].startswith('ptr ') or 'volatile' in parts[0]:
                raise SystemExit(f'{self.unit}: an unknown store: {text}')
            p = self.wide(parts[1][4:], indent)
            return self.out.append(f'{indent}store {parts[0]}, {WIDE} {p}{align}')
        if what in ('atomicrmw', 'cmpxchg', 'fence', 'va_arg', 'indirectbr', 'invoke'):
            raise SystemExit(f'{self.unit}: not known here: {text}')
        if what == 'ptrtoint':                      # (its upper half isn't empty: the compiler shall not think so)
            n = self.name()
            self.out.append(f'{indent}{n} = {re.sub(r", !.*$", "", text.split(" = ", 1)[1])}')
            return self.out.append(f'{indent}{result} = call i32 {HIDE}(i32 {n}) #9000')
        if what in ('zext', 'sext', 'or', 'add', 'shl') and 'ptrtoint (' in rest and 'i64' in rest:
            m = re.fullmatch(r'(?:nneg )?i32 (ptrtoint \(ptr .* to i32\)) to i64', rest)
            if not m:
                raise SystemExit(f'{self.unit}: not known here: {text}')
            n = self.name()
            self.out.append(f'{indent}{n} = call i32 {HIDE}(i32 {m[1]}) #9000')
            return self.out.append(f'{indent}{result} = {what} i32 {n} to i64')
        if what == 'call':
            return self.call(indent, text, result, rest)
        self.out.append(line)

    def call(self, indent, text, result, rest):
        rest = re.sub(r', ![\w.]+ !\d+', '', rest)
        intrinsic = re.search(r'@llvm\.([a-z_.]+)', rest)
        if intrinsic:
            kind = intrinsic[1]
            if kind.startswith(('lifetime', 'invariant', 'assume', 'experimental.noalias')):
                return
            if kind.startswith(('memcpy', 'memmove', 'memset')):
                return self.block(indent, rest, kind.split('.')[0])
            if kind.startswith('va_start'):
                # The front end reads x32's list: behind its six registers all is in one row. That row is made here.
                room, list_ = self.name(), value_of(split(rest[rest.index('(') + 1:-1] if rest.endswith(')') else
                                                          rest[rest.index('(') + 1:rest.rindex(')')])[0])
                self.out.append(f'{indent}{room} = alloca [24 x i64], align 16')
                self.out.append(f'{indent}{room}l = alloca [8 x i32], align 16')
                self.out.append(f'{indent}call void @llvm.va_start.p0(ptr {room}l)')
                self.out.append(f'{indent}call void @PC_variables(ptr {list_}, ptr {room}l, ptr {room})')
                self.used.add('declare dso_local void @PC_variables(ptr, ptr, ptr)')
                return
            if kind.startswith('va_end'):
                return
            return self.out.append(indent + (f'{result} = ' if result else '') + 'call ' + rest)
        # (attributes and a type, then what is called)
        at, depth = 0, 0
        while at < len(rest):
            m = re.compile(NAME).match(rest, at)
            if m and depth == 0 and rest[m.end():m.end() + 1] == '(':
                break
            depth += (rest[at] in '([{<') - (rest[at] in ')]}>')
            at += 1
        else:
            if ' asm ' in ' ' + rest:
                return self.out.append(indent + text)
            raise SystemExit(f'{self.unit}: an unknown call: {text}')
        head, callee, tail = rest[:at].strip(), m[0], rest[m.end():]
        if callee[0] == '@':
            return self.out.append(f'{indent}{f"{result} = " if result else ""}call {head} {callee}{tail}')
        p = self.wide(callee, indent)
        m = re.match(r'((?:(?:noundef|zeroext|signext|nonnull|noalias|align \d+|dereferenceable(?:_or_null)?\(\d+\)|range\(.*?\)\)?) )*)(.*)$', head)
        self.out.append(f'{indent}{f"{result} = " if result else ""}call {m[1]}addrspace(272) {m[2]} {p}{tail}')

    def block(self, indent, rest, kind):
        start = rest.index('(', rest.index('@llvm.'))
        parts = split(rest[start + 1:closing(rest, start)])
        to, size = value_of(parts[0]), parts[2].split()[-1]
        if parts[3] != 'i1 false':
            raise SystemExit(f'{self.unit}: a volatile block')
        if kind == 'memset':
            value = parts[1].split()[-1]
            if size.isdigit() and value.lstrip('-').isdigit() and int(size) <= 128:
                p = self.wide(to, indent)
                for at, n in self.pieces(int(size)):
                    number = int.from_bytes(bytes([int(value) & 255]) * n, 'little')
                    self.out.append(f'{indent}store i{n * 8} {number}, {WIDE} {self.at(p, at, indent)}, align 1')
                return
            self.used.add('declare dso_local void @MI_CpuFill8(ptr, i8 zeroext, i32)')
            return self.out.append(f'{indent}call void @MI_CpuFill8(ptr {to}, i8 zeroext {value}, i32 {size})')
        source = value_of(parts[1])
        if size.isdigit() and int(size) <= 128:
            p, q, values = self.wide(to, indent), self.wide(source, indent), []
            for at, n in self.pieces(int(size)):
                v = self.name()
                place = self.at(q, at, indent)
                self.out.append(f'{indent}{v} = load i{n * 8}, {WIDE} {place}, align 1')
                values.append((at, n, v))
            for at, n, v in values:
                self.out.append(f'{indent}store i{n * 8} {v}, {WIDE} {self.at(p, at, indent)}, align 1')
            return
        self.used.add(f'declare dso_local ptr @{kind}(ptr, ptr, i32)')
        n = self.name()
        self.out.append(f'{indent}{n} = call ptr @{kind}(ptr {to}, ptr {source}, i32 {size})')


def convert(text, unit):
    text = re.sub(r'^target datalayout = .*$', f'target datalayout = "{LAYOUT}"', text, flags=re.M)
    text = re.sub(r'^target triple = .*$', f'target triple = "{TRIPLE}"', text, flags=re.M)
    # (without the registers for floating point where nothing needs them: a thread doesn't keep them)
    features = ('+fp-armv8,+neon,' if re.search(r'\b(?:float|double)\b', text) else '-fp-armv8,-neon,') + FEATURES
    out, inside, used = [], None, set()
    lines = text.split('\n')
    for i, line in enumerate(lines):
        if line.startswith(('define ', 'declare ')):
            line = PARAMETER_ATTRIBUTES.sub('', PARAMETER_ATTRIBUTES.sub('', line))
            if line.startswith('declare ') and re.search(r'@llvm\.(mem|lifetime|invariant|assume|experimental|va_end)', line):
                continue
            if line.startswith('define '):
                fields = {}
                for j in range(i + 1, len(lines)):
                    if lines[j] == '}':
                        break
                    m = GEP.match(lines[j])
                    if m:
                        fields[m[1]] = (m[2], int(m[3]))
                inside = Function(unit, fields)
            out.append(line)
        elif line == '}':
            out += inside.out + [line]
            used |= inside.used
            inside = None
        elif inside is not None:
            if line and not line.startswith(('  ', '\t')) or line.lstrip().startswith((';', 'i', ']')) and not re.match(r'\s+i\w+ ?=', line):
                inside.out.append(line)             # (a label, or a line of a switch)
            else:
                inside.line(PARAMETER_ATTRIBUTES.sub('', PARAMETER_ATTRIBUTES.sub('', line)))
        elif line.startswith('attributes '):
            head, body = line.split(' = { ', 1)
            keep = ' '.join(FUNCTION_ATTRIBUTES.sub('', body.rsplit('}', 1)[0]).split())
            out.append(f'{head} = {{ {keep} "target-cpu"="generic" "target-features"="{features}" }}')
        else:
            out.append(line)
    text = '\n'.join(out)
    for d in sorted(used):
        if not re.search(r'^(define|declare) .*' + re.escape(re.search(r'@\w+', d)[0]) + r'\(', text, re.M):
            text += d + '\n'
    return text + 'attributes #9000 = { nounwind memory(none) }\n'


# What the assembly may not have: registers that a thread doesn't keep, and accesses by an address that isn't one of this computer's.
KEPT_WRONG = re.compile(r'\b(?:[dsqv](?:8|9|1[0-5])(?:\.\w+)?|[wx](?:18|24|25|26|27))\b')


def check(assembly, unit):
    for line in assembly.split('\n'):
        line = line.split('//')[0]
        if line.startswith('\t') and not line.startswith('\t.') and KEPT_WRONG.search(line):
            raise SystemExit(f'{unit}: a register that threads don\'t keep: {line.strip()}')
