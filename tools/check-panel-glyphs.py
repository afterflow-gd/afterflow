"""Fail when the panel fonts do not carry the glyph ids the binary remaps to.

Why this exists
--------------
The binary carries the id table from src/afterflow-wide-font.hpp, and the fonts carry
the matching glyphs - but the two are separate artifacts: the header is compiled in, the
fonts are packaged resources. A build that ships one without the other remaps every
translated character to an id the font does not declare, and the text draws as nothing
(or, on some engines, crashes while the label is built). v2.29.0 shipped exactly that:
a binary with the table, fonts from before the generator ran.

Run it before tagging a release, and in CI after checkout:

    python tools/check-panel-glyphs.py
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
HEADER = ROOT / "src" / "afterflow-wide-font.hpp"
FONTS = [ROOT / "resources" / "afterflow-body.fnt", ROOT / "resources" / "afterflow-display.fnt"]

SLOT_RE = re.compile(r"\{\s*(\d+)\s*,\s*(-?\d+)\s*\}")
CHAR_RE = re.compile(r"^char id=(-?\d+)")


def slots():
    """The { codepoint, offset } pairs the binary was compiled with."""
    if not HEADER.exists():
        sys.exit("missing " + str(HEADER))
    text = HEADER.read_text(encoding="utf-8")
    start = text.find("WIDE_FONT_SLOTS[] = {")
    end = text.find("};", start)
    if start < 0 or end < 0:
        sys.exit("could not find WIDE_FONT_SLOTS in " + str(HEADER))
    pairs = [(int(codepoint), int(offset)) for codepoint, offset in SLOT_RE.findall(text[start:end])]
    if not pairs:
        sys.exit("WIDE_FONT_SLOTS is empty in " + str(HEADER))
    return pairs


def declared(path):
    """Every glyph id the font file declares."""
    if not path.exists():
        sys.exit("missing " + str(path))
    ids = set()
    for line in path.read_text(encoding="utf-8").splitlines():
        match = CHAR_RE.match(line)
        if match:
            ids.add(int(match.group(1)))
    return ids


def main(argv):
    pairs = slots()
    failed = False
    # a path names a built .geode, so the check can also run over what is about to ship
    if len(argv) > 1:
        import zipfile

        for package in argv[1:]:
            with zipfile.ZipFile(package) as archive:
                fonts = [name for name in archive.namelist() if name.endswith(".fnt")]
                if not fonts:
                    failed = True
                    print("{}: ships no fonts".format(package))
                    continue
                for name in fonts:
                    text = archive.read(name).decode("utf-8")
                    ids = {int(match.group(1)) for match in (CHAR_RE.match(line) for line in text.splitlines()) if match}
                    missing = [codepoint for codepoint, offset in pairs if codepoint + offset not in ids]
                    if missing:
                        failed = True
                        print("{}: {} is missing {} of {} remapped glyphs".format(package, name, len(missing), len(pairs)))
                    else:
                        print("{}: {} carries all {} remapped glyphs".format(package, name, len(pairs)))
        return 1 if failed else 0
    for font in FONTS:
        ids = declared(font)
        missing = sorted(codepoint for codepoint, offset in pairs if codepoint + offset not in ids)
        if missing:
            failed = True
            print("{}: missing {} of {} remapped glyphs".format(font.name, len(missing), len(pairs)))
            print("  first codepoints: " + ", ".join("U+{:04X}".format(c) for c in missing[:8]))
        else:
            print("{}: carries all {} remapped glyphs".format(font.name, len(pairs)))
    if failed:
        print("run python tools/gen-panel-glyphs.py and commit the result")
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))