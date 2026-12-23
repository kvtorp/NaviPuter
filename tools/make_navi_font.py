"""
Makes the font of the screen, lib/1_screen/src/navi_font.cpp, from assets/fonts/JetBrainsMono-Regular.ttf: printable
ASCII, the degree sign, a right-pointing triangle and ö, the zero slashed, antialiased, as a VLW font compiled into
flash; and the user's own icons, the marks of the collections, from assets/<name>.png at the code points of
NaviFication's ICONS (navification/load.py). Run by hand when the font or an icon is to change:

    python tools/make_navi_font.py

The output is kept in git, so the build does not need this script. It needs freetype-py and Pillow (pip install
freetype-py pillow).

VLW is the smooth font format of Processing, which M5GFX draws with 8 bits of coverage per pixel. All integers are
big endian: a header of six (glyph count, version 11, size, 0, ascent, descent), a record of seven per glyph (code
point, height, width, advance, top above the baseline, left offset, 0), then the coverage of each glyph in turn, a
byte per pixel, row by row. The records go in the order of their code points: M5GFX finds a glyph by a binary search.

An icon is drawn white on black in a cell of the font's, ADVANCE by LINE pixels, its brightness the coverage, its top
row ASCENT above the baseline: the letters leave a column blank on either side, and the icons should too, as a mark
stands between the cursor and a name.

M5GFX takes the line height from the glyphs themselves, the tallest top plus the deepest bottom, not from the header.
Every glyph is therefore cropped to a box of LINE pixels, ASCENT above the baseline and the rest below, so that the
lines stay LINE apart and six of them fit the canvas. The box has room for every letter and digit; only the tips of
a few brackets, slashes and the like are trimmed, and the script lists them.

Chosen on the device, against FreeMono and the antialiased and 1-bit versions of Terminus, DejaVu Sans Mono and Fira
Mono: of all of them, JetBrains Mono antialiased read best without glasses and in low light, and was the only one
where r and n stay two letters. JetBrains Mono is under the SIL Open Font License 1.1, assets/fonts/OFL.txt, which
allows embedding it.
"""

import os
import struct
import sys

import freetype
from PIL import Image

TTF = os.path.join("assets", "fonts", "JetBrainsMono-Regular.ttf")
ICONS = "assets"
DEFINITIONS = "NaviFication"
OUTPUT = os.path.join("lib", "1_screen", "src", "navi_font.cpp")

PIXEL_SIZE = 17
LINE = 18

# Printable ASCII, then the degree sign and the filled right-pointing triangle: the text is printed as UTF-8, so a "°"
# in a string shows as the ring. The triangle stands for the right arrow key, whose / is all but hidden on the keyboard
# under the orange arrow. And ö, for Boötes among the asterisms
CHARACTERS = [chr(c) for c in range(0x20, 0x7F)] + ["°", "▶", "ö"]

# Glyphs taken from the font's alternates instead of its defaults: the slashed zero of the zero feature, as the dotted
# one reads as an 8 on the small screen
ALTERNATES = {"0": "zero.zero"}


def rasterise(face, character):
    """The glyph as coverage rows (0 to 255), its left offset, its top above the baseline, and its advance."""
    if character in ALTERNATES:
        face.load_glyph(face.get_name_index(ALTERNATES[character].encode("ascii")), freetype.FT_LOAD_RENDER)
    else:
        face.load_char(character, freetype.FT_LOAD_RENDER)
    glyph = face.glyph
    bitmap = glyph.bitmap
    rows = [list(bitmap.buffer[r * bitmap.pitch:r * bitmap.pitch + bitmap.width]) for r in range(bitmap.rows)]
    return rows, glyph.bitmap_left, glyph.bitmap_top, glyph.advance.x >> 6


def crop(glyph, ascent):
    """The glyph cut to ascent above the baseline and LINE - ascent below, and whether anything was cut."""
    rows, left, top, advance = glyph
    cut_top = max(0, top - ascent)
    cut_bottom = max(0, len(rows) - top - (LINE - ascent))
    kept = rows[cut_top:len(rows) - cut_bottom]
    return (kept, left, top - cut_top, advance), cut_top > 0 or cut_bottom > 0


def icon_codes():
    """The icons' code points by name, from the shared definitions."""
    sys.path.insert(0, DEFINITIONS)

    try:
        from navification.load import ICONS as codes
    finally:
        sys.path.remove(DEFINITIONS)

    return codes


def icon(name, advance, ascent):
    """The icon as a glyph: its whole cell, the brightness of each pixel its coverage."""
    image = Image.open(os.path.join(ICONS, f"{name}.png")).convert("L")
    if image.size != (advance, LINE):
        raise SystemExit(f"{name}.png is {image.size[0]} by {image.size[1]} px, not {advance} by {LINE}")

    rows = [[image.getpixel((x, y)) for x in range(advance)] for y in range(LINE)]
    return rows, 0, ascent, advance


def hex_lines(data):
    return ["    " + ", ".join(f"0x{b:02X}" for b in data[i:i + 16]) + "," for i in range(0, len(data), 16)]


def main():
    face = freetype.Face(TTF)
    face.set_pixel_sizes(0, PIXEL_SIZE)
    glyphs = {c: rasterise(face, c) for c in CHARACTERS}

    # Room for the tallest letter or digit; the rest gives way
    ascent = min(LINE - 1, max(glyphs[c][2] for c in CHARACTERS if c.isalnum()))
    cropped = []

    for c in CHARACTERS:
        glyphs[c], cut = crop(glyphs[c], ascent)
        if cut:
            cropped.append(c)

    icons = icon_codes()
    advance = glyphs["0"][3]
    glyphs.update({chr(code): icon(name, advance, ascent) for name, code in icons.items()})
    characters = sorted(glyphs, key=ord)

    header = struct.pack(">6i", len(characters), 11, LINE, 0, ascent, LINE - ascent)
    records = b""
    coverage = b""

    for c in characters:
        rows, left, top, advance = glyphs[c]
        width = len(rows[0]) if rows else 0
        records += struct.pack(">7i", ord(c), len(rows), width, advance, top, left, 0)
        coverage += bytes(v for row in rows for v in row)

    data = header + records + coverage

    lines = [
        '#include "navi_font.h"',
        "",
        "/*",
        f" * Generated by tools/make_navi_font.py from {os.path.basename(TTF)} and the user's icons,",
        f" * {PIXEL_SIZE} px, antialiased, in a line of {LINE} px: edit the script, never this file.",
        " * JetBrains Mono, Copyright 2020 The JetBrains Mono Project Authors, is under the SIL Open Font",
        " * License 1.1, assets/fonts/OFL.txt.",
        " */",
        "",
        "const uint8_t NaviMono[] = {",
        *hex_lines(data),
        "};",
        "",
    ]

    with open(OUTPUT, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines))

    print(f"{OUTPUT}: advance {glyphs['0'][3]} px, ascent {ascent} px, {len(data)} bytes, "
          f"tips trimmed off {''.join(cropped)!r}; icons {', '.join(f'{n} U+{c:04X}' for n, c in icons.items())}")


if __name__ == "__main__":
    main()
