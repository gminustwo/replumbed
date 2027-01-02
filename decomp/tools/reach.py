"""Which of the game's instructions check.py's runs of a function don't get to, and what decides about them.

  reach.py UNIT NAME [--quick]     writes build/reach/NAME.txt: the function's instructions, * before those no run got to.
                                   --quick: only the worlds that are made for the branches, for 20 seconds
"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import check  # noqa: E402
from brief import words  # noqa: E402
from check import REACHED, ROOT, SRC, Obj, compile_unit, load_world, sane_version, signatures, target_of, test, the_game  # noqa: E402


def main():
    unit, name = sys.argv[1:3]
    path = os.path.join(SRC, unit + '.cpp')
    module = None
    for line in open(path, encoding='utf-8'):
        if line.startswith('// ov') and line[5:8].isdigit():
            module = line[3:8]
            break
    obj, code, err = compile_unit(path, True)
    if code:
        sys.exit(err)
    o = Obj(obj, module)
    o.sane = sane_version(path, module)
    sigs, enums = signatures(path)
    full = next(n for n in o.functions() if n == name or name in n)
    f = target_of(full, module)
    takes = load_world(f.module, o, sigs, enums)
    start = time.monotonic()
    at = o.functions()[full][0]
    if '--quick' in sys.argv:
        said = check.test_with(f, at, sigs[full], enums, o, check.RUNS, full, takes, 20, anew=True)
    else:
        said = test(f, at, sigs[full], enums, o, name=full, takes=takes)
    print(full, *said, f'{time.monotonic() - start:.0f} s')
    got = REACHED.get((f.module, f.addr), set())
    os.makedirs(os.path.join(ROOT, 'build', 'reach'), exist_ok=True)
    out = os.path.join(ROOT, 'build', 'reach', full[:100] + '.txt')
    missed = 0
    with open(out, 'w', encoding='utf-8') as file:
        for a, text, note in words(the_game(), f):
            miss = a not in got and not text.startswith('.word')
            missed += miss
            file.write(f'{"*" if miss else " "} {a:08X}  {text:<40} {note}\n')
    print(f'{missed} instructions not reached: {out}')


if __name__ == '__main__':
    main()
