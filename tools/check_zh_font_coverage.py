#!/usr/bin/env python3
"""Assert the builtin Han and mathematical fonts cover firmware characters.

Run by the ``zh_font_coverage`` CTest so a missing glyph can never ship
silently (regression from the 2026-09 missing-glyph incident). This script only
*checks* -- it never writes files. Use ``tools/generate_zh_font.py`` to fix a
failure.

Exit code is non-zero when any scanned character is missing from
the Han font or ``assets/fonts/d991_symbols_10px.h``. The scan
roots and character classes are shared with the generator via
``zh_font_common`` so the two can never disagree.
"""

import re
import sys
from pathlib import Path

import zh_font_common as common


# One glyph entry: {0xXXXXu, {0x....u, ...}}. We capture ONLY the leading
# codepoint field -- the previous implementation matched every 0xXXXX in the
# file (including the 12 bitmap rows per entry), so the "provided" set was
# effectively all 4-digit hex and the check passed unconditionally.
_ENTRY_CP_RE = re.compile(r"\{\s*0x([0-9a-fA-F]{4,5})u\s*,\s*\{")
# 9x9 entries carry an explicit row count: {0x4e00u, 9u, {0x....u, ...}}
_ENTRY_CP9_RE = re.compile(r"\{\s*0x([0-9a-fA-F]{4,5})u\s*,\s*\d+u\s*,\s*\{")


def provided() -> set[str]:
    text = (common.ROOT / "driver" / "calculator_ui_zh_font.c").read_text(
        encoding="utf-8", errors="ignore")
    return {chr(int(code, 16)) for code in _ENTRY_CP_RE.findall(text)} | {
        chr(code) for code in common.symbol_font_codes()}


def provided_small() -> set[str]:
    text = (common.ROOT / "driver" / "calculator_ui_zh9_font.c").read_text(
        encoding="utf-8", errors="ignore")
    return {chr(int(code, 16)) for code in _ENTRY_CP9_RE.findall(text)}


def main() -> int:
    needed = common.scan_characters()
    have = provided()
    missing = sorted(needed - have)
    if missing:
        print("MISSING GLYPHS ({}): {}".format(len(missing), "".join(missing)))
        print("Run: python tools/generate_zh_font.py")
        return 1
    # The control-engineering input and solution pages draw a separate 9x9
    # face; a character added to their strings must reach that table too.
    needed_small = common.control_characters()
    missing_small = sorted(needed_small - provided_small())
    if missing_small:
        print("MISSING 9x9 GLYPHS ({}): {}".format(
            len(missing_small), "".join(missing_small)))
        print("Run: python tools/generate_zh9_font.py")
        return 1
    print("zh font coverage OK ({} characters in use, {} on the 9x9 face)"
          .format(len(needed), len(needed_small)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
