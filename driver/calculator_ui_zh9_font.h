#ifndef CALCULATOR_UI_ZH9_FONT_H
#define CALCULATOR_UI_ZH9_FONT_H

#include "calculator_ui_font.h"

/* Control-engineering input/solution face: BoutiqueBitmap9x9, a native 9x9
 * bitmap design.  Do not reuse it as the general Han font. */
#define CALCULATOR_UI_ZH9_WIDTH 9u
#define CALCULATOR_UI_ZH9_HEIGHT 9u
#define CALCULATOR_UI_ZH9_ADVANCE 10u

bool calculator_ui_builtin_zh9_read(void *context, uint32_t codepoint,
                                    calculator_ui_glyph_t *glyph);
const calculator_ui_font_provider_t *calculator_ui_builtin_zh9_font(void);

#endif
