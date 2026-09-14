#ifndef CALCULATOR_UI_ZH_FONT_H
#define CALCULATOR_UI_ZH_FONT_H

#include "calculator_ui_font.h"

#define CALCULATOR_UI_ZH_WIDTH 12u
#define CALCULATOR_UI_ZH_HEIGHT 12u
#define CALCULATOR_UI_ZH_ADVANCE 13u

bool calculator_ui_builtin_zh_read(void *context, uint32_t codepoint,
                                   calculator_ui_glyph_t *glyph);
const calculator_ui_font_provider_t *calculator_ui_builtin_zh_font(void);

#endif
