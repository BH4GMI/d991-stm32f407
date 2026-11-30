/* 冻结的排版基线 —— 只用于 Rust 引擎的对拍,不参与固件与其它主机测试。
 *
 * 这是 `calculator_ui_math_text.c` 迁移到 Rust(crate `d991-typeset`)之前的算法快照:命令
 * 表、度量与绘制原样保留,供 `driver/tests/test_typeset_parity.c` 当黄金
 * 参考。所有对外符号加 `reference_` 前缀,因此可以和 Rust 实现同时链接、
 * 同时调用、逐字节比较帧缓冲。
 *
 * 不要修改本文件。它记录的是被测对象的历史行为,不是产品代码;产品路径已经
 * 走 Rust(`calculator_ui_latex.c` 现在只是 C→Rust 的薄转发)。
 * 删除条件:Rust 引擎有了自己的黄金帧基线后,连同 `typeset_parity_tests`
 * 一起删除。
 */

#define calculator_ui_latex_parse reference_latex_parse
#define calculator_ui_latex_measure reference_latex_measure
#define calculator_ui_latex_diagnose reference_latex_diagnose
#define calculator_ui_latex_draw_region reference_latex_draw_region
#define calculator_ui_latex_draw reference_latex_draw
#define calculator_ui_math_text_width reference_math_text_width
#define calculator_ui_math_text_measure reference_math_text_measure
#define calculator_ui_math_text_draw reference_math_text_draw
#define calculator_ui_math_text_has_math reference_math_text_has_math

#include "calculator_ui_math_text.h"

#include <string.h>

/* Runs are copied so the text engine gets a NUL-terminated string.  Solution
   lines are bounded by CN_DOC_LINE (128); a longer run is skipped instead of
   being cut in the middle of a UTF-8 sequence. */
#define MATH_TEXT_RUN_MAX 128u

typedef struct {
    const char *text;
    size_t length;
    const char *raw; /* the run as written, delimiters included */
    size_t raw_length;
    bool math;
} math_text_run_t;

/* Split off the next run and return the bytes consumed, delimiters included.
   A `$` with no closing partner keeps the rest of the line as text so a
   malformed entry still shows something. */
static size_t next_run(const char *cursor, math_text_run_t *run)
{
    const char *start = cursor;
    if (*cursor == '$') {
        /* An opening `$` runs to the closing one, or to the end of the line:
           the document model has always allowed the closing delimiter to be
           omitted, and treating that as math (instead of plain text) is what
           actually renders the formula. */
        const char *close = strchr(cursor + 1, '$');
        run->text = cursor + 1;
        run->raw = start;
        if (close != NULL) {
            run->length = (size_t)(close - (cursor + 1));
            run->raw_length = (size_t)(close - start) + 1u;
        } else {
            run->length = strlen(cursor + 1);
            run->raw_length = strlen(start);
        }
        run->math = true;
        return run->raw_length;
    }
    while (*cursor != '\0' && *cursor != '$') ++cursor;
    run->text = start;
    run->length = (size_t)(cursor - start);
    run->raw = start;
    run->raw_length = run->length;
    run->math = false;
    return (size_t)(cursor - start);
}

static bool copy_run_span(const char *text, size_t length, char *buffer,
                          size_t capacity)
{
    if (length + 1u > capacity) return false;
    memcpy(buffer, text, length);
    buffer[length] = '\0';
    return true;
}

static bool copy_run(const math_text_run_t *run, char *buffer, size_t capacity)
{
    return copy_run_span(run->text, run->length, buffer, capacity);
}

bool calculator_ui_math_text_has_math(const char *text)
{
    const char *cursor = text;
    while (cursor != NULL && *cursor != '\0') {
        math_text_run_t run;
        size_t step = next_run(cursor, &run);
        if (run.math) return true;
        if (step == 0u) break;
        cursor += step;
    }
    return false;
}

static bool measure_math_run(const math_text_run_t *run,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, calculator_ui_latex_t *math,
    calculator_ui_latex_metrics_t *metrics)
{
    /* Intentional Q03 extension: formula runs use parser capacity; plain
       text and malformed-formula fallback retain their frozen 128-byte cap. */
    char source[CALCULATOR_UI_LATEX_MAX_INPUT + 1u];
    calculator_ui_latex_error_t error;
    if (!copy_run(run, source, sizeof(source))) return false;
    if (calculator_ui_latex_parse(math, source, &error) != CALCULATOR_UI_LATEX_OK)
        return false;
    return calculator_ui_latex_measure(math, font, text_font, metrics) ==
           CALCULATOR_UI_LATEX_OK;
}

static bool measure_text_run(const math_text_run_t *run,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool han_spacing,
    calculator_ui_text_metrics_t *metrics, int16_t *top, int16_t *bottom)
{
    char line[MATH_TEXT_RUN_MAX];
    if (!copy_run(run, line, sizeof(line))) return false;
    if (!calculator_ui_text_measure(line, font, text_font, han_spacing, metrics))
        return false;
    if (!calculator_ui_text_vertical_bounds(line, font, text_font, top, bottom)) {
        *top = 0;
        *bottom = 0;
    }
    return true;
}

/* A run whose LaTeX does not parse must still be visible: it is laid out as
 * its own source text, so a typo in a formula shows up as `$...$` on screen
 * instead of leaving a silent gap. */
static bool fallback_run(const math_text_run_t *run,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool han_spacing,
    calculator_ui_text_metrics_t *metrics, int16_t *top, int16_t *bottom)
{
    math_text_run_t raw = *run;
    raw.text = run->raw;
    raw.length = run->raw_length;
    raw.math = false;
    return measure_text_run(&raw, font, text_font, han_spacing, metrics, top,
                            bottom);
}

uint16_t calculator_ui_math_text_width(const char *text,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool han_spacing,
    calculator_ui_latex_t *math)
{
    const char *cursor = text;
    uint32_t width = 0u;
    while (cursor != NULL && *cursor != '\0') {
        math_text_run_t run;
        size_t step = next_run(cursor, &run);
        if (run.math) {
            calculator_ui_latex_metrics_t metrics;
            if (measure_math_run(&run, font, text_font, math, &metrics))
                width += metrics.width;
            else {
                calculator_ui_text_metrics_t plain;
                int16_t top, bottom;
                if (fallback_run(&run, font, text_font, han_spacing, &plain,
                                 &top, &bottom))
                    width += plain.width;
            }
        } else if (run.length != 0u) {
            calculator_ui_text_metrics_t metrics;
            int16_t top, bottom;
            if (measure_text_run(&run, font, text_font, han_spacing, &metrics,
                                 &top, &bottom))
                width += metrics.width;
        }
        if (step == 0u) break;
        cursor += step;
    }
    return width > UINT16_MAX ? UINT16_MAX : (uint16_t)width;
}

bool calculator_ui_math_text_measure(const char *text,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool han_spacing,
    calculator_ui_latex_t *math,
    calculator_ui_math_text_metrics_t *metrics)
{
    const char *cursor = text;
    uint32_t width = 0u;
    int16_t top = 0, bottom = 0;
    bool ink = false;
    if (metrics == NULL) return false;
    memset(metrics, 0, sizeof(*metrics));
    while (cursor != NULL && *cursor != '\0') {
        math_text_run_t run;
        size_t step = next_run(cursor, &run);
        if (run.math) {
            calculator_ui_latex_metrics_t latex;
            if (!measure_math_run(&run, font, text_font, math, &latex)) {
                calculator_ui_text_metrics_t plain;
                int16_t run_top, run_bottom;
                if (fallback_run(&run, font, text_font, han_spacing, &plain,
                                 &run_top, &run_bottom)) {
                    width += plain.width;
                    if (!ink || run_top < top) top = run_top;
                    if (!ink || run_bottom > bottom) bottom = run_bottom;
                    ink = true;
                }
            } else {
                /* The formula baseline sits `baseline` rows below its box top. */
                int16_t run_top = (int16_t)(-(int)latex.baseline);
                int16_t run_bottom =
                    (int16_t)((int)latex.height - 1 - (int)latex.baseline);
                width += latex.width;
                metrics->has_math = true;
                if (!ink || run_top < top) top = run_top;
                if (!ink || run_bottom > bottom) bottom = run_bottom;
                ink = true;
            }
        } else if (run.length != 0u) {
            calculator_ui_text_metrics_t plain;
            int16_t run_top, run_bottom;
            if (measure_text_run(&run, font, text_font, han_spacing, &plain,
                                 &run_top, &run_bottom)) {
                width += plain.width;
                if (!ink || run_top < top) top = run_top;
                if (!ink || run_bottom > bottom) bottom = run_bottom;
                ink = true;
            }
        }
        if (step == 0u) break;
        cursor += step;
    }
    metrics->width = width > UINT16_MAX ? UINT16_MAX : (uint16_t)width;
    metrics->top = top;
    metrics->bottom = bottom;
    return true;
}

void calculator_ui_math_text_draw(d991_lcd_t *lcd, int16_t x,
    int16_t baseline_y, const char *text,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool han_spacing,
    calculator_ui_latex_t *math, bool foreground_black)
{
    const char *cursor = text;
    int16_t pen = x;
    while (cursor != NULL && *cursor != '\0') {
        math_text_run_t run;
        size_t step = next_run(cursor, &run);
        if (run.math) {
            calculator_ui_latex_metrics_t metrics;
            if (measure_math_run(&run, font, text_font, math, &metrics)) {
                /* latex_draw positions the box bottom, so compensate for the
                   formula's own baseline to keep the shared text baseline. */
                int16_t origin = (int16_t)(baseline_y + (int)metrics.height - 1 -
                                           (int)metrics.baseline);
                calculator_ui_latex_draw(lcd, pen, origin, math, font, text_font,
                                         foreground_black);
                pen = (int16_t)(pen + metrics.width);
            } else {
                calculator_ui_text_metrics_t plain;
                int16_t run_top, run_bottom;
                if (fallback_run(&run, font, text_font, han_spacing, &plain,
                                 &run_top, &run_bottom)) {
                    char line[MATH_TEXT_RUN_MAX];
                    if (copy_run_span(run.raw, run.raw_length, line, sizeof(line))) {
                        calculator_ui_text_draw_clipped(lcd, pen, baseline_y, line,
                            font, text_font, han_spacing, foreground_black);
                        pen = (int16_t)(pen + plain.width);
                    }
                }
            }
        } else if (run.length != 0u) {
            char line[MATH_TEXT_RUN_MAX];
            calculator_ui_text_metrics_t metrics;
            if (copy_run(&run, line, sizeof(line)) &&
                calculator_ui_text_measure(line, font, text_font, han_spacing,
                                           &metrics)) {
                calculator_ui_text_draw_clipped(lcd, pen, baseline_y, line,
                    font, text_font, han_spacing, foreground_black);
                pen = (int16_t)(pen + metrics.width);
            }
        }
        if (step == 0u) break;
        cursor += step;
    }
}
