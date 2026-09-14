#ifndef BDF_FONT_PROVIDER_H
#define BDF_FONT_PROVIDER_H

#include "../calculator_ui_font.h"

typedef struct {
    const char *path;
    struct {
        uint32_t codepoint;
        calculator_ui_glyph_t glyph;
        bool valid;
    } cache[128];
} bdf_font_context_t;

bool bdf_font_read(void *context, uint32_t codepoint,
                   calculator_ui_glyph_t *glyph);

#endif
