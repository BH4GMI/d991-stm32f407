#ifndef CALCULATOR_UI_SYMBOL_FONT_H
#define CALCULATOR_UI_SYMBOL_FONT_H

#include "calculator_ui_small_ascii_font.h"
#include "calculator_ui_font.h"

/* D991 mathematical face: original bitmaps at their final 10-pixel size.
   Shared by text, LaTeX and graph labels; never sampled from the Han face. */
const calculator_ui_small_glyph_t *calculator_ui_symbol_glyph(uint32_t codepoint);
bool calculator_ui_script_read(uint32_t codepoint, calculator_ui_glyph_t *glyph);

/* Math baseline contract: the axis is above the baseline by these pixels.
   Glyph metadata (including operators, delimiters and script punctuation)
   belongs to the font provider; layout never edits the bitmap. */
#define D991_MATH_AXIS 4u
#define D991_SCRIPT_AXIS 2u
bool calculator_ui_math_glyph_read(uint32_t codepoint, bool script,
                                   calculator_ui_glyph_t *glyph);

#endif
