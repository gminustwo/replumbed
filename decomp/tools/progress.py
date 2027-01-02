"""How much is decompiled, by module: from config/progress.tsv, which a full check.py run writes.

What counts is the share of the game's bytes of code that did the same as ours: in functions that pass (equivalent or mocked), and
of those only the instructions that some run got to. It has to be 99% for the decompilation to be done.
"""
import collections
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from game import ROOT, Game  # noqa: E402

PASS = ('equivalent', 'mocked')


def main():
    game = Game()
    total, count = collections.Counter(), collections.Counter()
    for f in game.functions:
        total[f.module] += f.size
        count[f.module] += 1
    written, ready, passing, reached, grades, sizes, made = (collections.Counter() for _ in range(7))
    seen = set()
    for line in open(os.path.join(ROOT, 'config', 'progress.tsv'), encoding='utf-8'):
        m, addr, size, grade, share, *how = line.split()
        seen.add((m, int(addr, 16)))
        grades[grade] += 1
        sizes[grade] += int(size)
        if grade == 'WRONG':
            continue
        written[m] += int(size)
        ready[m] += 1
        made['functions'] += bool(how)
        made['bytes'] += int(size) * bool(how)
        if grade in PASS:
            passing[m] += int(size)
            reached[m] += int(size) * float(share) / 100
    print('                    functions           bytes   written   passing   reached')
    for m in total:
        print(f'{m:<8}{ready[m]:6} of {count[m]:5}  {total[m]:14}   {written[m] / total[m]:7.2%}   {passing[m] / total[m]:7.2%}   {reached[m] / total[m]:7.2%}')
    b = sum(total.values())
    print(f'all     {sum(ready.values()):6} of {sum(count.values()):5}  {b:14}   ' + '   '.join(f'{sum(c.values()) / b:7.2%}' for c in (written, passing, reached)))
    print(', '.join(f'{n} {g} ({sizes[g]} bytes)' for g, n in grades.most_common()))
    print(f'{made["functions"]} of them ({made["bytes"]} bytes) are made by the compiler: initializers, destructors, second copies (tools/made.py)')
    left = [f for f in game.functions if (f.module, f.addr) not in seen]
    print(f'not written: {len(left)} functions ({sum(f.size for f in left)} bytes)')
    print(f'not done: {b - int(sum(reached.values()))} bytes; 1% is {b // 100}')


if __name__ == '__main__':
    main()
