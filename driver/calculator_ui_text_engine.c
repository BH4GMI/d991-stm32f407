#include "calculator_ui_text_engine.h"
#ifdef D991_QEMU_BOARD
#include "qemu_trace.h"
#endif
#if defined(D991_UI_TEXT_TRACE_OVERFLOW)
#include <stdio.h>
#endif

#include "calculator_ui_small_ascii_font.h"
#include "calculator_ui_symbol_font.h"
#include "calculator_ui_latin_font.h"
#include "calculator_ui_zh_font.h"
#include "../assets/fonts/ascii/large_formula_7x13_rows.h"
#include "../assets/fonts/ascii/large_formula_symbols.h"
#include "../assets/fonts/ascii/large_math_variables.h"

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
           codepoint == 0x00b9u || codepoint == 0x00b2u ||
           codepoint == 0x00b3u || codepoint == 0x2070u ||
           (codepoint >= 0x2074u && codepoint <= 0x2079u) ||
           (codepoint >= 0x2080u && codepoint <= 0x2089u) ||
           codepoint == 0x1d62u || codepoint == 0x2071u;
}

/* Retain the numeric-script grammar accepted by existing documents. */
bool calculator_ui_layout_is_numeric_script(const calculator_ui_layout_node_t *node)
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

uint16_t calculator_ui_script_prefix_advance(const char *text, uint16_t byte_count)
{
    uint16_t width = 0u;
    while (text && *text && byte_count--) {
        const calculator_ui_small_glyph_t *glyph =
            calculator_ui_small_ascii_glyph((uint32_t)(uint8_t)*text);
        if (glyph) width = (uint16_t)(width + glyph->width + 1u);
        ++text;
    }
    return width;
}

static uint16_t script_exponent_width(const calculator_ui_layout_node_t *node)
{
    uint16_t width=calculator_ui_script_prefix_advance(node->text,UINT16_MAX);
    return width ? (uint16_t)(width - 1u) : 0u;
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
        if (glyph) x = (int16_t)(x + glyph->width + 1u);
        ++text;
    }
}

/* One primary digit face, independent of the surrounding text mode. */
static bool load_digit_glyph(uint32_t codepoint, calculator_ui_glyph_t *glyph)
{
    const calculator_ui_small_glyph_t *digit;
    unsigned row;
    if (codepoint < '0' || codepoint > '9') return false;
    digit = calculator_ui_small_ascii_glyph(codepoint);
    memset(glyph, 0, sizeof(*glyph));
    glyph->width = 5u;
    glyph->height = 8u;
    glyph->advance = 6u;
    for (row = 0; row < 8u; ++row) glyph->rows[row] = digit->rows[row] << 11u;
    return true;
}

static bool load_glyph(const calculator_ui_font_provider_t *font,
                       uint32_t codepoint, bool mixed,
                       calculator_ui_glyph_t *glyph)
{
    const calculator_ui_font_provider_t *builtin_zh =
        calculator_ui_builtin_zh_font();
    bool loaded = false;
    const calculator_ui_small_glyph_t *symbol;
    if (load_digit_glyph(codepoint, glyph)) return true;
    if(codepoint==(uint32_t)'*')codepoint=0x00d7u;
    /* Text-mode theta uses the same bitmap and mathematical baseline geometry
       as formula glyphs; its 10-row cell has two empty rows under the ink. */
    if (codepoint == 0x03b8u &&
        calculator_ui_math_glyph_read(codepoint, false, glyph)) return true;
    symbol=calculator_ui_symbol_glyph(codepoint);
    if(symbol!=NULL) {
        uint8_t row;
        memset(glyph,0,sizeof(*glyph));
        glyph->width=symbol->width;glyph->height=symbol->height;
        glyph->advance=(uint8_t)(symbol->width+1u);
        for(row=0;row<symbol->height;++row)
            glyph->rows[row]=(uint16_t)(symbol->rows[row]<<(16u-symbol->width));
        return true;
    }
    if (codepoint >= TEXT_ASCII_FIRST && codepoint <= TEXT_ASCII_LAST) {
        loaded = read_provider_glyph(calculator_ui_builtin_latin_font(), codepoint, glyph, false);
        if (loaded) align_mixed_glyph(codepoint, glyph);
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

static bool load_compact_ascii_glyph(uint32_t codepoint,
                                     calculator_ui_glyph_t *glyph)
{
    if (codepoint < TEXT_ASCII_FIRST || codepoint > TEXT_ASCII_LAST) return false;
    return load_glyph(NULL, codepoint, false, glyph);
}

static bool load_large_formula_glyph(uint32_t codepoint, calculator_ui_glyph_t *glyph)
{
    unsigned index;
    if ((codepoint >= 'X' && codepoint <= 'Z') || (codepoint >= 'x' && codepoint <= 'z')) {
        index = codepoint <= 'Z' ? codepoint - 'X' : 3u + codepoint - 'x';
        memset(glyph, 0, sizeof(*glyph));
        glyph->width = large_math_variables[index].width;
        glyph->height = 15u;
        glyph->advance = (uint8_t)(glyph->width + 1u);
        glyph->y_offset = 4;
        memcpy(glyph->rows, large_math_variables[index].rows,
               sizeof(large_math_variables[index].rows));
        return true;
    }
    if (codepoint == '*') codepoint = 0x00d7u;
    if (codepoint == 0x2212u) codepoint = '-';
    if (codepoint >= '0' && codepoint <= '9') index = codepoint - '0';
    else if (codepoint >= 'A' && codepoint <= 'Z') index = codepoint - 'A' + 10u;
    else if (codepoint >= 'a' && codepoint <= 'w') index = codepoint - 'a' + 36u;
    else {
        for (size_t i = 0; i < sizeof(large_formula_symbols) / sizeof(large_formula_symbols[0]); ++i) {
            if (large_formula_symbols[i].codepoint != codepoint) continue;
            memset(glyph, 0, sizeof(*glyph));
            glyph->width = large_formula_symbols[i].width;
            glyph->height = 13u;
            glyph->advance = (uint8_t)(glyph->width + 1u);
            glyph->y_offset = 3;
            for (uint8_t row = 0; row < glyph->height; ++row) {
                glyph->rows[row] = (uint16_t)(large_formula_symbols[i].rows[row]
                                              << (16u - glyph->width));
            }
            return true;
        }
        return false;
    }

    if (!calculator_ui_unpack_msb_glyph(large_formula_rows[index], 7u, 13u, 8u, glyph))
        return false;
    glyph->y_offset = 3;
    return true;
}

/* All measurement, diagnosis and painting consume the same styled provider. */
static bool load_styled_glyph(const calculator_ui_font_provider_t *font,
    uint32_t cp,bool mixed,calculator_ui_text_font_t style,calculator_ui_glyph_t *g)
{
    if(style==CALCULATOR_UI_TEXT_FONT_SCRIPT)
        return calculator_ui_math_glyph_read(cp,true,g);
    if(style==CALCULATOR_UI_TEXT_FONT_MATH && calculator_ui_math_glyph_read(cp,false,g))
        return true;
    if(style==CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII && load_compact_ascii_glyph(cp,g))
        return true;
    if(style==CALCULATOR_UI_TEXT_FONT_FORMULA_LARGE && load_large_formula_glyph(cp,g))
        return true;
    return load_glyph(font,cp,mixed,g);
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
                          bool mixed, calculator_ui_text_font_t style, bool han_spacing,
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
        if (codepoint == 0x1du) {
            previous_han = false;
            continue;
        }
        current_han = is_han(codepoint);
        if (han_spacing && previous_han && current_han) ++pen;
        if (!load_styled_glyph(font,codepoint,mixed,style,&glyph) &&
            !load_styled_glyph(font,'?',mixed,style,&glyph)) return false;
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
                         text_font,
                         han_spacing, metrics);
}

uint8_t calculator_ui_text_ink_height(
    const char *text, const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font)
{
    int16_t top,bottom;
    return calculator_ui_text_vertical_bounds(text,font,text_font,&top,&bottom)?
        (uint8_t)(bottom-top+1):0;
}

bool calculator_ui_text_vertical_bounds(
    const char *text, const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, int16_t *top, int16_t *bottom)
{
    const char *cursor = text;
    bool mixed = mixed_mode(text, text_font), ink = false;
    if (text == NULL || top == NULL || bottom == NULL) return false;
    *top = 0; *bottom = 0;
    while (*cursor) {
        uint32_t cp = decode_utf8(&cursor, NULL);
        calculator_ui_glyph_t glyph;
        unsigned row;
        if (cp == 0x1du) continue;
        if (!load_styled_glyph(font,cp,mixed,text_font,&glyph)) return false;
        for (row = 0; row < glyph.height; ++row) if (glyph.rows[row]) {
            int16_t y = (int16_t)(1 - (int)glyph.height + glyph.y_offset + (int)row);
            if (!ink || y < *top) *top = y;
            if (!ink || y > *bottom) *bottom = y;
            ink = true;
        }
    }
    return true;
}

bool calculator_ui_text_read_glyph(uint32_t cp,const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t mode,calculator_ui_glyph_t *glyph)
{
    return load_styled_glyph(font,cp,mode==CALCULATOR_UI_TEXT_FONT_MIXED||
        (mode==CALCULATOR_UI_TEXT_FONT_AUTO&&cp>=128u),mode,glyph);
}

bool calculator_ui_text_ink_bounds(const char *text,const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t mode,bool spacing,calculator_ui_ink_bounds_t *b)
{
    const char *cursor=text;int32_t pen=0;bool previous_han=false;
    if(!text||!b)return false;
    const bool mixed = mixed_mode(text,mode);
    memset(b,0,sizeof(*b));
    while(*cursor) {
        uint32_t cp=decode_utf8(&cursor,NULL);calculator_ui_glyph_t g;unsigned row;
        uint16_t columns=0,mask;int first=-1,last=-1;
        bool han=is_han(cp);
        if(cp==0x1du){previous_han=false;continue;}
        if(spacing&&previous_han&&han)++pen;
        if(!load_styled_glyph(font,cp,mixed,mode,&g))return false;
        mask=(uint16_t)(0xffffu<<(16u-g.width));
        /* OR the rows once: finding horizontal ink edges need not inspect
           every pixel of every row, and needs no font-specific cache. */
        for(row=0;row<g.height;++row) {
            uint16_t bits=(uint16_t)(g.rows[row]&mask);
            if(bits){if(first<0)first=(int)row;last=(int)row;columns|=bits;}
        }
        if(columns) {
            unsigned lc=0,rc=g.width-1u;
            int32_t l,r;int t,d;
            while(!(columns&(0x8000u>>lc)))++lc;
            while(!(columns&(0x8000u>>rc)))--rc;
            l=pen+g.x_offset+(int)lc;r=pen+g.x_offset+(int)rc;
            t=1-(int)g.height+g.y_offset+first;d=1-(int)g.height+g.y_offset+last;
            if(l<INT16_MIN||r>INT16_MAX)return false;
            if(!b->has_ink||l<b->left)b->left=(int16_t)l;
            if(!b->has_ink||r>b->right)b->right=(int16_t)r;
            if(!b->has_ink||t<b->top)b->top=(int16_t)t;
            if(!b->has_ink||d>b->bottom)b->bottom=(int16_t)d;
            b->has_ink=1;
        }
        pen+=g.advance;if(pen>INT16_MAX)return false;
        previous_han=han;
    }
    b->advance=(uint16_t)pen;return true;
}

bool calculator_ui_text_caret_bounds(const char *text,uint16_t byte_offset,
    const calculator_ui_font_provider_t *font,calculator_ui_text_font_t mode,
    int16_t *top,int16_t *bottom)
{
    const char *cursor=text;
    char selected[5]="8";
    if(!text||!top||!bottom)return false;
    while(*cursor) {
        const char *start=cursor;
        uint32_t cp=decode_utf8(&cursor,NULL);
        size_t length=(size_t)(cursor-start);
        if(cp==0x1du||cp==' ')continue;
        if(length>4)return false;
        memcpy(selected,start,length);selected[length]=0;
        if((size_t)(cursor-text)>byte_offset)break;
    }
    return calculator_ui_text_vertical_bounds(selected,font,mode,top,bottom);
}

/* Rows the tallest glyph of `text` paints below its baseline.  A Han glyph
   carries y_offset = 1, so its bitmap ends two rows under the baseline, while
   the large ASCII set ends above it.  The draw loop skips any glyph whose
   bitmap would leave the panel, so callers asking for a baseline too close to
   the bottom edge would lose whole characters; this lets the engine move such
   text up by exactly the amount needed instead of dropping it. */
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
        if (codepoint == 0x1du) continue;
        if (codepoint == (uint32_t)'?') ++diagnostics->question_mark_count;
        if (!load_styled_glyph(font,codepoint,mixed,text_font,&glyph)) {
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
                       text_font,
                       han_spacing, &metrics)) return 0u;
    return metrics.advance;
}

uint16_t calculator_ui_text_fit_ascii(
    const char *text, uint16_t width, const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font)
{
    uint16_t used = 0;
    uint32_t advance = 0;
    const bool mixed = text_font == CALCULATOR_UI_TEXT_FONT_MIXED;
    for (; text[used] != '\0'; ++used) {
        uint8_t cp = (uint8_t)text[used];
        calculator_ui_glyph_t glyph;
        if (cp >= 0x80u) return 0;
        if (cp == 0x1du) continue;
        if (!load_styled_glyph(font, cp, mixed, text_font, &glyph) &&
            !load_styled_glyph(font, '?', mixed, text_font, &glyph)) return 0;
        advance += glyph.advance;
        if (advance > width) return used == 0u ? 1u : used;
        if (used == UINT16_MAX - 1u) return UINT16_MAX;
    }
    return used;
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

static void text_draw_internal(
    d991_lcd_t *lcd, int16_t x, int16_t baseline_y, const char *text,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool han_spacing,
    bool foreground_black, bool opaque, bool clipped,
    int16_t clip_x,int16_t clip_y,uint16_t clip_width,uint16_t clip_height)
{
    const char *cursor = text;
    bool mixed = mixed_mode(text, text_font);
    bool previous_han = false;
    calculator_ui_text_metrics_t metrics;
    uint8_t height;
    int16_t pen = x;
#ifdef D991_QEMU_BOARD
    const char *visible_start = NULL, *visible_end = NULL;
    int16_t visible_x = x;
#endif
    if (lcd == NULL || text == NULL) return;
    if (!calculator_ui_text_measure(text, font, text_font, han_spacing,
                                    &metrics)) return;
    /* Leave a two-pixel safety margin above top-aligned text.  At the LCD
       glass edge the first raster row can be shaved by the panel border, so
       row zero/one are not a reliable place for the top of a glyph.  Keep the
       rule here so every caller, including formula-layout helpers, obeys it.
       The margin is measured against the glyph ink, not the font's cell
       height: a 12 px Han glyph inside a 13 px cell used to be pushed one row
       lower than necessary and then collided with the row below it. */
    if (!clipped && baseline_y >= 0 && metrics.height != 0u &&
        baseline_y < (int16_t)(metrics.height + 1u)) {
        baseline_y = (int16_t)(metrics.height + 1u);
    }
    /* Mirror rule for the bottom edge.  Graphics row 0 is the raw icon row,
       so the drawable area is y = 0 .. D991_LCD_GRAPHICS_HEIGHT - 1 and every
       glyph's ink ends on its baseline.  A request at baseline 63 therefore
       mapped onto a row that does not exist and the per-glyph fit test below
       skipped the whole string, which is why some bottom hints never showed
       up.  Clamping to the last existing row makes any baseline visible. */
    if (!clipped && baseline_y >= (int16_t)D991_LCD_GRAPHICS_HEIGHT) {
        baseline_y = (int16_t)(D991_LCD_GRAPHICS_HEIGHT - 1u);
    }
    height = metrics.height;
    while (*cursor != '\0' && pen < (int16_t)D991_LCD_WIDTH) {
#ifdef D991_QEMU_BOARD
        const char *glyph_start = cursor;
#endif
        uint32_t codepoint = decode_utf8(&cursor, NULL);
        calculator_ui_glyph_t glyph;
        bool current_han = is_han(codepoint);
        uint8_t row;
        uint8_t column;
        int16_t bitmap_x;
        int16_t bitmap_top;
        if (codepoint == 0x1du) {
            previous_han = false;
            continue;
        }
        if (han_spacing && previous_han && current_han) {
            if (opaque) fill_cell(lcd, pen, baseline_y, 1u, height, !foreground_black);
            ++pen;
        }
        if (!load_styled_glyph(font,codepoint,mixed,text_font,&glyph) &&
            !load_styled_glyph(font,'?',mixed,text_font,&glyph)) break;
        bitmap_x = (int16_t)(pen + glyph.x_offset);
        bitmap_top = (int16_t)(baseline_y - (int16_t)glyph.height + 1 +
                               glyph.y_offset);
        /* A glyph is drawn only when its whole ink fits on the display.
           Clipping would silently remove part of the ink (a digit missing a
           stroke is worse than an absent digit), so a glyph that crosses any
           edge is skipped rather than painted pixel by pixel.  The test uses
           the ink extent, not the font cell: a 12-row cell whose punctuation
           ink occupies the bottom four rows still fits on the last text line,
           while its empty cell rows would otherwise push it off the display. */
        {
            int16_t ink_first_row = -1, ink_last_row = -1;
            int16_t ink_first_col = -1, ink_last_col = -1;
            int16_t ink_top, ink_bottom, ink_left, ink_right;
            for (row = 0u; row < glyph.height; ++row) {
                if (glyph.rows[row] == 0u) continue;
                if (ink_first_row < 0) ink_first_row = (int16_t)row;
                ink_last_row = (int16_t)row;
                for (column = 0u; column < glyph.width; ++column) {
                    if ((glyph.rows[row] &
                         (uint16_t)(0x8000u >> column)) != 0u) {
                        if (ink_first_col < 0 || column < ink_first_col)
                            ink_first_col = (int16_t)column;
                        if (ink_last_col < 0 || column > ink_last_col)
                            ink_last_col = (int16_t)column;
                    }
                }
            }
            if (ink_first_row < 0 || ink_first_col < 0) {
                pen = (int16_t)(pen + glyph.advance);
                previous_han = current_han;
                continue;
            }
            ink_top = (int16_t)(bitmap_top + ink_first_row);
            ink_bottom = (int16_t)(bitmap_top + ink_last_row);
            ink_left = (int16_t)(bitmap_x + ink_first_col);
            ink_right = (int16_t)(bitmap_x + ink_last_col);
            if ((!clipped && (ink_left < 0 || ink_top < 0 ||
                ink_right >= (int16_t)D991_LCD_WIDTH ||
                ink_bottom >= (int16_t)D991_LCD_GRAPHICS_HEIGHT)) ||
                (clipped && (ink_right < clip_x || ink_bottom < clip_y ||
                 ink_left >= clip_x+(int)clip_width ||
                 ink_top >= clip_y+(int)clip_height))) {
#if defined(D991_UI_TEXT_TRACE_OVERFLOW)
                /* Host-only audit hook: a glyph that does not fit is skipped
                   whole, so the frame looks like missing characters.  The
                   preview target builds with this define to list every such
                   call site. */
                fprintf(stderr,
                        "TEXTDROP text=[%s] cp=U+%04lX pen=%d baseline=%d "
                        "bitmap_x=%d top=%d w=%u h=%u\n",
                        text, (unsigned long)codepoint, (int)pen,
                        (int)baseline_y, (int)bitmap_x, (int)bitmap_top,
                        (unsigned)glyph.width, (unsigned)glyph.height);
#endif
                pen = (int16_t)(pen + glyph.advance);
                previous_han = current_han;
                continue;
            }
        }
        if (opaque) {
            fill_cell(lcd, pen, baseline_y, glyph.advance, height,
                      !foreground_black);
        }
#ifdef D991_QEMU_BOARD
        if (visible_start == NULL) {
            visible_start = glyph_start;
            visible_x = pen;
        }
        visible_end = cursor;
#endif
        for (row = 0u; row < glyph.height; ++row) {
            for (column = 0u; column < glyph.width; ++column) {
                if ((glyph.rows[row] & (uint16_t)(0x8000u >> column)) != 0u) {
                    int16_t px=(int16_t)(bitmap_x+column),py=(int16_t)(bitmap_top+row);
                    if(px>=clip_x&&py>=clip_y&&px<clip_x+(int)clip_width&&py<clip_y+(int)clip_height)
                        set_pixel(lcd,px,py,foreground_black);
                }
            }
        }
        pen = (int16_t)(pen + glyph.advance);
        previous_han = current_han;
    }
#ifdef D991_QEMU_BOARD
    if (visible_start != NULL)
        d991_qemu_trace_text(visible_x, baseline_y, visible_start,
                            (size_t)(visible_end - visible_start), foreground_black);
#endif
}

void calculator_ui_text_draw(
    d991_lcd_t *lcd, int16_t x, int16_t baseline_y, const char *text,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool han_spacing,
    bool foreground_black, bool opaque)
{
    text_draw_internal(lcd,x,baseline_y,text,font,text_font,han_spacing,
                       foreground_black,opaque,false,0,0,D991_LCD_WIDTH,D991_LCD_GRAPHICS_HEIGHT);
}

void calculator_ui_text_draw_clipped(
    d991_lcd_t *lcd, int16_t x, int16_t baseline_y, const char *text,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool han_spacing, bool foreground_black)
{
    text_draw_internal(lcd,x,baseline_y,text,font,text_font,han_spacing,
                       foreground_black,false,true,0,0,D991_LCD_WIDTH,D991_LCD_GRAPHICS_HEIGHT);
}

void calculator_ui_text_draw_region(
    d991_lcd_t *lcd,int16_t x,int16_t baseline_y,const char *text,
    const calculator_ui_font_provider_t *font,calculator_ui_text_font_t text_font,
    bool han_spacing,bool black,int16_t clip_x,int16_t clip_y,uint16_t clip_width,uint16_t clip_height)
{
    text_draw_internal(lcd,x,baseline_y,text,font,text_font,han_spacing,black,false,true,
        clip_x,clip_y,clip_width,clip_height);
}

static uint16_t document_max_width(uint16_t first, uint16_t second)
{
    return first > second ? first : second;
}

static const calculator_ui_layout_node_t *script_content(const calculator_ui_layout_node_t *node)
{
    while (node != NULL && node->type == CALCULATOR_UI_LAYOUT_GROUP) node = node->first;
    return node;
}

void calculator_ui_script_geometry(
    const calculator_ui_layout_node_t *node,
    const calculator_ui_font_provider_t *font, calculator_ui_text_font_t text_font,
    calculator_ui_script_geometry_t *g)
{
    calculator_ui_document_metrics_t base, exponent;
    if (g == NULL) return;
    memset(g, 0, sizeof(*g));
    if (node == NULL || (node->type != CALCULATOR_UI_LAYOUT_POWER &&
                         node->type != CALCULATOR_UI_LAYOUT_SUBSCRIPT)) return;
    base = document_measure_internal(node->first, font, text_font);
    g->script = node->type == CALCULATOR_UI_LAYOUT_SUBSCRIPT ?
        script_content(node->second) : node->second;
    g->placeholder = is_empty_slot(node->second);
    /* Reserve the two-pixel insertion caret beside the base. Otherwise its
       end position paints over the exponent or the empty exponent frame. */
    g->script_x = (uint16_t)(base.width + 2u);
    g->script_font = text_font;
    if (text_font == CALCULATOR_UI_TEXT_FONT_FORMULA_LARGE ||
        text_font == CALCULATOR_UI_TEXT_FONT_SCRIPT) {
        bool large = text_font == CALCULATOR_UI_TEXT_FONT_FORMULA_LARGE;
        int16_t shift = node->type == CALCULATOR_UI_LAYOUT_POWER ?
            (large ? -7 : -4) : (large ? 4 : 3);
        g->script_font = CALCULATOR_UI_TEXT_FONT_SCRIPT;
        exponent = g->placeholder ? (calculator_ui_document_metrics_t){5u, 7u, 5} :
            document_measure_internal(node->second, font, g->script_font);
        int16_t script_top = (int16_t)(base.baseline + shift - exponent.baseline);
        g->base_y = script_top < 0 ? (uint8_t)-script_top : 0u;
        g->script_y = script_top > 0 ? (uint8_t)script_top : 0u;
        g->size.baseline = (int16_t)(g->base_y + base.baseline);
        g->size.width = (uint16_t)(g->script_x + exponent.width);
        g->size.height = (uint8_t)document_max_width(
            (uint16_t)(g->base_y + base.height), (uint16_t)(g->script_y + exponent.height));
        return;
    }
    exponent = document_measure_internal(node->second, font, text_font);
    g->numeric = calculator_ui_layout_is_numeric_script(g->script);
    g->size.width = (uint16_t)(g->script_x + (g->placeholder ? 6u :
        g->numeric ? script_exponent_width(g->script) : exponent.width + 1u));
    if (node->type == CALCULATOR_UI_LAYOUT_POWER) {
        /* Preserve the existing painted rise; the caret now uses it too. */
        g->base_y = g->placeholder ? 4u : (uint8_t)((exponent.height + 1u) / 2u);
        g->size.height = (uint8_t)(base.height + g->base_y);
    } else {
        g->script_y = g->placeholder ? (uint8_t)(base.height - 2u) :
            g->numeric ? (uint8_t)(base.height - 5u) : 5u;
        g->size.height = (uint8_t)(base.height + 5u);
    }
}

void calculator_ui_derivative_geometry(
    const calculator_ui_layout_node_t *node,
    const calculator_ui_font_provider_t *font, calculator_ui_text_font_t text_font,
    calculator_ui_derivative_geometry_t *g)
{
    calculator_ui_document_metrics_t body = document_measure_internal(node->first, font, text_font);
    calculator_ui_document_metrics_t point = document_measure_internal(node->second, font,
        CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII);
    calculator_ui_text_metrics_t numerator, denominator, condition;
    uint8_t core_height, condition_height;
    calculator_ui_text_measure("d", font, CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII, false, &numerator);
    calculator_ui_text_measure("dx", font, CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII, false, &denominator);
    calculator_ui_text_measure("x=", font, CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII, false, &condition);
    memset(g, 0, sizeof(*g));
    g->operator_width = denominator.width;
    g->numerator_baseline = (uint8_t)(numerator.height - 1u);
    g->rule_y = (uint8_t)(numerator.height + 1u);
    g->denominator_baseline = (uint8_t)(g->rule_y + 2u + denominator.height);
    core_height = (uint8_t)(g->denominator_baseline + 1u);
    if (body.height + 2u > core_height) core_height = (uint8_t)(body.height + 2u);
    g->function_x = (uint16_t)(g->operator_width + 8u);
    g->function_y = (uint8_t)((core_height - body.height) / 2u);
    g->bracket_top = (uint8_t)(g->function_y - 1u);
    g->bracket_bottom = (uint8_t)(g->function_y + body.height);
    g->bar_x = (uint16_t)(g->function_x + body.width + 7u);
    condition_height = point.height > condition.height ? point.height : condition.height;
    g->condition_y = (uint8_t)(core_height - 5u);
    g->point_y = (uint8_t)(g->condition_y + condition_height - point.height);
    g->point_x = (uint16_t)(g->bar_x + 3u + condition.width);
    g->size.width = (uint16_t)(g->point_x + point.width);
    g->size.height = (uint8_t)(g->condition_y + condition_height);
    g->size.baseline = (int16_t)(g->function_y + body.baseline);
}

static calculator_ui_document_metrics_t document_measure_internal(
    const calculator_ui_layout_node_t *node,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font)
{
    calculator_ui_document_metrics_t size = {0};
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
            {
                int16_t ink_top,ink_bottom;
                size.height = text_metrics.height;
                size.baseline = (int16_t)(size.height - 1u);
                if (calculator_ui_text_vertical_bounds(node->text, font, text_font,
                        &ink_top, &ink_bottom)) {
                    size.height = (uint8_t)(ink_bottom - ink_top + 1);
                    size.baseline = (int16_t)-ink_top;
                }
            }
        }
        break;
    case CALCULATOR_UI_LAYOUT_FRACTION:
        first = document_measure_internal(node->first, font, text_font);
        second = document_measure_internal(node->second, font, text_font);
        size.width = (uint16_t)(document_max_width(first.width, second.width) + 4u);
        size.height = (uint8_t)(first.height + second.height + 3u);
        size.baseline = (int16_t)(first.height + (text_font == CALCULATOR_UI_TEXT_FONT_SCRIPT ? 3 : 5));
        break;
    case CALCULATOR_UI_LAYOUT_ROOT:
        first = document_measure_internal(node->first, font, text_font);
        second = document_measure_internal(node->second, font, text_font);
        size.width = (uint16_t)(first.width + (node->second == NULL ? 7u : 11u));
        size.height = (uint8_t)(first.height + 3u);
        size.baseline = (int16_t)(first.baseline + 3);
        if (node->second != NULL && second.height > size.height) size.height = second.height;
        if (size.height < 10u) size.height = 10u;
        break;
    case CALCULATOR_UI_LAYOUT_POWER:
    case CALCULATOR_UI_LAYOUT_SUBSCRIPT: {
        calculator_ui_script_geometry_t g;
        calculator_ui_script_geometry(node, font, text_font, &g);
        size = g.size;
        break;
    }
    case CALCULATOR_UI_LAYOUT_INTEGRAL: {
        calculator_ui_text_metrics_t dx;
        const calculator_ui_text_font_t limit_font =
            CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII;
        first = document_measure_internal(node->first, font, text_font);
        /* Integral limits are scripts. Keep them compact while the integrand
           retains the main formula font, matching the CW display hierarchy. */
        second = document_measure_internal(node->second, font, limit_font);
        third = document_measure_internal(node->third, font, limit_font);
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
        size.baseline = (int16_t)((size.height - first.height) / 2 + first.baseline);
        break;
    }
    case CALCULATOR_UI_LAYOUT_SUM:
    case CALCULATOR_UI_LAYOUT_PRODUCT: {
        const calculator_ui_text_font_t limit_font =
            CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII;
        first=document_measure_internal(node->first,font,text_font);
        second=document_measure_internal(node->second,font,limit_font);
        third=document_measure_internal(node->third,font,limit_font);
        size.width=(uint16_t)(first.width+document_max_width((uint16_t)(second.width+16u),third.width)+6u);
        size.height=first.height > 34u ? first.height : 34u;
        size.baseline = (int16_t)((size.height - first.height) / 2 + first.baseline);
        break;
    }
    case CALCULATOR_UI_LAYOUT_DERIVATIVE: {
        calculator_ui_derivative_geometry_t geometry;
        calculator_ui_derivative_geometry(node, font, text_font, &geometry);
        size = geometry.size;
        break;
    }
    case CALCULATOR_UI_LAYOUT_ROW:
        first = document_measure_internal(node->first, font, text_font);
        second = document_measure_internal(node->second, font, text_font);
        size.width = (uint16_t)(first.width + second.width + 1u);
        if (text_font == CALCULATOR_UI_TEXT_FONT_FORMULA_LARGE ||
            text_font == CALCULATOR_UI_TEXT_FONT_SCRIPT) {
            size.baseline = first.baseline > second.baseline ? first.baseline : second.baseline;
            int16_t first_descent = (int16_t)(first.height - first.baseline);
            int16_t second_descent = (int16_t)(second.height - second.baseline);
            size.height = (uint8_t)(size.baseline +
                (first_descent > second_descent ? first_descent : second_descent));
        } else {
            size.height = first.height > second.height ? first.height : second.height;
        }
        break;
    case CALCULATOR_UI_LAYOUT_PARENTHESES:
        first = document_measure_internal(node->first, font, text_font);
        size.width = (uint16_t)(first.width + 8u);
        size.height = (uint8_t)(first.height + 2u);
        size.baseline = (int16_t)(first.baseline + 1);
        break;
    case CALCULATOR_UI_LAYOUT_OPEN_PARENTHESIS:
        first = document_measure_internal(node->first, font, text_font);
        size.width = (uint16_t)(first.width + 4u);
        size.height = (uint8_t)(first.height + 2u);
        size.baseline = (int16_t)(first.baseline + 1);
        break;
    case CALCULATOR_UI_LAYOUT_GROUP:
        size = document_measure_internal(node->first, font, text_font);
        break;
    case CALCULATOR_UI_LAYOUT_PLACEHOLDER:
        size.width = 8u;
        size.height = 12u;
        size.baseline = 9;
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
    case CALCULATOR_UI_LAYOUT_TEXT: {
        int16_t ink_top=-(int16_t)(size.height-1u),ink_bottom;
        (void)calculator_ui_text_vertical_bounds(node->text,font,text_font,&ink_top,&ink_bottom);
        calculator_ui_text_draw_clipped(lcd, x, (int16_t)(top-ink_top),
                                node->text, font, text_font, false,
                                foreground_black);
        break;
    }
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
    case CALCULATOR_UI_LAYOUT_POWER:
    case CALCULATOR_UI_LAYOUT_SUBSCRIPT: {
        calculator_ui_script_geometry_t g;
        calculator_ui_script_geometry(node, font, text_font, &g);
        document_draw_top(lcd, x, (int16_t)(top + g.base_y), node->first, font,
                          text_font, foreground_black);
        if (g.placeholder)
            draw_document_frame(lcd, (int16_t)(x + g.script_x),
                                (int16_t)(top + g.script_y), 5u, 7u, foreground_black);
        else if (g.numeric)
            draw_script_exponent(lcd, (int16_t)(x + g.script_x),
                                 (int16_t)(top + g.script_y), g.script->text, foreground_black);
        else
            document_draw_top(lcd, (int16_t)(x + g.script_x),
                              (int16_t)(top + g.script_y), node->second, font,
                              g.script_font, foreground_black);
        break;
    }
    case CALCULATOR_UI_LAYOUT_INTEGRAL:
    {
        const calculator_ui_text_font_t limit_font =
            CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII;
        first = document_measure_internal(node->first, font, text_font);
        second = document_measure_internal(node->second, font, limit_font);
        third = document_measure_internal(node->third, font, limit_font);
        draw_integral_symbol(lcd, x, top + 2, foreground_black);
        document_draw_top(lcd,
            x + 7 + (int16_t)(document_max_width(second.width, third.width) - third.width),
            top, node->third, font, limit_font, foreground_black);
        document_draw_top(lcd,
            x + 7 + (int16_t)(document_max_width(second.width, third.width) - second.width),
            top + 19, node->second, font, limit_font, foreground_black);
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
    }
    case CALCULATOR_UI_LAYOUT_SUM:
    case CALCULATOR_UI_LAYOUT_PRODUCT: {
        const calculator_ui_text_font_t limit_font =
            CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII;
        uint16_t limit_width;
        first=document_measure_internal(node->first,font,text_font);
        second=document_measure_internal(node->second,font,limit_font);
        third=document_measure_internal(node->third,font,limit_font);
        limit_width=document_max_width((uint16_t)(second.width+16u),third.width);
        child_x=(int16_t)(x+(limit_width-10u)/2u);
        if (node->type == CALCULATOR_UI_LAYOUT_SUM) {
            static const uint16_t sigma_rows[15] = {
                0x03ffu, 0x0200u, 0x0180u, 0x00c0u, 0x0060u,
                0x0030u, 0x0018u, 0x000cu, 0x0018u, 0x0030u,
                0x0060u, 0x00c0u, 0x0180u, 0x0200u, 0x03ffu
            };
            uint8_t row;
            uint8_t column;
            for (row = 0u; row < 15u; ++row) {
                for (column = 0u; column < 10u; ++column) {
                    if ((sigma_rows[row] &
                         (uint16_t)(0x0200u >> column)) != 0u) {
                        (void)d991_lcd_set_graphics_pixel(
                            lcd, (uint16_t)(child_x + column),
                            (uint8_t)(top + 9u + row), foreground_black);
                    }
                }
            }
        } else {
            d991_lcd_draw_line(lcd,child_x,top+10,child_x+9,top+10,foreground_black);
            d991_lcd_draw_line(lcd,child_x,top+10,child_x,top+11,foreground_black);
            d991_lcd_draw_line(lcd,child_x+1,top+10,child_x+1,top+22,foreground_black);
            d991_lcd_draw_line(lcd,child_x+8,top+10,child_x+8,top+22,foreground_black);
            d991_lcd_draw_line(lcd,child_x,top+22,child_x+9,top+22,foreground_black);
        }
        document_draw_top(lcd,(int16_t)(x+(limit_width-third.width)/2u),top,node->third,font,limit_font,foreground_black);
        calculator_ui_text_draw(lcd,(int16_t)(x+(limit_width-second.width-16u)/2u),(int16_t)(top+32u),"x=",font,limit_font,false,foreground_black,false);
        document_draw_top(lcd,(int16_t)(x+(limit_width-second.width-16u)/2u+16u),top+23,node->second,font,limit_font,foreground_black);
        document_draw_top(lcd,(int16_t)(x+6u+limit_width),(int16_t)(top+(size.height-first.height)/2u),node->first,font,text_font,foreground_black);
        break;
    }
    case CALCULATOR_UI_LAYOUT_DERIVATIVE: {
        calculator_ui_derivative_geometry_t g;
        calculator_ui_text_metrics_t numerator;
        int16_t left, right, bar, upper, lower;
        calculator_ui_derivative_geometry(node, font, text_font, &g);
        first=document_measure_internal(node->first,font,text_font);
        calculator_ui_text_measure("d",font,CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,false,&numerator);
        calculator_ui_text_draw_clipped(lcd,x+(g.operator_width-numerator.width)/2u,
            top+g.numerator_baseline,"d",font,CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,false,foreground_black);
        d991_lcd_draw_line(lcd,x,top+g.rule_y,x+g.operator_width-1u,top+g.rule_y,foreground_black);
        calculator_ui_text_draw_clipped(lcd,x,top+g.denominator_baseline,"dx",font,
            CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,false,foreground_black);
        document_draw_top(lcd,x+g.function_x,top+g.function_y,node->first,font,text_font,foreground_black);
        left=(int16_t)(x+g.function_x-4u); right=(int16_t)(x+g.function_x+first.width+1u);
        upper=(int16_t)(top+g.bracket_top); lower=(int16_t)(top+g.bracket_bottom);
        d991_lcd_draw_line(lcd,left+2,upper,left,upper+2,foreground_black);
        d991_lcd_draw_line(lcd,left,upper+2,left,lower-2,foreground_black);
        d991_lcd_draw_line(lcd,left,lower-2,left+2,lower,foreground_black);
        d991_lcd_draw_line(lcd,right,upper,right+2,upper+2,foreground_black);
        d991_lcd_draw_line(lcd,right+2,upper+2,right+2,lower-2,foreground_black);
        d991_lcd_draw_line(lcd,right+2,lower-2,right,lower,foreground_black);
        bar=(int16_t)(x+g.bar_x);
        d991_lcd_draw_line(lcd,bar,upper,bar,lower,foreground_black);
        second=document_measure_internal(node->second,font,CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII);
        calculator_ui_text_draw_clipped(lcd,bar+3,top+g.point_y+second.height-1u,"x=",font,
            CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,false,foreground_black);
        document_draw_top(lcd,x+g.point_x,top+g.point_y,node->second,font,
            CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,foreground_black);
        break;
    }
    case CALCULATOR_UI_LAYOUT_ROW:
        first = document_measure_internal(node->first, font, text_font);
        second = document_measure_internal(node->second, font, text_font);
        document_draw_top(lcd, x,
                          (int16_t)(top + calculator_ui_document_row_child_y(size, first, text_font)),
                          node->first, font, text_font, foreground_black);
        document_draw_top(lcd, x + (int16_t)first.width + 1,
                          (int16_t)(top + calculator_ui_document_row_child_y(size, second, text_font)),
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
