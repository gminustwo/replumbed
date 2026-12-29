"""Check launcher settings and both menus with a hidden OpenGL window."""
import argparse
import hashlib
from pathlib import Path
import subprocess
import tempfile

from test_roms import LANGUAGES, SINGLE_LANGUAGE


def run(exe, rom, profile, *options):
    command = [exe, rom, '--hidden', '--launcher', '--user', profile, '--ui-shots', profile,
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
    # Open Video, move past Aspect ratio and switch to Pillarbox. Reopen the
    # launcher to check that the choice sticks and can be reset to Extend walls.
    script = '10:key Up,20:key Return,26:key Right,32:key Right,40:key Down,50:key Down'
    for key, value in (('Right', 'pillarbox'), ('Left', '(the default)')):
        log = run(exe, rom, profile, '--ui-script', f'{script},60:key {key},80:quit')
        if f'settings: changed in the launcher: display.small_rooms -> {value}' not in log:
            raise RuntimeError(f'Could not set Small rooms to {value}')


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
