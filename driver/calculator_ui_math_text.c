/* 行内混排的 C 入口 —— 切分、合成与绘制都在 `rust/crates/d991-typeset`。
 *
 * 一行解答通常是 `由 $D(s)=s^3+4s^2+5s+2$ 得`:文字段与公式段共用一条
 * 基线,行宽与墨迹上下界取各段的最值。这些判断(哪个 `$` 收尾、公式解析
 * 失败时要不要退回原文、公式基线怎么对齐到文字基线)现在只有一份实现,
 * 就是 `line.rs` 里的 `measure_line` / `draw_line`。
 *
 * 这个文件只做三件翻译:
 *
 * 1. `calculator_ui_latex_t *` 直接当排版工作区(两者布局相同);
 * 2. 把 `d991_lcd_t` 换成绘制上下文,Rust 不知道 LCD 的内部结构;
 * 3. 把 `uint8_t` 状态码翻回 C 的 `bool`/`uint16_t`。
 *
 * 逐像素对拍见 `driver/tests/test_typeset_parity.c`(整行绘制 285 帧),
 * 冻结的旧实现是 `driver/reference/calculator_ui_math_text_reference.c`。
 */

#include "calculator_ui_math_text.h"
#include "d991_typeset.h"

#include <string.h>

static d991_ts_draw_context_t draw_context(d991_lcd_t *lcd,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool foreground_black)
{
    d991_ts_draw_context_t context;
    context.surface = calculator_ui_surface_lcd(lcd);
    context.lcd = lcd;
    context.font = font;
    context.text_font = (uint8_t)text_font;
    context.black = foreground_black ? 1u : 0u;
    return context;
}

bool calculator_ui_math_text_has_math(const char *text)
{
    /* 任何 `$` 都会开启一个公式段;文字段在 `$` 前就停了。 */
    return text != NULL && strchr(text, '$') != NULL;
}

uint16_t calculator_ui_math_text_width(const char *text,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool han_spacing,
    calculator_ui_latex_t *math)
{
    return d991_ts_line_width(text, font, (uint8_t)text_font,
                             han_spacing ? 1u : 0u, math);
}

bool calculator_ui_math_text_measure(const char *text,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool han_spacing,
    calculator_ui_latex_t *math,
    calculator_ui_math_text_metrics_t *metrics)
{
    d991_ts_line_metrics_t measured;
    if (metrics == NULL) return false;
    memset(metrics, 0, sizeof(*metrics));
    if (text == NULL) return false;
    if (d991_ts_measure_line(text, font, (uint8_t)text_font,
            han_spacing ? 1u : 0u, math, &measured) != D991_TS_OK) return false;
    metrics->width = measured.width;
    metrics->top = measured.top;
    metrics->bottom = measured.bottom;
    metrics->has_math = measured.has_math != 0u;
    return true;
}

void calculator_ui_math_text_draw(d991_lcd_t *lcd, int16_t x,
    int16_t baseline_y, const char *text,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool han_spacing,
    calculator_ui_latex_t *math, bool foreground_black)
{
    d991_ts_draw_context_t context;
    if (lcd == NULL || text == NULL) return;
    context = draw_context(lcd, font, text_font, foreground_black);
    (void)d991_ts_draw_line(&context, x, baseline_y, text, font,
        (uint8_t)text_font, han_spacing ? 1u : 0u, math);
}
