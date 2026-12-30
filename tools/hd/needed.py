"""Which files of a game the HD maker opens, for tools/hd/android/games:
    needed.py ROM ROMFS [--wii FILES ...]          makes the packs into a folder that goes again and prints the files of ROMFS
--wii and the like: as nsmb_hd.py has them; Deluxe's own option is there already."""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
HOOK = """import os, sys
_f = open(os.path.join(os.environ['NSMB_OPENED'], '%d.txt' % os.getpid()), 'a', encoding='utf-8', buffering=1)
sys.addaudithook(lambda what, a: what == 'open' and isinstance(a[0], str) and _f.write(os.path.abspath(a[0]) + '\\n'))
"""


def main():
    rom, romfs, more = sys.argv[1], os.path.abspath(sys.argv[2]), sys.argv[3:]
    with tempfile.TemporaryDirectory() as work:
        for name in ('hook', 'opened', 'user'):
            os.mkdir(os.path.join(work, name))
        with open(os.path.join(work, 'hook', 'sitecustomize.py'), 'w') as f:
            f.write(HOOK)
        env = dict(os.environ, PYTHONPATH=os.path.join(work, 'hook'), NSMB_OPENED=os.path.join(work, 'opened'))
        subprocess.run([sys.executable, os.path.join(HERE, 'nsmb_hd.py'), rom, os.path.join(work, 'user'), '--deluxe', romfs, *more], env=env, check=True, stdout=sys.stderr)
        opened = set()
        for name in os.listdir(os.path.join(work, 'opened')):
            with open(os.path.join(work, 'opened', name), encoding='utf-8') as f:
                opened.update(line.rstrip('\n') for line in f)
    print('\n'.join(sorted({os.path.relpath(p, romfs).replace(os.sep, '/') for p in opened if p.startswith(romfs + os.sep) and os.path.isfile(p)})))


main()
