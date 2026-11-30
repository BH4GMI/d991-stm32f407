#!/usr/bin/env python3
"""Regenerate ``driver/calculator_ui_zh_font.c`` with zero manual statistics.

Closed loop
-----------
    python tools/generate_zh_font.py [--vwf PATH]

1. Scan every firmware-visible source file for Chinese / CJK-punctuation /
   fullwidth characters (``zh_font_common.scan_characters``).
2. Parse the *current* ``calculator_ui_zh_font.c`` so the 280 already-shipped
   glyphs keep their exact bitmaps -- on-screen style is preserved.
3. Exclude characters already supplied by the shared mathematical face.
   For any remaining character missing from the current file, pull its
   12x12 bitmap deterministically from the local Vonwaon Bitmap 12px VWF font
   (``--vwf``, defaults to the offline copy on disk).
4. Rewrite the C source + header in the existing format.

After this runs, ``tools/check_zh_font_coverage.py`` (the CTest) passes with no
missing glyphs. Re-run it whenever a new Chinese string is added to the
firmware and the font is regenerated automatically -- no one counts characters
by hand any more.
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

import zh_font_common as common


HEADER = """#ifndef CALCULATOR_UI_ZH_FONT_H
#define CALCULATOR_UI_ZH_FONT_H

#include "calculator_ui_font.h"

#define CALCULATOR_UI_ZH_WIDTH 12u
#define CALCULATOR_UI_ZH_HEIGHT 12u
#define CALCULATOR_UI_ZH_ADVANCE 13u

bool calculator_ui_builtin_zh_read(void *context, uint32_t codepoint,
                                   calculator_ui_glyph_t *glyph);
const calculator_ui_font_provider_t *calculator_ui_builtin_zh_font(void);

#endif
"""

SOURCE = """#include "calculator_ui_zh_font.h"

/* 12x12 UI subset auto-generated from the Vonwaon Bitmap 12px VWF font. */

#include <stddef.h>

typedef struct {
    uint32_t codepoint;
    uint16_t rows[CALCULATOR_UI_ZH_HEIGHT];
} calculator_ui_zh_entry_t;

static const calculator_ui_zh_entry_t glyphs[] = {
"""

FOOTER = """};

bool calculator_ui_builtin_zh_read(void *context, uint32_t codepoint,
                                   calculator_ui_glyph_t *glyph)
{
    size_t index;
    size_t row;
    (void)context;
    if (glyph == NULL) {
        return false;
    }
    for (index = 0u; index < sizeof(glyphs) / sizeof(glyphs[0]); ++index) {
        if (glyphs[index].codepoint == codepoint) {
            glyph->width = CALCULATOR_UI_ZH_WIDTH;
            glyph->height = CALCULATOR_UI_ZH_HEIGHT;
            glyph->advance = CALCULATOR_UI_ZH_ADVANCE;
            glyph->x_offset = 0;
            glyph->y_offset = 0;
            if (codepoint == 0x00b9u || codepoint == 0x00b2u ||
                codepoint == 0x00b3u || codepoint == 0x2070u ||
                (codepoint >= 0x2074u && codepoint <= 0x2079u)) {
                glyph->width = 3u;
                glyph->advance = 4u;
            }
            for (row = 0u; row < CALCULATOR_UI_GLYPH_MAX_HEIGHT; ++row) {
                glyph->rows[row] = row < CALCULATOR_UI_ZH_HEIGHT ?
                                   glyphs[index].rows[row] : 0u;
            }
            return true;
        }
    }
    return false;
}

const calculator_ui_font_provider_t *calculator_ui_builtin_zh_font(void)
{
    static const calculator_ui_font_provider_t provider = {
        .context = NULL,
        .read_glyph = calculator_ui_builtin_zh_read
    };
    return &provider;
}
"""


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--vwf", type=Path, default=common.DEFAULT_VWF,
        help="Path to the Vonwaon Bitmap 12px VWF font (VWF1 format).")
    parser.add_argument(
        "--out-dir", type=Path, default=common.ROOT / "driver",
        help="Directory to write calculator_ui_zh_font.{c,h} into.")
    args = parser.parse_args()

    needed = common.scan_characters()
    needed_codes = {ord(char) for char in needed} - common.symbol_font_codes()

    existing = common.parse_existing_font(
        args.out_dir / "calculator_ui_zh_font.c")
    existing_codes = {code for code, _ in existing}

    glyphs = common.load_vwf(args.vwf)
    # Compact 3x5 superscript digits, aligned to the top of the 12px cell.
    # These mathematical glyphs are absent from the upstream VWF subset.
    supers = [0x2070, 0x00b9, 0x00b2, 0x00b3, 0x2074,
              0x2075, 0x2076, 0x2077, 0x2078, 0x2079]
    digit_rows = [(7,5,5,5,7), (2,6,2,2,7), (7,1,7,4,7),
                  (7,1,7,1,7), (5,5,7,1,1), (7,4,7,1,7),
                  (7,4,7,5,7), (7,1,2,2,2), (7,5,7,5,7), (7,5,7,1,7)]
    for code, rows in zip(supers, digit_rows):
        glyphs[code] = [v << 13 for v in rows] + [0] * 7

    # Preserve the already-shipped entries (and their order / bitmaps) so the
    # UI look does not change. Then append every scanned character that is not
    # already present, in codepoint order for a stable, reviewable diff.
    result: list[tuple[int, list[int]]] = list(existing)
    seen: set[int] = set(existing_codes)

    missing_from_vwf: list[int] = []
    for code in sorted(needed_codes - seen):
        bitmap = glyphs.get(code)
        if bitmap is None:
            missing_from_vwf.append(code)
            continue
        result.append((code, bitmap))
        seen.add(code)

    if missing_from_vwf:
        names = ", ".join(
            f"U+{code:04X} ({chr(code)!r})" for code in missing_from_vwf)
        raise common.FontSourceError(
            "The following scanned characters are not present in the VWF "
            f"font ({args.vwf}):\n  {names}")

    added = len(result) - len(existing)
    entries = []
    for code, rows in result:
        row_text = ", ".join(f"0x{value:04x}u" for value in rows)
        comment = chr(code) if 0x20 <= code < 0x7f or code > 0x7f else "?"
        entries.append(f"    {{0x{code:04x}u, {{{row_text}}}}}, /* {comment} */")

    out_c = args.out_dir / "calculator_ui_zh_font.c"
    out_h = args.out_dir / "calculator_ui_zh_font.h"
    out_c.write_text(SOURCE + "\n".join(entries) + "\n" + FOOTER,
                     encoding="utf-8", newline="\n")
    out_h.write_text(HEADER, encoding="ascii", newline="\n")

    print(f"wrote {len(result)} glyphs to {out_c}")
    print(f"  preserved : {len(existing)}")
    print(f"  added     : {added}")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except common.FontSourceError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        sys.exit(2)
