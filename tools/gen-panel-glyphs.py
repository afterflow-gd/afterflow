"""Add every glyph the panel draws to the two bitmap fonts the panel ships.

Why this exists
---------------
cocos2d-x resolves bitmap-font glyphs by *codepoint*, and the table it keeps stops well
below cyrillic, so a label containing cyrillic draws nothing at all. Shipping a second
font for those scripts crashes the game while the font is being registered, so instead
the glyphs are baked into the two fonts the panel already loads: the authored Poppins
glyphs stay exactly as they are, and every codepoint the translations use that Poppins
has no glyph for - it ships latin and devanagari only, so that is all of cyrillic and the
vietnamese tone marks - is drawn from Montserrat instead and declared at a free id below
the engine cap. Text is re-encoded through the generated slot table as the very last step
before it reaches a label, which is what src/afterflow-wide-font.hpp is for.

Re-run this after adding languages or strings:

    python tools/gen-panel-glyphs.py
"""

import re
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
RESOURCES = ROOT / "resources"
FONTS_DIR = ROOT / "tools" / "fonts"
MAIN = ROOT / "src" / "main.cpp"
HPP = ROOT / "src" / "afterflow-wide-font.hpp"

# the engine looks a bitmap font glyph up with the bytes it was handed, so every codepoint
# that is not a single byte has to be moved down to one
GLYPH_TABLE_LIMIT = 0x100
# first id handed out to a glyph that had to be moved. 0x7f up is empty in both authored
# atlases, so a slot can not collide with a glyph that is already there
FIRST_SLOT = 0x7F
SPACING = 2

# each panel font names the Montserrat weight that matches how heavy it is set
FONTS = [
    {"name": "body", "weight": 400, "file": "afterflow-body.fnt", "image": "afterflow-body.png"},
    {"name": "display", "weight": 600, "file": "afterflow-display.fnt", "image": "afterflow-display.png"},
]

ATTR_RE = re.compile(r"(\w+)=(-?\d+)")
ESCAPE = re.compile(r"\\u([0-9a-fA-F]{4})|\\.")
# a single variable file carries every weight, so it is checked in next to this script;
# --source overrides the search
DEFAULT_SOURCE = [FONTS_DIR / "Montserrat.ttf", Path("C:/Windows/Fonts/Montserrat.ttf")]

SOURCES = []
# codepoints the source has no glyph for at all, reported once rather than per font
MISSING = []
# the regular names a variable font's weight axis is labelled with
STANDARD_WEIGHTS = {
    "Thin": 100, "ExtraLight": 200, "Light": 300, "Regular": 400, "Medium": 500,
    "SemiBold": 600, "Bold": 700, "ExtraBold": 800, "Black": 900,
}


def parse(line):
    return {key: int(value) for key, value in ATTR_RE.findall(line)}


_ESCAPES = {"n": "\n", "t": "\t"}


def unescape(chunk):
    """Decode the C++ escape sequences a chunk of source can contain."""
    out = []
    index = 0
    while index < len(chunk):
        if chunk[index] != "\\":
            out.append(chunk[index])
            index += 1
            continue
        marker = chunk[index + 1:index + 2]
        if marker == "u" and index + 6 <= len(chunk):
            out.append(chr(int(chunk[index + 2:index + 6], 16)))
            index += 6
            continue
        out.append(_ESCAPES.get(marker, marker))
        index += 2
    return "".join(out)


def used_codepoints():
    """Every codepoint the panel can put into a label, taken from the translation table."""
    text = MAIN.read_text(encoding="utf-8")
    start = text.find("static Translation const TABLE[] = {")
    if start < 0:
        sys.exit("could not find the translation table in " + str(MAIN))
    end = text.find("};", start)
    # every escape first, so a quote can never end a string early, then every character
    # left standing - the table is small, and being exhaustive matters more than being clever
    used = set(range(0x20, 0x7F))  # the deck also writes numbers, units and brand text
    used.add(0xA0)  # the non breaking space the translations are spaced with
    for escape in ESCAPE.findall(text[start:end]):
        if escape[1:2] == "u":
            used.add(int(escape[2:], 16))
        elif escape != "\\\\" and escape != '\\"':
            used.add(ord(_ESCAPES.get(escape[1:], escape[1:])))
    for character in unescape(text[start:end]):
        if character not in '"\n\t':
            used.add(ord(character))
    return used


def slot_table(used):
    """Codepoints the engine cannot resolve, mapped onto free ids below its cap."""
    reachable = {codepoint for codepoint in used if codepoint < GLYPH_TABLE_LIMIT}
    stranded = sorted(codepoint for codepoint in used if codepoint >= GLYPH_TABLE_LIMIT)
    free = [value for value in range(FIRST_SLOT, GLYPH_TABLE_LIMIT) if value not in reachable]
    if len(stranded) > len(free):
        sys.exit("the panel uses {} codepoints above the glyph cap but only {} ids are free".format(
            len(stranded), len(free)))
    mapping = dict(zip(stranded, free))
    if len(mapping) != len(stranded):
        sys.exit("two codepoints were given the same slot id")
    return mapping


def slot_delta(slot, codepoint):
    """How much a slot moves a codepoint by. The offset is what gets encoded rather than the
    slot id itself, so a codepoint is only ever shifted by its own distance - encoding the
    ids instead would apply every earlier shift again and land the text on unmapped ids."""
    return slot - codepoint


def source_path():
    for path in SOURCES:
        if path.exists():
            return path
    sys.exit("Montserrat is missing: expected one of {} (or pass --source PATH)".format(
        ", ".join(str(path) for path in SOURCES)))


def weight_name(source, weight):
    """The axis name closest to a weight - the source is one variable file, not a file per
    weight like Poppins ships, so the weight is picked in memory."""
    if getattr(weight_name, "source", None) != source:
        try:
            names = ImageFont.truetype(str(source), 64).get_variation_names()
        except OSError:
            names = []  # a static face has no weight axis to read
        table = {STANDARD_WEIGHTS[name.decode()]: name for name in names
                 if name.decode() in STANDARD_WEIGHTS}
        if not table:
            sys.exit("{} is not a variable font, so it cannot provide several weights".format(source.name))
        weight_name.source = source
        weight_name.table = table
    return weight_name.table[min(weight_name.table, key=lambda axis: abs(axis - weight))]


def weighted_face(source, weight, size):
    face = ImageFont.truetype(str(source), size)
    face.set_variation_by_name(weight_name(source, weight))
    return face


def find_face(source, size, samples):
    """Pick the glyph size whose metrics best match the authored glyphs."""
    best = None
    for offset in (0, -1, 1, -2, 2):
        score = 0.0
        hits = 0
        face = ImageFont.truetype(str(source), size + offset)
        for codepoint, glyph in samples.items():
            box = face.getbbox(chr(codepoint), anchor="ls")
            if box is None:
                continue
            hits += 1
            score += abs((box[2] - box[0]) - glyph["width"])
            score += abs((box[3] - box[1]) - glyph["height"])
            score += abs(round(face.getlength(chr(codepoint))) - glyph["xadvance"])
        if hits < 5:
            continue
        score /= hits
        if best is None or score < best[0]:
            best = (score, size + offset)
    if best is None:
        sys.exit("{} could not be matched against the authored glyphs".format(source))
    print("  {} at {} px (metric error {:.2f})".format(source.name, best[1], best[0]))
    return best[1]


def char_line(glyph):
    return (
        "char id={id:<6} x={x:<5} y={y:<5} width={width:<6} height={height:<6} "
        "xoffset={xoffset:<6} yoffset={yoffset:<6} xadvance={xadvance:<6} page={page}  chnl={chnl}"
    ).format(**glyph)


def font_header(font):
    header = []
    chars = []
    for line in (RESOURCES / font["file"]).read_text(encoding="utf-8").splitlines():
        if line.startswith("char id="):
            glyph = parse(line)
            glyph.setdefault("page", 0)
            glyph.setdefault("chnl", 15)
            glyph["line"] = line
            chars.append(glyph)
        else:
            header.append(line)
    return header, [glyph for glyph in chars if glyph["id"] < FIRST_SLOT]


def authored_size(font):
    header, _ = font_header(font)
    return int(re.search(r"size=(\d+)", " ".join(header)).group(1))


def author_samples(font):
    _, base = font_header(font)
    picked = (65, 72, 77, 103, 111, 120, 46)
    return {glyph["id"]: glyph for glyph in base if glyph["id"] in picked}


def drawn(face, character):
    """Where the glyph lands, or None when the face has nothing to draw for it - a missing
    glyph still reports the box of the .notdef rectangle, so drawing it is the only way to
    tell a real letter from a box of tofu."""
    box = face.getbbox(character, anchor="ls")
    if box is None:
        return None
    if box[2] - box[0] <= 0 or box[3] - box[1] <= 0:
        return box  # a space: nothing to draw, but a width to advance by
    probe = Image.new("L", (box[2] - box[0], box[3] - box[1]), 0)
    ImageDraw.Draw(probe).text((-box[0], -box[1]), character, font=face, fill=255, anchor="ls")
    if probe.getbbox() is None:
        return None
    inner = probe.crop((1, 1, probe.size[0] - 1, probe.size[1] - 1))
    if inner.getbbox() is None:
        return None
    return box


def extend(font, wanted, glyph_size):
    fnt_path = RESOURCES / font["file"]
    png_path = RESOURCES / font["image"]
    header = []
    base = []
    for line in fnt_path.read_text(encoding="utf-8").splitlines():
        if line.startswith("char id="):
            glyph = parse(line)
            glyph.setdefault("page", 0)
            glyph.setdefault("chnl", 15)
            glyph["line"] = line
            # the authored glyphs are everything below the first slot id; re-running this tool
            # has to give the same result, so the atlas is rebuilt from those alone
            if glyph["id"] < FIRST_SLOT:
                base.append(glyph)
        elif line.startswith("chars count="):
            header.append("CHARS")
        elif line.startswith("common"):
            header.append("COMMON " + line)
        else:
            header.append(line)

    joined = " ".join(header)
    scale_w = int(re.search(r"scaleW=(\d+)", joined).group(1))
    scale_h = int(re.search(r"scaleH=(\d+)", joined).group(1))
    base_id = int(re.search(r"base=(\d+)", joined).group(1))

    print("{}: {} authored glyphs, {}x{} atlas".format(font["name"], len(base), scale_w, scale_h))
    face = weighted_face(source_path(), font["weight"], glyph_size)

    image = Image.open(png_path).convert("RGBA")
    if image.size != (scale_w, scale_h):
        sys.exit("{} is {} but the font says {}x{}".format(png_path.name, image.size, scale_w, scale_h))

    used_bottom = max(glyph["y"] + glyph["height"] for glyph in base) + SPACING
    atlas = image.crop((0, 0, scale_w, used_bottom))

    pen_x = SPACING
    pen_y = used_bottom + SPACING
    row_height = 0
    added = []
    for codepoint in sorted(wanted):
        character = chr(wanted[codepoint])
        box = drawn(face, character)
        if box is None:
            print("  no glyph for U+{:04X}, skipped".format(codepoint))
            MISSING.append(codepoint)
            continue
        width = box[2] - box[0]
        height = box[3] - box[1]
        advance = max(round(face.getlength(character)), 0)
        if advance <= 0:
            added.append({"id": codepoint, "x": 0, "y": 0, "width": 0, "height": 0,
                          "xoffset": 0, "yoffset": base_id, "xadvance": advance,
                          "page": 0, "chnl": 15})
            continue
        if pen_x + width + SPACING > scale_w:
            pen_x = SPACING
            pen_y += row_height + SPACING
            row_height = 0
        cell = Image.new("RGBA", (width, height), (0, 0, 0, 0))
        ImageDraw.Draw(cell).text((-box[0], -box[1]), character, font=face, fill=(255, 255, 255, 255), anchor="ls")
        added.append({"id": codepoint, "x": pen_x, "y": pen_y, "width": width, "height": height,
                      "xoffset": box[0], "yoffset": base_id + box[1], "xadvance": advance,
                      "page": 0, "chnl": 15, "cell": cell})
        pen_x += width + SPACING
        row_height = max(row_height, height)

    total_height = pen_y + row_height + SPACING
    total_height += total_height % 2
    canvas = Image.new("RGBA", (scale_w, total_height), (0, 0, 0, 0))
    canvas.paste(atlas, (0, 0))
    for glyph in added:
        if "cell" in glyph:
            canvas.paste(glyph.pop("cell"), (glyph["x"], glyph["y"]))
    canvas.save(png_path)

    out = []
    for line in header:
        if line == "CHARS":
            out.append("chars count={}".format(len(base) + len(added)))
        elif line.startswith("COMMON "):
            out.append(re.sub(r"scaleH=\d+", "scaleH={}".format(total_height), line[len("COMMON "):]))
        else:
            out.append(line)
    out.extend(glyph["line"] for glyph in base)
    out.extend(char_line(glyph) for glyph in added)
    fnt_path.write_text("\n".join(out) + "\n", encoding="utf-8")
    print("  {} new glyphs, atlas now {}x{}".format(len(added), scale_w, total_height))
    return added


def parse_args():
    arguments = sys.argv[1:]
    sources = list(DEFAULT_SOURCE)
    if arguments:
        if len(arguments) != 2 or arguments[0] != "--source":
            sys.exit("usage: python tools/gen-panel-glyphs.py [--source PATH]")
        sources = [Path(arguments[1])]
    return sources


def main():
    SOURCES.extend(parse_args())
    source = source_path()

    used = used_codepoints()
    slots = slot_table(used)
    print("{} codepoints used by the panel, {} above the cap".format(len(used), len(slots)))

    # codepoints the engine can reach keep their real id; everything above the cap is drawn at
    # the free id the slot table hands it, but always from the codepoint it stands in for -
    # slot ids land in U+0080..U+009F, which freetype hands to the drawing code as a lone
    # byte rather than as a character, so drawing the slot itself gets control pictures
    wanted = {codepoint: codepoint for codepoint in used if GLYPH_TABLE_LIMIT > codepoint >= FIRST_SLOT}
    wanted.update({slot: codepoint for codepoint, slot in slots.items()})
    # the sizes are calibrated once, against the smaller atlas, and reused for both so the
    # extra glyphs sit on the same baseline in either font
    for weight in {definition["weight"] for definition in FONTS}:
        weighted_face(source, weight, 64)  # fails early when the file cannot serve a weight

    first = next(iter(FONTS))
    glyph_size = find_face(source, authored_size(first), author_samples(first))
    for font in FONTS:
        added = extend(font, wanted, glyph_size)
        if MISSING:
            sys.exit("{} cannot draw {}".format(source.name, ["U+{:04X}".format(codepoint) for codepoint in MISSING]))

    lines = [
        "// generated by tools/gen-panel-glyphs.py - do not edit by hand.",
        "//",
        "// The panel fonts declare the glyphs the translations need that Poppins does not draw at",
        "// free ids inside the range the engine looks a glyph up in. Text drawn with those fonts is",
        "// re-encoded through this table: one { codepoint, offset } pair per moved glyph, sorted by",
        "// codepoint. The offset is the distance to the id the glyph was moved to, so adding it to",
        "// a codepoint moves that codepoint and nothing else.",
        "#pragma once",
        "",
        "namespace afterflow {",
        "",
        "struct WideFontSlot {",
        "    unsigned int codepoint;",
        "    int offset;",
        "};",
        "",
        "inline constexpr WideFontSlot WIDE_FONT_SLOTS[] = {",
    ]
    for codepoint in sorted(slots):
        lines.append("    {{ {}, {} }},".format(codepoint, slot_delta(slots[codepoint], codepoint)))
    lines += ["};", "", "}  // namespace afterflow", ""]
    HPP.write_text("\n".join(lines), encoding="utf-8")
    print("header: {} remapped codepoints".format(len(slots)))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
