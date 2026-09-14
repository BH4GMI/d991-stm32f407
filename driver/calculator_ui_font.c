#include "calculator_ui_font.h"

#include <stddef.h>
#include <string.h>

bool calculator_ui_unpack_msb_glyph(const uint8_t *packed, uint8_t width,
                                    uint8_t height, uint8_t advance,
                                    calculator_ui_glyph_t *glyph)
{
    uint8_t bytes_per_row;
    uint8_t row;
    if (packed == NULL || glyph == NULL || width == 0u || height == 0u ||
        width > CALCULATOR_UI_GLYPH_MAX_WIDTH ||
        height > CALCULATOR_UI_GLYPH_MAX_HEIGHT || advance < width) {
        return false;
    }
    bytes_per_row = (uint8_t)((width + 7u) / 8u);
    memset(glyph, 0, sizeof(*glyph));
    glyph->width = width;
    glyph->height = height;
    glyph->advance = advance;
    glyph->x_offset = 0;
    glyph->y_offset = 0;
    for (row = 0u; row < height; ++row) {
        size_t offset = (size_t)row * bytes_per_row;
        glyph->rows[row] = (uint16_t)((uint16_t)packed[offset] << 8u);
        if (bytes_per_row == 2u) {
            glyph->rows[row] |= packed[offset + 1u];
        }
    }
    return true;
}
