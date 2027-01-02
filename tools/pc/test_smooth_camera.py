"""Compare stage motion with and without subpixel rendering on a local EU or US ROM."""

import argparse
from pathlib import Path
import subprocess
import tempfile

from PIL import Image

from test_roms import run


def check(exe, rom, profile):
    def settings(enabled=False):
        options = "" if enabled is None else f"smooth_camera={int(enabled)}\n"
        (profile / "settings.ini").write_text(
            "[game]\neu_language=fr\n[discord]\nstatus=0\n[update]\ncheck=0\n"
            f"[display]\nhd=0\nresolution=0\nsmall_rooms=pillarbox\n{options}", encoding="utf-8"
        )

    def frames(slot, numbers, enabled, actions="1:-"):
        settings(enabled)
        command = [exe, rom, "--hidden", "--user", profile, "--shot-dir", profile,
                   "--window", "1280x720", "--aspect", "16:9", "--fps", "native",
                   "--load-state", str(slot), "--input", actions, "--frames", str(numbers[-1] + 2),
                   "--shot-at", ",".join(map(str, numbers))]
        result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=90)
        log = result.stdout.decode(errors="replace")
        if result.returncode or "error:" in log or "gpu: warning" in log or f"states: loaded slot {slot}" not in log:
            raise RuntimeError(log[-2400:])
        for number in numbers:
            path = profile / f"frame_{number:06}_window.png"
            with Image.open(path) as image:
                yield image.convert("RGB")
            path.unlink()

    settings()
    run(exe, rom, profile, "--title-skip", "on", "--frames", "2880", "--input",
        "430:A,440:-,580:A,590:-", "--state-script", "2870:save:3", expect=("states: saved slot 3",))
    for level, frame, slot in (("1-1", 467, 1), ("5-2", 345, 6)):
        run(exe, rom, profile, "--load-state", "3", "--test-level", level, "--frames", str(frame + 5),
            "--input", "5:RIGHT,45:-,108:A,120:-", "--state-script", f"{frame}:save:{slot}",
            expect=(f"test: every level loaded is {level}, area 1", f"states: saved slot {slot}"))

    # Track one cloud while Mario stands still, then the wall and the pipe
    # during the opening zoom. Compare changes of velocity in output pixels.
    def motion(enabled):
        cloud = []
        wall = []
        pipe = []
        for image in frames(1, range(3, 18), enabled):
            pixels = image.load()
            cloud.append(next(x for x in range(430, 770) if pixels[x, 78][0] > 135))
        for image in frames(6, range(23, 48), enabled):
            pixels = image.load()
            wall.append(next(x for x in range(890, 1220) if pixels[x, 210][0] > pixels[x, 210][2]))
            pipe.append(next(x for x in range(720, 1000) if pixels[x, 560][1] > pixels[x, 560][2] + 30))
        return cloud, wall, pipe

    def peak(xs):
        return max(abs(a - 2 * b + c) for a, b, c in zip(xs, xs[1:], xs[2:]))

    original = motion(False)
    if motion(None) != original:
        raise RuntimeError("The camera should be unsmoothed by default")
    for name, old, new in zip(("1-1 cloud", "5-2 wall", "5-2 pipe"), original, motion(True)):
        if peak(new) > 2 or peak(new) >= peak(old) or abs((new[-1] - new[0]) - (old[-1] - old[0])) > 5:
            raise RuntimeError(f"{name} moved unexpectedly: {old} -> {new}")
        print(f"{name} peak change in speed: {peak(old)} -> {peak(new)} px/frame")

    # Each replay starts on the map. Track a fixed edge during the zoom
    # and check its travel as well as smoothness so a frozen view fails.
    def prepare(level, frame, actions=""):
        run(exe, rom, profile, "--load-state", "3", "--test-level", level, "--frames", str(frame + 5),
            "--input", "5:RIGHT,45:-,108:A,120:-" + actions, "--state-script", f"{frame}:save:1",
            expect=("states: saved slot 1",))

    def verify(name, positions, travel):
        if abs(positions[-1] - positions[0] - travel) > 2 or peak(positions) > 2:
            raise RuntimeError(f"{name} moved unexpectedly: {positions}")
        print(f"{name} peak change in speed: {peak(positions)} px/frame")

    prepare("1-1-1@3928,414", 660, ",486:RIGHT,527:RIGHT+A,561:RIGHT,589:-")
    ground = []
    landing, leaving = range(94, 122), range(247, 279)
    for image in frames(1, [*landing, *leaving], True):
        pixels = image.load()
        ground.append(next(y for y in range(625, 687) if pixels[850, y][1] > 210
                           and pixels[850, y][0] > 65 and pixels[850, y][2] < 55))
    verify("1-1 flagpole landing", ground[:len(landing)], -20)
    verify("1-1 flagpole exit", ground[len(landing):], 20)

    prepare("1-3-1@704,880", 465)
    mushroom = []
    for image in frames(1, range(35, 51), True, "1:-,31:A,45:-"):
        pixels = image.load()
        mushroom.append(next(y for y in range(565, 699) if pixels[855, y][0] > 185
                             and pixels[855, y][1] < 110 and pixels[855, y][2] < 60))
    verify("1-3 spin jump", mushroom, 19)

    prepare("2-2-1@3872,870", 563, ",486:DOWN")
    pipe = []
    for image in frames(1, range(24, 40), True, "1:DOWN,64:-"):
        pixels = image.load()
        pipe.append(next(x for x in range(420, 519) if pixels[x, 518][1] > pixels[x, 518][2] + 50
                         and pixels[x, 518][0] < 100))
    verify("2-2 pipe cannon", pipe, 9)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("rom", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        check(args.exe.resolve(), args.rom.resolve(), Path(directory))
