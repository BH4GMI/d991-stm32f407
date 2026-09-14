#include "gt21l16s2w_font.h"

#include <stddef.h>
#include <string.h>

static bool fallback_read(const gt21l16s2w_font_t *font, uint32_t codepoint,
                          calculator_ui_glyph_t *glyph)
{
    return font->fallback != NULL && font->fallback->read_glyph != NULL &&
           font->fallback->read_glyph(font->fallback->context, codepoint, glyph);
}

static bool read_glyph(void *context, uint32_t codepoint,
                       calculator_ui_glyph_t *glyph)
{
    gt21l16s2w_font_t *font = context;
    uint8_t gb2312[2];
    uint8_t packed[24];

    if (font == NULL || glyph == NULL) {
        return false;
    }
    if (codepoint < 0x80u || codepoint > 0xffffu || font->device == NULL ||
        !gt21l16s2w_is_present(font->device)) {
        return fallback_read(font, codepoint, glyph);
    }
    memset(gb2312, 0, sizeof(gb2312));
    memset(packed, 0, sizeof(packed));
    if (!font->api.unicode_to_gb2312(font->api.context,
                                      (uint16_t)codepoint, gb2312) ||
        !font->api.read_12x12(font->api.context, gb2312, packed) ||
        !calculator_ui_unpack_msb_glyph(packed, 12u, 12u, 13u, glyph)) {
        return fallback_read(font, codepoint, glyph);
    }
    return true;
}

bool gt21l16s2w_font_create(gt21l16s2w_font_t *font,
                             gt21l16s2w_t *device,
                             const gt21l16s2w_font_api_t *api,
                             const calculator_ui_font_provider_t *fallback)
{
    if (font == NULL || device == NULL || api == NULL ||
        api->unicode_to_gb2312 == NULL || api->read_12x12 == NULL) {
        return false;
    }
    memset(font, 0, sizeof(*font));
    font->device = device;
    font->api = *api;
    font->fallback = fallback;
    font->provider.context = font;
    font->provider.read_glyph = read_glyph;
    return true;
}

const calculator_ui_font_provider_t *gt21l16s2w_font_provider(
    gt21l16s2w_font_t *font)
{
    return font == NULL ? NULL : &font->provider;
}
