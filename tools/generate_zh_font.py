from pathlib import Path
import re

from PIL import Image, ImageDraw, ImageFont


ROOT = Path(__file__).resolve().parents[1]
FONT_CANDIDATES = (
    ROOT / "third_party" / "fonts" / "fusion_pixel_12" / "Cubic_11.ttf",
    Path(r"C:\Windows\Fonts\Noto Sans SC Medium (TrueType).otf"),
    Path(r"C:\Windows\Fonts\NotoSansSC-VF.ttf"),
    Path(r"C:\Windows\Fonts\msyh.ttc"),
)
FONT = next((path for path in FONT_CANDIDATES if path.exists()), None)
OUTPUT = ROOT / "driver"
GT21_REFERENCE = (ROOT / "tmp" / "lkdGui_gt21" / "Demo" / "program" /
                  "User" / "MyGui" / "port" / "fontDriver" /
                  "GB2312_12_12.c")
CHARACTERS = "计算复数进制矩阵向量统计分布电子表格函数方程不等式比例输入输出角度单位显示格式工程程序符号分数结果数字分隔对比度自动关机数学线性标准固定科学带假开闭错误已满达到为空此处无选项变量设置弧梯普通内存清除储管理正常未安装据有扩展全部返回再次按确认操作完成未知数式×÷°"


GLYPH_SIZE = 12


def collect_source_characters() -> str:
    """Include every Chinese character used by firmware-visible strings."""
    characters = []
    roots = (ROOT / "driver", ROOT / "keil_project" / "Core" / "Src",
             ROOT / "pc_simulator" / "qemu" / "firmware")
    for root in roots:
        for path in root.glob("*.c"):
            source = path.read_text(encoding="utf-8", errors="ignore")
            characters.extend(character for character in source
                              if "\u4e00" <= character <= "\u9fff")
    return "".join(characters)


CHARACTERS = "".join(dict.fromkeys(CHARACTERS + collect_source_characters()))


def load_gt21_reference() -> dict[int, list[int]]:
    """Read the vendor 12x12 reference table when it is available.

    The reference table is used only at generation time. The generated
    firmware source contains the small UI subset, never the complete ROM.
    """
    if not GT21_REFERENCE.exists():
        return {}
    source = GT21_REFERENCE.read_text(encoding="utf-8", errors="ignore")
    comments = list(re.finditer(r"/\*\s*0x([0-9A-Fa-f]{4})\s*\[", source))
    entries: dict[int, list[int]] = {}
    for index, comment in enumerate(comments):
        end = comments[index + 1].start() if index + 1 < len(comments) else len(source)
        values = [int(value, 16) for value in re.findall(
            r"0x([0-9A-Fa-f]{2})", source[comment.end():end])[:24]]
        if len(values) == 24:
            entries[int(comment.group(1), 16)] = values
    return entries


GT21_GLYPHS = load_gt21_reference()


def glyph_rows(character: str) -> list[int]:
    if ord(character) >= 0x80 and GT21_GLYPHS:
        try:
            code = int(character.encode("gb2312").hex(), 16)
        except UnicodeEncodeError:
            code = 0
        values = GT21_GLYPHS.get(code)
        if values is not None:
            return [(values[row * 2] << 8) | values[row * 2 + 1]
                    for row in range(GLYPH_SIZE)]
    if FONT is None:
        raise FileNotFoundError("No GT21 reference or supported Chinese font found")
    font = ImageFont.truetype(str(FONT), 13)
    canvas = Image.new("L", (28, 28), 0)
    draw = ImageDraw.Draw(canvas)
    box = draw.textbbox((0, 0), character, font=font)
    width = box[2] - box[0]
    height = box[3] - box[1]
    x = (28 - width) // 2 - box[0]
    y = (28 - height) // 2 - box[1]
    draw.text((x, y), character, font=font, fill=255)
    crop = canvas.crop((8, 8, 8 + GLYPH_SIZE, 8 + GLYPH_SIZE))
    rows = []
    for row in range(GLYPH_SIZE):
        bits = 0
        for column in range(GLYPH_SIZE):
            if crop.getpixel((column, row)) >= 96:
                bits |= 1 << (15 - column)
        rows.append(bits)
    return rows


def main() -> None:
    header = """#ifndef CALCULATOR_UI_ZH_FONT_H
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
    entries = []
    for character in CHARACTERS:
        rows = ", ".join(f"0x{value:04x}u" for value in glyph_rows(character))
        entries.append(f"    {{0x{ord(character):04x}u, {{{rows}}}}}, /* {character} */")
    source = """#include \"calculator_ui_zh_font.h\"

/* 12x12 UI subset generated from the GT21L16S2W GB2312 reference table. */

#include <stddef.h>

typedef struct {
    uint32_t codepoint;
    uint16_t rows[CALCULATOR_UI_ZH_HEIGHT];
} calculator_ui_zh_entry_t;

static const calculator_ui_zh_entry_t glyphs[] = {
""" + "\n".join(entries) + """
};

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
    (OUTPUT / "calculator_ui_zh_font.h").write_text(header, encoding="ascii", newline="\n")
    (OUTPUT / "calculator_ui_zh_font.c").write_text(source, encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
