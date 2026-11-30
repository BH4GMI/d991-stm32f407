#!/usr/bin/env python3
"""Regenerate ``driver/calculator_ui_zh9_font.c`` from BoutiqueBitmap9x9.

Only the control-engineering UI uses the 9x9 face (input forms and worked
solutions); every other screen keeps the 12x12 Vonwaon subset.  Keeping the
subset to the characters those pages can actually draw avoids paying flash for
a full 13k-glyph font.

The glyph cell is the font's own 9x9 design window (x 0..900, y -200..700 at a
100-unit grid), so every glyph lands on the same baseline and the caller can
advance a fixed 10 px.  Extraction tests pixel centres with the non-zero
winding rule -- the same method already verified against FreeType for the
comparison renders.

    python tools/generate_zh9_font.py [--ttf PATH] [--check]
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

from fontTools.pens.pointInsidePen import PointInsidePen
from fontTools.ttLib import TTFont

import zh_font_common as common

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_TTF = ROOT / "third_party/fonts/boutique9/BoutiqueBitmap9x9_1.93.ttf"
OUT_C = ROOT / "driver/calculator_ui_zh9_font.c"
OUT_H = ROOT / "driver/calculator_ui_zh9_font.h"

GRID = 100          # design units per pixel
CELL_X, CELL_Y = 0, -200
CELL_W = CELL_H = 9
MAX_ROWS = 10       # zeta/phi keep their one-pixel descender below the cell


def control_characters() -> set[str]:
    """Delegated to zh_font_common so the coverage CTest checks the same set."""
    return common.control_characters()


def outlines(font: TTFont, cp: int):
    glyf = font["glyf"]
    name = font.getBestCmap().get(cp)
    if name is None:
        return None, None
    glyph = glyf[name]
    if glyph.numberOfContours <= 0:
        return None, None
    return glyph, glyf


def descent_px(font: TTFont, cp: int) -> int:
    """Whole pixels this glyph reaches below the 9-row cell, if any."""
    glyph, glyf = outlines(font, cp)
    if glyph is None:
        return 0
    ys = [point[1] for point in glyph.getCoordinates(glyf)[0]]
    low = min(ys)
    if low >= CELL_Y:
        return 0
    extra = (CELL_Y - low + GRID - 1) // GRID
    return min(extra, MAX_ROWS - CELL_H)


def extract(font: TTFont, cp: int):
    glyph, glyf = outlines(font, cp)
    if glyph is None:
        return None
    drop = descent_px(font, cp)
    rows = CELL_H + drop
    top = CELL_Y + CELL_H * GRID
    bitmap = []
    for r in range(rows):
        py = top - (r + 0.5) * GRID
        line = []
        for c in range(CELL_W):
            px = CELL_X + (c + 0.5) * GRID
            pen = PointInsidePen(glyf, (px, py))
            glyph.draw(pen, glyf)
            line.append(1 if pen.getResult() else 0)
        bitmap.append(line)
    return bitmap


def outside(font: TTFont, cp: int) -> bool:
    glyph, glyf = outlines(font, cp)
    if glyph is None:
        return False
    ys = [point[1] for point in glyph.getCoordinates(glyf)[0]]
    xs = [point[0] for point in glyph.getCoordinates(glyf)[0]]
    low = CELL_Y - descent_px(font, cp) * GRID
    return any(
        x < CELL_X or x > CELL_X + CELL_W * GRID
        or y < low or y > CELL_Y + CELL_H * GRID
        for x, y in zip(xs, ys)
    )


HEADER = """#ifndef CALCULATOR_UI_ZH9_FONT_H
#define CALCULATOR_UI_ZH9_FONT_H

#include "calculator_ui_font.h"

/* Control-engineering input/solution face: BoutiqueBitmap9x9, a native 9x9
 * bitmap design.  Do not reuse it as the general Han font. */
#define CALCULATOR_UI_ZH9_WIDTH 9u
#define CALCULATOR_UI_ZH9_HEIGHT 9u
#define CALCULATOR_UI_ZH9_ADVANCE 10u

bool calculator_ui_builtin_zh9_read(void *context, uint32_t codepoint,
                                    calculator_ui_glyph_t *glyph);
const calculator_ui_font_provider_t *calculator_ui_builtin_zh9_font(void);

#endif
"""


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--ttf", type=Path, default=DEFAULT_TTF)
    parser.add_argument("--check", action="store_true",
                        help="verify the checked-in C file is up to date")
    args = parser.parse_args()

    font = TTFont(args.ttf, fontNumber=0)
    chars = sorted(control_characters(), key=ord)
    missing = [ch for ch in chars if extract(font, ord(ch)) is None]
    if missing:
        print("missing in font: " + "".join(missing), file=sys.stderr)
        return 1
    clipped = [ch for ch in chars if outside(font, ord(ch))]
    if clipped:
        print("glyph ink outside the 9x9 cell: " + "".join(clipped),
              file=sys.stderr)
        return 1

    body = []
    for ch in chars:
        bitmap = extract(font, ord(ch))
        packed = []
        for row in bitmap:
            value = 0
            for c, bit in enumerate(row):
                if bit:
                    value |= 1 << (15 - c)
            packed.append(value)
        packed += [0] * (MAX_ROWS - len(packed))
        body.append(
            "    {0x%04xu, %uu, {%s}}, /* %s */"
            % (ord(ch), len(bitmap),
               ", ".join("0x%04xu" % v for v in packed), ch)
        )
    text = (
        "#include \"calculator_ui_zh9_font.h\"\n"
        "\n"
        "/* 9x9 UI subset auto-generated from BoutiqueBitmap9x9 1.93.\n"
        " * Copyright (c) 2020-2022 Cen-cyun Liu, Luke Liu; free permissive\n"
        " * terms in third_party/fonts/boutique9/OFL.txt.  Regenerate with\n"
        " * tools/generate_zh9_font.py -- never hand-edit. */\n"
        "\n"
        "#include <stddef.h>\n"
        "\n"
        "typedef struct {\n"
        "    uint32_t codepoint;\n"
        "    uint8_t height;\n"
        "    uint16_t rows[%du];\n"
        "} calculator_ui_zh9_entry_t;\n"
        "\n" % MAX_ROWS
        + "static const calculator_ui_zh9_entry_t glyphs[] = {\n"
        + "\n".join(body) + "\n"
        "};\n"
        "\n"
        "bool calculator_ui_builtin_zh9_read(void *context, uint32_t codepoint,\n"
        "                                    calculator_ui_glyph_t *glyph)\n"
        "{\n"
        "    size_t index;\n"
        "    size_t row;\n"
        "    (void)context;\n"
        "    if (glyph == NULL) return false;\n"
        "    for (index = 0u; index < sizeof(glyphs) / sizeof(glyphs[0]); ++index) {\n"
        "        if (glyphs[index].codepoint == codepoint) {\n"
        "            glyph->width = CALCULATOR_UI_ZH9_WIDTH;\n"
        "            glyph->height = glyphs[index].height;\n"
        "            glyph->advance = CALCULATOR_UI_ZH9_ADVANCE;\n"
        "            glyph->x_offset = 0;\n"
        "            glyph->y_offset = 0;\n"
        "            for (row = 0u; row < CALCULATOR_UI_GLYPH_MAX_HEIGHT; ++row)\n"
        "                glyph->rows[row] = row < glyphs[index].height ?\n"
        "                                   glyphs[index].rows[row] : 0u;\n"
        "            return true;\n"
        "        }\n"
        "    }\n"
        "    return false;\n"
        "}\n"
        "\n"
        "const calculator_ui_font_provider_t *calculator_ui_builtin_zh9_font(void)\n"
        "{\n"
        "    static const calculator_ui_font_provider_t provider = {\n"
        "        .context = NULL,\n"
        "        .read_glyph = calculator_ui_builtin_zh9_read\n"
        "    };\n"
        "    return &provider;\n"
        "}\n"
    )

    if args.check:
        current = OUT_C.read_text(encoding="utf-8") if OUT_C.exists() else ""
        if current != text:
            print("calculator_ui_zh9_font.c is stale", file=sys.stderr)
            return 1
        print("calculator_ui_zh9_font.c is current (%d glyphs)" % len(chars))
        return 0

    OUT_C.write_text(text, encoding="utf-8", newline="\n")
    OUT_H.write_text(HEADER, encoding="utf-8", newline="\n")
    print("wrote %s (%d glyphs, %d bytes)"
          % (OUT_C.relative_to(ROOT), len(chars), len(text.encode("utf-8"))))
    return 0


if __name__ == "__main__":
    sys.exit(main())
