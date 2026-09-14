# -*- coding: utf-8 -*-
"""Generate driver/calculator_ui_small_ascii_font.c from ascii_font_6x10.h.

Source: 6x10 cell, column-major, bit0 = top row, top-left aligned with the
digit/cap top line on row 0; baseline is row 9.  Output: per-glyph cropped
width + right-aligned MSB rows, full 10-row cell, advance 7.  '-' is
hand-drawn as a midline bar so negative exponents render.
"""
import pathlib
import re

ROOT = pathlib.Path(__file__).resolve().parents[1]
SRC = ROOT / "assets" / "fonts" / "ascii" / "ascii_font_6x10.h"
OUT = ROOT / "driver" / "calculator_ui_small_ascii_font.c"

text = open(SRC, "r", encoding="utf-8").read()
rows_txt = re.search(r"ascii_font_6x10\[62\]\[12\] = \{(.*?)\n\};", text, re.S).group(1)
entries = re.findall(r"\{([0-9xA-Fa-f,\s]*?)\}", rows_txt)
assert len(entries) == 62, len(entries)
chars = [chr(c) for c in range(0x30, 0x3a)] + \
        [chr(c) for c in range(0x41, 0x5b)] + \
        [chr(c) for c in range(0x61, 0x7b)]

def decode(ent):
    bytes_ = [int(b, 0) for b in ent.split(",")]
    assert len(bytes_) == 12
    g = [[0] * 6 for _ in range(10)]
    for col in range(6):
        lo, hi = bytes_[2 * col], bytes_[2 * col + 1]
        for bit in range(8):
            if lo & (1 << bit) and bit < 10:
                g[bit][col] = 1
            if hi & (1 << bit) and 8 + bit < 10:
                g[8 + bit][col] = 1
    return g

table = {}  # codepoint -> (width, height, rows[list of int])
for ch, ent in zip(chars, entries):
    g = decode(ent)
    xs = [c for c in range(6) if any(g[r][c] for r in range(10))]
    x0, x1 = xs[0], xs[-1]
    width = x1 - x0 + 1
    rows = []
    for r in range(10):
        v = 0
        for c in range(x0, x1 + 1):
            v = (v << 1) | g[r][c]
        rows.append(v)
    table[ord(ch)] = (width, 10, rows)

# hand-drawn minus for negative exponents: midline bar of the 10-row band
table[ord('-')] = (6, 10, [0, 0, 0, 0, 0x1e, 0x1e, 0, 0, 0, 0])

order = [ord(c) for c in chars] + [ord('-')]
order.sort()
lines = ["""/* Small ASCII glyph set for script positions (superscript exponents and
   other compact areas), taken from the 6x10 alphanumeric pixel font
   (VonwaonBitmap 12px render, column-major source, converted to MSB rows):
   10-row cell, digit/cap top line on row 0, baseline on row 9, advance 7.
   '-' is hand-drawn as a midline bar for negative exponents. */
#include "calculator_ui_small_ascii_font.h"

#include <stddef.h>

#define SMALL_FIRST 0x2du
#define SMALL_LAST 0x7au

static const calculator_ui_small_glyph_t small_glyphs[] = {""",
]
# Full 0x2d..0x7a range so the lookup index (codepoint - SMALL_FIRST) stays
# direct; codepoints outside the font get zero-width sentinel entries.
for cp in range(0x2d, 0x7b):
    if cp not in table:
        lines.append("    /* U+%04X */ {0u, 0u," % cp)
        lines.append("     {0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},")
        continue
    w, h, rows = table[cp]
    w, h, rows = table[cp]
    rows_txt = ", ".join("0x%02x" % v for v in rows)
    lines.append("    /* %c */ {%du, %du, /* width height */" % (cp, w, h))
    lines.append("     {%s}}," % rows_txt)
lines.append("};")
lines.append("""
const calculator_ui_small_glyph_t *calculator_ui_small_ascii_glyph(
    uint32_t codepoint)
{
    if (codepoint < SMALL_FIRST || codepoint > SMALL_LAST) return NULL;
    if (codepoint > (uint32_t)'9' && codepoint < (uint32_t)'A') return NULL;
    if (codepoint > (uint32_t)'Z' && codepoint < (uint32_t)'a') return NULL;
    if (codepoint > (uint32_t)'z') return NULL;
    {
        const calculator_ui_small_glyph_t *glyph =
            &small_glyphs[codepoint - SMALL_FIRST];
        return glyph->width != 0u ? glyph : NULL;
    }
}
""")
open(OUT, "w", encoding="utf-8", newline="\n").write("\n".join(lines))
print("wrote", OUT, len(order), "entries")
