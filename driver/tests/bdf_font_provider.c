#include "bdf_font_provider.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool bdf_font_read(void *context, uint32_t codepoint,
                   calculator_ui_glyph_t *glyph)
{
    bdf_font_context_t *font = context;
    FILE *file;
    char line[128];
    bool matching = false;
    bool bitmap = false;
    unsigned width = 0u;
    unsigned height = 0u;
    unsigned advance = 0u;
    int x_offset = 0;
    int y_offset = 0;
    unsigned row = 0u;
    size_t cache_index;

    if (font == NULL || font->path == NULL || glyph == NULL) {
        return false;
    }
    cache_index = codepoint % (sizeof(font->cache) / sizeof(font->cache[0]));
    if (font->cache[cache_index].valid &&
        font->cache[cache_index].codepoint == codepoint) {
        *glyph = font->cache[cache_index].glyph;
        return true;
    }
    file = fopen(font->path, "rb");
    if (file == NULL) {
        return false;
    }
    memset(glyph, 0, sizeof(*glyph));
    while (fgets(line, sizeof(line), file) != NULL) {
        unsigned value;
        if (sscanf(line, "ENCODING %u", &value) == 1) {
            matching = value == codepoint;
            bitmap = false;
            row = 0u;
            continue;
        }
        if (!matching) {
            continue;
        }
        if (sscanf(line, "DWIDTH %u", &advance) == 1) {
            continue;
        }
        if (sscanf(line, "BBX %u %u %d %d", &width, &height,
                   &x_offset, &y_offset) == 4) {
            if (width == 0u || width > CALCULATOR_UI_GLYPH_MAX_WIDTH ||
                height == 0u || height > CALCULATOR_UI_GLYPH_MAX_HEIGHT) {
                fclose(file);
                return false;
            }
            continue;
        }
        if (strncmp(line, "BITMAP", 6u) == 0) {
            bitmap = true;
            continue;
        }
        if (bitmap && strncmp(line, "ENDCHAR", 7u) == 0) {
            glyph->width = (uint8_t)width;
            glyph->height = (uint8_t)height;
            glyph->advance = (uint8_t)(advance >= width ? advance : width);
            glyph->x_offset = (int8_t)x_offset;
            glyph->y_offset = (int8_t)(10 - (y_offset + (int)height));
            fclose(file);
            if (row != height) {
                return false;
            }
            font->cache[cache_index].codepoint = codepoint;
            font->cache[cache_index].glyph = *glyph;
            font->cache[cache_index].valid = true;
            return true;
        }
        if (bitmap && row < height) {
            unsigned long bits = strtoul(line, NULL, 16);
            unsigned storage_bits = ((width + 7u) / 8u) * 8u;
            glyph->rows[row++] = (uint16_t)(bits << (16u - storage_bits));
        }
    }
    fclose(file);
    return false;
}
