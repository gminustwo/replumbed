"""Rebuild or check the menu fonts using FontTools.

Run from the repository root with Python 3 and fonttools (tested with 4.69.1).
With no arguments this checks the embedded fonts. To rebuild, pass a directory
with JP.ttf, KR.ttf and SC.ttf from the corresponding Google Fonts folders:
https://github.com/google/fonts/tree/main/ofl/notosansjp (also notosanskr and
notosanssc). Use the NotoSansXX[wght].ttf files and keep their shared OFL.txt.
"""
import argparse
from pathlib import Path
import re

from fontTools import subset
from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont

FRONTEND = Path("pc/frontend")
FONTS = Path("pc/third_party/fonts/NotoSans")


def catalog():
    """The last three columns of each label or achievement are ja, ko and zh-Hans."""
    labels = (FRONTEND / "menu_text.cpp").read_text(encoding="utf-8")
    awards = (FRONTEND / "award_text.cpp").read_text(encoding="utf-8")
    for line in labels.splitlines():
        if line.startswith('        {"'):
            row = re.findall(r'"([^"]*)"', line)
            if len(row) != 8 or not all(row):
                raise ValueError(f"Incomplete translations: {line}")
            yield row[-3:]
    for entry in awards.split("        add({")[1:]:
        copies = re.findall(r'\{"([^"]*)", "([^"]*)"\}', entry.split(");", 1)[0])
        if len(copies) != 7 or not all(a and b for a, b in copies):
            raise ValueError(f"Incomplete achievement: {entry[:80]}")
        yield [a + b for a, b in copies[-3:]]


def generate(source, target, codes):
    font = TTFont(source, recalcTimestamp=False)
    options = subset.Options()
    options.layout_features = []
    options.hinting = False
    options.name_IDs = [0, 1, 2, 4, 5, 6, 13, 14]
    selection = subset.Subsetter(options)
    selection.populate(unicodes=codes)
    selection.subset(font)
    instantiateVariableFont(font, {"wght": 550}, inplace=True)
    font.save(target)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", nargs="?", type=Path)
    args = parser.parse_args()
    rows = list(catalog())
    for i, region in enumerate(("JP", "KR", "SC")):
        # Inter covers the Latin characters and the ellipsis.
        needed = {ord(c) for row in rows for c in row[i] if ord(c) > 0x17F and not 0x2013 <= ord(c) <= 0x2026}
        path = FONTS / f"Menu{region}.ttf"
        if args.source:
            generate(args.source / f"{region}.ttf", path, needed)
        missing = needed.difference(TTFont(path).getBestCmap())
        if missing or not needed:
            raise ValueError(f"{region}: missing characters {sorted(missing)}")
        print(f"{region}: {len(needed)} characters checked in {len(rows)} entries")
