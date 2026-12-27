"""Headless checks for an installed build. The ROMs are supplied locally by the tester."""

import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile


LANGUAGES = ("en", "fr", "de", "it", "es")
WORLD_SIZES = (9, 10, 10, 11, 11, 12, 11, 12)


def run(exe, rom, profile, *options, expect=(), status=0):
    command = [exe, rom, "--headless", "--user", profile, "--shot-dir", profile, *options]
    result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120)
    log = result.stdout.decode(errors="replace")
    missing = [line for line in expect if line not in log]
    if result.returncode != status or missing or (status == 0 and "error:" in log):
        raise RuntimeError(f"Exit {result.returncode}, missing {missing}\n{log[-2000:]}")
    return log


def picture(profile, frame):
    # Consume the file so an old capture cannot pass the next check.
    path = profile / f"frame_{frame:06}.png"
    data = path.read_bytes()
    path.unlink()
    if not data.startswith(b"\x89PNG\r\n\x1a\n") or len(data) < 500:
        raise RuntimeError(f"Missing or blank image at frame {frame}")
    return hashlib.sha256(data).digest()


def check_levels(exe, rom, profile):
    pictures = set()
    for world, count in enumerate(WORLD_SIZES, 1):
        for number in range(1, count + 1):
            level = f"{world}-{number}"
            run(exe, rom, profile, "--load-state", "3", "--test-level", level,
                "--input", "5:RIGHT,45:-,108:A,120:-", "--frames", "510", "--shot-at", "491",
                expect=(f"test: every level loaded is {level}, area 1", "states: loaded slot 3",
                        "state: scene: in a level"))
            pictures.add(picture(profile, 491))
    if len(pictures) != sum(WORLD_SIZES):
        raise RuntimeError(f"Expected {sum(WORLD_SIZES)} different starting areas, got {len(pictures)}")


def check_mod(exe, rom, profile, language):
    # Change one byte of padding. The patch must see the original file, before EU remapping.
    data = bytearray(rom.read_bytes())
    data[0x200] ^= 1
    patch = profile / "test.ips"
    patch.write_bytes(b"PATCH" + (0x200).to_bytes(3, "big") + bytes((0, 1, data[0x200])) + b"EOF")
    expected = hashlib.sha1(data).hexdigest()
    slots = profile / "states"
    if language:
        slots /= f"A2DP-{language}"
    original = (slots / "slot_5.state").read_bytes()
    run(exe, rom, profile, "--mod", patch, "--frames", "540", "--state-script", "520:save:5",
        expect=(f"sha1 of its ROM {expected}", "mods: its program: the game's", "states: saved slot 5"))
    if not (slots / "test" / "slot_5.state").exists() or (slots / "slot_5.state").read_bytes() != original:
        raise RuntimeError("The mod did not keep its own save state")
    run(exe, rom, profile, "--mod", patch, "--load-state", "5", "--frames", "20",
        expect=("states: loaded slot 5", "state: scene: the title screen"))


def check_game(exe, rom, profile, language, levels):
    # Leave an EU preference set for the US case. It must not affect A2DE.
    eu = bool(language)
    code = "A2DP" if eu else "A2DE"
    preference = language if eu else "fr"
    (profile / "settings.ini").write_text(f"[game]\neu_language={preference}\n", encoding="ascii")
    log = run(exe, rom, profile, "--title-skip", "on", "--frames", "3710",
              "--input", "430:A,440:-,580:A,590:-,2890:RIGHT,2940:-,3010:A,3020:-,"
                         "3410:RIGHT+Y,3480:RIGHT+Y+B,3520:RIGHT+Y,3590:-",
              "--state-script", "2870:save:3,3360:save:5", "--shot-at", "520,3700",
              expect=(f"({code})", "state: scene: the world map", "state: place: World 1-1",
                      "state: scene: in a level", "states: saved slot 3", "states: saved slot 5"))
    if eu and f"European ROM (A2DP), language {language}\n" not in log.replace("\r\n", "\n"):
        raise RuntimeError(f"The game did not select {language}")
    if not eu and "European ROM" in log:
        raise RuntimeError("The US ROM used the European loader")
    if (profile / "saves" / f"{code}.sav").stat().st_size != 8192:
        raise RuntimeError("Unexpected cartridge save size")
    file_menu = picture(profile, 520)
    picture(profile, 3700)

    run(exe, rom, profile, "--load-state", "5", "--frames", "240",
        expect=("states: loaded slot 5", "state: place: World 1-1"))
    check_mod(exe, rom, profile, language)
    # Open the single-player minigames, then the instructions for Wanted!
    run(exe, rom, profile, "--title-skip", "off", "--frames", "1450", "--shot-at", "820,1410",
        "--touch", "420:140-131,430:-,830:110-140,840:-,1130:38-72,1140:-,1200:112-68,1210:-",
        expect=("state: scene: the minigames (337)",))
    menus = file_menu, picture(profile, 820), picture(profile, 1410)
    # Let Snowball Slalom time out. Its result and buttons come from overlays,
    # separate from the translated instructions checked above.
    run(exe, rom, profile, "--title-skip", "off", "--frames", "3500", "--shot-at", "3480",
        "--touch", "420:140-131,430:-,830:110-140,840:-,1130:38-24,1140:-,1200:110-70,1210:-,1450:125-160,1460:-",
        expect=("state: place: Minigames, Snowball Slalom",))
    result = picture(profile, 3480)
    if levels:
        check_levels(exe, rom, profile)
    print(f"{code} {language or 'US'} passed", flush=True)
    return (*menus, result)


def check_europe(exe, rom, root, levels):
    screens = [set() for _ in range(4)]
    for language in LANGUAGES:
        profile = root / language
        profile.mkdir()
        captures = check_game(exe, rom, profile, language, levels)
        for seen, capture in zip(screens, captures):
            seen.add(capture)
    if any(len(seen) != len(LANGUAGES) for seen in screens):
        raise RuntimeError("Expected five translations of each menu, instruction screen and Slalom result")

    # A misplaced snapshot must still be rejected, even though the ROM hash matches.
    source = root / "en" / "states" / "A2DP-en" / "slot_5.state"
    target = root / "fr" / "states" / "A2DP-fr" / "slot_6.state"
    shutil.copyfile(source, target)
    run(exe, rom, root / "fr", "--load-state", "6", "--frames", "20",
        expect=("slot 6 not loaded: This state was saved in a different game language.",))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("--eu", type=Path, help="European A2DP revision 0 ROM")
    parser.add_argument("--us", type=Path, help="US A2DE ROM")
    parser.add_argument("--levels", action="store_true", help="Also load the first area of every level")
    args = parser.parse_args()
    if not (args.eu or args.us):
        parser.error("Supply --eu, --us, or both")
    exe = args.exe.resolve()
    with tempfile.TemporaryDirectory(prefix="replumbed-test-") as directory:
        root = Path(directory)
        # A header alone must never select the EU mapping, even via direct launch.
        invalid = root / "invalid.nds"
        invalid.write_bytes(bytes(12) + b"A2DP" + bytes(496))
        run(exe, invalid, root, "--frames", "1", status=1, expect=("Unsupported European ROM",))
        if args.eu:
            check_europe(exe, args.eu.resolve(), root, args.levels)
        if args.us:
            check_game(exe, args.us.resolve(), root, None, args.levels)


if __name__ == "__main__":
    main()
