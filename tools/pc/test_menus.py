"""Check launcher settings and both menus with a hidden OpenGL window."""
import argparse
import hashlib
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

from test_roms import LANGUAGES, SINGLE_LANGUAGE


def run(exe, rom, profile, *options, launch='--launcher'):
    command = [exe, rom, '--hidden', launch, '--user', profile, '--ui-shots', profile,
               '--aspect', '16:9', '--scale', '3', *options]
    result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120)
    log = result.stdout.decode(errors='replace')
    if result.returncode or 'error:' in log:
        raise RuntimeError(log[-2000:])
    return log


def profile_for(root, name, language):
    profile = root / name
    profile.mkdir()
    (profile / 'settings.ini').write_text(
        f'[game]\neu_language={language}\n[update]\ncheck=0\n[discord]\nstatus=0\n', encoding='ascii')
    return profile


def check_selector(exe, rom, profile, european):
    # Settings opens on Gameplay. Move left to Prelaunch and down twice.
    # On a single-language ROM this selects the folder button, which ignores Right.
    script = '10:key Up,20:key Return,26:key Left,32:key Down,43:key Down'
    for i in range(len(LANGUAGES)):
        script += f',{60 + 20 * i}:key Right'
    log = run(exe, rom, profile, '--ui-script', script + ',180:quit')
    prefix = 'settings: changed in the launcher: game.eu_language -> '
    changes = [line.split(prefix, 1)[1] for line in log.splitlines() if prefix in line]
    expected = ['de', 'it', 'es', '(the default)', 'fr'] if european else []
    if changes != expected:
        raise RuntimeError(f'Unexpected language changes {changes}, expected {expected}')


def check_small_rooms(exe, rom, profile):
    # Open Video, move past DS mode and Aspect ratio and switch to Pillarbox. Reopen the
    # launcher to check that the choice sticks and can be reset to Extend walls.
    script = '10:key Up,20:key Return,26:key Right,32:key Right,37:key Down,43:key Down,50:key Down'
    for key, value in (('Right', 'pillarbox'), ('Left', '(the default)')):
        log = run(exe, rom, profile, '--ui-script', f'{script},60:key {key},80:quit')
        if f'settings: changed in the launcher: display.small_rooms -> {value}' not in log:
            raise RuntimeError(f'Could not set Small rooms to {value}')


def check_window_mode(exe, rom, profile):
    # Video > Display mode. Select windowed fullscreen and reopen the launcher.
    video = '10:key Up,20:key Return,26:key Right,32:key Right,37:key Down,43:key Down,50:key Down,60:key Down'
    log = run(exe, rom, profile, '--ui-script', f'5:shot initial,{video},70:key Right,84:quit')
    if 'display.fullscreen -> borderless' not in log:
        raise RuntimeError('Could not select windowed fullscreen')
    log = run(exe, rom, profile, '--ui-script',
              '6:shot start,12:key F11,27:shot window,34:key F11,47:shot back,55:quit')
    modes = [s for s in log.splitlines() if s in ('display: windowed fullscreen', 'display: a window')]
    if modes != ['display: windowed fullscreen', 'display: a window', 'display: windowed fullscreen']:
        raise RuntimeError(f'Unexpected display modes after restart and F11: {modes}')

    def size(name):
        with (profile / f'{name}.png').open('rb') as image:
            return struct.unpack('>II', image.read(24)[16:])

    if size('window') != size('initial') or size('start') != size('back'):
        raise RuntimeError('F11 did not restore the window size')


def check_quit(exe, rom, root):
    for name, launch, before in [('launcher', '--launcher', ''), ('play', '--play', ''),
                                 ('paused', '--play', '5:key Escape,')]:
        profile = profile_for(root, 'quit-' + name, 'en')
        script = before + '10:key F4,12:key AltGr+F4,15:shot open,20:key Alt+F4,25:shot running,30:quit'
        run(exe, rom, profile, '--ui-script', script, '--frames', '60', launch=launch)
        if not (profile / 'open.png').exists() or (profile / 'running.png').exists():
            raise RuntimeError(f'Unexpected F4 or Alt+F4 behavior in {name}')


def check_pages(exe, rom, root):
    seen = {}
    for language in LANGUAGES:
        profile = profile_for(root, language, language)
        log = run(exe, rom, profile, '--ui-shot-at', '320', '--frames', '930')
        if f'European ROM (A2DP), language {language}' not in log:
            raise RuntimeError(f'Game did not start in {language}')
        for menu, count in (('launcher', 11), ('menu', 9)):
            for i in range(count):
                page = f'{menu}_page{i}.png'
                data = (profile / page).read_bytes()
                if not data.startswith(b'\x89PNG\r\n\x1a\n'):
                    raise RuntimeError(f'Invalid screenshot {page}')
                seen.setdefault(page, set()).add(hashlib.sha256(data).digest())
    for page, captures in seen.items():
        if len(captures) != len(LANGUAGES):
            raise RuntimeError(f'Expected five distinct versions of {page}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    parser.add_argument('--eu', type=Path)
    for flag in SINGLE_LANGUAGE:
        parser.add_argument(f'--{flag}', type=Path)
    args = parser.parse_args()
    single = {flag: getattr(args, flag) for flag in SINGLE_LANGUAGE if getattr(args, flag)}
    if not args.eu and not single:
        parser.error('Supply at least one of --us, --eu, --jp, --kr or --cn')
    with tempfile.TemporaryDirectory(prefix='replumbed-ui-') as folder:
        root = Path(folder)
        room_rom = args.eu or next(iter(single.values()))
        check_small_rooms(args.exe.resolve(), room_rom.resolve(), profile_for(root, 'rooms', 'en'))
        print('Small rooms selector passed')
        if sys.platform == 'win32':
            check_quit(args.exe.resolve(), room_rom.resolve(), root)
            print('Alt+F4 passed')
            check_window_mode(args.exe.resolve(), room_rom.resolve(), profile_for(root, 'window', 'en'))
            print('Windowed fullscreen and F11 passed')
        if args.eu:
            check_selector(args.exe.resolve(), args.eu.resolve(), profile_for(root, 'eu', 'fr'), True)
            check_pages(args.exe.resolve(), args.eu.resolve(), root)
            print('European language selector and menu pages passed')
        gameplay = set()
        for flag, path in single.items():
            profile = profile_for(root, flag, 'fr')
            check_selector(args.exe.resolve(), path.resolve(), profile, False)
            run(args.exe.resolve(), path.resolve(), profile, '--ui-shot-at', '320', '--frames', '930')
            # The Gameplay page has no file names or game artwork. A fallback to
            # English would produce the same image as the US release.
            gameplay.add(hashlib.sha256((profile / 'launcher_page4.png').read_bytes()).digest())
            if not (profile / 'menu_page0.png').is_file():
                raise RuntimeError(f'Missing in-game menu for {flag}')
            print(f'{SINGLE_LANGUAGE[flag]} menu ignored the saved European preference')
        if len(gameplay) != len(single):
            raise RuntimeError('Expected a different menu language for each single-language ROM')


if __name__ == '__main__':
    main()
