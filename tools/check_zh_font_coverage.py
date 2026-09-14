"""Assert the builtin zh font covers every Han/CJK-punctuation character used
by firmware-visible sources. Run as a ctest so a missing glyph can never ship
silently (regression from the 2026-09 missing-punctuation incident)."""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SCAN = [
    ROOT / "driver",
    ROOT / "pc_simulator",
    ROOT / "gd32_project" / "Core" / "Src",
    ROOT / "extension_sdk" / "examples" / "ControlNative",
]

def needed():
    chars = set()
    for base in SCAN:
        for path in base.glob("*.c"):
            source = path.read_text(encoding="utf-8", errors="ignore")
            for c in source:
                if ("\u4e00" <= c <= "\u9fff" or "\u3000" <= c <= "\u303f"
                        or "\uff00" <= c <= "\uffef"):
                    chars.add(c)
    return chars

def provided():
    text = (ROOT / "driver" / "calculator_ui_zh_font.c").read_text(
        encoding="utf-8")
    return {chr(int(code, 16))
            for code in re.findall(r"0x([0-9a-fA-F]{4})", text)}

def main():
    missing = sorted(needed() - provided())
    if missing:
        print("MISSING GLYPHS:", "".join(missing))
        print("Run tools/generate_zh_font.py and rebuild.")
        return 1
    print("zh font coverage OK")
    return 0

if __name__ == "__main__":
    sys.exit(main())
