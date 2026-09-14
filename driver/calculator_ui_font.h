#ifndef CALCULATOR_UI_FONT_H
#define CALCULATOR_UI_FONT_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CALCULATOR_UI_GLYPH_MAX_WIDTH  16u
#define CALCULATOR_UI_GLYPH_MAX_HEIGHT 16u

typedef struct {
    uint16_t rows[CALCULATOR_UI_GLYPH_MAX_HEIGHT];
    uint8_t width;
    uint8_t height;
    uint8_t advance;
    /* Offsets are relative to the lower-left text origin. y_offset moves
       the glyph bitmap bottom downward on the LCD when positive. */
    int8_t x_offset;
    int8_t y_offset;
} calculator_ui_glyph_t;

typedef bool (*calculator_ui_read_glyph_fn)(void *context, uint32_t codepoint,
                                            calculator_ui_glyph_t *glyph);

typedef struct {
    void *context;
    calculator_ui_read_glyph_fn read_glyph;
} calculator_ui_font_provider_t;

bool calculator_ui_unpack_msb_glyph(const uint8_t *packed, uint8_t width,
                                    uint8_t height, uint8_t advance,
                                    calculator_ui_glyph_t *glyph);

#ifdef __cplusplus
}
#endif

#endif
