/* 排版引擎的 C 入口 —— 算法在 `rust/crates/d991-typeset`。
 *
 * 这个文件现在只做三件事:
 *
 * 1. 把 `calculator_ui_latex_t` 交给 Rust,并把错误码/字节偏移翻译回
 *    C 的枚举;
 * 2. 把 `d991_lcd_t` 换成绘制上下文(帧缓冲、图形区第 0 行偏移、裁剪
 *    矩形),Rust 不懂 LCD 的内部结构;
 * 3. 保留 `calculator_ui_latex_diagnose`:它只是遍历文本节点、累加
 *    `calculator_ui_text_diagnose` 的计数,属于文字引擎的职责。
 *
 * 为什么要这层转发而不是让 caller 直接调 Rust:产品代码
 * (`calculator_ui_math_text.c`、`control_native.c`)用的一直是
 * `calculator_ui_latex.h` 这套接口。保持它不变,迁移就不触碰任何调用点,
 * 也不会同时存在两套排版语义。
 *
 * 逐像素对拍见 `driver/tests/test_typeset_parity.c`:冻结的 C 实现在
 * `driver/reference/calculator_ui_latex_reference.c`,同一进程里跑两边,
 * 比较整棵解析树与整帧像素。
 */

#include "calculator_ui_latex.h"
#include "d991_typeset.h"

#include <limits.h>
#include <string.h>

calculator_ui_latex_status_t calculator_ui_latex_parse(
    calculator_ui_latex_t *document, const char *source,
    calculator_ui_latex_error_t *error)
{
    uint16_t offset = 0u;
    uint8_t status;
    if (document == NULL || source == NULL) return CALCULATOR_UI_LATEX_ERROR_ARGUMENT;
    status = d991_ts_parse(document, source, &offset);
    if (error != NULL) {
        error->status = (calculator_ui_latex_status_t)status;
        error->byte_offset = offset;
    }
    return (calculator_ui_latex_status_t)status;
}

calculator_ui_latex_status_t calculator_ui_latex_measure(
    calculator_ui_latex_t *document,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font,
    calculator_ui_latex_metrics_t *metrics)
{
    d991_ts_latex_metrics_t measured;
    uint8_t status;
    if (document == NULL || metrics == NULL) return CALCULATOR_UI_LATEX_ERROR_ARGUMENT;
    memset(&measured, 0, sizeof(measured));
    status = d991_ts_measure(document, font, (uint8_t)text_font, &measured);
    if (status == D991_TS_OK) {
        metrics->width = measured.width;
        metrics->height = measured.height;
        metrics->baseline = measured.baseline;
    }
    return (calculator_ui_latex_status_t)status;
}

bool calculator_ui_latex_diagnose(
    const calculator_ui_latex_t *document,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font,
    calculator_ui_text_diagnostics_t *diagnostics)
{
    uint16_t index;
    if (document == NULL || diagnostics == NULL) return false;
    memset(diagnostics, 0, sizeof(*diagnostics));
    for (index = 0u; index < document->node_count; ++index) {
        calculator_ui_text_diagnostics_t current;
        const calculator_ui_latex_node_t *node = &document->nodes[index];
        if (node->type != CALCULATOR_UI_LATEX_NODE_TEXT) continue;
        if (!calculator_ui_text_diagnose(document->text + node->text_offset,
                                         font, text_font, &current)) return false;
#define LATEX_SATURATING_ADD(field) \
        diagnostics->field = current.field > UINT32_MAX - diagnostics->field ? \
                             UINT32_MAX : diagnostics->field + current.field
        LATEX_SATURATING_ADD(question_mark_count);
        LATEX_SATURATING_ADD(invalid_utf8_count);
        LATEX_SATURATING_ADD(missing_glyph_count);
#undef LATEX_SATURATING_ADD
        if (diagnostics->first_missing_codepoint == 0u) {
            diagnostics->first_missing_codepoint = current.first_missing_codepoint;
        }
    }
    return true;
}

void calculator_ui_latex_draw_region(
    d991_lcd_t *lcd, int16_t x, int16_t lower_left_y,
    const calculator_ui_latex_t *document,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool foreground_black,
    calculator_ui_rect_t clip)
{
    d991_ts_draw_context_t context;
    if (lcd == NULL || document == NULL) return;
    context.surface = calculator_ui_surface_lcd(lcd);
    context.surface.clip = calculator_ui_rect_intersect(context.surface.clip, clip);
    context.lcd = lcd;
    context.font = font;
    context.text_font = (uint8_t)text_font;
    context.black = foreground_black ? 1u : 0u;
    (void)d991_ts_draw(&context, x, lower_left_y, document);
}

void calculator_ui_latex_draw(
    d991_lcd_t *lcd, int16_t x, int16_t lower_left_y,
    const calculator_ui_latex_t *document,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool foreground_black)
{
    calculator_ui_latex_draw_region(lcd, x, lower_left_y, document, font,
        text_font, foreground_black,
        calculator_ui_rect(0, 0, D991_LCD_WIDTH, D991_LCD_GRAPHICS_HEIGHT));
}
