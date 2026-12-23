#!/usr/bin/env python3
"""Compiles the game for the PC: build.py [-o build/pc/game.elf]

The result is x86-64 code with 32-bit pointers ("x32"), linked for fixed addresses: the variables and tables into the first
part of the DS's main memory, where the game's own were, the code outside of the DS's memory. pc/host loads it and is the
console around it. The pictures and tables that config/assets.txt names stay out of it: the host fills them in from the ROM.

Every volatile access of the game becomes a call of PC_read... or PC_write... (include/PC/Port.hpp): most of them are the
hardware's registers, the others are variables that a loop waits for. Shifts and divisions get the ARM's results where the
PC's differ: a shift by 32 or more leaves nothing, a division by 0 gives the dividend back and doesn't stop the program.
"""
import concurrent.futures
import glob
import hashlib
import os
import re
import struct
import subprocess
import sys

TOOLS = os.environ.get('NSMB_CLANG_BIN', 'C:/msys64/ucrt64/bin')
CLANG = os.path.join(TOOLS, 'clang.exe' if os.name == 'nt' else 'clang')
LLD = os.path.join(TOOLS, 'ld.lld.exe' if os.name == 'nt' else 'ld.lld')
OUT = 'build/pc'
FLAGS = '''--target=x86_64-unknown-linux-gnux32 -DNSMB_PC -march=x86-64-v2 -mno-red-zone -O2 -std=gnu++98 -ffreestanding
    -fno-builtin -fno-exceptions -fno-rtti -fsigned-char -fshort-wchar -fno-strict-aliasing -ffunction-sections -fdata-sections
    -fno-strict-bool=nonzero -fwrapv -fwrapv-pointer -fno-delete-null-pointer-checks -fno-lifetime-dse -fcheck-new
    -fno-threadsafe-statics -fno-use-cxa-atexit -fno-pic -fno-stack-protector -fno-asynchronous-unwind-tables
    -fno-vectorize -fno-slp-vectorize -w -Iinclude'''.split()
# pc/game has these.
REPLACED = {'src/Nitro/' + n + '.cpp' for n in ('Init', 'OsCache', 'OsException', 'OsProtection', 'OsReset', 'OsSystem', 'Svc',
                                                'MiCpuCopy', 'FsOverlay')} | {'src/Runtime/Console.cpp', 'src/Runtime/Division.cpp'}
CODE_START = 0x10000000
STACKS_START = 0x0C000000
DATA_START, DATA_END = 0x02000000, 0x021901E0       # the main memory before the arena

# ---------------------------------------------------------------- volatile accesses

POINTER = r'(?:ptr )?(inttoptr \(i32 -?\d+ to ptr\)|getelementptr [^)]*\)|[%@][-\w.$"]+)'
LOAD = re.compile(r'^(\s*)(%[-\w.$"]+) = load volatile (i1|i8|i16|i32|i64|ptr), ' + POINTER + r'(?:, align \d+)?(.*)$')
STORE = re.compile(r'^(\s*)store volatile (i8|i16|i32|i64|ptr) (.+?), ' + POINTER + r'(?:, align \d+)?(.*)$')
SIZES = {'i8': 8, 'i16': 16, 'i32': 32, 'i64': 64, 'ptr': 32}


def address_of(pointer, name, lines, indent):
    m = re.fullmatch(r'inttoptr \(i32 (-?\d+) to ptr\)', pointer)
    if m:
        return m[1]
    lines.append(f'{indent}%{name} = ptrtoint ptr {pointer} to i32')
    return '%' + name


def replace_volatile(text, unit):
    out, count, used = [], 0, set()
    for line in text.split('\n'):
        if ' volatile ' not in line or line.lstrip().startswith((';', '@')):
            out.append(line)
            continue
        count += 1
        m = LOAD.match(line)
        if m:
            indent, result, kind, pointer, _ = m.groups()
            size = SIZES[kind]
            address = address_of(pointer, f'pc.a{count}', out, indent)
            ext = 'zeroext ' if size < 32 else ''
            if kind == 'ptr':
                out.append(f'{indent}%pc.v{count} = call i32 @PC_read32(i32 {address})')
                out.append(f'{indent}{result} = inttoptr i32 %pc.v{count} to ptr')
            else:
                out.append(f'{indent}{result} = call {ext}{kind} @PC_read{size}(i32 {address})')
            used.add(f'declare {ext}i{size} @PC_read{size}(i32)')
            continue
        m = STORE.match(line)
        if not m:
            raise SystemExit(f'{unit}: an unknown volatile access: {line.strip()}')
        indent, kind, value, pointer, _ = m.groups()
        size = SIZES[kind]
        address = address_of(pointer, f'pc.a{count}', out, indent)
        ext = 'zeroext ' if size < 32 else ''
        if kind == 'ptr':
            out.append(f'{indent}%pc.v{count} = ptrtoint ptr {value} to i32')
            value = f'%pc.v{count}'
        out.append(f'{indent}call void @PC_write{size}(i32 {address}, i{size} {ext}{value})')
        used.add(f'declare void @PC_write{size}(i32, i{size} {ext.strip()})')
    text = '\n'.join(out)
    text += ''.join(d + '\n' for d in sorted(used) if not re.search(r'^(define|declare) .*@' + re.search(r'@(\w+)', d)[1] + r'\(', text, re.M))
    if re.search(r'@llvm\.mem\w+\.[^\n]*i1 true\)', text):
        raise SystemExit(f'{unit}: a volatile block')
    return text


# ---------------------------------------------------------------- what the ARM does differently

SHIFT = re.compile(r'^(\s*)(%[-\w.$"]+) = (shl|lshr|ashr)(?: nuw| nsw| exact)* (i8|i16|i32) (\S+), (%[-\w.$"]+)(.*)$')
DIVIDE = re.compile(r'^(\s*)(%[-\w.$"]+) = ([su])(div|rem)(?: exact)? (i8|i16|i32|i64) (\S+), (%[-\w.$"]+)(.*)$')
ZERO_BITS = re.compile(r'(call .*@llvm\.ct[lt]z\.i\d+\(.*), i1 true\)')


def replace_arithmetic(text):
    out, count, used = [], 0, set()
    for line in text.split('\n'):
        line = ZERO_BITS.sub(r'\1, i1 false)', line)
        count += 1
        m = SHIFT.match(line)
        if m:
            indent, result, kind, size, value, amount, _ = m.groups()
            t = f'%pc.t{count}'
            limit = 31 if size == 'i32' else int(size[1:]) - 1
            out.append(f'{indent}{t}.big = icmp ugt {size} {amount}, {limit}')
            if kind == 'ashr':
                out.append(f'{indent}{t}.by = select i1 {t}.big, {size} {limit}, {size} {amount}')
                out.append(f'{indent}{result} = ashr {size} {value}, {t}.by')
            else:
                out.append(f'{indent}{t}.by = select i1 {t}.big, {size} 0, {size} {amount}')
                out.append(f'{indent}{t}.is = {kind} {size} {value}, {t}.by')
                out.append(f'{indent}{result} = select i1 {t}.big, {size} 0, {size} {t}.is')
            continue
        m = DIVIDE.match(line)
        if m:
            indent, result, sign, what, size, a, b, _ = m.groups()
            name, wide = f'PC_{sign}{what}', 'i64' if size == 'i64' else 'i32'
            name += wide[1:]
            used.add(f'declare {wide} @{name}({wide}, {wide}) memory(none)')
            if size == wide:
                out.append(f'{indent}{result} = call {wide} @{name}({wide} {a}, {wide} {b})')
            else:
                t, ext = f'%pc.t{count}', 'sext' if sign == 's' else 'zext'
                out.append(f'{indent}{t}.a = {ext} {size} {a} to i32')
                out.append(f'{indent}{t}.b = {ext} {size} {b} to i32')
                out.append(f'{indent}{t}.r = call i32 @{name}(i32 {t}.a, i32 {t}.b)')
                out.append(f'{indent}{result} = trunc i32 {t}.r to {size}')
            continue
        out.append(line)
    return '\n'.join(out) + ''.join(d + '\n' for d in sorted(used))


def run(command, **kw):
    r = subprocess.run(command, capture_output=True, text=True, **kw)
    if r.returncode:
        raise SystemExit(' '.join(command[-4:]) + '\n' + r.stderr[:6000])
    return r.stdout


def object_name(path):
    return f'{OUT}/obj/' + re.sub(r'\.\w+$', '', path.replace('\\', '/')).replace('/', '_') + '.o'


def compile_one(path, headers):
    source = open(path, 'rb').read()
    out = object_name(path)
    key = hashlib.sha1(source + headers + repr(FLAGS).encode()).hexdigest()
    if os.path.exists(out) and os.path.exists(out + '.key') and open(out + '.key').read() == key:
        return out, False
    if path.endswith('.S'):
        run([CLANG, FLAGS[0], '-c', path, '-o', out])
    else:
        ir = out[:-2] + '.ll'
        run([CLANG, *FLAGS, '-Ipc/game', '-S', '-emit-llvm', path, '-o', ir])
        text = open(ir, encoding='utf-8').read()
        if os.path.basename(path) != 'Hardware.cpp':
            text = replace_arithmetic(replace_volatile(text, path))
        open(ir, 'w', encoding='utf-8', newline='\n').write(text)
        run([CLANG, FLAGS[0], '-march=x86-64-v2', '-mno-red-zone', '-O2', '-fno-pic', '-ffunction-sections', '-fdata-sections',
             '-w', '-c', '-x', 'ir', ir, '-o', out])
    open(out + '.key', 'w').write(key)
    return out, True

# ---------------------------------------------------------------- what is in the objects


def symbols_of(path):
    data = open(path, 'rb').read()
    shoff, = struct.unpack_from('<I', data, 32)
    size, count, _ = struct.unpack_from('<HHH', data, 46)
    heads = [struct.unpack_from('<10I', data, shoff + i * size) for i in range(count)]
    for h in heads:
        if h[1] != 2:
            continue
        strings = heads[h[6]][4]
        for at in range(h[4], h[4] + h[5], 16):
            name, value, length, info, _, section = struct.unpack_from('<IIIBBH', data, at)
            if name and section and section < 0xFF00:
                yield data[strings + name:data.index(b'\0', strings + name)].decode()


def module_of(path):
    first = open(path, encoding='utf-8').readline()
    m = re.match(r'// ov(\d+)', first)
    return int(m[1]) + 1 if m else 0


def main():
    target = sys.argv[sys.argv.index('-o') + 1] if '-o' in sys.argv else f'{OUT}/game.elf'
    os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
    os.makedirs(f'{OUT}/obj', exist_ok=True)
    headers = b''.join(open(p, 'rb').read() for p in sorted(glob.glob('include/**/*.hpp', recursive=True) + glob.glob('pc/game/*.hpp')))
    headers += open(__file__, 'rb').read()
    headers = hashlib.sha1(headers).digest()
    units = [p.replace('\\', '/') for p in sorted(glob.glob('src/**/*.cpp', recursive=True))]
    units = [p for p in units if p not in REPLACED]
    ours = [p.replace('\\', '/') for p in sorted(glob.glob('pc/game/*.cpp') + glob.glob('pc/game/*.S'))]
    with concurrent.futures.ThreadPoolExecutor(int(os.environ.get('NSMB_JOBS', '16'))) as pool:
        done = list(pool.map(lambda p: compile_one(p, headers), units + ours))
    objects = {p: o for p, (o, _) in zip(units + ours, done)}
    print(f'{sum(new for _, new in done)} of {len(done)} files compiled')

    # The order in the DS's program is the order in which the static initializers run.
    address = {}
    for line in open('config/symbols.txt'):
        part = line.split()
        if len(part) >= 3 and not part[0].startswith('#'):
            address.setdefault(part[2], int(part[1], 16))
    modules = {}
    for p in units:
        places = [address[n] for n in symbols_of(objects[p]) if n in address]
        modules.setdefault(module_of(p), []).append((min(places, default=0xFFFFFFFF), p))
    count = max(modules) + 1
    for m in modules:
        modules[m].sort()

    # The pictures and tables of the ROM: room for them, and a list for the host.
    asset_lines, assets = [], {}
    listing = ['    .section .assetlist,"a",@progbits', '    .globl PC_assets', 'PC_assets:']
    for line in open('config/assets.txt'):
        if line.startswith('#') or not line.strip():
            continue
        module, place, size, name = line.split()
        index = int(module[2:]) + 1 if module.startswith('ov') else 0
        kind = {'main': 0, 'arm9b': 1, 'itcm': 2}.get(module, index + 2)       # where in the ROM: 3 is overlay 0
        assets.setdefault(index, []).append(name)
        asset_lines += [f'    .section .asset.m{index},"aw",@progbits', '    .balign 32', f'    .globl {name}', f'{name}:', f'    .skip {size}']
        listing += [f'    .long {kind}, 0x{place}, {size}, {name}']
    listing += ['    .long 0, 0, 0, 0', '    .section .note.GNU-stack,"",@progbits']
    open(f'{OUT}/assets.S', 'w', newline='\n').write('\n'.join(asset_lines + listing) + '\n')
    run([CLANG, FLAGS[0], '-c', f'{OUT}/assets.S', '-o', f'{OUT}/obj/assets.o'])

    script = ['ENTRY(PC_start)', 'SECTIONS {', f'. = {DATA_START:#x};']
    files = {m: [objects[p] for _, p in modules.get(m, [])] for m in range(count)}
    files[0] += [objects[p] for p in ours]
    every = [f for m in range(count) for f in files[m]] + [f'{OUT}/obj/assets.o']

    def each(m, kinds):
        return [f'"{f}"({kinds})' for f in files[m]]
    for m in range(count):
        if m not in modules:
            continue
        script += [f'.data.m{m} : ALIGN(32) {{ PC_data{m} = .;', *each(m, '.data .data.*'), f'"{OUT}/obj/assets.o"(.asset.m{m})',
                   f'. = ALIGN(32); PC_dataEnd{m} = .; }}']
    script += ['.rodata : ALIGN(32) {', '*(.rodata .rodata.*)', '. = ALIGN(4);']
    for m in range(count):
        script += [f'PC_init{m} = .;', *(each(m, '.init_array') if m in modules else []), f'PC_initEnd{m} = .;']
    script += ['PC_modules = .;']
    for m in range(count):
        script += [' '.join(f'LONG({f"PC_{n}{m}" if m in modules or n.startswith("init") else 0});' for n in
                            ('text', 'textEnd', 'data', 'dataEnd', 'bss', 'bssEnd', 'init', 'initEnd'))]
    script += [f'PC_moduleCount = .; LONG({count});', '*(.assetlist)', '}']
    for m in range(count):
        if m in modules:
            script += [f'.bss.m{m} (NOLOAD) : ALIGN(32) {{ PC_bss{m} = .;', *each(m, '.bss .bss.* COMMON'), f'. = ALIGN(32); PC_bssEnd{m} = .; }}']
    script += [f'PC_dataLimit = .; ASSERT(. <= {DATA_END:#x}, "the variables are too large")',
               f'. = {STACKS_START:#x};', '.stacks (NOLOAD) : { *(.stacks) }', f'. = {CODE_START:#x};']
    for m in range(count):
        if m in modules:
            script += [f'.text.m{m} : ALIGN(16) {{ PC_text{m} = .;', *each(m, '.text .text.*'), f'PC_textEnd{m} = .; }}']
    script += ['/DISCARD/ : { *(.comment) *(.note.GNU-stack) *(.llvm_addrsig) *(.eh_frame) }', '}']
    open(f'{OUT}/game.ld', 'w', newline='\n').write('\n'.join(script) + '\n')
    open(f'{OUT}/objects.rsp', 'w', newline='\n').write('\n'.join(f'"{f}"' for f in every) + '\n')
    run([LLD, '-m', 'elf32_x86_64', '-static', '--no-undefined', '-T', f'{OUT}/game.ld', f'@{OUT}/objects.rsp', '-o', target + '.new',
         f'-Map={OUT}/game.map'])
    if os.path.exists(target) and open(target, 'rb').read() == open(target + '.new', 'rb').read():
        os.remove(target + '.new')              # so that what is built from it stays as it is
    else:
        os.replace(target + '.new', target)
    print(f'{target}: {os.path.getsize(target)} bytes')


if __name__ == '__main__':
    main()
