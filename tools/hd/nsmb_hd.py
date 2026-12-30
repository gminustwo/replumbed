"""Makes the HD packs from the player's own games: what the port's start screen runs (pc/frontend/hd.cpp).

    nsmb-hd ROM USER [--deluxe ROMFS] [--wiiu GAME] [--wii FILES] [--wii-textures FOLDER] [--logo PNG]...
    nsmb-hd --character ROM SOURCE USER

ROM: New Super Mario Bros. (USA or Europe revision 0) for the DS. USER: the port's user folder; the packs go into its "elements", "models",
"scenes" and "sounds", with ".new" after their names: the port puts them in their places. ROMFS: the files of New Super Mario Bros. U Deluxe
(a folder with Pack, Model, ...). GAME: New Super Mario Bros. U for the Wii U: a folder with its "content", a .wua, or a .zip or .7z with one of
them in it, which is unpacked into USER's ".unpacked" while the packs are made. FILES: those of New Super Mario Bros. Wii (a folder with
Object, Stage, ...). One of the three is enough; with more there are packs from each, and the first two's have from the Wii game what only that
has. FOLDER: a texture pack of the Wii game for the Dolphin emulator
(Load/Textures/SMN...), for what it has larger. --logo: a large picture of the DS game's logo, for the title (the first one that is that logo
is taken; without one it is drawn from the DS's).

The second one makes a character to play as (tools/characters/make_character.py has what SOURCE can be) for USER's "characters", with ".new"
after its name too, and says "name NAME".

It says how far it is on its output: "progress 0.42", then "done", or "error: ..." and exit code 1. All else goes to stderr.
"""
import os
import shutil
import signal
import sys
import threading
import time
import traceback

os.environ.setdefault('OPENBLAS_NUM_THREADS', '1')         # (numpy's: memory for each of the processor's threads in every process here, 10 GB in all)
HERE = os.path.dirname(os.path.abspath(__file__))
if not getattr(sys, 'frozen', False):
    sys.path[:0] = [os.path.join(HERE, '..', p) for p in ('elements', 'models', 'textures', 'characters', 'sounds')]
import make  # noqa: E402
import make_character  # noqa: E402
import make_pack  # noqa: E402
import make_scenes  # noqa: E402
import make_sounds  # noqa: E402
import unpack  # noqa: E402
import wii_scenes  # noqa: E402
import wua  # noqa: E402
from workers import REAL, Pool  # noqa: E402

DELUXE, WIIU, WII = 'NSMBU Deluxe', 'NSMB U', 'NSMB Wii'  # the packs' names (as in pc/frontend/hd.h)
# When each part is ready, as a share of the time (measured).
PARTS = {'coins': .09, 'blocks': .33, 'things': .4, 'counters': .41, 'signs': .415, 'hud': .42, 'pipes': .44, 'flats': .8, 'ground': .81,
         'title': .82, 'elements': 1.0}


def models(rom, romfs, target, wii, textures):
    sys.stdout = sys.stderr
    make_pack.make(rom, romfs, target, wii, textures)


def scenes(files, target, textures, of_wii):
    sys.stdout = sys.stderr
    (wii_scenes if of_wii else make_scenes).make(files, target, textures=textures)


def sounds(rom, files, target, of_wii):
    sys.stdout = sys.stderr
    if make_sounds.there(files, of_wii):
        make_sounds.make(rom, files, target, of_wii)
    else:
        print('sounds: there are none in %s' % files)


def character(rom, source, user):
    out, sys.stdout = sys.stdout, sys.stderr
    folder = os.path.join(user, 'characters')
    os.makedirs(folder, exist_ok=True)
    try:
        out.write('name %s\ndone\n' % make_character.make(rom, source, folder, '.new'))
    except Exception as e:
        traceback.print_exc()
        out.write('error: %s\n' % (' '.join(str(e).split()) or type(e).__name__))
        sys.exit(1)


def main():
    if sys.argv[1:2] == ['--character'] and len(sys.argv) == 5:
        return character(*sys.argv[2:])
    args, more = sys.argv[1:], {'--logo': [], '--deluxe': [], '--wiiu': [], '--wii': [], '--wii-textures': []}
    for option, values in more.items():
        while option in args:
            i = args.index(option)
            values.append(args[i + 1])
            del args[i:i + 2]
    logos, deluxe, wiiu, wii, textures = more['--logo'], *((more[k] or [None])[-1] for k in ('--deluxe', '--wiiu', '--wii', '--wii-textures'))
    games = [(name, files) for name, files in ((DELUXE, deluxe), (WIIU, wiiu), (WII, wii)) if files]
    if len(args) != 2 or not games:
        sys.exit(__doc__)
    rom, user = args
    if os.name != 'nt':                         # (the port ended: so do the processes made here)
        signal.signal(signal.SIGTERM, lambda *_: os.killpg(0, signal.SIGKILL))
    out, sys.stdout = sys.stdout, sys.stderr
    start = time.time()

    def say(line):
        out.write(line + '\n')
        out.flush()

    # The last part's share, the next one's, when it was ready, and how long the next one will take at this pace
    now = [(0.0, min(PARTS.values()) / len(games), start, 10.0)]
    ended = threading.Event()
    done = [0]                                      # games

    def part(name):
        t, share = time.time(), (done[0] + PARTS[name]) / len(games)
        print('%.1f s: %s' % (t - start, name), file=sys.stderr, flush=True)
        after = min((s for s in ((g + p) / len(games) for g in range(len(games)) for p in PARTS.values()) if s > share + 1e-6), default=1.0)
        now[0] = share, after, t, max((after - share) * (t - start) / share, .1)

    def tell():                                     # (between the parts, about how far it should be)
        said = -1
        while not ended.wait(.25):
            share, after, t, takes = now[0]
            k = min((time.time() - t) / takes, 1) * .95
            if int((share + (after - share) * k) * 100) > said:
                said = int((share + (after - share) * k) * 100)
                say('progress %.2f' % (said / 100))
    teller = threading.Thread(target=tell, daemon=True)
    teller.start()
    targets = [[os.path.join(user, *p) for p in (('elements', name + '.nsmbhd'), ('models', name + '.nsmbmodels'), ('scenes', name + '.nsmbscenes'),
                                                    ('sounds', name + '.nsmbsounds'))] for name, _ in games]
    unpacked = os.path.join(user, '.unpacked')
    try:
        for t in targets[0]:
            os.makedirs(os.path.dirname(t), exist_ok=True)
        for (name, files), (elements, model, scene, sound) in zip(games, targets):
            if name == WIIU and unpack.is_archive(files):
                shutil.rmtree(unpacked, ignore_errors=True)
                files = unpack.unpack(files, unpacked)
                print('%.1f s: unpacked' % (time.time() - start), file=sys.stderr, flush=True)
            print('%.1f s: %s from %s' % (time.time() - start, name, files), file=sys.stderr, flush=True)
            with Pool(3) as ex:
                others = [ex.submit(models, rom, None if name == WII else files, model + '.new', wii, textures),
                          ex.submit(scenes, files, scene + '.new', textures, name == WII), ex.submit(sounds, rom, files, sound + '.new', name == WII)]
                make.make(rom, files, elements + '.new', logos, said=part, textures=textures)
                for o in others:
                    o.result()
            done[0] += 1
        ended.set()
        teller.join()
    except Exception as e:
        ended.set()
        teller.join()
        traceback.print_exc()
        for t in sum(targets, []):
            for name in (t + '.new', t + '.new.new'):
                if os.path.exists(name):
                    os.remove(name)
        say('error: %s' % (' '.join(str(e).split()) or type(e).__name__))
        sys.exit(1)
    finally:
        for f in wua.OPEN:
            f.close()
        shutil.rmtree(unpacked, ignore_errors=True)
    say('done')


if __name__ == '__main__':
    if REAL:
        from multiprocessing import freeze_support
        freeze_support()
    main()
