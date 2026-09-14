# -*- coding: utf-8 -*-
"""Rebuild driver/calculator_ui_large_ascii_font.c.

Digits and letters come from ascii_font_6x13.h (VonwaonBitmap-16px render,
6x13 cell, column-major with bit0 = top row, top-left aligned, 3 descender
rows below the row-9 baseline).  Per-glyph ink is cropped and stored as
right-aligned MSB rows with height + y_offset (y_offset = ink bottom - 9).

Punctuation keeps the previous VonwaonBitmap-12px entries (11-row cell,
baseline = last row, y_offset = 0).  + - = and x/division signs stay
hand-drawn on the 10-row digit band (rows 0..9 of a 13-row cell).
"""
import pathlib
import re

ROOT = pathlib.Path(__file__).resolve().parents[1]
SRC_6X13 = ROOT / "assets" / "fonts" / "ascii" / "ascii_font_7x13.h"
SRC_CUR = ROOT / "driver" / "calculator_ui_large_ascii_font.c"
OUT = SRC_CUR

BASELINE_ROW = 9  # digits occupy rows 0..9 of the 13-row cell

# ---------- parse ascii_font_6x13.h ----------
text = open(SRC_6X13, "r", encoding="utf-8").read()
rows_txt = re.search(r"ascii_font_7x13\[62\]\[14\] = \{(.*?)\n\};", text, re.S).group(1)
entries = re.findall(r"\{([0-9xA-Fa-f,\s]*?)\}", rows_txt)
assert len(entries) == 62, len(entries)
chars = [chr(c) for c in range(0x30, 0x3a)] + \
        [chr(c) for c in range(0x41, 0x5b)] + \
        [chr(c) for c in range(0x61, 0x7b)]

grid = {}  # char -> 13 rows x 7 cols of 0/1
for ch, ent in zip(chars, entries):
    bytes_ = [int(b, 0) for b in ent.split(",")]
    assert len(bytes_) == 14
    g = [[0] * 7 for _ in range(13)]
    for col in range(7):
        lo, hi = bytes_[2 * col], bytes_[2 * col + 1]
        for bit in range(8):
            if lo & (1 << bit):
                g[bit][col] = 1
            if hi & (1 << bit) and 8 + bit < 13:
                g[8 + bit][col] = 1
    grid[ch] = g

def crop(ch):
    g = grid[ch]
    ys = [r for r in range(13) if any(g[r])]
    xs = [c for c in range(7) if any(g[r][c] for r in range(13))]
    y0, y1, x0, x1 = ys[0], ys[-1], xs[0], xs[-1]
    width = x1 - x0 + 1
    height = y1 - y0 + 1
    y_off = y1 - BASELINE_ROW
    rows = []
    for r in range(y0, y1 + 1):
        v = 0
        for c in range(x0, x1 + 1):
            v = (v << 1) | g[r][c]
        rows.append(v)
    return width, height, y_off, rows

# ---------- parse current driver .c for punctuation entries ----------
cur = open(SRC_CUR, "r", encoding="utf-8").read()
body = re.search(r"large_glyphs\[\] = \{(.*?)\n\};", cur, re.S).group(1)
old_entries = re.findall(
    r"\{(\d+)u, (\d+)u, \d+u?, -?\d+, /\*[^*]*\*/\s*\n?\s*\{([^}]*)\}\}", body)
if len(old_entries) < 96:
    old_entries = re.findall(
        r"\{(\d+)u, (\d+)u,\s*\n?\s*\{([^}]*)\}\}", body)
assert len(old_entries) >= 96, len(old_entries)

HAND = {ord('+'), ord('-'), ord('=')}
ops = {}

# hand-drawn square brackets for the large set: 3 px wide, 12 px tall,
# bottom on baseline + 2 (13-row cell, baseline row 9)
BRACKETS = {
    # MSB of the width-bit value is the leftmost column: '[' has its
    # vertical stroke on columns 0-1 (0x06), ']' on columns 1-2 (0x03).
    ord('['): (3, 4, 12, 2, [0x07] + [0x06] * 10 + [0x07]),
    ord(']'): (3, 4, 12, 2, [0x07] + [0x03] * 10 + [0x07]),
}

def op(width, adv, rows):
    return width, adv, 10, 0, rows

ops[ord('+')] = op(7, 8, [0, 0, 0x08, 0x08, 0x08, 0x7f, 0x08, 0x08, 0x08, 0])
ops[ord('-')] = op(7, 8, [0, 0, 0, 0, 0, 0x7f, 0, 0, 0, 0])
ops[ord('=')] = op(7, 8, [0, 0, 0, 0x7f, 0, 0, 0x7f, 0, 0, 0])
ops[0x00d7] = op(7, 8, [0, 0x63, 0x36, 0x1c, 0x08, 0x1c, 0x36, 0x63, 0, 0])
ops[0x00f7] = op(5, 8, [0, 0, 0x0c, 0, 0, 0x7f, 0, 0x0c, 0, 0])

def is_alnum(cp):
    return 0x30 <= cp <= 0x39 or 0x41 <= cp <= 0x5a or 0x61 <= cp <= 0x7a

# 'i' keeps width 6: its 4 px ink gets a 1 px margin on each side, so the
# stem sits centered inside the 8 px advance. Rows are right-aligned
# (MSB = leftmost column), so widening by 2 shifts the value left by 1.
def center_narrow(ch):
    w, h, yo, rws = crop(ch)
    return w + 2, h, yo, [v << 1 for v in rws]

table = {}  # codepoint -> (width, adv, height, y_off, rows[13])
for cp in range(0x21, 0x7f):
    if is_alnum(cp):
        if cp == ord('i'):
            w, h, yo, rws = center_narrow(chr(cp))
            table[cp] = (w, 8, h, yo, rws)
        else:
            w, h, yo, rws = crop(chr(cp))
            table[cp] = (w, 8, h, yo, rws)
    elif cp in HAND:
        continue
    else:
        w, adv, rws = old_entries[cp - 0x21]
        rws = [int(v, 0) for v in rws.replace("\n", " ").split(",") if v.strip()]
        assert len(rws) in (11, 13), len(rws)
        table[cp] = (int(w), int(adv), 11, 0, rws + [0] * (13 - len(rws)))
for cp, val in ops.items():
    table[cp] = val
for cp, val in BRACKETS.items():
    table[cp] = val

order = list(range(0x21, 0x7f)) + [0x00d7, 0x00f7]
assert set(order) == set(table.keys()), set(order) ^ set(table.keys())

lines = []
lines.append("""/* Large ASCII glyph set for the calculate screen.  Digits and letters
   come from the 7x13 alphanumeric pixel font (VonwaonBitmap 16px render,
   column-major source, converted to MSB rows): 13-row cell, top-left
   aligned, rows 0..9 hold the digit band whose last row is the baseline
   and rows 10..12 reserve the descender space, which is compressed away
   per glyph via height + y_offset.  Punctuation keeps the earlier
   VonwaonBitmap-12px forms (11-row cell, baseline = last row).  The
   midline signs + - = and the multiplication/division signs stay
   hand-drawn, centred on the 10-row digit band; the font's own symbol
   forms are deliberately not used. */
#include "calculator_ui_large_ascii_font.h"

#include <stddef.h>

#define LARGE_FIRST 0x21u
#define LARGE_LAST 0x7eu
#define LARGE_EXTRA_D7 0x00d7u
#define LARGE_EXTRA_F7 0x00f7u

static const calculator_ui_large_glyph_t large_glyphs[] = {""")
for cp in order:
    w, adv, h, yo, rws = table[cp]
    rws = list(rws) + [0] * (13 - len(rws))
    label = "%c" % cp if 0x21 <= cp <= 0x7e else "U+%04X" % cp
    rws_txt = ", ".join("0x%02x" % v for v in rws)
    yo_txt = "%d" % yo
    lines.append("    /* %s */ {%du, %du, %du, %s, /* width adv h y_off */" % (label, w, adv, h, yo_txt))
    lines.append("     {%s}}," % rws_txt)
lines.append("};")
lines.append("""
const calculator_ui_large_glyph_t *calculator_ui_large_ascii_glyph(
    uint32_t codepoint)
{
    if (codepoint >= LARGE_FIRST && codepoint <= LARGE_LAST) {
        const calculator_ui_large_glyph_t *glyph =
            &large_glyphs[codepoint - LARGE_FIRST];
        return glyph->width != 0u ? glyph : NULL;
    }
    if (codepoint == LARGE_EXTRA_D7) {
        return &large_glyphs[LARGE_LAST - LARGE_FIRST + 1u];
    }
    if (codepoint == LARGE_EXTRA_F7) {
        return &large_glyphs[LARGE_LAST - LARGE_FIRST + 2u];
    }
    return NULL;
}
""")
open(OUT, "w", encoding="utf-8", newline="\n").write("\n".join(lines))
print("wrote", OUT, "entries", len(order))
