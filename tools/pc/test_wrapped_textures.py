"""Compare the DS and OpenGL rendering of two enemies with mirrored texture coordinates."""
import argparse
from pathlib import Path
import subprocess
import tempfile

from PIL import Image

from test_roms import run


def yellow_pixels(path, box, scale):
    with Image.open(path) as image:
        region = image.convert("RGB").crop(tuple(x * scale for x in box))
        colors = region.getcolors(region.width * region.height)
        return sum(n for n, (r, g, b) in colors if r > 90 and r > g > 50 and 2 * g > 3 * b) / scale**2


def check(exe, rom, profile):
    # Start a new file, then reuse the map state to enter each underground area.
    run(exe, rom, profile, "--title-skip", "on", "--frames", "2880", "--input", "430:A,440:-,580:A,590:-",
        "--state-script", "2870:save:3", expect=("states: saved slot 3",))
    for enemy, stage, frame, box in (
        ("Spike Top", "5-2-2", 581, (102, 60, 134, 86)),
        ("Buzzy Beetle", "5-7-2", 517, (95, 145, 132, 180)),  # 5-C
    ):
        run(exe, rom, profile, "--load-state", "3", "--test-level", stage, "--input", "5:RIGHT,45:-,108:A,120:-",
            "--state-script", f"{frame - 4}:save:4", "--frames", str(frame), expect=("states: saved slot 4",))
        shots = profile / stage
        shots.mkdir()
        subprocess.run([exe, rom, "--user", profile, "--hidden", "--ds-hud", "--aspect", "4:3", "--fps", "native",
                        "--window", "1024x768", "--load-state", "4", "--shot-dir", shots, "--shot-at", "4",
                        "--frames", "6"], check=True, timeout=60, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        # A gray shell covering the face and feet removes more than half of the yellow.
        # Allow for differences in how the two renderers rasterize small triangles.
        ds = yellow_pixels(shots / "frame_000004.png", box, 1)
        gl = yellow_pixels(shots / "frame_000004_window.png", box, 4)
        if ds < 40 or gl < 0.6 * ds:
            raise RuntimeError(f"{enemy}: expected a visible face and feet (DS {ds}, OpenGL {gl:.1f})")
        print(f"{enemy} passed (DS {ds}, OpenGL {gl:.1f})")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("rom", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="replumbed-textures-") as directory:
        check(args.exe.resolve(), args.rom.resolve(), Path(directory))
