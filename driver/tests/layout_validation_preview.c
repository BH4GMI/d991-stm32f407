#include "../calculator_ui_render.h"
#include "../calculator_ui_zh_font.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define PREVIEW_SCALE 6u

static void noop_data(void *context, uint8_t value) { (void)context; (void)value; }
static uint8_t noop_read(void *context) { (void)context; return 0u; }
static void noop_bool(void *context, bool value) { (void)context; (void)value; }
static void noop_delay(void *context, uint32_t value) { (void)context; (void)value; }
static void noop_bus_delay(void *context) { (void)context; }

static d991_lcd_bus_t make_bus(void)
{
    d991_lcd_bus_t bus = {
        .context = NULL,
        .write_data_bus = noop_data,
        .read_data_bus = noop_read,
        .set_data_bus_output = noop_bool,
        .set_cs = noop_bool,
        .set_rd = noop_bool,
        .set_wr = noop_bool,
        .set_rs = noop_bool,
        .set_reset = noop_bool,
        .delay_ms = noop_delay,
        .bus_delay = noop_bus_delay
    };
    return bus;
}

/* A compact TF-like provider: its sparse glyphs deliberately start near the
 * top of the raw cell so the production centering policy is exercised. */
static bool simulated_tf_read(void *context, uint32_t codepoint,
                              calculator_ui_glyph_t *glyph)
{
    (void)context;
    if (glyph == NULL) return false;
    memset(glyph, 0, sizeof(*glyph));
    glyph->width = 12u;
    glyph->height = 12u;
    glyph->advance = 12u;
    if (codepoint == 0x4e2du || codepoint == 0x6587u) {
        for (uint8_t row = 0u; row < 12u; ++row) {
            glyph->rows[row] = (uint16_t)((row == 0u || row == 11u) ?
                0xfff0u : 0x8010u);
        }
        return true;
    }
    if (codepoint == 0xff0cu) {
        glyph->rows[0] = 0x0180u;
        glyph->rows[1] = 0x0180u;
        glyph->rows[2] = 0x0300u;
        return true;
    }
    if (codepoint == 0x3002u) {
        glyph->rows[0] = 0x0600u;
        glyph->rows[1] = 0x0900u;
        glyph->rows[2] = 0x0600u;
        return true;
    }
    if (codepoint == 0xff1au) {
        glyph->rows[0] = 0x0300u;
        glyph->rows[1] = 0x0300u;
        glyph->rows[5] = 0x0300u;
        glyph->rows[6] = 0x0300u;
        return true;
    }
    if (codepoint == 0x00d7u) {
        glyph->rows[0] = 0x8000u;
        glyph->rows[1] = 0x4000u;
        glyph->rows[2] = 0x2000u;
        glyph->rows[3] = 0x4000u;
        glyph->rows[4] = 0x8000u;
        return true;
    }
    return calculator_ui_builtin_zh_read(NULL, codepoint, glyph);
}

static void write_u16(FILE *file, uint16_t value)
{
    fputc((int)(value & 0xffu), file);
    fputc((int)(value >> 8u), file);
}

static void write_u32(FILE *file, uint32_t value)
{
    write_u16(file, (uint16_t)value);
    write_u16(file, (uint16_t)(value >> 16u));
}

static bool save_bmp(const char *path, const d991_lcd_t *lcd)
{
    const uint32_t width = D991_LCD_WIDTH * PREVIEW_SCALE;
    const uint32_t height = D991_LCD_RAM_HEIGHT * PREVIEW_SCALE;
    const uint32_t stride = (width * 3u + 3u) & ~3u;
    const uint32_t image_size = stride * height;
    FILE *file = fopen(path, "wb");
    if (file == NULL) return false;
    fputc('B', file); fputc('M', file);
    write_u32(file, 54u + image_size); write_u32(file, 0u); write_u32(file, 54u);
    write_u32(file, 40u); write_u32(file, width); write_u32(file, height);
    write_u16(file, 1u); write_u16(file, 24u); write_u32(file, 0u);
    write_u32(file, image_size); write_u32(file, 2835u); write_u32(file, 2835u);
    write_u32(file, 0u); write_u32(file, 0u);
    for (uint32_t oy = 0u; oy < height; ++oy) {
        uint32_t source_y = D991_LCD_RAM_HEIGHT - 1u - oy / PREVIEW_SCALE;
        for (uint32_t ox = 0u; ox < width; ++ox) {
            bool black = d991_lcd_get_raw_pixel(lcd,
                (uint16_t)(ox / PREVIEW_SCALE), (uint8_t)source_y);
            uint8_t value = black ? 20u : 235u;
            fputc(value, file); fputc(value, file); fputc(value, file);
        }
        for (uint32_t pad = width * 3u; pad < stride; ++pad) fputc(0, file);
    }
    fclose(file);
    return true;
}

int main(int argc, char **argv)
{
    d991_lcd_t lcd;
    d991_lcd_bus_t bus = make_bus();
    calculator_ui_font_provider_t tf = {NULL, simulated_tf_read};
    const char *output = argc > 1 ? argv[1] : "layout_validation.bmp";
    if (d991_lcd_create(&lcd, &bus) != D991_LCD_OK) return 1;
    d991_lcd_clear_buffer(&lcd, false);
    calculator_ui_draw_text(&lcd, 2, 10, "ASCII: 12345 -9 8", NULL, true, false);
    calculator_ui_draw_extension_text_mode(&lcd, 2, 27,
        "排布 5，3，8 × -9。", &tf,
        CALCULATOR_UI_TEXT_FONT_MIXED, true, false);
    calculator_ui_draw_extension_text_mode(&lcd, 2, 44,
        "中排 共2次 -15 5,3,8 x -9", &tf,
        CALCULATOR_UI_TEXT_FONT_AUTO, true, false);
    calculator_ui_draw_extension_text_mode(&lcd, 2, 61,
        "标布：，。×", &tf,
        CALCULATOR_UI_TEXT_FONT_MIXED, true, false);
    return save_bmp(output, &lcd) ? 0 : 2;
}
