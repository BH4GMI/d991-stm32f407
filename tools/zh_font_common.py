"""Shared helpers for the D991 builtin Chinese font automation.

This module is the single source of truth for *what characters the firmware
needs* and *where their 12x12 bitmaps come from*. Both ``generate_zh_font.py``
(the regeneration entry) and ``check_zh_font_coverage.py`` (the no-op checker
used by CTest) import from here so the two can never silently diverge.

Glyph source
------------
The bitmaps are extracted deterministically and offline from the Vonwaon
Bitmap 12px VWF font (VWF1 format). This replaces the old behaviour where
``generate_zh_font.py`` either relied on a vendor GB2312 reference table that
is not always present, or fell back to whatever system TTF happened to be
installed. Those sources were non-deterministic and required manual
intervention; the VWF copy is a fixed artifact on disk, so a missing glyph can
now be autofilled with ``tools/generate_zh_font.py`` and the result is byte
stable across machines.

VWF1 record layout (see ``tools/build_vonwaon_font.py`` for the writer):
    header : <4s H B B H H I>  = "VWF1", version, width, height, record_size, 0, count
    record : <I> codepoint (UTF-32) + (width*height/8 rounded up) bitmap bytes
    for 12x12 : record_size = 4 + 24, bitmap = 12 rows x 2 bytes big-endian,
    MSB of each row = leftmost pixel -- exactly the packing used by
    ``calculator_ui_zh_font.c`` (bit 15 = column 0).
"""

from __future__ import annotations

import re
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

# Default offline glyph source. Overridable with --vwf.
DEFAULT_VWF = ROOT / "assets" / "fonts" / "vonwaon" / "VonwaonBitmap12.vwf"

# Directories scanned for firmware-visible Chinese / CJK-punctuation strings.
# Keep in sync between generator and checker. Non-recursive ``*.c`` glob so we
# do not drag in vendored third_party fonts or generated build artifacts.
SCAN_ROOTS = (
    ROOT / "driver",
    ROOT / "driver" / "control_native",
    ROOT / "keil_project" / "Core" / "Src",
    ROOT / "pc_simulator" / "qemu" / "firmware",
    ROOT / "extension_sdk" / "examples" / "ControlNative",
    ROOT / "rust" / "crates" / "d991-control" / "src",
    ROOT / "rust" / "crates" / "d991-control-doc" / "src",
)


class FontSourceError(RuntimeError):
    """Raised when the glyph source cannot satisfy a request."""


_STRING_LITERAL_RE = re.compile(r'"(?:[^"\\\n]|\\.)*"')
_BLOCK_COMMENT_RE = re.compile(r"/\*.*?\*/", re.S)
_LINE_COMMENT_RE = re.compile(r"//[^\n]*")


def _strip_comments(source: str) -> str:
    return _LINE_COMMENT_RE.sub(" ", _BLOCK_COMMENT_RE.sub(" ", source))


def scan_characters(roots=SCAN_ROOTS) -> set[str]:
    """Return every non-ASCII glyph that a firmware string can put on the LCD.

    Only string literals are scanned: a comment cannot be drawn, so a dash in
    prose must not grow the font.  Everything inside a literal is included,
    whatever its Unicode block -- arrows (``←``..``↓``), ``×`` or
    ``…`` are drawn by the same 12x12 path as Han characters.  Keeping the
    rule at "non-ASCII in a literal" means a new symbol in a UI string is
    covered automatically, instead of silently falling back to ``?`` because a
    hand-maintained class list did not mention its block.
    """
    chars: set[str] = set()
    for base in roots:
        if not base.exists():
            continue
        for path in list(base.glob("*.c")) + list(base.glob("*.h")) + list(base.glob("*.rs")):
            try:
                source = path.read_text(encoding="utf-8", errors="ignore")
            except OSError:
                continue
            for literal in _STRING_LITERAL_RE.findall(_strip_comments(source)):
                chars.update(char for char in literal if ord(char) > 0x7f)
    return chars


CONTROL_ROOT = ROOT / "driver" / "control_native"


def control_characters() -> set[str]:
    """Characters the control-engineering pages can draw.

    Those two pages (parameter input and worked solution) use the 9x9 face, so
    this is the exact set ``generate_zh9_font.py`` must supply and
    ``check_zh_font_coverage.py`` verifies.  Both import it from here, so the
    generator and the checker can never disagree about what "control" means.
    """
    return scan_characters((CONTROL_ROOT,
        ROOT / "rust" / "crates" / "d991-control" / "src",
        ROOT / "rust" / "crates" / "d991-control-doc" / "src"))


def load_vwf(path: Path) -> dict[int, list[int]]:
    """Parse a VWF1 file into ``{codepoint: [12 rows of uint16]}``."""
    if not path.exists():
        raise FontSourceError(
            f"VWF font not found: {path}\n"
            f"Pass the correct path with --vwf to generate_zh_font.py."
        )
    data = path.read_bytes()
    if len(data) < 16 or data[:4] != b"VWF1":
        raise FontSourceError(f"{path} is not a VWF1 font (bad magic).")
    _magic, _ver, width, height, record_size, _pad, count = struct.unpack_from(
        "<4sHBBHHI", data, 0)
    if width != 12 or height != 12:
        raise FontSourceError(
            f"{path} is {width}x{height}; expected 12x12 bitmaps.")
    if record_size < 6:
        raise FontSourceError(f"{path} has an invalid record size {record_size}.")

    glyphs: dict[int, list[int]] = {}
    offset = 16
    bitmap_bytes = record_size - 4
    expected_rows = bitmap_bytes // 2
    for _ in range(count):
        codepoint = struct.unpack_from("<I", data, offset)[0]
        bitmap = data[offset + 4: offset + 4 + bitmap_bytes]
        rows = [struct.unpack_from(">H", bitmap, r * 2)[0]
                for r in range(expected_rows)]
        glyphs[codepoint] = rows
        offset += record_size
    return glyphs


def symbol_font_codes() -> set[int]:
    """Non-Han glyphs supplied by the shared mathematical bitmap face."""
    source = (ROOT / 'assets/fonts/d991_symbols_10px.h').read_text(encoding='utf-8')
    return {int(value, 16) for value in re.findall(r'\{0x([0-9a-fA-F]+),\{', source)}


# Match one glyph entry: {0xXXXXu, {0x....u, ...}}, capturing the codepoint
# and the inner bitmap values. Only the codepoint field is captured here; the
# bitmap is re-parsed separately.
_ENTRY_RE = re.compile(
    r"\{\s*0x([0-9a-fA-F]{4,5})u\s*,\s*\{([^}]*)\}\s*\}")
_ROW_RE = re.compile(r"0x([0-9a-fA-F]{4})")


def parse_existing_font(path: Path) -> list[tuple[int, list[int]]]:
    """Parse the current ``calculator_ui_zh_font.c`` back into ordered entries.

    Used by the generator so the 280 already-shipped glyphs keep their exact
    bitmaps (preserving on-screen style); only genuinely missing glyphs are
    pulled from the VWF.
    """
    if not path.exists():
        return []
    text = path.read_text(encoding="utf-8", errors="ignore")
    entries: list[tuple[int, list[int]]] = []
    for match in _ENTRY_RE.finditer(text):
        codepoint = int(match.group(1), 16)
        rows = [int(value, 16) for value in _ROW_RE.findall(match.group(2))]
        if len(rows) == 12:
            entries.append((codepoint, rows))
    return entries
