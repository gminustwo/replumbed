"""Windows OpenGL comparison checks. Run with an installed executable and a local EU or US ROM."""

import argparse
import hashlib
from pathlib import Path
import subprocess
import tempfile

from PIL import Image

from test_roms import run


MODES = ("nearest", "scale2x", "mmpx", "hq2x", "scalefx", "scalefx-9x")
DEFAULT_LABEL = "Nearest Neighbor (game default)"
COUNTERS = ((52, 31, 146, 88), (875, 32, 1041, 81), (1095, 26, 1205, 84))


def store_fire_flower(profile):
    # Both copies of slot 1 in the fresh test profile (System/Save.hpp).
    save, = (profile / "saves").glob("*.sav")
    data = bytearray(save.read_bytes())
    for block in (0x100, 0x1100):
        start = block + 10
        if data[start:start + 4] != b"7000":
            raise RuntimeError("Unexpected MainSave format")
        data[start + 4] |= 1  # File in use
        data[start + 92] = 2  # MainSave::inventoryPowerup
        checksum = sum(data[block + 2:start])
        for byte in data[start:start + 0x248]:
            checksum = ((checksum << 1) & 0xffff | checksum >> 15) ^ byte
        data[block:block + 2] = checksum.to_bytes(2, "little")
    save.write_bytes(data)


def check(exe, rom, profile, packs, elements):
    def settings(mode=None, protect=None, hd=False, legacy_hd=False):
        options = "" if mode is None else f"filter={mode}\n"
        if protect is not None:
            options += f"filter_protect={int(protect)}\n"
        (profile / "settings.ini").write_text(
            "[game]\neu_language=fr\n[discord]\nstatus=0\n[update]\ncheck=0\n"
            f"[display]\nhd={int(hd)}\nfilter_hd={int(legacy_hd)}\nresolution=720\nsmall_rooms=pillarbox\n"
            f"{options}[hud]\nitem=top-right\n", encoding="utf-8"
        )

    def render(*args, slot=4):
        command = [exe, rom, "--hidden", "--user", profile, "--shot-dir", profile,
                   "--window", "1280x720", "--aspect", "16:9", "--fps", "native",
                   "--load-state", str(slot), "--input", "1:-", *args]
        result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60)
        log = result.stdout.decode(errors="replace")
        if result.returncode or "error:" in log or "gpu: warning" in log or f"states: loaded slot {slot}" not in log:
            raise RuntimeError(log[-2400:])
        return log

    def capture(mode=None, protect=None, slot=4, pack=None, ground=None, legacy_hd=False, hd=True):
        settings(mode, protect, hd=hd and bool(pack or ground), legacy_hd=legacy_hd)
        args = ["--models", pack, "--models-report", "10"] if pack else []
        if ground:
            args.extend(["--elements", ground])
        log = render("--shot-at", "10", "--frames", "12", *args, slot=slot)
        if protect is None and "protect 1" not in log:
            raise RuntimeError("HUD protection was not enabled by default")
        if pack and ("small_model, owner" in log) != hd:
            raise RuntimeError(f"Unexpected Mario replacement in {mode} with {pack}, HD={hd}")
        file = profile / "frame_000010_window.png"
        with Image.open(file) as png:
            picture = png.convert("RGB")
        file.unlink()
        if picture.size != (1280, 720):
            raise RuntimeError(f"Unexpected window size {picture.size}")
        return picture

    def counters(picture):
        return tuple(picture.crop(box).tobytes() for box in COUNTERS)

    def check_overlay(slot, pack):
        # The background shows through the pause box and around the world
        # label. Compare the opaque letters alone and a separate scenery crop.
        if slot == 3:
            label, scenery = (25, 14, 285, 79), (336, 322, 794, 505)
        else:
            label, scenery = (408, 208, 875, 501), (419, 573, 904, 705)
        pictures = set()
        for mode in MODES:
            pic = capture(mode, slot=slot, pack=pack)
            mask = pic.crop(label).convert("L").point(lambda x: int(x < 8) if slot == 3 else int(x > 240))
            if mode == "nearest":
                reference = mask.tobytes()
                if not mask.getbbox():
                    raise RuntimeError(f"Missing overlay in slot {slot}")
            if mask.tobytes() != reference:
                raise RuntimeError(f"{mode} changed protected lettering in slot {slot}")
            pictures.add(hashlib.sha256(pic.crop(scenery).tobytes()).digest())
        if len(pictures) != len(MODES):
            raise RuntimeError(f"Duplicate filtered scenery in slot {slot} with {pack or 'DS models'}")

    def make_states():
        settings("nearest")
        run(exe, rom, profile, "--title-skip", "on", "--frames", "2880", "--input",
            "430:A,440:-,580:A,590:-", "--state-script", "2870:save:3", expect=("states: saved slot 3",))
        run(exe, rom, profile, "--load-state", "3", "--test-level", "1-1-1", "--frames", "650",
            "--input", "5:RIGHT,45:-,108:A,120:-,551:START,569:-", "--state-script", "530:save:4,640:save:5",
            expect=("states: saved slot 4", "state: scene: in a level", "the pause menu opened", "states: saved slot 5"))

    make_states()
    baseline = capture()
    for key in ("nearest", "scalefx-hybrid"):
        if capture(key).tobytes() != baseline.tobytes():
            raise RuntimeError(f"Expected the original rendering for {key}")
    pictures = {hashlib.sha256(baseline.tobytes()).digest()}
    for mode in MODES[1:]:
        pic = capture(mode)
        digest = hashlib.sha256(pic.tobytes()).digest()
        if counters(pic) != counters(baseline) or digest in pictures:
            raise RuntimeError(f"{mode} changed a protected counter or duplicated a previous image")
        pictures.add(digest)

    if counters(capture("hq2x", False)) == counters(baseline):
        raise RuntimeError("Including the HUD had no effect")
    settings(legacy_hd=True)
    events = ["10:key F2", "20:key Left Shift", "21:key F2", "30:key Left Shift", "31:key F2"]
    events.extend(f"{i * 12 + 45}:key F2" for i in range(len(MODES) - 1))
    end = len(MODES) * 12 + 45
    events.extend([f"{end}:key F3", f"{end+10}:key F4", f"{end+80}:quit"])
    log = render("--ui-script", ",".join(events), "--frames", str(end + 110))
    actual = [line.split(",")[0][8:] for line in log.splitlines() if line.startswith("filter: ")]
    expected = [DEFAULT_LABEL, "Scale2x", DEFAULT_LABEL, "Scale2x", "MMPX 2x", "HQ2x",
                "ScaleFX 3x", "ScaleFX 9x", DEFAULT_LABEL]
    if actual != expected or "protect 0" in log or "benchmark:" in log:
        raise RuntimeError(f"Live switching failed. Observed {actual}\n{log[-1800:]}")
    print(f"{len(pictures)} distinct images, protected HUD, opt-in HUD filtering and live shortcuts OK", flush=True)
    for pack in [None, *packs]:
        check_overlay(3, pack)
        check_overlay(5, pack)
        print(f"Map and pause menu OK with {pack or 'DS models'}", flush=True)

        if pack:
            # One switch controls all imported art, regardless of filter settings.
            ds = capture("scalefx", slot=5)
            off = capture("scalefx", slot=5, pack=pack, hd=False, legacy_hd=True)
            if ds.tobytes() != off.tobytes():
                raise RuntimeError(f"HD graphics off still showed a model from {pack}")
            original = capture("scalefx", slot=5, pack=pack)
            legacy = capture("scalefx", slot=5, pack=pack, legacy_hd=True)
            if original.tobytes() != legacy.tobytes():
                raise RuntimeError(f"Obsolete filter_hd setting changed the image with {pack}")
            settings("scalefx", hd=True, legacy_hd=True)
            log = render("--models", pack, "--ui-script",
                         "10:key Left Shift,11:key F1,35:key F2,60:key Left Shift,61:key F1,95:quit",
                         "--frames", "125", slot=5)
            looks = [line.startswith("graphics: HD ") for line in log.splitlines() if line.startswith("graphics: ")]
            filters = [line.split(",")[0] for line in log.splitlines() if line.startswith("filter: ")]
            if looks != [True, False, True] or filters != ["filter: ScaleFX 3x", "filter: ScaleFX 9x"]:
                raise RuntimeError(f"HD and filter shortcuts interfered with each other: {looks}, {filters}")
            print(f"HD switch and legacy setting OK with {pack}", flush=True)

    for ground in elements:
        # The ground is imported. The clouds and castle still come from the ROM.
        reference = capture("nearest", ground=ground)
        mixed = capture("scalefx", ground=ground)
        legacy = capture("scalefx", ground=ground, legacy_hd=True)
        for box, expected in [((325, 670, 900, 713), (True, True)), ((375, 117, 850, 457), (False, True))]:
            a, b, c = [pic.crop(box).tobytes() for pic in (reference, mixed, legacy)]
            if (a == b, b == c) != expected:
                raise RuntimeError(f"Unexpected DS/HD filtering in {box} with {ground}")
        # A flat blue sky must keep the original HD compositor's palette.
        if reference.getpixel((710, 166)) != mixed.getpixel((710, 166)):
            raise RuntimeError(f"DS palette changed in the HD compositor with {ground}")
        if counters(mixed) != counters(reference):
            raise RuntimeError(f"HD filtering changed a protected HUD counter with {ground}")
        print(f"Independent ground and scenery filtering OK with {ground}", flush=True)

    # The translucent empty label shares a HUD piece with the power-up.
    # Compare identical scenery and toggle only HUD protection.
    label = (1160, 123, 1224, 150)
    if capture("hq2x").crop(label).tobytes() == capture("hq2x", False).crop(label).tobytes():
        raise RuntimeError("The empty slot text was not protected")

    store_fire_flower(profile)
    make_states()
    for slot in (3, 4, 5):
        # Inside the opaque circle on the map, in the level and during pause.
        box = (1196, 636, 1249, 685) if slot == 3 else (1165, 106, 1219, 165)
        original = capture("nearest", slot=slot).crop(box).tobytes()
        for mode in MODES[1:] if slot == 4 else ("scalefx-9x",):
            icon = capture(mode, slot=slot).crop(box).tobytes()
            included = capture(mode, False, slot=slot).crop(box).tobytes()
            if icon == original or icon != included:
                raise RuntimeError(f"Unexpected stored item filtering in slot {slot} with {mode}")
    print("Stored power-up filtering and protected empty label OK", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("rom", type=Path)
    parser.add_argument("--models", type=Path, action="append", default=[],
                        help="Also test this .nsmbmodels pack with Mario replacements (repeatable)")
    parser.add_argument("--elements", type=Path, action="append", default=[],
                        help="Also test this .nsmbhd pack with ground replacements (repeatable)")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        check(args.exe.resolve(), args.rom.resolve(), Path(directory),
              [p.resolve() for p in args.models], [p.resolve() for p in args.elements])
