"""Check the first and repeated parts of the grassland in World 1-1 on the GPU renderer."""
import argparse
from pathlib import Path
import subprocess
import tempfile

from PIL import Image, ImageChops

from test_roms import run


def capture(exe, rom, profile, slot, aspect, size):
    shots = profile / f"{slot}-{size}"
    shots.mkdir()
    command = [exe, rom, "--user", profile, "--hidden", "--mute", "--aspect", aspect, "--window", size,
               "--fps", "native", "--load-state", str(slot), "--shot-dir", shots, "--shot-at", "6", "--frames", "9"]
    result = subprocess.run(command, timeout=60, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    log = result.stdout.decode(errors="replace")
    if result.returncode or f"states: loaded slot {slot}" not in log:
        raise RuntimeError(log[-2000:])
    with Image.open(shots / "frame_000006_window.png") as image:
        return image.convert("RGB")


def check_hills(image, aspect):
    # At the start of 1-1 the small pink hill spans x=176..207. Both
    # slopes should have sky above them and no pink should be left at x=251.
    scale = image.height // 192

    def pixel(x, y):
        return image.getpixel((x * scale + scale // 2, y * scale + scale // 2))

    sky = pixel(176, 124)
    if sky != pixel(207, 124) or sky[2] <= sky[0] + 40 or pixel(192, 124) == sky:
        raise RuntimeError(f"{aspect}: the pink hill's summit is cut off")
    for x in (176, 207):
        r, g, b = pixel(x, 137)
        if min(r, b) <= g + 16:
            raise RuntimeError(f"{aspect}: missing pink slope at {x}")
    r, g, b = pixel(251, 137)
    if g <= r or b > g:
        raise RuntimeError(f"{aspect}: the green hill is cut off at the repeat")


def check(exe, rom, profile):
    run(exe, rom, profile, "--title-skip", "on", "--frames", "2880", "--input", "430:A,440:-,580:A,590:-",
        "--state-script", "2870:save:3", expect=("states: saved slot 3",))
    for x, slot in ((672, 4), (1408, 5), (112, 6)):
        run(exe, rom, profile, "--load-state", "3", "--test-level", f"1-1-1@{x},464",
            "--input", "5:RIGHT,45:-,108:A,120:-", "--state-script", f"398:save:{slot}", "--frames", "401",
            expect=(f"states: saved slot {slot}", "state: place: World 1-1"))

    for aspect, size in (("4:3", "768x576"), ("16:9", "1024x576"), ("21:9", "1344x576")):
        check_hills(capture(exe, rom, profile, 6, aspect, size), aspect)

    # At 21:9 the map can wrap while the original tower is still visible on the left.
    start = capture(exe, rom, profile, 4, "21:9", "1344x576")
    scale = start.height // 192
    roof = start.crop((0, 80 * scale, 16 * scale, 104 * scale))
    if not any(r > g + 50 and r > b + 25 for _, (r, g, b) in roof.getcolors(roof.width * roof.height)):
        raise RuntimeError("The original castle disappeared too early")

    # The right slope is visible in both halves of BG1 above the ledge.
    slopes = [start.crop((x * scale, 120 * scale, (x + 20) * scale, 127 * scale)) for x in (146, 402)]
    if slopes[0].getcolors(1) or ImageChops.difference(*slopes).getbbox():
        raise RuntimeError("The second copy of the pink hill does not match the first")

    # Below the blocks we should see the same hills 256 DS pixels apart, even before the game swaps the map.
    for aspect, size in (("16:10", "1536x960"), ("16:9", "1024x576"), ("21:9", "1344x576")):
        image = capture(exe, rom, profile, 5, aspect, size)
        scale = image.height // 192
        left, right = [image.crop((x * scale, 128 * scale, (x + 12) * scale, 144 * scale)) for x in (36, 292)]
        if left.getcolors(1) or ImageChops.difference(left, right).getbbox():
            raise RuntimeError(f"{aspect}: the grassland did not repeat the hills")
        print(f"{aspect} passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("rom", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="replumbed-grassland-") as directory:
        check(args.exe.resolve(), args.rom.resolve(), Path(directory))
