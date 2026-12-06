"""Build resources/afterflow.prsevend/afterflow-wide.fnt and src/afterflow-wide-font.hpp.

Why this exists
---------------
cocos2d-x's bitmap font renderer (the one Geometry Dash ships) keeps its glyph table indexed by
*codepoint*, and the table is capped well below the Cyrillic range: chatFont.fnt declares glyphs up
to U+2739, but only the low ids are reachable, so a label containing "журнал" draws nothing at all.
Vietnamese tone marks (U+1EA1 and up) and the em dash are equally unreachable, which is why spanish
looked fine while russian looked broken.

The fix is a remapped copy of the game's own font: every glyph the panel needs above the cap is
re-declared at a free id below it, in a .fnt that still points at the game's chatFont.png atlas, so
no texture is shipped or copied. Text drawn with that font is re-encoded through the generated slot
table at the last moment, which is what src/afterflow-wide-font.hpp is for.

Re-run this after adding languages or strings:

    python tools/gen-wide-font.py
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
GAME_FONT = Path(r"C:/Program Files (x86)/Steam/steamapps/common/Geometry Dash/Resources/chatFont.fnt")
OUT_FNT = ROOT / "resources" / "afterflow-wide.fnt"
OUT_HPP = ROOT / "src" / "afterflow-wide-font.hpp"
MAIN = ROOT / "src" / "main.cpp"

# the fixed cap in the cocos2d-x bitmap font glyph table; ids at or above it never resolve
GLYPH_TABLE_LIMIT = 330

ATTR_RE = re.compile(r'(\w+)=(-?\d+)')


def parse(line):
    return dict(ATTR_RE.findall(line))


def used_codepoints():
    """Every codepoint the panel can put into a label, taken from the translation table."""
    text = MAIN.read_text(encoding="utf-8")
    start = text.find("static Translation const TABLE[] = {")
    if start < 0:
        sys.exit("could not find the translation table in " + str(MAIN))
    end = text.find("        };", start)
    used = set(range(0x20, 0x7F))  # the deck also writes numbers, units and brand text
    for line in text[start:end].splitlines():
        if not line.strip().startswith("{ "):
            continue
        for chunk in re.findall(r'"((?:[^"]|\\")*)"', line):
            decoded = chunk.encode().decode("unicode_escape").encode("latin1").decode("utf-8")
            for ch in decoded:
                if ch not in '"\\':
                    used.add(ord(ch))
    return used


def char_line(values):
    return (
        f"char id={values['id']:<6} x={values['x']:<5} y={values['y']:<5} width={values['width']:<6} "
        f"height={values['height']:<6} xoffset={values['xoffset']:<6} yoffset={values['yoffset']:<6} "
        f"xadvance={values['xadvance']:<6} page={values['page']}  chnl={values['chnl']}"
    )


def main():
    if not GAME_FONT.exists():
        sys.exit(f"game font not found: {GAME_FONT}")

    raw = GAME_FONT.read_text(encoding="utf-8", errors="ignore").splitlines()
    entries = {}
    for line in raw:
        if line.startswith("char id="):
            values = parse(line)
            if not values:
                sys.exit("unparsed char line: " + line[:80])
            values = {k: int(v) for k, v in values.items()}
            entries[values["id"]] = values
    if len(entries) < 500:
        sys.exit(f"only parsed {len(entries)} chars - update the parser")

    used = used_codepoints()
    reachable = {cp for cp in used if cp < GLYPH_TABLE_LIMIT}
    stranded = sorted(cp for cp in used if cp >= GLYPH_TABLE_LIMIT)

    # slots are the ids below the cap that no reachable codepoint occupies, so re-encoded text can
    # never be confused with text that was already fine
    slots = [i for i in range(0x20, GLYPH_TABLE_LIMIT) if i not in reachable]
    if len(stranded) > len(slots):
        sys.exit(f"need {len(stranded)} slots, only {len(slots)} free below the cap")

    mapping = {}
    for codepoint, slot in zip(stranded, slots):
        if codepoint not in entries:
            sys.exit(f"U+{codepoint:04X} is used by the panel but missing from chatFont")
        mapping[codepoint] = slot
    assert len(set(mapping.values())) == len(mapping), "slot collision"
    for slot in mapping.values():
        assert slot not in reachable, f"slot {slot} collides with a used codepoint"

    # an original id that is neither reachable nor stranded is dropped; one that happens to be a
    # slot for a stranded glyph has to go, or the slot would be declared twice
    stranded = {cp: mapping[cp] for cp in mapping}
    emit_as_is = {cp for cp in entries if cp in reachable}
    keep = emit_as_is | set(stranded.values())
    out = []
    for line in raw:
        if line.startswith("info "):
            out.append(line.replace('face="', 'face="afterflow-wide '))
        elif line.startswith("page "):
            out.append('page id=0 file="chatFont.png"')  # same atlas, same rectangles
        elif line.startswith("chars count="):
            out.append(f"chars count={len(keep)}")
        elif line.startswith("char id="):
            values = {k: int(v) for k, v in parse(line).items()}
            cid = values["id"]
            if cid in stranded:
                values["id"] = stranded[cid]
                out.append(char_line(values))
            elif cid in emit_as_is:
                out.append(char_line(values))
        elif line.startswith("kerning "):
            values = {k: int(v) for k, v in parse(line).items()}
            first = mapping.get(values["first"], values["first"])
            second = mapping.get(values["second"], values["second"])
            if first in keep and second in keep:
                out.append(f"kerning first={first} second={second} amount={values['amount']}")
        else:
            out.append(line)

    emitted = sorted(int(parse(l)["id"]) for l in out if l.startswith("char id="))
    assert len(emitted) == len(set(emitted)), "duplicate ids in the generated font"
    assert emitted == sorted(keep), "id set mismatch"
    assert max(emitted) < GLYPH_TABLE_LIMIT, "generated font is above the cap"

    OUT_FNT.parent.mkdir(parents=True, exist_ok=True)
    OUT_FNT.write_text("\n".join(out) + "\n", encoding="utf-8")

    body = "".join(f"    {{ {c}, {mapping[c]} }},\n" for c in sorted(mapping))
    OUT_HPP.write_text(
        "// generated by tools/gen-wide-font.py - do not edit by hand\n"
        "//\n"
        "// cocos' bitmap font glyph table is indexed by codepoint and capped below the cyrillic\n"
        "// range, so afterflow-wide.fnt re-declares the glyphs the panel needs above that cap at\n"
        "// free ids below it. text drawn with that font is re-encoded through this table: pairs of\n"
        "// { from, to } codepoints, sorted by `from`.\n"
        "#pragma once\n\n"
        "namespace afterflow {\n\n"
        "struct WideFontSlot {\n"
        "    unsigned int from;\n"
        "    unsigned int to;\n"
        "};\n\n"
        f"inline constexpr WideFontSlot WIDE_FONT_SLOTS[] = {{\n{body}}};\n\n"
        "}  // namespace afterflow\n",
        encoding="utf-8",
    )

    print(f"font   : {OUT_FNT.relative_to(ROOT)}  ({len(keep)} glyphs, max id {max(emitted)})")
    print(f"header : {OUT_HPP.relative_to(ROOT)}  ({len(mapping)} remapped codepoints)")
    print(f"reachable as-is    : {len(reachable)}")
    print(f"remapped below cap : {len(mapping)}")
    for codepoint in sorted(mapping)[:6]:
        print(f"    U+{codepoint:04X} -> slot {mapping[codepoint]}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
