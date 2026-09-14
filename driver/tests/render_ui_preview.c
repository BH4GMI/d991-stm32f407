#include "../calculator_ui.h"
#include "../calculator_ui_render.h"
#include "../d991_lcd.h"
#include "bdf_font_provider.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#define PREVIEW_SCALE 4u

static void write_data(void *context, uint8_t value) { (void)context; (void)value; }
static uint8_t read_data(void *context) { (void)context; return 0u; }
static void set_bool(void *context, bool value) { (void)context; (void)value; }
static void delay_ms(void *context, uint32_t value) { (void)context; (void)value; }
static void delay_bus(void *context) { (void)context; }

static d991_lcd_bus_t make_bus(void)
{
    d991_lcd_bus_t bus = {
        .context = NULL,
        .write_data_bus = write_data,
        .read_data_bus = read_data,
        .set_data_bus_output = set_bool,
        .set_cs = set_bool,
        .set_rd = set_bool,
        .set_wr = set_bool,
        .set_rs = set_bool,
        .set_reset = set_bool,
        .delay_ms = delay_ms,
        .bus_delay = delay_bus
    };
    return bus;
}

static void write_u16(FILE *file, uint16_t value)
{
    fputc((int)(value & 0xffu), file);
    fputc((int)(value >> 8u), file);
}

static void write_u32(FILE *file, uint32_t value)
{
    write_u16(file, (uint16_t)(value & 0xffffu));
    write_u16(file, (uint16_t)(value >> 16u));
}

static bool save_bmp(const char *path, const d991_lcd_t *lcd)
{
    const uint32_t width = D991_LCD_WIDTH * PREVIEW_SCALE;
    const uint32_t height = D991_LCD_RAM_HEIGHT * PREVIEW_SCALE;
    const uint32_t stride = (width * 3u + 3u) & ~3u;
    const uint32_t image_size = stride * height;
    FILE *file = fopen(path, "wb");
    uint32_t output_y;
    if (file == NULL) {
        return false;
    }
    fputc('B', file);
    fputc('M', file);
    write_u32(file, 54u + image_size);
    write_u32(file, 0u);
    write_u32(file, 54u);
    write_u32(file, 40u);
    write_u32(file, width);
    write_u32(file, height);
    write_u16(file, 1u);
    write_u16(file, 24u);
    write_u32(file, 0u);
    write_u32(file, image_size);
    write_u32(file, 2835u);
    write_u32(file, 2835u);
    write_u32(file, 0u);
    write_u32(file, 0u);
    for (output_y = 0u; output_y < height; ++output_y) {
        uint32_t source_y = D991_LCD_RAM_HEIGHT - 1u - output_y / PREVIEW_SCALE;
        uint32_t output_x;
        for (output_x = 0u; output_x < width; ++output_x) {
            uint32_t source_x = output_x / PREVIEW_SCALE;
            bool black = d991_lcd_get_raw_pixel(lcd, (uint16_t)source_x, (uint8_t)source_y);
            uint8_t red = black ? 24u : 201u;
            uint8_t green = black ? 31u : 215u;
            uint8_t blue = black ? 24u : 181u;
            fputc(blue, file);
            fputc(green, file);
            fputc(red, file);
        }
        while ((ftell(file) - 54L) % stride != 0L) {
            fputc(0, file);
        }
    }
    fclose(file);
    return true;
}

int main(void)
{
    static bdf_font_context_t zpix_context = {
        .path = "../../../third_party/fonts/zpix/zpix.bdf"
    };
    static const calculator_ui_font_provider_t zpix_font = {
        (void *)&zpix_context, bdf_font_read
    };
    static const calculator_ui_layout_node_t numerator = {CALCULATOR_UI_LAYOUT_TEXT, "21x(5)", NULL, NULL, NULL};
    static const calculator_ui_layout_node_t denominator = {CALCULATOR_UI_LAYOUT_TEXT, "57", NULL, NULL, NULL};
    static const calculator_ui_layout_node_t inner_fraction = {CALCULATOR_UI_LAYOUT_FRACTION, NULL, &numerator, &denominator, NULL};
    static const calculator_ui_layout_node_t one = {CALCULATOR_UI_LAYOUT_TEXT, "1", NULL, NULL, NULL};
    static const calculator_ui_layout_node_t one_over = {CALCULATOR_UI_LAYOUT_FRACTION, NULL, &one, &inner_fraction, NULL};
    static const calculator_ui_layout_node_t parenthesized = {CALCULATOR_UI_LAYOUT_PARENTHESES, NULL, &one_over, NULL, NULL};
    static const calculator_ui_layout_node_t limit_163 = {CALCULATOR_UI_LAYOUT_TEXT, "163", NULL, NULL, NULL};
    static const calculator_ui_layout_node_t integral = {CALCULATOR_UI_LAYOUT_INTEGRAL, NULL, &parenthesized, &one, &limit_163};
    static const calculator_ui_layout_node_t result_num = {CALCULATOR_UI_LAYOUT_TEXT, "8", NULL, NULL, NULL};
    static const calculator_ui_layout_node_t result_den = {CALCULATOR_UI_LAYOUT_TEXT, "74", NULL, NULL, NULL};
    static const calculator_ui_layout_node_t result_fraction = {CALCULATOR_UI_LAYOUT_FRACTION, NULL, &result_num, &result_den, NULL};
    static const calculator_ui_layout_node_t result_negative = {CALCULATOR_UI_LAYOUT_TEXT, "-", NULL, NULL, NULL};
    static const calculator_ui_layout_node_t signed_result = {CALCULATOR_UI_LAYOUT_ROW, NULL, &result_negative, &result_fraction, NULL};
    static const calculator_ui_layout_node_t decimal_base = {CALCULATOR_UI_LAYOUT_TEXT, "1.125221178x10", NULL, NULL, NULL};
    static const calculator_ui_layout_node_t decimal_exponent = {CALCULATOR_UI_LAYOUT_TEXT, "-4", NULL, NULL, NULL};
    static const calculator_ui_layout_node_t decimal = {CALCULATOR_UI_LAYOUT_POWER, NULL, &decimal_base, &decimal_exponent, NULL};
    d991_lcd_t lcd;
    d991_lcd_bus_t bus = make_bus();
    calculator_ui_t ui;
    if (d991_lcd_create(&lcd, &bus) != D991_LCD_OK) {
        return 1;
    }
    calculator_ui_init(&ui);
    calculator_ui_render_natural_with_font(&lcd, &ui, &integral,
                                           &signed_result, &decimal, &zpix_font);
    if (!save_bmp("ui_calculate.bmp", &lcd)) {
        return 2;
    }
    ui.screen = CALCULATOR_UI_SCREEN_MENU;
    ui.menu_index = 0u;
    calculator_ui_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_menu.bmp", &lcd)) {
        return 3;
    }
    ui.menu_index = 8u;
    calculator_ui_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_menu_page2.bmp", &lcd)) {
        return 8;
    }
    ui.menu_index = 9u;
    calculator_ui_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_menu_page2_a.bmp", &lcd)) {
        return 9;
    }
    ui.screen = CALCULATOR_UI_SCREEN_SETUP;
    ui.setup_index = 0u;
    calculator_ui_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_setup.bmp", &lcd)) {
        return 4;
    }
    ui.setup_index = 8u;
    ui.setup_scroll = 5u;
    calculator_ui_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_setup_storage.bmp", &lcd)) {
        return 5;
    }
    ui.screen = CALCULATOR_UI_SCREEN_STORAGE;
    ui.storage_present = true;
    ui.storage_calculator_data = true;
    ui.storage_extension_data = true;
    ui.storage_index = 1u;
    calculator_ui_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_storage.bmp", &lcd)) {
        return 6;
    }
    {
        const uint32_t ids[] = {0x12345678u, 0x00abc123u};
        const uint16_t bytes[] = {42u, 128u};
        const char *const names[] = {"1729实验", ""};
        ui.screen = CALCULATOR_UI_SCREEN_STORAGE_PROGRAMS;
        ui.storage_program_index = 0u;
        (void)calculator_ui_set_storage_programs(&ui, ids, bytes, names, 2u);
        calculator_ui_render_with_font(&lcd, &ui, &zpix_font);
        if (!save_bmp("ui_storage_programs.bmp", &lcd)) return 7;
    }
    return 0;
}
