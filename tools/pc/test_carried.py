"""Check HD shell and Bob-omb carrying in 1-1 with a local ROM and model pack."""
import argparse
from pathlib import Path
import re
import struct
import subprocess
import tempfile

from test_roms import run


# Course sprite number, settings, optional sprite bank change, model in the pack.
CASES = {
    "green": (149, 16, None, "shell"),
    "red": (149, 17, None, "shell"),
    "mario-red": (149, 17, None, "shell"),
    "buzzy": (52, 2, (3, 3), "met_shell"),
    "spiny": (37, 3, (4, 1), "togezo_shell"),
    "spring": (33, 0, None, "jump_step"),
    "bob": (28, 0x20000000, (4, 1), "bombhei"),
}


def fixture(rom, patch, sprite, settings, bank):
    # Locate 1-1 by its first two Goombas. Only change the first one, in memory.
    data = rom.read_bytes()
    signature = b"".join(struct.pack("<HHHHI", 148, x, 29, 0, 0) for x in (24, 97))
    if data.count(signature) != 1:
        raise ValueError("Could not identify World 1-1")
    first = data.index(signature)
    course = first - 388
    banks, size = struct.unpack_from("<II", data, course + 13 * 8)
    if (banks, size) != (808, 16):
        raise ValueError("Unexpected sprite banks")

    def record(at, payload):
        return at.to_bytes(3, "big") + len(payload).to_bytes(2, "big") + payload

    change = record(first, struct.pack("<HHHHI", sprite, 11, 29, 0, settings))
    if bank:
        change += record(course + banks + bank[0], bytes([bank[1]]))
    patch.write_bytes(b"PATCH" + change + b"EOF")


def check(exe, rom, pack, profile, name, elements):
    sprite, settings, bank, model = CASES[name]
    patch = profile / (name + ".ips")
    fixture(rom, patch, sprite, settings, bank)
    (profile / "settings.ini").write_text("[game]\neu_language=en\n[display]\nhd=1\nparts=1\n")
    # Start a new file in the temporary profile. Mark the opening as seen and
    # select Super Mario for the alternate shells, small Mario for the Koopa.
    run(exe, rom, profile, "--mod", patch, "--title-skip", "on", "--frames", "850",
        "--input", "430:A,440:-,580:A,590:-")
    save = profile / "saves" / (name + ".sav")
    data = bytearray(save.read_bytes())
    for base in (256, 4096 + 256):
        start = base + 10
        if data[start:start + 4] != b"7000":
            raise ValueError("Unexpected file format")
        data[start + 4] |= 1
        data[start + 48] = int(name != "green")
        checksum = sum(data[base + 2:start])
        for byte in data[start:start + 0x248]:
            checksum = (((checksum << 1) & 65535) | (checksum >> 15)) ^ byte
        struct.pack_into("<H", data, base, checksum)
    save.write_bytes(data)
    choose = "L+R+A" if name == "red" else "A"
    menu = ",".join(f"{frame}:{choose},{frame + 10}:-" for frame in (430, 580, 720, 870, 1020))
    run(exe, rom, profile, "--mod", patch, "--title-skip", "on", "--frames", "1950",
        "--input", menu + ",1555:RIGHT,1595:-,1658:A,1670:-", "--state-script", "1945:save:2",
        expect=("states: saved slot 2",))
    options = ["--elements", elements] if name == "spring" else []
    result = subprocess.run([exe, rom, "--user", profile, "--mod", patch, "--models", pack, *options, "--models-report", "5",
                             "--hidden", "--mute", "--window", "960x540", "--aspect", "16:9", "--fps", "native",
                             "--load-state", "2", "--frames", "273",
                             "--input", "1:-,10:RIGHT+Y,64:Y,146:LEFT+Y,171:Y,205:RIGHT+Y,226:Y,254:-"],
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=90)
    log = result.stdout.decode(errors="replace")
    if result.returncode or "states: loaded slot 2" not in log:
        raise RuntimeError(log[-2000:])

    def center(frame, part):
        m = re.search(rf"models: frame {frame}, {part}, .*this one (-?\d+)\.\.(-?\d+) x (-?\d+)\.\.(-?\d+)", log)
        if not m:
            raise RuntimeError(f"No {part} on frame {frame} for {name}")
        return (int(m[1]) + int(m[2])) / 2, (int(m[3]) + int(m[4])) / 2

    body = {"green": "small_model", "red": "luigi_model"}.get(name, "mario_model")
    # The item's projected center crosses the chest on the turn. On the
    # backswing it must be behind the player, then free to travel on its own.
    bounds = {135: (4, 10), 150: (-1, 4), 180: (-10, -5)}
    if name == "spring":  # The player sets it down when stationary.
        bounds[270] = (7, 14)
    elif name != "bob":  # Its fuse expires before the throw.
        bounds.update({260: (-9, -2), 270: (15, 32)})
    for frame, (low, high) in bounds.items():
        x, y = center(frame, model)
        bx, by = center(frame, body)
        if name == 'mario-red' and frame < 254 and not -12 <= y - by <= 0:
            raise RuntimeError(f'{name}, frame {frame}: shell outside glove height ({y - by})')
        distance = x - bx
        if not low <= distance <= high:
            raise RuntimeError(f"{name}, frame {frame}: offset {distance}, expected {low}..{high}")
    print(f"{name} passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("rom", type=Path)
    parser.add_argument("pack", type=Path)
    parser.add_argument("--case", choices=CASES)
    parser.add_argument("--elements", type=Path, help="Matching .nsmbhd pack to test the springboard too")
    args = parser.parse_args()
    if args.case == "spring" and not args.elements:
        parser.error("The springboard needs --elements")
    for case in [args.case] if args.case else CASES:
        if case == "spring" and not args.elements:
            continue
        with tempfile.TemporaryDirectory(prefix="replumbed-carry-") as directory:
            check(args.exe.resolve(), args.rom.resolve(), args.pack.resolve(), Path(directory), case, args.elements)
