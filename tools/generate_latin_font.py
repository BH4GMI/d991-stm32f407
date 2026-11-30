#!/usr/bin/env python3
"""Generate the embedded D991 Latin glyph subset from Fusion Pixel BDF."""

from pathlib import Path
from d991_digit_font import apply_digits


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "third_party/fonts/fusion_pixel_12/extracted/fusion-pixel-12px-monospaced-latin.bdf"
HEADER = ROOT / "driver/calculator_ui_latin_font.h"
OUTPUT = ROOT / "driver/calculator_ui_latin_font.c"
FIRST = 32
LAST = 126
SOURCE_HEIGHT = 12
TOP_CROP = 2
OUTPUT_HEIGHT = 10


SOURCE_PREFIX = """/* Fusion Pixel 6x10 ASCII; digits retain the D991 5x8 design.
 * Copyright (c) 2022 TakWolf, SIL OFL 1.1; see third_party/fonts/fusion_pixel_12/extracted/OFL.txt. */
#include "calculator_ui_latin_font.h"
#include "calculator_ui_small_ascii_font.h"
#include <stddef.h>
#include <string.h>

static const calculator_ui_small_glyph_t latin_glyphs[95] = {
"""
SOURCE_SUFFIX = """
};

const calculator_ui_small_glyph_t *calculator_ui_small_ascii_glyph(uint32_t cp)
{
    return cp>=32u && cp<=126u ? &latin_glyphs[cp-32u] : NULL;
}

static bool read_latin_glyph(void *context, uint32_t cp, calculator_ui_glyph_t *g)
{
    const calculator_ui_small_glyph_t *src=calculator_ui_small_ascii_glyph(cp);
    unsigned row;
    (void)context;
    if (!src || !g) return false;
    memset(g,0,sizeof(*g));
    g->width=src->width; g->height=10; g->advance=(uint8_t)(src->width+1u);
    for(row=0;row<10;++row) g->rows[row]=(uint16_t)(src->rows[row]<<(16u-src->width));
    return true;
}

const calculator_ui_font_provider_t *calculator_ui_builtin_latin_font(void)
{
    static const calculator_ui_font_provider_t provider={NULL,read_latin_glyph};
    return &provider;
}
"""


def read_glyphs() -> dict[int, list[int]]:
    lines = SOURCE.read_text(encoding="ascii").splitlines()
    glyphs: dict[int, list[int]] = {}
    encoding: int | None = None
    bitmap: list[int] | None = None
    for line in lines:
        if line.startswith("ENCODING "):
            encoding = int(line.split()[1])
        elif line == "BITMAP":
            bitmap = []
        elif line == "ENDCHAR":
            if encoding is not None and FIRST <= encoding <= LAST:
                if bitmap is None or len(bitmap) != SOURCE_HEIGHT:
                    raise ValueError(f"invalid bitmap height for U+{encoding:04X}")
                glyphs[encoding] = bitmap[TOP_CROP:TOP_CROP + OUTPUT_HEIGHT]
            encoding = None
            bitmap = None
        elif bitmap is not None:
            bitmap.append(int(line, 16))
    missing = [codepoint for codepoint in range(FIRST, LAST + 1) if codepoint not in glyphs]
    if missing:
        raise ValueError(f"missing ASCII glyphs: {missing}")
    return apply_digits(glyphs)


def write_header() -> None:
    HEADER.write_text(
        """#ifndef CALCULATOR_UI_LATIN_FONT_H
#define CALCULATOR_UI_LATIN_FONT_H

#include "calculator_ui_font.h"

#ifdef __cplusplus
extern "C" {
#endif

const calculator_ui_font_provider_t *calculator_ui_builtin_latin_font(void);

#ifdef __cplusplus
}
#endif

#endif
""",
        encoding="ascii",
    )


def write_source(glyphs: dict[int, list[int]]) -> None:
    rows = []
    for cp in range(FIRST, LAST + 1):
        values = [v >> 3 for v in glyphs[cp]]
        width = 5
        if cp in (ord('('),ord(')')):
            width = 3
            values = [1,2,4,4,4,4,2,1,0,0]
            if cp == ord(')'):
                values = [int(f'{v:03b}'[::-1],2) for v in values]
        if cp == ord('+'):
            values = [0,0,0,4,4,31,4,4,0,0]
        if cp == ord('-'):
            values = [0,0,0,0,0,31,0,0,0,0]
        if cp == ord('='):
            values = [0,0,0,0,31,0,31,0,0,0]
        if cp in (ord('['), ord(']')):
            values = [0x1c] + [0x18] * 7 + [0x1c, 0]
            if cp == ord(']'):
                values = [int(f'{v:05b}'[::-1], 2) for v in values]
        comment = chr(cp) if ord('0') <= cp <= ord('9') else f'U+{cp:04X}'
        rows.append('    /* ' + comment + ' */ {'+str(width)+'u, 10u,\n     {' +
                    ', '.join(f'0x{v:02x}' for v in values) + '}},')
    source = SOURCE_PREFIX + '\n'.join(rows) + SOURCE_SUFFIX
    OUTPUT.write_text(source, encoding='ascii')


def main() -> None:
    glyphs = read_glyphs()
    write_header()
    write_source(glyphs)
    print(f"wrote {len(glyphs)} Latin glyphs")


if __name__ == "__main__":
    main()
