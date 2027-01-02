"""What a compiler makes on its own: the static initializers, which set up a source file's global objects before anything else
runs, the functions that destroy arrays of them, and the destructors of classes that don't write one.

  made.py [module...]     grades every one of the game's, and says what differs (-v: also what is the same)

Nobody writes them: they come from the definitions of classes and objects. So each of the game's is compared with what follows
from ours. An initializer runs once, on the memory as it is when a module has been loaded: it has no arguments. Every word it
writes must be the same in ours (a constant, or written by what clang makes), the same destructors must be registered for the
same objects, and hardware must be written alike. What ours sets up that no initializer of the game does counts as a
difference too. Destructors are run like any other function (see check.py), as are second copies of a function in another module.
"""
import concurrent.futures as cf
import ctypes
import hashlib
import json
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import check  # noqa: E402
from check import FLAGS, OBJ, OURS, ROOT, SRC, Did, Obj, Result, engine, initializers, the_game, units  # noqa: E402

REGISTER = '__register_global_object'
BUDGET = 2000000
RULES = 9                               # a new value makes every kept result old


def stamp(files):
    return [(f, os.stat(f).st_mtime_ns, os.stat(f).st_size) if os.path.exists(f) else (f, 0, 0) for f in files]


def compile_start(path):
    """Compiles a unit with its destructors registered. What didn't change since the last time isn't compiled again."""
    obj = os.path.join(OBJ, os.path.relpath(path, SRC))[:-4] + '.start.opaque.o'
    deps = obj[:-1] + 'deps.json'
    if os.path.exists(obj) and os.path.exists(deps):
        old = json.load(open(deps))
        if old['flags'] == [*FLAGS, RULES] and [list(x) for x in stamp([f for f, _, _ in old['files']])] == old['files']:
            return obj
    obj, code, _ = check.compile_unit(path, opaque=True, start=True)
    if code:
        return None
    text = open(obj[:-1] + 'd', encoding='utf-8').read().replace('\\\n', ' ').split(': ', 1)[1]
    with open(deps, 'w') as f:
        json.dump({'flags': [*FLAGS, RULES], 'files': stamp(text.split())}, f)
    return obj


def registering():
    """registerDestructor(function, object, ...), which is clang's __cxa_atexit, as a call of the game's __register_global_object(object, function, ...)."""
    words = (0xE1A0C000, 0xE1A00001, 0xE1A0100C, 0xE51FF004, the_game().by_name[REGISTER][1])
    return [(names, w) for names, w in check.MEMORY if 'atexit' not in names] + [(('registerDestructor',), words)]


def module_of(path):
    for line in open(path, encoding='utf-8'):
        m = re.match(r'// (ov\d{3})\b', line)
        if m:
            return m[1]
    return None


def place(addr, module, mod=''):
    """The module whose file or zeroed memory has an address, as a module's code sees it."""
    game = the_game()
    seen = [mod] if mod else list(reversed(game.modules_for(module or 'main')))
    for m in seen:
        if game.sections[m].contains(addr, 1) or any(a <= addr < b for a, b in game.zeros.get(m, ())):
            return m
    return None


def prepare(module, obj=None):
    """Memory as it is when a module has just been loaded."""
    e, game = engine(), the_game()
    e.clearImage()
    check.World.count += 1
    e.functionStarts((ctypes.c_uint32 * 1)(), 0)
    e.writable((ctypes.c_uint32 * 1)(), 0)
    e.variables(0)
    e.alwaysRun(0, 0)
    e.guarded(0, 0, 0)
    e.stride(0, 0)
    e.stubKind(0)
    e.resultKind(0, 0)
    e.argumentWords(0, 0)
    e.outputBytes(0, 0, 0, 0)
    e.returnsThis((ctypes.c_uint32 * 1)(), 0)
    for m in game.modules_for(module):
        s = game.sections[m]
        e.load(s.base, bytes(s.image), len(s.image))
        for a, b in game.zeros.get(m, ()):
            if b > a:
                e.load(a, bytes(b - a), b - a)
    if obj:
        size = (obj.veneers - OURS + 0x7F) & ~0x7F
        e.load(OURS, bytes(obj.image[:size]), size)


def run(entry, lo, hi, end):
    """What an initializer does: (why it stopped or None, {address: word}, [hardware writes], [(object, destructor)])."""
    e, r = engine(), Result()
    e.skip(the_game().by_name[REGISTER][1])
    e.run(entry, (ctypes.c_uint32 * 1)(), 0, 1, 0, 0, lo, hi, OURS, end, BUDGET, None, ctypes.byref(r))
    did = Did(e, r)
    k = e.skippedCount()
    s = e.skippedCalls()
    made = [(s[i * 3], s[i * 3 + 1]) for i in range(k)]
    e.skip(0)
    return (f'{check.STATUS[r.status]} {r.badAddr:#x} at {r.badPc:#x}' if r.status else None), {a: v for a, (v, _) in did.writes.items()}, did.io, made


def destroyed(entry, lo, hi, end):
    """What a function that destroys an array's elements calls, in order: [(object, destructor)]."""
    e, game, r = engine(), the_game(), Result()
    for n in ('__cxa_vec_dtor', '__cxa_vec_cleanup'):
        f = game.at[game.by_name[n]]
        e.alwaysRun(f.addr, f.addr + f.size)
    e.run(entry, (ctypes.c_uint32 * 1)(), 0, 1, 1, 0, lo, hi, OURS, end, BUDGET, None, ctypes.byref(r))
    did = Did(e, r)
    e.alwaysRun(0, 0)
    return None if r.status or did.writes or did.io else [(c[1], c[0] & ~1) for c in did.calls]


def unit_start(path):
    """What a unit of ours has set up once the program starts: {module: {address: word}}, and the rest."""
    rel = os.path.relpath(path, SRC).replace('\\', '/')
    module = module_of(path)
    obj = compile_start(path)
    if not obj:
        return {'unit': rel, 'error': 'does not compile'}
    o, game = Obj(obj, module, memory=registering()), the_game()
    h = hashlib.sha256(bytes(o.image[:o.veneers - OURS]))
    h.update(repr([(s, o.game_address(s[0]) if s[1] >> 4 else None) for s in o.sym]).encode())
    h.update(str(RULES).encode())
    kept = os.path.join(ROOT, 'build', 'kept', 'start-' + h.hexdigest()[:40] + '.json')
    if os.path.exists(kept):
        return json.load(open(kept))
    out = {'unit': rel, 'functions': sorted(o.functions()), 'words': [], 'made': [], 'io': [], 'loose': [], 'arrays': []}
    bits = {}                                           # (module, address): value and which of its bytes are an object's
    where = {}                                          # objects without an address in the game

    def put(m, addr, byte):
        v, k = bits.get((m, addr & ~3), (0, 0))
        n = 8 * (addr & 3)
        bits[(m, addr & ~3)] = v & ~(0xFF << n) | byte << n, k | 1 << (addr & 3)
    for name, info, x, val, size in o.sym:
        if info & 15 != 1 or not size or not 0 < x < 0xFF00:
            continue
        key = game.by_name.get(name)
        at = o.in_game(name, x)
        if at is None:
            where[o.sec[x]['addr'] + val] = name, size
            continue
        m = place(at, module, key[0] if key else '')
        if not m:
            continue
        image = bytes(size) if o.sec[x]['type'] == 8 else o.image[o.sec[x]['addr'] + val - OURS:][:size]
        for i in range(size):
            put(m, at + i, image[i])
    first = [n for n in o.functions(False) if n.startswith('_GLOBAL__sub_I')]
    if first:
        prepare(module or 'main', o)
    for n in first:
        why, words, io, made = run(o.functions(False)[n][0], OURS, o.veneers, o.veneers)
        if why:
            out['error'] = why
        for a, v in words.items():
            m = place(a, module)
            if m:
                for i in range(4):                      # a word written next to an object is not one of its bytes
                    if (m, a) not in bits or bits[(m, a)][1] >> i & 1 or v >> 8 * i & 0xFF:
                        put(m, a + i, v >> 8 * i & 0xFF)
            else:
                out['loose'].append((a, v))
        for a, f in made:
            if a:
                out['made'].append((place(a, module) or '', a, f))
                continue
            gone = destroyed(f, OURS, o.veneers, o.veneers)
            if not gone:
                out['error'] = f'{names_of(o).get(f) or hex(f)} destroys nothing'
                continue
            out['made'] += [(place(a, module) or '', a, d) for a, d in gone]
            out['arrays'].append([(place(a, module) or '', a, d) for a, d in gone])
        out['io'] += io
    for (m, a), (v, k) in bits.items():
        out['words'].append((m, a, v, k))
    # What ours points to in its own file, so that it can be compared with what the game points to.
    own = {v for _, _, v, _ in out['words'] if OURS <= v < o.veneers} | {f for _, _, f in out['made'] if OURS <= f < o.veneers}
    out['own'] = {str(v): bytes(o.image[v - OURS:v - OURS + 256]).hex() for v in own}
    names = names_of(o)
    out['called'] = {str(v): names[v] for v in own if v in names}
    for a, (n, size) in where.items():
        for v in own:
            if a <= v < a + size:
                out['called'][str(v)] = n
    with open(f'{kept}.{os.getpid()}', 'w') as f:
        json.dump(out, f)
    os.replace(f'{kept}.{os.getpid()}', kept)
    return json.loads(json.dumps(out))


def names_of(o):
    return {a: n for n, (a, _) in {**o.functions(False), **o.functions()}.items()}


def same_target(m, theirs, ours, u):
    """Whether two words that differ lead to the same thing: a text, or the same function under another name."""
    game = the_game()
    if str(ours) in u['own']:
        t, s = bytes.fromhex(u['own'][str(ours)]), game.owner(theirs, m)
        n = t.find(b'\0') + 1
        if s and n > 1 and game.sections[s].contains(theirs, n) and bytes(game.sections[s].image[theirs - game.sections[s].base:][:n]) == t[:n]:
            return True
    a, b = (game.name_of(x, m) or '' for x in (theirs, ours))
    return bool(re.search('D[12]Ev$', a) and a[:-3] == b[:-3] and re.search('D[12]Ev$', b))


def grade(modules=None, jobs=8):
    """[(module, address, size, grade, note)] of every initializer of the game."""
    game, have, made, arrays, out, loose = the_game(), {}, {}, {}, [], []
    paths = [p for p in units('') if not modules or (module_of(p) or 'main') in modules or any(u in os.path.relpath(p, SRC) for u in modules)]
    with cf.ProcessPoolExecutor(jobs) as pool:
        results = list(pool.map(unit_start, paths, chunksize=4))
    for u in results:
        if u.get('error'):
            loose.append(f'{u["unit"]}: {u["error"]}')
            if 'words' not in u:
                continue
        for m, a, v, k in u['words']:
            old = have.get((m, a))
            if old:                                     # two small objects in one word
                mask = sum(0xFF << 8 * i for i in range(4) if k >> i & 1)
                have[(m, a)] = (old[0] & ~mask | v & mask, old[1] | k, u)
            else:
                have[(m, a)] = (v, k, u)
        for m, a, f in u['made']:
            made[(m, a)] = f, u
        for row in u['arrays']:
            arrays[tuple(row[0][:2])] = row, u
    written = set()
    for m in sorted({f.module for f in game.functions}):
        if modules and m not in modules:
            continue
        todo = [game.at.get((m, a & ~1)) for a in initializers(m)]
        if not any(todo):
            continue
        prepare(m)
        for f in filter(None, todo):
            why, words, io, objects = run(f.addr | f.thumb, f.addr, f.addr + f.size, OURS)
            bad = [why] if why else []
            used = set()
            for a, v in sorted(words.items()):
                p = place(a, m)
                written.add((p, a))
                ours = have.get((p, a))
                if not ours:
                    bad.append(f'{a:#x}: {v:#x} in the game, no object of ours')
                    continue
                used.add(ours[2]['unit'])
                mask = sum(0xFF << 8 * i for i in range(4) if ours[1] >> i & 1)
                if v != ours[0] & mask and not same_target(m, v, ours[0], ours[2]):
                    bad.append(f'{a:#x} ({game.name_of(a, m) or "?"}): {v:#x} in the game, {ours[0] & mask:#x} in ours')
            pairs = []
            for a, d in objects:
                stub = None if a else game.at.get((m, d & ~1))
                if not stub:
                    pairs.append((a, d))
                    continue
                gone = destroyed(d, stub.addr, stub.addr + stub.size, OURS)
                if not gone:
                    bad.append(f'{stub.name} destroys nothing')
                    continue
                pairs += gone
                # The function that destroys an array: ours must do it in the same order.
                row, u = arrays.get((place(gone[0][0], m), gone[0][0]), ([], None))
                same = len(row) == len(gone) and all(x[1] == y[0] and (x[2] == y[1] or same_target(m, y[1], x[2], u)) for x, y in zip(row, gone))
                out.append((m, stub.addr, stub.size, 'equivalent' if same else 'WRONG',
                            f'destroys {len(gone)} objects from {game.name_of(min(a for a, _ in gone), m) or "?"} on', [] if same else ['not in ours']))
            for a, d in pairs:
                p = place(a, m)
                written.add((p, a, 'made'))
                ours = made.get((p, a))
                name = game.name_of(a, m) or hex(a)
                if not ours:
                    bad.append(f'{name}: destructor {game.name_of(d, m) or hex(d)} registered in the game, none in ours')
                elif ours[0] != d and not same_target(m, d, ours[0], ours[1]):
                    bad.append(f'{name}: destructor {game.name_of(d, m) or hex(d)} in the game, '
                               f'{game.name_of(ours[0], m) or ours[1]["called"].get(str(ours[0])) or hex(ours[0])} in ours')
            if io:
                bad.append(f'{len(io)} hardware writes')
            note = f'{len(words) * 4} bytes set up, {len(objects)} destructors registered, from {", ".join(sorted(used)) or "nothing"}'
            out.append((m, f.addr, f.size, 'WRONG' if bad else 'equivalent', note, bad))
    for (p, a), (v, k, u) in sorted(have.items(), key=lambda x: (str(x[0][0]), x[0][1])):
        if v and (p, a) not in written and not game.sections[p].contains(a, 1) and not modules:
            loose.append(f'{u["unit"]}: {p} {a:#x} ({game.name_of(a, p) or "?"}) is {v:#x} at the start in ours, nothing in the game')
    for (p, a), (f, u) in sorted(made.items()):
        if (p, a, 'made') not in written and not modules:
            loose.append(f'{u["unit"]}: {p} {a:#x} ({game.name_of(a, p or None) or "?"}) gets a destructor registered in ours, none in the game')
    return out, loose


def left_job(job):
    """Grades the functions of one unit that only this way of compiling has: [(module, address, size, grade, note, name)]."""
    path, names = job
    o, game = Obj(compile_start(path), module_of(path), memory=registering()), the_game()
    o.sane = check.sane_version(path, module_of(path))
    sigs, enums = check.signatures(path)
    out = []
    for name, m, addr in names:
        f = game.at[(m, addr)]
        takes = check.load_world(m, o, sigs, enums)
        if name not in sigs:
            out.append((m, addr, f.size, 'untested', 'no signature', name))
            continue
        try:
            out.append((m, addr, f.size, *check.test(f, o.functions()[name][0], sigs[name], enums, o, name=name, takes=takes)[:2], name))
        except ValueError as x:
            out.append((m, addr, f.size, 'untested', str(x), name))
    return out


def grade_left(graded, modules=None, jobs=8):
    """Grades what the units have when every class gets its own destructor and every copy of a function counts.
    graded: the (module, address) of all that has a grade already."""
    game, where, todo = the_game(), {}, {}
    with cf.ProcessPoolExecutor(jobs) as pool:
        for path, u in zip(units(''), pool.map(unit_start, units(''), chunksize=8)):
            for n in u.get('functions', ()):
                where.setdefault(n, []).append(path)
        for m, a, n in game.symbols:
            f = game.at.get((m, a & ~1)) if m else None
            if not f or (m, f.addr) in graded or modules and m not in modules:
                continue
            # Of an abstract class, clang only makes the form that derived ones call.
            forms = ([re.sub(r'([CD])1E', r'\g<1>2E', n, count=1)] if re.search(r'[CD]1E', n) else []) + [n]
            n = next((x for x in forms if x in where), None)
            if n:
                graded.add((m, f.addr))
                todo.setdefault(next((p for p in where[n] if module_of(p) == m), where[n][0]), []).append((n, m, f.addr))
        return [row for rows in pool.map(left_job, todo.items()) for row in rows]


def everything(graded, modules=None, jobs=8):
    """(rows of (module, address, size, grade, note, what differs), other differences) of all that has no grade yet.
    graded: the (module, address) of what has one."""
    rows, loose = grade(modules, jobs)
    return rows + [(m, a, size, g, f'{name}: {note}', [note] if g == 'WRONG' else [])
                   for m, a, size, g, note, name in grade_left(graded | {(r[0], r[1]) for r in rows}, modules, jobs)], loose


def main():
    jobs = 8
    args = [a for a in sys.argv[1:] if a != '-v']
    if '--jobs' in args:
        i = args.index('--jobs')
        jobs = int(args[i + 1])
        del args[i:i + 2]
    if os.name == 'nt':
        ctypes.windll.kernel32.SetPriorityClass(ctypes.c_void_p(-1), 0x4000)
    with open(os.path.join(ROOT, 'config', 'progress.tsv'), encoding='utf-8') as f:
        graded = {(r[0], int(r[1], 16)) for r in map(str.split, f) if r[-1] != 'made'}      # check.py's own
    rows, loose = everything(graded, args, jobs)
    total = {}
    for m, a, size, g, note, bad in rows:
        total[g] = total.get(g, 0) + size
        if g != 'equivalent' or '-v' in sys.argv:
            print(f'{g:<11}{m} {a:08X} {size:5}  {note}')
        for b in bad[:12]:
            print(f'      {b}')
        if len(bad) > 12:
            print(f'      and {len(bad) - 12} more')
    for x in loose:
        print('  ', x)
    print(', '.join(f'{sum(1 for r in rows if r[3] == g)} {g} ({n} bytes)' for g, n in total.items()), f'; {len(loose)} other differences')
    return 1 if loose or total.get('WRONG') else 0


if __name__ == '__main__':
    sys.exit(main())
