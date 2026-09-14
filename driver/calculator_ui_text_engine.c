#include "calculator_ui_text_engine.h"

#include "calculator_ui_large_ascii_font.h"
#include "calculator_ui_small_ascii_font.h"
#include "calculator_ui_latin12_font.h"
#include "calculator_ui_latin_font.h"
#include "calculator_ui_zh_font.h"

#include <limits.h>
#include <stddef.h>
#include <string.h>

#define TEXT_ASCII_FIRST 0x20u
#define TEXT_ASCII_LAST  0x7eu
#define TEXT_COMPACT_HEIGHT 10u
#define TEXT_MIXED_HEIGHT   12u

static bool is_han(uint32_t codepoint);
static void set_pixel(d991_lcd_t *lcd, int16_t x, int16_t y, bool black);
static calculator_ui_document_metrics_t document_measure_internal(
    const calculator_ui_layout_node_t *node,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font);

static bool valid_glyph(const calculator_ui_glyph_t *glyph)
{
    return glyph != NULL && glyph->width > 0u &&
           glyph->width <= CALCULATOR_UI_GLYPH_MAX_WIDTH &&
           glyph->height > 0u && glyph->height <= CALCULATOR_UI_GLYPH_MAX_HEIGHT &&
           glyph->advance > 0u;
}

static bool read_provider_glyph(const calculator_ui_font_provider_t *font,
                                uint32_t codepoint,
                                calculator_ui_glyph_t *glyph,
                                bool center_ink)
{
    int16_t first_row = -1;
    int16_t last_row = -1;
    uint8_t row;
    if (font == NULL || font->read_glyph == NULL || glyph == NULL ||
        !font->read_glyph(font->context, codepoint, glyph) ||
        !valid_glyph(glyph)) {
        return false;
    }
    glyph->y_offset = 0;
    if (center_ink) {
        for (row = 0u; row < glyph->height; ++row) {
            if (glyph->rows[row] != 0u) {
                if (first_row < 0) first_row = (int16_t)row;
                last_row = (int16_t)row;
            }
        }
        if (first_row >= 0 && last_row >= first_row) {
            int16_t ink_height = (int16_t)(last_row - first_row + 1);
            int16_t spare = (int16_t)glyph->height - ink_height;
            glyph->y_offset = (int8_t)(spare / 2 - first_row);
        }
    }
    return true;
}

static bool is_bottom_aligned_punctuation(uint32_t codepoint)
{
    switch (codepoint) {
    case 0x3001u: /* 、 */
    case 0x3002u: /* 。 */
    case 0xff0cu: /* ， */
    case 0xff0eu: /* ． */
    case 0xff1au: /* ： */
    case 0xff1bu: /* ； */
    case 0xff01u: /* ！ */
    case 0xff1fu: /* ？ */
        return true;
    default:
        return false;
    }
}

static bool is_center_aligned_symbol(uint32_t codepoint)
{
    switch (codepoint) {
    case (uint32_t)'-':
    case (uint32_t)'+':
    case (uint32_t)'=':
    case (uint32_t)'*':
    case (uint32_t)':':
    case (uint32_t)';':
    case 0x00d7u: /* × */
    case 0x00f7u: /* ÷ */
        return true;
    default:
        return false;
    }
}

/* Align the ink inside a mixed 12-pixel cell without changing its bitmap.
 * The lower-left origin is the common baseline for digits and letters. */
static void align_mixed_glyph(uint32_t codepoint, calculator_ui_glyph_t *glyph)
{
    int16_t first_row = -1;
    int16_t last_row = -1;
    uint8_t row;
    int16_t offset;
    if (glyph == NULL || glyph->height == 0u) return;
    for (row = 0u; row < glyph->height; ++row) {
        if (glyph->rows[row] != 0u) {
            if (first_row < 0) first_row = (int16_t)row;
            last_row = (int16_t)row;
        }
    }
    if (first_row < 0 || last_row < first_row) return;
    if (is_bottom_aligned_punctuation(codepoint)) {
        offset = (int16_t)glyph->height - 1 - last_row;
    } else if (is_center_aligned_symbol(codepoint)) {
        offset = ((int16_t)glyph->height - 1 - first_row - last_row) / 2;
        if (offset < 0) offset = 0;
    } else if (is_han(codepoint)) {
        /* Full-width ideographs use the visual centre of their ink. */
        offset = ((int16_t)glyph->height - 1 - first_row - last_row) / 2;
        if (offset < 0) offset = 0;
    } else {
        offset = (int16_t)glyph->height - 1 - last_row;
    }
    glyph->y_offset = (int8_t)offset;
}

/* Full-width punctuation has only a few ink columns, but many TF records
 * still reserve a 12-pixel cell. Compact that in-memory glyph so adjacent
 * Han characters do not inherit the unused horizontal space. */
static void compact_punctuation_glyph(uint32_t codepoint,
                                      calculator_ui_glyph_t *glyph)
{
    uint16_t compact_rows[CALCULATOR_UI_GLYPH_MAX_HEIGHT];
    uint8_t left = glyph != NULL ? glyph->width : 0u;
    uint8_t right = 0u;
    uint8_t row;
    uint8_t column;
    uint8_t ink_width;
    uint8_t advance;
    bool found = false;
    if (!is_bottom_aligned_punctuation(codepoint) || glyph == NULL) return;
    for (row = 0u; row < glyph->height; ++row) {
        for (column = 0u; column < glyph->width; ++column) {
            if ((glyph->rows[row] & (uint16_t)(0x8000u >> column)) != 0u) {
                if (!found || column < left) left = column;
                if (!found || column > right) right = column;
                found = true;
            }
        }
    }
    if (!found) return;
    ink_width = (uint8_t)(right - left + 1u);
    advance = ink_width < 7u ? 7u : (uint8_t)(ink_width + 1u);
    memset(compact_rows, 0, sizeof(compact_rows));
    for (row = 0u; row < glyph->height; ++row) {
        for (column = left; column <= right; ++column) {
            if ((glyph->rows[row] & (uint16_t)(0x8000u >> column)) != 0u) {
                compact_rows[row] |=
                    (uint16_t)(0x8000u >> (uint8_t)(column - left));
            }
        }
        glyph->rows[row] = compact_rows[row];
    }
    glyph->width = ink_width;
    glyph->advance = advance;
    glyph->x_offset = (int8_t)((advance - ink_width) / 2u);
}

static bool fixed_internal_glyph(uint32_t codepoint)
{
    return codepoint == 0x4e00u ||
           (codepoint >= 0x2080u && codepoint <= 0x2089u) ||
           codepoint == 0x1d62u || codepoint == 0x2071u;
}

/* A power exponent made only of digits (and a leading minus) renders as a
   small 6x10 superscript from the small ASCII set, like the FX-991
   x^2/x^3/x^-1 display. */
static bool script_exponent_text(const calculator_ui_layout_node_t *node)
{
    const char *text;
    if (node == NULL || node->type != CALCULATOR_UI_LAYOUT_TEXT) return false;
    text = node->text;
    if (text == NULL || text[0] == '\0') return false;
    while (*text != '\0') {
        if ((*text < '0' || *text > '9') && *text != '-') return false;
        ++text;
    }
    return true;
}

static uint16_t script_exponent_width(const calculator_ui_layout_node_t *node)
{
    uint16_t count = 0u;
    const char *text = node->text;
    while (*text != '\0') {
        ++count;
        ++text;
    }
    return (uint16_t)(count * 7u - 1u);
}

/* Superscripts sit fully above the base; other exponents are raised by half
   their height so the bottom of the exponent reaches the base middle. */
static uint8_t power_base_offset(const calculator_ui_layout_node_t *node,
                                 const calculator_ui_font_provider_t *font,
                                 calculator_ui_text_font_t text_font)
{
    calculator_ui_document_metrics_t second;
    if (script_exponent_text(node)) return 3u;
    second = document_measure_internal(node->second, font, text_font);
    return (uint8_t)((second.height + 1u) / 2u);
}

static void draw_script_exponent(d991_lcd_t *lcd, int16_t x, int16_t top,
                                 const char *text, bool foreground_black)
{
    while (*text != '\0') {
        const calculator_ui_small_glyph_t *glyph =
            calculator_ui_small_ascii_glyph((uint32_t)(uint8_t)*text);
        if (glyph != NULL) {
            uint8_t row;
            uint8_t column;
            for (row = 0u; row < glyph->height; ++row) {
                for (column = 0u; column < glyph->width; ++column) {
                    if ((glyph->rows[row] &
                         (uint16_t)(1u << (glyph->width - 1u - column))) != 0u) {
                        (void)d991_lcd_set_graphics_pixel(
                            lcd, (uint16_t)(x + column), (uint8_t)(top + row),
                            foreground_black);
                    }
                }
            }
        }
        x = (int16_t)(x + 7);
        ++text;
    }
}

static bool load_glyph(const calculator_ui_font_provider_t *font,
                       uint32_t codepoint, bool mixed,
                       calculator_ui_glyph_t *glyph)
{
    const calculator_ui_font_provider_t *builtin_zh =
        calculator_ui_builtin_zh_font();
    bool loaded = false;
    /* The multiplication key stores '*' in the expression, but every Casio
       display draws it as the multiplication sign; keep one glyph so the
       variable x is never confused with an operator. */
    if (codepoint == (uint32_t)'*') codepoint = 0x00d7u;
    if (mixed) {
        /* Formula lines draw digits/operators with the Han-height glyph set
           so numbers match the Chinese subset instead of the 9-row latin12
           forms; x/÷ come from here too, never the wide fullwidth signs. */
        const calculator_ui_large_glyph_t *large =
            calculator_ui_large_ascii_glyph(codepoint);
        if (large != NULL) {
            uint8_t row;
            memset(glyph, 0, sizeof(*glyph));
            glyph->width = large->width;
            glyph->height = large->height;
            glyph->advance = large->advance;
            glyph->y_offset = large->y_offset;
            for (row = 0u; row < large->height; ++row) {
                /* The draw loop tests bits from 0x8000 downward; the table
                   stores right-aligned rows, so shift them MSB-first. */
                glyph->rows[row] =
                    (uint16_t)(large->rows[row] << (16u - large->width));
            }
            return true;
        }
    }
    if (codepoint >= TEXT_ASCII_FIRST && codepoint <= TEXT_ASCII_LAST) {
        loaded = read_provider_glyph(mixed ? calculator_ui_builtin_latin12_font() :
                                             calculator_ui_builtin_latin_font(),
                                     codepoint, glyph, false);
        if (loaded && mixed) align_mixed_glyph(codepoint, glyph);
        return loaded;
    }
    /* A few flat/special glyphs have an intentional internal layout in the
     * built-in UI set. Prefer that layout when the TF card also contains a
     * differently cropped version; this selects a provider glyph without
     * modifying either font's bitmap. */
    if (fixed_internal_glyph(codepoint) &&
        read_provider_glyph(builtin_zh, codepoint, glyph, false)) {
        return true;
    }
    loaded = read_provider_glyph(font, codepoint, glyph, false);
    if (!loaded && font != builtin_zh) {
        loaded = read_provider_glyph(builtin_zh, codepoint, glyph, false);
    }
    if (loaded && mixed) {
        align_mixed_glyph(codepoint, glyph);
        compact_punctuation_glyph(codepoint, glyph);
    }
    return loaded;
}

static uint32_t decode_utf8_checked(const char **cursor, const char *end,
                                    bool *valid)
{
    const uint8_t *bytes = (const uint8_t *)*cursor;
    size_t available;
    uint32_t codepoint;
    if (valid != NULL) *valid = true;
    if (cursor == NULL || *cursor == NULL || **cursor == '\0') return 0u;
    available = end == NULL ? SIZE_MAX : (size_t)(end - *cursor);
    if (bytes[0] < 0x80u) {
        ++*cursor;
        return bytes[0];
    }
    if (available >= 2u && bytes[1] != 0u &&
        bytes[0] >= 0xc2u && bytes[0] <= 0xdfu &&
        (bytes[1] & 0xc0u) == 0x80u) {
        codepoint = ((uint32_t)(bytes[0] & 0x1fu) << 6u) |
                    (uint32_t)(bytes[1] & 0x3fu);
        *cursor += 2;
        return codepoint;
    }
    if (available >= 3u && bytes[1] != 0u && bytes[2] != 0u &&
        (bytes[0] & 0xf0u) == 0xe0u &&
        (bytes[1] & 0xc0u) == 0x80u && (bytes[2] & 0xc0u) == 0x80u) {
        codepoint = ((uint32_t)(bytes[0] & 0x0fu) << 12u) |
                    ((uint32_t)(bytes[1] & 0x3fu) << 6u) |
                    (uint32_t)(bytes[2] & 0x3fu);
        if (codepoint >= 0x800u && !(codepoint >= 0xd800u && codepoint <= 0xdfffu)) {
            *cursor += 3;
            return codepoint;
        }
    }
    if (available >= 4u && bytes[1] != 0u && bytes[2] != 0u &&
        bytes[3] != 0u && bytes[0] >= 0xf0u && bytes[0] <= 0xf4u &&
        (bytes[1] & 0xc0u) == 0x80u && (bytes[2] & 0xc0u) == 0x80u &&
        (bytes[3] & 0xc0u) == 0x80u) {
        codepoint = ((uint32_t)(bytes[0] & 0x07u) << 18u) |
                    ((uint32_t)(bytes[1] & 0x3fu) << 12u) |
                    ((uint32_t)(bytes[2] & 0x3fu) << 6u) |
                    (uint32_t)(bytes[3] & 0x3fu);
        if (codepoint >= 0x10000u && codepoint <= 0x10ffffu) {
            *cursor += 4;
            return codepoint;
        }
    }
    if (valid != NULL) *valid = false;
    ++*cursor;
    return '?';
}

static uint32_t decode_utf8(const char **cursor, const char *end)
{
    return decode_utf8_checked(cursor, end, NULL);
}

bool calculator_ui_text_contains_non_ascii(const char *text)
{
    while (text != NULL && *text != '\0') {
        if ((uint8_t)*text >= 0x80u) return true;
        ++text;
    }
    return false;
}

static bool is_han(uint32_t codepoint)
{
    return (codepoint >= 0x3400u && codepoint <= 0x4dbfu) ||
           (codepoint >= 0x4e00u && codepoint <= 0x9fffu) ||
           (codepoint >= 0xf900u && codepoint <= 0xfaffu);
}

static bool mixed_mode(const char *text, calculator_ui_text_font_t text_font)
{
    return text_font == CALCULATOR_UI_TEXT_FONT_MIXED ||
           (text_font == CALCULATOR_UI_TEXT_FONT_AUTO &&
            calculator_ui_text_contains_non_ascii(text));
}

static uint8_t line_height(bool mixed)
{
    return mixed ? TEXT_MIXED_HEIGHT : TEXT_COMPACT_HEIGHT;
}

static uint16_t saturated_u16(size_t value)
{
    return value > UINT16_MAX ? UINT16_MAX : (uint16_t)value;
}

/* An empty slot is a placeholder, or a structural wrapper (group/parens)
   around one: the power exponent template "^\x1e\x1f" parses into this. */
static bool is_empty_slot(const calculator_ui_layout_node_t *node)
{
    if (node == NULL) return false;
    if (node->type == CALCULATOR_UI_LAYOUT_PLACEHOLDER) return true;
    if (node->type == CALCULATOR_UI_LAYOUT_GROUP ||
        node->type == CALCULATOR_UI_LAYOUT_PARENTHESES ||
        node->type == CALCULATOR_UI_LAYOUT_OPEN_PARENTHESIS) {
        return is_empty_slot(node->first);
    }
    return false;
}

bool calculator_ui_layout_is_empty_slot(const calculator_ui_layout_node_t *node)
{
    return is_empty_slot(node);
}

static bool measure_range(const char *text, const char *end,
                          const calculator_ui_font_provider_t *font,
                          bool mixed, bool han_spacing,
                          calculator_ui_text_metrics_t *metrics)
{
    const char *cursor = text;
    size_t pen = 0u;
    size_t right = 0u;
    uint8_t height = line_height(mixed);
    bool previous_han = false;
    if (text == NULL || metrics == NULL) return false;
    while (*cursor != '\0' && (end == NULL || cursor < end)) {
        const char *before = cursor;
        uint32_t codepoint = decode_utf8(&cursor, end);
        calculator_ui_glyph_t glyph;
        bool current_han;
        int32_t glyph_right;
        if (end != NULL && cursor > end) {
            cursor = before;
            break;
        }
        current_han = is_han(codepoint);
        if (han_spacing && previous_han && current_han) ++pen;
        if (!load_glyph(font, codepoint, mixed, &glyph) &&
            !load_glyph(font, '?', mixed, &glyph)) return false;
        if (glyph.y_offset <= 0) {
            uint8_t glyph_height = (uint8_t)(glyph.height - glyph.y_offset);
            if (glyph_height > height) height = glyph_height;
        }
        glyph_right = (int32_t)pen + glyph.x_offset + glyph.width;
        if (glyph_right > 0 && (size_t)glyph_right > right) right = (size_t)glyph_right;
        pen += glyph.advance;
        previous_han = current_han;
    }
    metrics->advance = saturated_u16(pen);
    metrics->width = saturated_u16(right > pen ? right : pen);
    metrics->height = height;
    return true;
}

bool calculator_ui_text_measure(
    const char *text, const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool han_spacing,
    calculator_ui_text_metrics_t *metrics)
{
    return measure_range(text, NULL, font, mixed_mode(text, text_font),
                         han_spacing, metrics);
}

bool calculator_ui_text_diagnose(
    const char *text, const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font,
    calculator_ui_text_diagnostics_t *diagnostics)
{
    const char *cursor = text;
    bool mixed;
    if (text == NULL || diagnostics == NULL) return false;
    diagnostics->question_mark_count = 0u;
    diagnostics->invalid_utf8_count = 0u;
    diagnostics->missing_glyph_count = 0u;
    diagnostics->first_missing_codepoint = 0u;
    mixed = mixed_mode(text, text_font);
    while (*cursor != '\0') {
        calculator_ui_glyph_t glyph;
        bool valid;
        uint32_t codepoint = decode_utf8_checked(&cursor, NULL, &valid);
        if (!valid) {
            ++diagnostics->invalid_utf8_count;
            continue;
        }
        if (codepoint == (uint32_t)'?') ++diagnostics->question_mark_count;
        if (!load_glyph(font, codepoint, mixed, &glyph)) {
            ++diagnostics->missing_glyph_count;
            if (diagnostics->first_missing_codepoint == 0u) {
                diagnostics->first_missing_codepoint = codepoint;
            }
        }
    }
    return true;
}

uint16_t calculator_ui_text_prefix_advance(
    const char *text, uint16_t byte_count,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool han_spacing)
{
    calculator_ui_text_metrics_t metrics;
    const char *end;
    if (text == NULL) return 0u;
    end = text + byte_count;
    if (!measure_range(text, end, font, mixed_mode(text, text_font),
                       han_spacing, &metrics)) return 0u;
    return metrics.advance;
}

static void set_pixel(d991_lcd_t *lcd, int16_t x, int16_t y, bool black)
{
    if (lcd != NULL && x >= 0 && x < (int16_t)D991_LCD_WIDTH &&
        y >= 0 && y < (int16_t)D991_LCD_GRAPHICS_HEIGHT) {
        (void)d991_lcd_set_graphics_pixel(lcd, (uint16_t)x, (uint8_t)y, black);
    }
}

static void fill_cell(d991_lcd_t *lcd, int16_t x, int16_t baseline_y,
                      uint8_t width, uint8_t height, bool black)
{
    uint8_t row;
    uint8_t column;
    int16_t top = (int16_t)(baseline_y - (int16_t)height + 1);
    for (row = 0u; row < height; ++row) {
        for (column = 0u; column < width; ++column) {
            set_pixel(lcd, (int16_t)(x + column), (int16_t)(top + row), black);
        }
    }
}

void calculator_ui_text_draw(
    d991_lcd_t *lcd, int16_t x, int16_t baseline_y, const char *text,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool han_spacing,
    bool foreground_black, bool opaque)
{
    const char *cursor = text;
    bool mixed = mixed_mode(text, text_font);
    bool previous_han = false;
    calculator_ui_text_metrics_t metrics;
    uint8_t height;
    int16_t pen = x;
    if (lcd == NULL || text == NULL) return;
    if (!calculator_ui_text_measure(text, font, text_font, han_spacing,
                                    &metrics)) return;
    height = metrics.height;
    while (*cursor != '\0' && pen < (int16_t)D991_LCD_WIDTH) {
        uint32_t codepoint = decode_utf8(&cursor, NULL);
        calculator_ui_glyph_t glyph;
        bool current_han = is_han(codepoint);
        uint8_t row;
        uint8_t column;
        int16_t bitmap_x;
        int16_t bitmap_top;
        if (han_spacing && previous_han && current_han) {
            if (opaque) fill_cell(lcd, pen, baseline_y, 1u, height, !foreground_black);
            ++pen;
        }
        if (!load_glyph(font, codepoint, mixed, &glyph) &&
            !load_glyph(font, '?', mixed, &glyph)) break;
        if (opaque) {
            fill_cell(lcd, pen, baseline_y, glyph.advance, height,
                      !foreground_black);
        }
        bitmap_x = (int16_t)(pen + glyph.x_offset);
        bitmap_top = (int16_t)(baseline_y - (int16_t)glyph.height + 1 +
                               glyph.y_offset);
        for (row = 0u; row < glyph.height; ++row) {
            for (column = 0u; column < glyph.width; ++column) {
                if ((glyph.rows[row] & (uint16_t)(0x8000u >> column)) != 0u) {
                    set_pixel(lcd, (int16_t)(bitmap_x + column),
                              (int16_t)(bitmap_top + row), foreground_black);
                }
            }
        }
        pen = (int16_t)(pen + glyph.advance);
        previous_han = current_han;
    }
}

static uint16_t document_max_width(uint16_t first, uint16_t second)
{
    return first > second ? first : second;
}

static calculator_ui_document_metrics_t document_measure_internal(
    const calculator_ui_layout_node_t *node,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font)
{
    calculator_ui_document_metrics_t size = {0u, 0u};
    calculator_ui_document_metrics_t first;
    calculator_ui_document_metrics_t second;
    calculator_ui_document_metrics_t third;
    calculator_ui_text_metrics_t text_metrics;
    if (node == NULL) return size;
    switch (node->type) {
    case CALCULATOR_UI_LAYOUT_TEXT:
        if (calculator_ui_text_measure(node->text, font, text_font,
                                       false, &text_metrics)) {
            size.width = text_metrics.width;
            size.height = text_metrics.height;
        }
        break;
    case CALCULATOR_UI_LAYOUT_FRACTION:
        first = document_measure_internal(node->first, font, text_font);
        second = document_measure_internal(node->second, font, text_font);
        size.width = (uint16_t)(document_max_width(first.width, second.width) + 4u);
        size.height = (uint8_t)(first.height + second.height + 3u);
        break;
    case CALCULATOR_UI_LAYOUT_ROOT:
        first = document_measure_internal(node->first, font, text_font);
        second = document_measure_internal(node->second, font, text_font);
        size.width = (uint16_t)(first.width + (node->second == NULL ? 7u : 11u));
        size.height = (uint8_t)(first.height + 3u);
        if (node->second != NULL && second.height > size.height) size.height = second.height;
        if (size.height < 10u) size.height = 10u;
        break;
    case CALCULATOR_UI_LAYOUT_POWER: {
        uint8_t base_offset = power_base_offset(node, font, text_font);
        first = document_measure_internal(node->first, font, text_font);
        second = document_measure_internal(node->second, font, text_font);
        if (is_empty_slot(node->second)) {
            /* Empty exponent slot: a small raised box beside the base. */
            size.width = (uint16_t)(first.width + 6u);
            size.height = (uint8_t)(first.height + 4u);
            break;
        }
        size.width = (uint16_t)(first.width + second.width + 1u);
        if (script_exponent_text(node->second)) {
            size.width = (uint16_t)(first.width +
                                    script_exponent_width(node->second));
        }
        size.height = (uint8_t)(first.height + base_offset);
        break;
    }
    case CALCULATOR_UI_LAYOUT_INTEGRAL: {
        calculator_ui_text_metrics_t dx;
        first = document_measure_internal(node->first, font, text_font);
        second = document_measure_internal(node->second, font, text_font);
        third = document_measure_internal(node->third, font, text_font);
        size.width = (uint16_t)(first.width +
                               document_max_width(second.width, third.width) + 13u);
        if (calculator_ui_text_measure("dx", font, text_font, false, &dx)) {
            /* Casio-style definite integral: the trailing "dx" is display
               only, the source has no characters for it. */
            size.width = (uint16_t)(size.width + dx.advance + 1u);
        }
        size.height = first.height > 27u ? first.height : 27u;
        if ((uint16_t)(second.height + 19u) > size.height) {
            size.height = (uint8_t)(second.height + 19u);
        }
        break;
    }
    case CALCULATOR_UI_LAYOUT_ROW:
        first = document_measure_internal(node->first, font, text_font);
        second = document_measure_internal(node->second, font, text_font);
        size.width = (uint16_t)(first.width + second.width + 1u);
        size.height = first.height > second.height ? first.height : second.height;
        break;
    case CALCULATOR_UI_LAYOUT_PARENTHESES:
        first = document_measure_internal(node->first, font, text_font);
        size.width = (uint16_t)(first.width + 8u);
        size.height = (uint8_t)(first.height + 2u);
        break;
    case CALCULATOR_UI_LAYOUT_OPEN_PARENTHESIS:
        first = document_measure_internal(node->first, font, text_font);
        size.width = (uint16_t)(first.width + 4u);
        size.height = (uint8_t)(first.height + 2u);
        break;
    case CALCULATOR_UI_LAYOUT_GROUP:
        size = document_measure_internal(node->first, font, text_font);
        break;
    case CALCULATOR_UI_LAYOUT_PLACEHOLDER:
        size.width = 8u;
        size.height = 12u;
        break;
    default:
        break;
    }
    return size;
}

bool calculator_ui_document_contains_non_ascii(
    const calculator_ui_layout_node_t *node)
{
    if (node == NULL) return false;
    if (node->type == CALCULATOR_UI_LAYOUT_TEXT &&
        calculator_ui_text_contains_non_ascii(node->text)) return true;
    return calculator_ui_document_contains_non_ascii(node->first) ||
           calculator_ui_document_contains_non_ascii(node->second) ||
           calculator_ui_document_contains_non_ascii(node->third);
}

bool calculator_ui_document_measure(
    const calculator_ui_layout_node_t *node,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font,
    calculator_ui_document_metrics_t *metrics)
{
    if (node == NULL || metrics == NULL) return false;
    *metrics = document_measure_internal(node, font, text_font);
    return metrics->height != 0u;
}

static void draw_document_frame(d991_lcd_t *lcd, int16_t x, int16_t top,
                                uint16_t width, uint16_t height, bool black)
{
    int16_t right = (int16_t)(x + width - 1u);
    int16_t bottom = (int16_t)(top + height - 1u);
    d991_lcd_draw_line(lcd, x, top, right, top, black);
    d991_lcd_draw_line(lcd, x, bottom, right, bottom, black);
    d991_lcd_draw_line(lcd, x, top, x, bottom, black);
    d991_lcd_draw_line(lcd, right, top, right, bottom, black);
}

static void draw_integral_symbol(d991_lcd_t *lcd, int16_t x, int16_t top,
                                 bool black)
{
    d991_lcd_draw_line(lcd, x + 6, top, x + 3, top + 2, black);
    d991_lcd_draw_line(lcd, x + 3, top + 2, x + 3, top + 20, black);
    d991_lcd_draw_line(lcd, x + 3, top + 20, x, top + 23, black);
    set_pixel(lcd, x + 5, top, black);
    set_pixel(lcd, x + 1, top + 23, black);
}

static void document_draw_top(
    d991_lcd_t *lcd, int16_t x, int16_t top,
    const calculator_ui_layout_node_t *node,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool foreground_black)
{
    calculator_ui_document_metrics_t size;
    calculator_ui_document_metrics_t first;
    calculator_ui_document_metrics_t second;
    calculator_ui_document_metrics_t third;
    int16_t child_x;
    if (node == NULL) return;
    size = document_measure_internal(node, font, text_font);
    switch (node->type) {
    case CALCULATOR_UI_LAYOUT_TEXT:
        calculator_ui_text_draw(lcd, x, (int16_t)(top + size.height - 1u),
                                node->text, font, text_font, false,
                                foreground_black, false);
        break;
    case CALCULATOR_UI_LAYOUT_FRACTION:
        first = document_measure_internal(node->first, font, text_font);
        second = document_measure_internal(node->second, font, text_font);
        child_x = (int16_t)(x + (size.width - first.width) / 2u);
        document_draw_top(lcd, child_x, top, node->first, font, text_font,
                          foreground_black);
        d991_lcd_draw_line(lcd, x, top + first.height + 1,
                          x + (int16_t)size.width - 1, top + first.height + 1,
                          foreground_black);
        child_x = (int16_t)(x + (size.width - second.width) / 2u);
        document_draw_top(lcd, child_x, top + first.height + 3, node->second,
                          font, text_font, foreground_black);
        break;
    case CALCULATOR_UI_LAYOUT_ROOT: {
        int16_t bottom;
        int16_t overbar_y = (int16_t)(top + 1);
        first = document_measure_internal(node->first, font, text_font);
        child_x = node->second == NULL ? x : (int16_t)(x + 4);
        if (node->second != NULL) {
            document_draw_top(lcd, x, top, node->second, font, text_font,
                              foreground_black);
        }
        /* The radical stretches on the y axis with its content: the rising
           stroke reaches the bottom of the tallest child, so a fraction or
           tall power inside grows the whole root, like the FX-991. */
        bottom = (int16_t)(top + size.height - 1u);
        d991_lcd_draw_line(lcd, child_x, bottom - 2, child_x + 2, bottom,
                          foreground_black);
        d991_lcd_draw_line(lcd, child_x + 2, bottom, child_x + 5, overbar_y,
                          foreground_black);
        d991_lcd_draw_line(lcd, child_x + 5, overbar_y,
                          child_x + 5 + (int16_t)first.width, overbar_y,
                          foreground_black);
        document_draw_top(lcd, child_x + 6, top + 3, node->first, font,
                          text_font, foreground_black);
        break;
    }
    case CALCULATOR_UI_LAYOUT_POWER: {
        uint8_t base_offset = power_base_offset(node, font, text_font);
        first = document_measure_internal(node->first, font, text_font);
        if (is_empty_slot(node->second)) {
            document_draw_top(lcd, x, (int16_t)(top + 4), node->first, font,
                              text_font, foreground_black);
            draw_document_frame(lcd, (int16_t)(x + first.width + 1u), top,
                                5u, 7u, foreground_black);
            break;
        }
        if (script_exponent_text(node->second)) {
            document_draw_top(lcd, x, (int16_t)(top + base_offset), node->first,
                              font, text_font, foreground_black);
            draw_script_exponent(lcd, (int16_t)(x + first.width), top,
                                 node->second->text, foreground_black);
        } else {
            second = document_measure_internal(node->second, font, text_font);
            document_draw_top(lcd, x, (int16_t)(top + base_offset), node->first,
                              font, text_font, foreground_black);
            document_draw_top(lcd, (int16_t)(x + first.width + 1), top,
                              node->second, font, text_font, foreground_black);
        }
        break;
    }
    case CALCULATOR_UI_LAYOUT_INTEGRAL:
        first = document_measure_internal(node->first, font, text_font);
        second = document_measure_internal(node->second, font, text_font);
        third = document_measure_internal(node->third, font, text_font);
        draw_integral_symbol(lcd, x, top + 2, foreground_black);
        document_draw_top(lcd,
            x + 7 + (int16_t)(document_max_width(second.width, third.width) - third.width),
            top, node->third, font, text_font, foreground_black);
        document_draw_top(lcd,
            x + 7 + (int16_t)(document_max_width(second.width, third.width) - second.width),
            top + 19, node->second, font, text_font, foreground_black);
        document_draw_top(lcd,
            x + (int16_t)document_max_width(second.width, third.width) + 13,
            top + (int16_t)(size.height - first.height) / 2, node->first,
            font, text_font, foreground_black);
        {
            calculator_ui_text_metrics_t dx;
            if (calculator_ui_text_measure("dx", font, text_font, false, &dx)) {
                calculator_ui_text_draw(lcd,
                    (int16_t)(x + (int16_t)document_max_width(second.width,
                                 third.width) + 13 + first.width + 1),
                    (int16_t)(top + (int16_t)(size.height - first.height) / 2 +
                              first.height - 1u),
                    "dx", font, text_font, false, foreground_black, false);
            }
        }
        break;
    case CALCULATOR_UI_LAYOUT_ROW:
        first = document_measure_internal(node->first, font, text_font);
        second = document_measure_internal(node->second, font, text_font);
        document_draw_top(lcd, x, top + (int16_t)(size.height - first.height) / 2,
                          node->first, font, text_font, foreground_black);
        document_draw_top(lcd, x + (int16_t)first.width + 1,
                          top + (int16_t)(size.height - second.height) / 2,
                          node->second, font, text_font, foreground_black);
        break;
    case CALCULATOR_UI_LAYOUT_PARENTHESES:
        first = document_measure_internal(node->first, font, text_font);
        d991_lcd_draw_line(lcd, x + 3, top, x + 1, top + 2, foreground_black);
        d991_lcd_draw_line(lcd, x + 1, top + 2, x + 1,
                          top + first.height - 1, foreground_black);
        d991_lcd_draw_line(lcd, x + 1, top + first.height - 1,
                          x + 3, top + first.height + 1, foreground_black);
        d991_lcd_draw_line(lcd, x + first.width + 4, top,
                          x + first.width + 6, top + 2, foreground_black);
        d991_lcd_draw_line(lcd, x + first.width + 6, top + 2,
                          x + first.width + 6, top + first.height - 1,
                          foreground_black);
        d991_lcd_draw_line(lcd, x + first.width + 6, top + first.height - 1,
                          x + first.width + 4, top + first.height + 1,
                          foreground_black);
        document_draw_top(lcd, x + 4, top + 1, node->first, font, text_font,
                          foreground_black);
        break;
    case CALCULATOR_UI_LAYOUT_OPEN_PARENTHESIS:
        first = document_measure_internal(node->first, font, text_font);
        d991_lcd_draw_line(lcd, x + 3, top, x + 1, top + 2, foreground_black);
        d991_lcd_draw_line(lcd, x + 1, top + 2, x + 1,
                          top + first.height - 1, foreground_black);
        d991_lcd_draw_line(lcd, x + 1, top + first.height - 1,
                          x + 3, top + first.height + 1, foreground_black);
        document_draw_top(lcd, x + 4, top + 1, node->first, font, text_font,
                          foreground_black);
        break;
    case CALCULATOR_UI_LAYOUT_GROUP:
        document_draw_top(lcd, x, top, node->first, font, text_font,
                          foreground_black);
        break;
    case CALCULATOR_UI_LAYOUT_PLACEHOLDER:
        draw_document_frame(lcd, x, top, 8u, 11u, foreground_black);
        break;
    default:
        break;
    }
}

void calculator_ui_document_draw(
    d991_lcd_t *lcd, int16_t x, int16_t lower_left_y,
    const calculator_ui_layout_node_t *node,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool foreground_black)
{
    calculator_ui_document_metrics_t size;
    if (lcd == NULL || node == NULL) return;
    size = document_measure_internal(node, font, text_font);
    if (size.height == 0u) return;
    document_draw_top(lcd, x, (int16_t)(lower_left_y - size.height + 1u),
                      node, font, text_font, foreground_black);
}
