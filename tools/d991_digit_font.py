"""Keep generated Latin providers consistent with the canonical compact face."""
import re
from pathlib import Path


def apply_digits(glyphs, top=0):
    source = (Path(__file__).resolve().parents[1] /
              'driver/calculator_ui_latin_font.c').read_text(encoding='utf-8')
    for digit in range(10):
        match = re.search(r'/\* ' + str(digit) + r' \*/[^\n]*\n\s*\{([^}]+)\}', source)
        if not match:
            raise ValueError(f'missing D991 digit {digit}')
        rows = [int(v, 16) for v in re.findall(r'0x([0-9a-fA-F]+)', match.group(1))]
        if len(rows) != 10 or any(value > 0x1f for value in rows):
            raise ValueError(f'invalid D991 digit {digit}')
        glyphs[ord('0') + digit] = [0] * top + [value << 3 for value in rows]
    return glyphs
