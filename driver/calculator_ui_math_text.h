/* Inline math inside a single text line.
 *
 * A line is split into plain-text runs and `$...$` math runs that share one
 * baseline.  Solutions read like homework ("由 $D(s)=s^3+2s^2+s+K$ 得") in a
 * single row instead of occupying one row per formula, which is what made the
 * answer pages loose and formula-poor.
 *
 * The LaTeX document is caller-owned scratch: a calculator_ui_latex_t is far
 * too large for a stack frame, and every run is parsed into the same buffer.
 * Vertical anchoring uses the formula's own baseline, not its box bottom, so a
 * fraction or a raised script still sits on the surrounding text baseline.
 */
#ifndef CALCULATOR_UI_MATH_TEXT_H
#define CALCULATOR_UI_MATH_TEXT_H

#include <stdbool.h>
#include <stdint.h>

#include "calculator_ui_latex.h"
#include "calculator_ui_text_engine.h"

typedef struct {
    uint16_t width;
    int16_t top;    /* ink rows above the baseline (negative or zero) */
    int16_t bottom; /* ink rows below the baseline (zero or positive) */
    bool has_math;  /* at least one $...$ run was typeset */
} calculator_ui_math_text_metrics_t;

/* Width of one line, without laying out the ink. */
uint16_t calculator_ui_math_text_width(const char *text,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool han_spacing,
    calculator_ui_latex_t *math);

bool calculator_ui_math_text_measure(const char *text,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool han_spacing,
    calculator_ui_latex_t *math,
    calculator_ui_math_text_metrics_t *metrics);

void calculator_ui_math_text_draw(d991_lcd_t *lcd, int16_t x,
    int16_t baseline_y, const char *text,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool han_spacing,
    calculator_ui_latex_t *math, bool foreground_black);

/* True when the line needs the LaTeX engine at all. */
bool calculator_ui_math_text_has_math(const char *text);

#endif
