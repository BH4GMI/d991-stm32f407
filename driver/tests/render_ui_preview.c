#include "../calculator_ui.h"
#include "../calculator_controller.h"
#include "../calculator_ui_render.h"
#include "../d991_lcd.h"
#include "bdf_font_provider.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define PREVIEW_SCALE 4u

static void write_data(void *context, uint8_t value) { (void)context; (void)value; }
static uint8_t read_data(void *context) { (void)context; return 0u; }
static void set_bool(void *context, bool value) { (void)context; (void)value; }
static void delay_ms(void *context, uint32_t value) { (void)context; (void)value; }
static void delay_bus(void *context) { (void)context; }

static bool extension_preview_name(void *context, uint32_t index, char *name,
                                   size_t capacity)
{
    static const char *const names[] = {"控制工程"};
    size_t length;
    (void)context;
    if (index >= sizeof(names) / sizeof(names[0]) || name == NULL ||
        capacity == 0u) return false;
    length = strlen(names[index]);
    if (length >= capacity) return false;
    memcpy(name, names[index], length + 1u);
    return true;
}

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

static bool preview_english;
static bool preview_save_frames = true;

/* Every frame goes through this wrapper.  --english renders the very same state
   with the English UI so the translation table and the wider Latin labels are
   exercised on all pages, not only on the hand written *_en frames. */
static void preview_render_with_font(d991_lcd_t *lcd, calculator_ui_t *ui,
                                     const calculator_ui_font_provider_t *font)
{
    bool restore_english = calculator_ui_is_english(ui);
    if (preview_english) calculator_ui_set_english(ui, true);
    calculator_ui_render_with_font(lcd, ui, font);
    if (preview_english && !restore_english) calculator_ui_set_english(ui, false);
}

static void preview_render(d991_lcd_t *lcd, calculator_ui_t *ui)
{
    preview_render_with_font(lcd, ui, NULL);
}

static bool save_bmp(const char *path, const d991_lcd_t *lcd)
{
    const uint32_t width = D991_LCD_WIDTH * PREVIEW_SCALE;
    const uint32_t height = D991_LCD_RAM_HEIGHT * PREVIEW_SCALE;
    const uint32_t stride = (width * 3u + 3u) & ~3u;
    const uint32_t image_size = stride * height;
    FILE *file = fopen(path, "wb");
    uint32_t output_y;
    if (!preview_save_frames) return true;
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

int main(int argc, char **argv)
{
    bool check_i18n = false;
    bool measure_text = false;
    int argument;
    static bdf_font_context_t zpix_context = {
        .path = "../../../third_party/fonts/zpix/zpix.bdf"
    };

    for (argument = 1; argument < argc; ++argument) {
        if (strcmp(argv[argument], "--english") == 0) {
            preview_english = true;
        } else if (strcmp(argv[argument], "--check-i18n") == 0) {
            preview_english = true;
            check_i18n = true;
            preview_save_frames = false;
        } else if (strcmp(argv[argument], "--measure") == 0) {
            /* Everything after it is text to measure, not an option. */
            measure_text = true;
            break;
        } else {
            fprintf(stderr, "unknown option: %s\n"
                            "usage: render_ui_preview [--english] [--check-i18n]\n"
                            "       render_ui_preview --measure \"text\" ...\n",
                    argv[argument]);
            return 2;
        }
    }
    static const calculator_ui_font_provider_t zpix_font = {
        (void *)&zpix_context, bdf_font_read
    };
    if (measure_text) {
        /* Width budget for content strings: a body line must stay inside the
           186 px column, a list label inside 180 px.  Printing the three font
           modes lets a translation be sized before it is written into the
           table, instead of after it has already overflowed a page. */
        static const struct { const char *name; calculator_ui_text_font_t mode; }
            modes[] = {
                {"auto", CALCULATOR_UI_TEXT_FONT_AUTO},
                {"compact", CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII},
                {"mixed", CALCULATOR_UI_TEXT_FONT_MIXED}
            };
        for (argument = 2; argument < argc; ++argument) {
            printf("%s\n", argv[argument]);
            for (size_t mode = 0u; mode < sizeof(modes) / sizeof(modes[0]);
                 ++mode) {
                calculator_ui_text_metrics_t metrics;
                bool ok = calculator_ui_text_measure(argv[argument], &zpix_font,
                                                     modes[mode].mode, false,
                                                     &metrics);
                printf("  %-8s width=%u\n", modes[mode].name,
                       ok ? (unsigned)metrics.width : 0u);
            }
        }
        return 0;
    }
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
    static const calculator_ui_layout_node_t sum_body = {CALCULATOR_UI_LAYOUT_TEXT, "x+1", NULL, NULL, NULL};
    static const calculator_ui_layout_node_t product_body = {CALCULATOR_UI_LAYOUT_TEXT, "x", NULL, NULL, NULL};
    static const calculator_ui_layout_node_t sum_lower = {CALCULATOR_UI_LAYOUT_TEXT, "1", NULL, NULL, NULL};
    static const calculator_ui_layout_node_t sum_upper = {CALCULATOR_UI_LAYOUT_TEXT, "2", NULL, NULL, NULL};
    static const calculator_ui_layout_node_t sum_formula = {CALCULATOR_UI_LAYOUT_SUM, NULL, &sum_body, &sum_lower, &sum_upper};
    static const calculator_ui_layout_node_t product_formula = {CALCULATOR_UI_LAYOUT_PRODUCT, NULL, &product_body, &sum_lower, &sum_upper};
    d991_lcd_t lcd;
    d991_lcd_bus_t bus = make_bus();
    calculator_ui_t ui;
    calculator_controller_t controller;
    if (d991_lcd_create(&lcd, &bus) != D991_LCD_OK) {
        return 1;
    }
    calculator_ui_init(&ui);
    calculator_ui_render_natural_with_font(&lcd, &ui, &integral,
                                           &signed_result, &decimal, &zpix_font);
    if (!save_bmp("ui_calculate.bmp", &lcd)) {
        return 2;
    }
    calculator_ui_render_natural_with_font(&lcd, &ui, &sum_formula, NULL,
                                           NULL, &zpix_font);
    if (!save_bmp("ui_cw_sum_limits_typography.bmp", &lcd)) return 2;
    calculator_ui_render_natural_with_font(&lcd, &ui, &product_formula, NULL,
                                           NULL, &zpix_font);
    if (!save_bmp("ui_cw_product_limits_typography.bmp", &lcd)) return 2;
    calculator_ui_init(&ui);
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui.display_enabled = true;
    ui.cursor_visible = true;
    strcpy(ui.expression, "sum(x,1,2)");
    ui.cursor = 6u;
    preview_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_cw_sum_lower_limit_cursor.bmp", &lcd)) return 2;
    ui.cursor = 8u;
    preview_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_cw_sum_upper_limit_cursor.bmp", &lcd)) return 2;
    ui.screen = CALCULATOR_UI_SCREEN_MENU;
    ui.menu_index = 0u;
    preview_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_menu.bmp", &lcd)) {
        return 3;
    }
    ui.menu_page = 1u;
    ui.menu_index = 8u;
    preview_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_menu_page2.bmp", &lcd)) {
        return 8;
    }
    ui.menu_index = 9u;
    preview_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_menu_page2_a.bmp", &lcd)) {
        return 9;
    }
    if (!calculator_ui_set_extension_provider(&ui, 1u,
            extension_preview_name, NULL)) return 9;
    ui.screen = CALCULATOR_UI_SCREEN_D991_TOOLS;
    calculator_ui_set_d991_tool_index(&ui, 0u);
    preview_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_d991_tools.bmp", &lcd)) return 9;
    ui.screen = CALCULATOR_UI_SCREEN_TUTORIAL;
    ui.tutorial_level = 0u;
    ui.tutorial_category = 0u;
    ui.tutorial_topic = 0u;
    ui.tutorial_page = 0u;
    preview_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_tutorial_categories.bmp", &lcd)) return 9;
    ui.tutorial_category = 4u;
    preview_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_tutorial_categories_page2.bmp", &lcd)) return 9;
    ui.tutorial_category = 1u;
    ui.tutorial_level = 1u;
    preview_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_tutorial_topics.bmp", &lcd)) return 9;
    ui.tutorial_topic = 1u;
    ui.tutorial_level = 2u;
    ui.tutorial_page = 0u;
    preview_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_tutorial_topic_detail.bmp", &lcd)) return 9;
    /* Every tutorial topic page is content driven: render all fifteen so a
       wording change cannot overflow a line unnoticed. */
    for (uint8_t help_category = 0u; help_category < 5u; ++help_category) {
        for (uint8_t help_topic = 0u; help_topic < 3u; ++help_topic) {
            char help_name[32];
            ui.tutorial_level = 2u;
            ui.tutorial_category = help_category;
            ui.tutorial_topic = help_topic;
            ui.tutorial_page = 0u;
            preview_render_with_font(&lcd, &ui, &zpix_font);
            (void)snprintf(help_name, sizeof(help_name), "ui_tutorial_%u_%u_p1.bmp",
                           (unsigned)help_category + 1u, (unsigned)help_topic + 1u);
            if (!save_bmp(help_name, &lcd)) return 9;
        }
    }
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui.screen = CALCULATOR_UI_SCREEN_CATALOG;
    ui.catalog_kind = 0u;
    ui.catalog_index = 0u;
    calculator_ui_set_english(&ui, true);
    preview_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_cw_catalog_en.bmp", &lcd)) return 9;
    ui.catalog_kind = 12u;
    ui.catalog_index = 0u;
    preview_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_cw_tools_catalog_en.bmp", &lcd)) return 9;
    calculator_ui_set_english(&ui, false);
    ui.app = CALCULATOR_UI_APP_BASE_N;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui.base_options = true;
    ui.base_options_page = 0u;
    preview_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_cw_base_logic_menu.bmp", &lcd)) return 9;
    ui.base_options_page = 1u;
    preview_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_cw_base_prefix_menu.bmp", &lcd)) return 9;
    ui.base_options = false;
    ui.app = CALCULATOR_UI_APP_CALCULATE;
    ui.screen = CALCULATOR_UI_SCREEN_MENU;
    ui.menu_index = 0u;
    ui.screen = CALCULATOR_UI_SCREEN_SETUP_ROOT;
    ui.setup_root_index = 0u;
    preview_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_cw_setup_root.bmp", &lcd)) return 4;
    ui.setup_group = CALCULATOR_UI_SETUP_GROUP_CALC;
    ui.screen = CALCULATOR_UI_SCREEN_SETUP;
    ui.setup_index = 0u;
    preview_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_cw_calc_settings.bmp", &lcd)) return 4;
    ui.screen = CALCULATOR_UI_SCREEN_SETUP_DETAIL;
    ui.setup_index = 5u;
    calculator_ui_set_complex_polar(&ui, false);
    preview_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_cw_complex_result_setting.bmp", &lcd)) return 4;
    ui.app = CALCULATOR_UI_APP_COMPLEX;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui.expression[0] = '\0';
    strcpy(ui.result, "2<60");
    ui.result_valid = true;
    calculator_ui_set_complex_polar(&ui, true);
    preview_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_cw_complex_polar_result.bmp", &lcd)) return 4;
    ui.app = CALCULATOR_UI_APP_CALCULATE;
    ui.setup_group = CALCULATOR_UI_SETUP_GROUP_SYSTEM;
    ui.screen = CALCULATOR_UI_SCREEN_SETUP;
    ui.setup_index = 0u;
    preview_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_cw_system_settings.bmp", &lcd)) return 4;
    ui.setup_index = 4u;
    ui.setup_scroll = 1u;
    preview_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_cw_system_settings_tools.bmp", &lcd)) return 4;
    ui.setup_index = 0u;
    ui.setup_scroll = 0u;
    calculator_ui_set_english(&ui, true);
    ui.screen = CALCULATOR_UI_SCREEN_SETUP_ROOT;
    preview_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_cw_setup_root_en.bmp", &lcd)) return 4;
    ui.screen = CALCULATOR_UI_SCREEN_SETUP_DETAIL;
    ui.setup_index = 1u;
    preview_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_cw_language_en.bmp", &lcd)) return 4;
    calculator_ui_set_english(&ui, false);
    ui.screen = CALCULATOR_UI_SCREEN_SETUP;
    ui.setup_group = CALCULATOR_UI_SETUP_GROUP_LEGACY;
    ui.setup_index = 0u;
    preview_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_setup.bmp", &lcd)) {
        return 4;
    }
    ui.setup_index = 8u;
    ui.setup_scroll = 5u;
    preview_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_setup_storage.bmp", &lcd)) {
        return 5;
    }
    ui.screen = CALCULATOR_UI_SCREEN_STORAGE;
    ui.storage_present = true;
    ui.storage_calculator_data = true;
    ui.storage_index = 1u;
    preview_render_with_font(&lcd, &ui, &zpix_font);
    if (!save_bmp("ui_storage.bmp", &lcd)) {
        return 6;
    }
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    ui.cursor_visible = false;
    calculator_ui_open_catalog(&ui, 0u);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_catalog.bmp", &lcd)) return 10;
    ui.result_valid = true;
    ui.result_format_mask_valid = true;
    ui.result_format_mask = 1u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_catalog_result.bmp", &lcd)) return 10;
    ui.result_valid = false;
    ui.result_format_mask_valid = false;
    (void)calculator_engine_set_variable(&controller.engine, 'A', 1.234567);
    (void)calculator_engine_set_variable(&controller.engine, 'B', -4.5);
    (void)calculator_engine_set_variable(&controller.engine, 'X', 0.3333333333333333);
    calculator_ui_open_catalog(&ui, 5u);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_variable_list.bmp", &lcd)) return 10;
    ui.memory_letter = 'A';
    calculator_ui_open_catalog(&ui, 7u);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_variable_actions.bmp", &lcd)) return 10;
    calculator_ui_open_catalog(&ui, 6u);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_function_management.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, true);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_function_management_en.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, false);
    calculator_ui_open_catalog(&ui, 2u);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_constants.bmp", &lcd)) return 10;
    calculator_ui_open_catalog(&ui, 21u);
    ui.catalog_index = 0u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_constants_general.bmp", &lcd)) return 10;
    calculator_ui_open_catalog(&ui, 1u);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_function_categories_cn.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, true);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_function_categories_en.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, false);
    calculator_ui_open_catalog(&ui, 20u);
    ui.catalog_index = 2u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_functions_cn.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, true);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_functions_en.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, false);
    calculator_ui_open_catalog(&ui, 3u);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_conversion_categories.bmp", &lcd)) return 10;
    calculator_ui_open_catalog(&ui, 35u);
    ui.catalog_index = 0u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_conversions.bmp", &lcd)) return 10;
    {
        const char *const expressions[] = {"pi/6", "sqrt(2)+sqrt(8)", "logbase(2,16)", "const(1)", "sin(30)", "sum(x+1,1,5)", "d/dx(x^3,2)"};
        const char *const paths[] = {"ui_cw_pi.bmp", "ui_cw_radical.bmp", "ui_cw_log.bmp", "ui_cw_scientific.bmp", "ui_cw_sine.bmp", "ui_cw_sum.bmp", "ui_cw_derivative.bmp"};
        unsigned item;
        for (item = 0u; item < sizeof(expressions)/sizeof(expressions[0]); ++item) {
            ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
            ui.result_valid = false;
            strcpy(ui.expression, expressions[item]);
            ui.cursor = (uint16_t)strlen(ui.expression);
            ui.pending_action = CALCULATOR_UI_ACTION_EVALUATE;
            (void)calculator_controller_process(&controller);
            if (ui.error) return 11;
            preview_render(&lcd, &ui);
            if (!save_bmp(paths[item], &lcd)) return 10;
        }
    }
    {
        calculator_ui_t sample;
        calculator_ui_init(&sample);
        strcpy(sample.expression, "x^2+y^(-3)+z+logbase(z,16)");
        sample.cursor = (uint16_t)strlen(sample.expression);
        preview_render(&lcd, &sample);
        if (!save_bmp("ui_cw_large_math_symbols_and_scripts.bmp", &lcd)) return 10;
    }
    ui.result_valid = true;
    ui.result_format_mask_valid = true;
    ui.result_format_mask = (uint16_t)((1u << 0u) | (1u << 1u));
    calculator_ui_open_catalog(&ui, 4u);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_format.bmp", &lcd)) return 10;
    /* Page families use a fresh controller context so an earlier asynchronous
       solve/integral preview cannot leave the shared numeric job lock active. */
    calculator_controller_deinit(&controller);
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    ui.app = CALCULATOR_UI_APP_STATISTICS;
    ui.screen = CALCULATOR_UI_SCREEN_STATISTICS_TYPE;
    ui.statistics_paired = false;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_type.bmp", &lcd)) return 10;
    ui.statistics_paired = true;
    ui.statistics_type_focus = 1u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_type_paired.bmp", &lcd)) return 10;
    strcpy(ui.advanced_fields[0], "1,2,3,4,5");
    ui.advanced_fields[1][0] = '\0';
    ui.advanced_fields[2][0] = '\0';
    ui.advanced_fields[3][0] = '\0';
    ui.advanced_operation = 0u;
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    (void)calculator_controller_process(&controller);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics.bmp", &lcd)) return 10;
    calculator_statistics_clear(&controller.engine.statistics, true);
    if (calculator_statistics_add(&controller.engine.statistics, 1.0, 2.0) != CALC_OK ||
        calculator_statistics_add(&controller.engine.statistics, 2.0, 4.0) != CALC_OK ||
        calculator_statistics_add(&controller.engine.statistics, 3.0, 8.0) != CALC_OK) return 12;
    ui.screen = CALCULATOR_UI_SCREEN_STATISTICS_EDITOR;
    ui.statistics_model = &controller.engine.statistics;
    ui.statistics_paired = true;
    ui.statistics_columns = 2u;
    ui.statistics_frequency_enabled = false;
    ui.statistics_visible_rows = 3u;
    ui.statistics_row = 1u;
    ui.statistics_column = 1u;
    ui.statistics_options = false;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_editor.bmp", &lcd)) return 10;
    strcpy(ui.statistics_cell_input, "2.5E-3");
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_cell_scientific.bmp", &lcd)) return 10;
    strcpy(ui.statistics_cell_input,"123456789012345");
    preview_render(&lcd,&ui);
    if(!save_bmp("ui_cw_statistics_cell_long_edit.bmp",&lcd))return 10;
    strcpy(ui.statistics_cell_input,"2.5E-3");
    calculator_ui_set_error_id(&ui, CALCULATOR_UI_MESSAGE_FREQUENCY_INVALID);
    calculator_ui_set_english(&ui, true);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_frequency_error_en.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, false);
    ui.error = false;
    ui.statistics_cell_input[0] = '\0';
    ui.statistics_row = 3u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_editor_scrolled.bmp", &lcd)) return 10;
    ui.statistics_row = 79u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_editor_last_page.bmp", &lcd)) return 10;
    ui.statistics_row = 1u;
    ui.statistics_action_menu = true;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_actions.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, true);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_actions_en.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, false);
    ui.statistics_action_menu = false;
    ui.statistics_options = true;
    ui.statistics_options_page = 0u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_options.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, true);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_options_en.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, false);
    ui.statistics_options = false;
    ui.statistics_edit_menu = true;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_edit_tools.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, true);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_edit_tools_en.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, false);
    ui.statistics_edit_menu = false;
    ui.statistics_sort_menu = true;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_sort_tools.bmp", &lcd)) return 10;
    ui.statistics_sort_menu = false;
    ui.statistics_options_page = 1u;
    ui.statistics_options = true;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_regression_1.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, true);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_regression_1_en.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, false);
    ui.statistics_options_page = 2u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_regression_2.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, true);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_regression_2_en.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, false);
    ui.statistics_options = false;
    ui.app = CALCULATOR_UI_APP_EQUATION;
    ui.screen = CALCULATOR_UI_SCREEN_EQUATION_TYPE;
    ui.verify_enabled = false;
    ui.advanced_operation = 0u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_equation_type_system.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, true);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_equation_type_system_en.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, false);
    ui.advanced_operation = 1u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_equation_type_polynomial.bmp", &lcd)) return 10;
    ui.advanced_operation = 2u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_equation_type_solve.bmp", &lcd)) return 10;
    ui.advanced_operation = 0u;
    ui.equation_size = 3u;
    ui.screen = CALCULATOR_UI_SCREEN_EQUATION_SIZE;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_equation_size_linear.bmp", &lcd)) return 10;
    ui.screen = CALCULATOR_UI_SCREEN_EQUATION_COEFFICIENTS;
    ui.advanced_field_count = 4u;
    strcpy(ui.advanced_fields[0], "3");
    strcpy(ui.advanced_fields[1], "1,1,1,2");
    strcpy(ui.advanced_fields[2], "1,-1,1,0");
    strcpy(ui.advanced_fields[3], "2,1,-1,4");
    ui.equation_coefficient_row = 1u;
    ui.equation_coefficient_column = 1u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_equation_coefficients_linear.bmp", &lcd)) return 10;
    ui.equation_size = 4u;
    ui.advanced_field_count = 5u;
    strcpy(ui.advanced_fields[0], "4");
    strcpy(ui.advanced_fields[1], "1,0,0,0,1");
    strcpy(ui.advanced_fields[2], "0,1,0,0,2");
    strcpy(ui.advanced_fields[3], "0,0,1,0,3");
    strcpy(ui.advanced_fields[4], "0,0,0,1,4");
    ui.equation_coefficient_row = 3u;
    ui.equation_coefficient_column = 4u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_equation_coefficients_linear_4unknown.bmp", &lcd)) return 10;
    ui.advanced_operation = 1u;
    ui.equation_size = 4u;
    ui.advanced_field_count = 2u;
    strcpy(ui.advanced_fields[0], "4");
    strcpy(ui.advanced_fields[1], "1,0,0,0,1");
    ui.equation_coefficient_row = 0u;
    ui.equation_coefficient_column = 4u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_equation_coefficients_polynomial.bmp", &lcd)) return 10;
    ui.equation_coefficient_editing = true;
    strcpy(ui.equation_coefficient_input, "2E+0");
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_equation_coefficient_scientific.bmp", &lcd)) return 10;
    ui.equation_coefficient_editing = false;
    ui.app = CALCULATOR_UI_APP_INEQUALITY;
    ui.screen = CALCULATOR_UI_SCREEN_EQUATION_SIZE;
    ui.equation_size = 3u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_inequality_degree.bmp", &lcd)) return 10;
    ui.screen = CALCULATOR_UI_SCREEN_INEQUALITY_RELATION;
    ui.advanced_operation = CALC_RELATION_GREATER_EQUAL;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_inequality_relation.bmp", &lcd)) return 10;
    ui.screen = CALCULATOR_UI_SCREEN_EQUATION_COEFFICIENTS;
    ui.equation_size = 3u;
    strcpy(ui.advanced_fields[0], "1,2,-3,4");
    ui.equation_coefficient_row = 0u;
    ui.equation_coefficient_column = 2u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_inequality_coefficients.bmp", &lcd)) return 10;
    strcpy(ui.advanced_result, "x≤-3, 1≤x");
    ui.advanced_result_valid = true;
    ui.screen = CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
    ui.output = CALCULATOR_UI_OUTPUT_MATH;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_inequality_result_math.bmp", &lcd)) return 10;
    strcpy(ui.advanced_result, "x≤a, b≤x\na=-3\nb=1");
    ui.output = CALCULATOR_UI_OUTPUT_LINEAR;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_inequality_result_linear.bmp", &lcd)) return 10;
    ui.app = CALCULATOR_UI_APP_RATIO;
    ui.advanced_operation = 0u;
    ui.screen = CALCULATOR_UI_SCREEN_RATIO_TYPE;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_ratio_type.bmp", &lcd)) return 10;
    ui.screen = CALCULATOR_UI_SCREEN_EQUATION_COEFFICIENTS;
    strcpy(ui.advanced_fields[0], "2");
    strcpy(ui.advanced_fields[1], "3");
    ui.advanced_fields[2][0] = '\0';
    strcpy(ui.advanced_fields[3], "12");
    ui.equation_coefficient_column = 3u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_ratio_x_over_d.bmp", &lcd)) return 10;
    ui.advanced_operation = 1u;
    strcpy(ui.advanced_fields[2], "8");
    ui.advanced_fields[3][0] = '\0';
    ui.equation_coefficient_column = 2u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_ratio_c_over_x.bmp", &lcd)) return 10;
    strcpy(ui.advanced_result, "X=8");
    ui.advanced_result_valid = true;
    ui.screen = CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_ratio_result.bmp", &lcd)) return 10;
    ui.app = CALCULATOR_UI_APP_EQUATION;
    ui.advanced_operation = 2u;
    ui.equation_size = 2u;
    strcpy(ui.equation_solve_variables, "ABCxyz");
    ui.equation_solve_variable_index = 3u;
    ui.screen = CALCULATOR_UI_SCREEN_EQUATION_SOLVE_TARGET;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_equation_solve_target.bmp", &lcd)) return 10;
    ui.equation_solve_variable = 'x';
    ui.calculus_job_running = false;
    ui.equation_solve_running = false;
    strcpy(ui.expression, "x^2-2=0");
    strcpy(ui.advanced_fields[0], "1");
    strcpy(ui.advanced_fields[1], "执行");
    ui.advanced_field_count = 2u;
    ui.advanced_field = 1u;
    ui.advanced_scroll = 0u;
    ui.advanced_result[0] = '\0';
    ui.advanced_result_valid = false;
    ui.screen = CALCULATOR_UI_SCREEN_ADVANCED;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_equation_solve_initial.bmp", &lcd)) return 10;
    strcpy(ui.advanced_result, "x = 1.41421\nL-R = 0");
    ui.advanced_result_valid = true;
    ui.screen = CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_equation_solve_result.bmp", &lcd)) return 10;
    ui.equation_solve_running = true;
    strcpy(ui.advanced_result, "正在求解...");
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_equation_solve_running.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, true);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_equation_solve_running_en.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, false);
    ui.equation_solve_running = false;
    strcpy(ui.advanced_result, "无法收敛\n当前近似值 1");
    ui.advanced_result_valid = true;
    ui.equation_solve_continue_prompt = true;
    ui.format_selection = 0u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_equation_solve_continue.bmp", &lcd)) return 10;
    ui.format_selection = 1u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_equation_solve_return_edit.bmp", &lcd)) return 10;
    ui.format_selection = 0u;
    calculator_ui_set_english(&ui, true);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_equation_solve_continue_en.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, false);
    ui.equation_solve_continue_prompt = false;
    ui.app = CALCULATOR_UI_APP_CALCULATE;
    ui.screen = CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
    ui.calculus_job_running = true;
    ui.calculus_job_kind = 1u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_integral_running.bmp", &lcd)) return 10;
    ui.calculus_job_kind = 2u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_derivative_running.bmp", &lcd)) return 10;
    ui.calculus_job_kind = 3u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_sum_running.bmp", &lcd)) return 10;
    ui.calculus_job_kind = 4u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_product_running.bmp", &lcd)) return 10;
    ui.calculus_job_kind = 2u;
    calculator_ui_set_english(&ui, true);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_derivative_running_en.bmp", &lcd)) return 10;
    ui.calculus_job_kind = 3u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_sum_running_en.bmp", &lcd)) return 10;
    ui.calculus_job_kind = 4u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_product_running_en.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, false);
    ui.calculus_job_running = false;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    strcpy(ui.expression, "sum(sum(x,1,2),1,2)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    calculator_ui_set_error_id(&ui,
        CALCULATOR_UI_MESSAGE_CALCULUS_COMBINATION_UNAVAILABLE);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_calculus_combination_error.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, true);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_calculus_combination_error_en.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, false);
    ui.error = false;
    strcpy(ui.expression, "sum(Ans+x,1,2)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    calculator_ui_set_error_id(&ui,
        CALCULATOR_UI_MESSAGE_UNSUPPORTED_OPERATION);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_unsupported_operation_error.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, true);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_unsupported_operation_error_en.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, false);
    ui.error = false;
    ui.screen = CALCULATOR_UI_SCREEN_STATISTICS_EDITOR;
    ui.app = CALCULATOR_UI_APP_STATISTICS;
    ui.statistics_regression_type = 1u;
    ui.statistics_calculation = true;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui.expression[0] = '\0';
    ui.cursor = 0u;
    ui.result_valid = false;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_calc.bmp", &lcd)) return 10;
    ui.statistics_paired = true;
    ui.statistics_columns = 2u;
    ui.statistics_action_menu = true;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_calc_actions.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, true);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_calc_actions_en.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, false);
    ui.statistics_action_menu = false;
    ui.screen = CALCULATOR_UI_SCREEN_STATISTICS_EDITOR;
    ui.statistics_options = true;
    ui.statistics_options_page = 3u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_calc_regression_1.bmp", &lcd)) return 10;
    ui.statistics_options_page = 4u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_calc_regression_2.bmp", &lcd)) return 10;
    ui.statistics_options = false;
    ui.statistics_options_page = 0u;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    calculator_ui_open_catalog(&ui, 10u);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_catalog.bmp", &lcd)) return 10;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui.statistics_regression_type = 0u;
    ui.expression[0] = '\0';
    strcpy(ui.expression, "yhat(2)+xhat(5)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.pending_action = CALCULATOR_UI_ACTION_EVALUATE;
    (void)calculator_controller_process(&controller);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_estimate.bmp", &lcd)) return 10;
    ui.statistics_calculation = false;
    ui.advanced_operation = 1u;
    ui.pending_action = CALCULATOR_UI_ACTION_STATISTICS_REGRESSION;
    (void)calculator_controller_process(&controller);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_regression_result.bmp", &lcd)) return 10;
    ui.statistics_regression_type = 0u;
    ui.pending_action = CALCULATOR_UI_ACTION_STATISTICS_SUMMARY;
    (void)calculator_controller_process(&controller);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_summary.bmp", &lcd)) return 10;
    ui.statistics_result_page = 1u;
    ui.pending_action = CALCULATOR_UI_ACTION_STATISTICS_SUMMARY_PAGE;
    (void)calculator_controller_process(&controller);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_summary_variance.bmp", &lcd)) return 10;
    ui.screen = CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
    ui.statistics_summary_result = true;
    calculator_ui_set_error_id(&ui, CALCULATOR_UI_MESSAGE_NO_STAT_DATA);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_result_error.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, true);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_result_error_en.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, false);
    ui.error = false;
    ui.statistics_summary_result = false;
    ui.app = CALCULATOR_UI_APP_TABLE;
    strcpy(ui.advanced_fields[0], "x^2");
    strcpy(ui.advanced_fields[1], "2*x");
    strcpy(ui.advanced_fields[2], "0");
    strcpy(ui.advanced_fields[3], "20");
    strcpy(ui.advanced_fields[4], "1");
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    (void)calculator_controller_process(&controller);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_table.bmp", &lcd)) return 10;
    ui.table_cell_editing = true;
    strcpy(ui.table_cell_input, "2E+3");
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_table_cell_scientific.bmp", &lcd)) return 10;
    strcpy(ui.table_cell_input,"12345678901234567890123");
    preview_render(&lcd,&ui);
    if(!save_bmp("ui_cw_table_cell_long_edit.bmp",&lcd))return 10;
    ui.cursor_visible=false;
    preview_render(&lcd,&ui);
    if(!save_bmp("ui_cw_table_cell_long_blink_off.bmp",&lcd))return 10;
    ui.cursor_visible=true;
    ui.table_cell_editing = false;
    ui.screen = CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
    ui.advanced_result_valid = true;
    ui.table_tools = true;
    ui.table_tools_page = 0u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_table_tools.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, true);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_table_tools_en.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, false);
    ui.table_tools = false;
    ui.table_tools = true;
    ui.table_tools_page = 1u;
    ui.verify_enabled = true;
    calculator_ui_set_verification_state(&ui, CALCULATOR_UI_APP_TABLE, true);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_table_tools_verify.bmp", &lcd)) return 10;
    ui.table_tools = false;
    ui.pending_action = CALCULATOR_UI_ACTION_TABLE_VERIFY_CHANGED;
    (void)calculator_controller_process(&controller);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_table_verify.bmp", &lcd)) return 10;
    ui.format_selection = 1u;
    ui.table_row = 0u;
    strcpy(ui.table_cell_input, "0");
    ui.pending_action = CALCULATOR_UI_ACTION_TABLE_CELL_COMMIT;
    (void)calculator_controller_process(&controller);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_table_verify_feedback.bmp", &lcd)) return 10;
    ui.verify_enabled = false;
    calculator_ui_set_verification_state(&ui, CALCULATOR_UI_APP_TABLE, false);
    ui.pending_action = CALCULATOR_UI_ACTION_TABLE_VERIFY_CHANGED;
    (void)calculator_controller_process(&controller);
    ui.table_type_menu = true;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_table_type.bmp", &lcd)) return 10;
    ui.table_type_menu = false;
    ui.screen = CALCULATOR_UI_SCREEN_ADVANCED;
    ui.advanced_field_count = 5u;
    ui.advanced_scroll = 0u;
    ui.advanced_field = 2u;
    strcpy(ui.advanced_fields[0], "x^2");
    strcpy(ui.advanced_fields[1], "2*x");
    strcpy(ui.advanced_fields[2], "0");
    strcpy(ui.advanced_fields[3], "20");
    strcpy(ui.advanced_fields[4], "1");
    ui.advanced_result_valid = false;
    ui.statistics_summary_result = false;
    ui.error = false;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_table_range.bmp", &lcd)) return 10;
    ui.app = CALCULATOR_UI_APP_MATRIX;
    ui.matrix_target = 1u;
    ui.matrix_target_dimensions[0] = 0x22u;
    ui.matrix_target_dimensions[1] = 0u;
    ui.matrix_target_dimensions[2] = 0x32u;
    ui.screen = CALCULATOR_UI_SCREEN_MATRIX_TARGET;
    ui.array_target_action = CALCULATOR_UI_ARRAY_DEFINE;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_matrix_targets.bmp", &lcd)) return 10;
    ui.array_target_action = CALCULATOR_UI_ARRAY_MANAGE;
    ui.matrix_target = 0u;
    ui.matrix_target_option = 1u;
    ui.screen = CALCULATOR_UI_SCREEN_MATRIX_TARGET_OPTIONS;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_matrix_target_options.bmp", &lcd)) return 10;
    ui.matrix_rows = 2u;
    ui.matrix_columns = 3u;
    ui.matrix_dimension_field = 1u;
    ui.screen = CALCULATOR_UI_SCREEN_MATRIX_DIMENSIONS;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_matrix_dimensions.bmp", &lcd)) return 10;
    {
        const char *matrix_values[6] = {"1", "2", "3", "4", "5", "6"};
        ui.matrix_rows = 2u;
        ui.matrix_columns = 3u;
        ui.matrix_row = 1u;
        ui.matrix_column = 1u;
        calculator_ui_set_matrix_snapshot(&ui, 2u, 3u, matrix_values);
        ui.screen = CALCULATOR_UI_SCREEN_MATRIX_EDITOR;
        preview_render(&lcd, &ui);
        if (!save_bmp("ui_cw_matrix_editor.bmp", &lcd)) return 10;
        strcpy(ui.matrix_cell_input, "2E+3");
        ui.matrix_cell_input_dirty = true;
        preview_render(&lcd, &ui);
        if (!save_bmp("ui_cw_matrix_editor_scientific.bmp", &lcd)) return 10;
        ui.matrix_cell_input_dirty = false;
        ui.matrix_view_target = CALCULATOR_UI_MATRIX_ANSWER_TARGET;
        ui.screen = CALCULATOR_UI_SCREEN_MATRIX_VIEWER;
        preview_render(&lcd, &ui);
        if (!save_bmp("ui_cw_matans_viewer.bmp", &lcd)) return 10;
    }
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui.expression[0] = '\0';
    ui.result[0] = '\0';
    ui.result_valid = false;
    ui.matrix_options = true;
    ui.matrix_options_stage = 0u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_matrix_menu.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, true);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_matrix_menu_en.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, false);
    ui.matrix_options_stage = 7u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_matrix_abs_menu.bmp", &lcd)) return 10;
    ui.matrix_options = false;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    strcpy(ui.expression, "Det(MatA)");
    strcpy(ui.result, "9.99e-14");
    ui.result_valid = true;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_matrix_det_decimal_result.bmp", &lcd)) return 10;
    ui.expression[0] = '\0';
    ui.result[0] = '\0';
    ui.result_valid = false;
    ui.app = CALCULATOR_UI_APP_VECTOR;
    ui.vector_dimensions[0] = 2u;
    ui.vector_dimensions[1] = 3u;
    ui.matrix_target = 1u;
    ui.screen = CALCULATOR_UI_SCREEN_VECTOR_TARGET;
    ui.array_target_action = CALCULATOR_UI_ARRAY_DEFINE;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_vector_targets.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, true);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_vector_targets_en.bmp", &lcd)) return 10;
    ui.array_target_action = CALCULATOR_UI_ARRAY_MANAGE;
    calculator_ui_set_english(&ui, false);
    ui.vector_target_option = 3u;
    ui.screen = CALCULATOR_UI_SCREEN_VECTOR_TARGET_OPTIONS;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_vector_target_options.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, true);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_vector_target_options_en.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, false);
    ui.screen = CALCULATOR_UI_SCREEN_VECTOR_TARGET;
    ui.matrix_rows = 3u;
    ui.screen = CALCULATOR_UI_SCREEN_VECTOR_DIMENSIONS;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_vector_dimensions.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, true);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_vector_dimensions_en.bmp", &lcd)) return 10;
    calculator_ui_set_english(&ui, false);
    {
        const char *vector_values[3] = {"1", "2", "3"};
        ui.matrix_rows = 1u;
        ui.matrix_columns = 3u;
        ui.matrix_row = 0u;
        ui.matrix_column = 1u;
        calculator_ui_set_matrix_snapshot(&ui, 1u, 3u, vector_values);
        ui.screen = CALCULATOR_UI_SCREEN_VECTOR_EDITOR;
        preview_render(&lcd, &ui);
        if (!save_bmp("ui_cw_vector_editor.bmp", &lcd)) return 10;
        calculator_ui_set_english(&ui, true);
        preview_render(&lcd, &ui);
        if (!save_bmp("ui_cw_vector_editor_en.bmp", &lcd)) return 10;
        calculator_ui_set_english(&ui, false);
        ui.screen = CALCULATOR_UI_SCREEN_VECTOR_VIEWER;
        ui.matrix_view_target = CALC_ENGINE_VECTOR_SLOTS;
        preview_render(&lcd, &ui);
        if (!save_bmp("ui_cw_vector_ans.bmp", &lcd)) return 10;
    }
    ui.screen = CALCULATOR_UI_SCREEN_CATALOG;
    ui.catalog_kind = 11u;
    ui.catalog_index = 5u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_vector_catalog.bmp", &lcd)) return 10;
    ui.screen = CALCULATOR_UI_SCREEN_CATALOG;
    ui.catalog_kind = 14u;
    ui.catalog_index = 1u;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_engineering_symbols.bmp", &lcd)) return 10;
    ui.catalog_kind = 0u;
    /* Visible positions change when contextual catalog entries are hidden. */
    ui.catalog_index = (uint8_t)(calculator_ui_catalog_visible_count(&ui)-1u);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_engineering_catalog_entry.bmp", &lcd)) return 10;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui.app = CALCULATOR_UI_APP_CALCULATE;
    strcpy(ui.expression, "1E\x1d+1");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_engineering_prefix_expression.bmp", &lcd)) return 10;
    {
        calculator_ui_t saved=ui;
        calculator_ui_init(&ui);
        (void)calculator_ui_handle_matrix_key(&ui,2u,3u);
        preview_render(&lcd,&ui);
        if(!save_bmp("ui_cw_empty_power_base_cursor.bmp",&lcd))return 10;
        ui.cursor=4u;
        preview_render(&lcd,&ui);
        if(!save_bmp("ui_cw_empty_power_exponent_cursor.bmp",&lcd))return 10;
        ui.cursor=1u;
        (void)calculator_ui_insert_text(&ui,"9");
        preview_render(&lcd,&ui);
        if(!save_bmp("ui_cw_power_filled_base_cursor.bmp",&lcd))return 10;
        ui=saved;
    }
    ui.app = CALCULATOR_UI_APP_EQUATION;
    ui.equation_roots_valid = true;
    ui.equation_root_count = 2u;
    ui.equation_root_index = 1u;
    ui.equation_root_format[0] = 7u;
    ui.equation_root_format[1] = 0xffu;
    strcpy(ui.advanced_result, "x1=1<90\nx2=0-1i");
    ui.advanced_result_valid = true;
    ui.result_scroll = 0u;
    ui.result_valid = true;
    ui.result_format_mask = (uint16_t)((1u << 6u) | (1u << 7u));
    ui.result_format_mask_valid = true;
    ui.screen = CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_equation_complex_roots.bmp", &lcd)) return 10;
    ui.catalog_return_screen = CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
    ui.catalog_kind = 4u;
    ui.catalog_index = 0u;
    ui.screen = CALCULATOR_UI_SCREEN_CATALOG;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_equation_format.bmp", &lcd)) return 10;
    ui.verify_enabled = true;
    calculator_ui_set_verification_state(&ui, CALCULATOR_UI_APP_EQUATION, true);
    ui.advanced_operation = 0u;
    ui.table_tools_page = CALCULATOR_UI_EQ_VERIFY_NONE;
    strcpy(ui.advanced_fields[0], "2");
    strcpy(ui.advanced_fields[1], "2,1,5");
    strcpy(ui.advanced_fields[2], "1,-1,1");
    ui.advanced_field_count = 5u;
    ui.screen = CALCULATOR_UI_SCREEN_ADVANCED;
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    (void)calculator_controller_process(&controller);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_equation_verify_menu.bmp", &lcd)) return 10;
    ui.format_selection = 0u;
    (void)calculator_ui_handle_matrix_key(&ui, 8u, 4u);
    (void)calculator_controller_process(&controller);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_equation_verify_input.bmp", &lcd)) return 10;
    strcpy(ui.advanced_fields[3], "2");
    strcpy(ui.advanced_fields[4], "1");
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    (void)calculator_controller_process(&controller);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_equation_verify_feedback.bmp", &lcd)) return 10;
    (void)calculator_ui_handle_matrix_key(&ui, 8u, 4u);
    (void)calculator_controller_process(&controller);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_equation_verify_answer.bmp", &lcd)) return 10;
    (void)calculator_ui_handle_matrix_key(&ui, 8u, 4u);
    (void)calculator_controller_process(&controller);
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_equation_verify_solved.bmp", &lcd)) return 10;
    ui.verify_enabled = false;
    calculator_ui_set_verification_state(&ui, CALCULATOR_UI_APP_EQUATION, false);
    ui.app = CALCULATOR_UI_APP_CALCULATE;
    ui.setup_index = CALCULATOR_UI_SETUP_RESET_INDEX;
    ui.setup_scroll = 8u;
    ui.screen = CALCULATOR_UI_SCREEN_SETUP;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_setup_reset.bmp", &lcd)) return 10;
    ui.setup_index = CALCULATOR_UI_SETUP_MULTILINE_FONT_INDEX;
    ui.small_multiline_font = true;
    ui.screen = CALCULATOR_UI_SCREEN_SETUP_DETAIL;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_multiline_font_setting.bmp", &lcd)) return 10;
    {
        calculator_ui_t saved=ui;
        calculator_ui_init(&ui);ui.screen=CALCULATOR_UI_SCREEN_SETUP_DETAIL;
        for(ui.setup_index=0;ui.setup_index<calculator_ui_setup_item_count(&ui);++ui.setup_index)
            if(calculator_ui_setup_setting_index(&ui,ui.setup_index)==CALCULATOR_UI_SETUP_FREQUENCY_INDEX)break;
        ui.frequency_editing=true;ui.frequency_field=0;strcpy(ui.frequency_input,"168");
        preview_render(&lcd,&ui);
        if(!save_bmp("ui_cw_frequency_live_edit.bmp",&lcd))return 10;
        ui.cursor_visible=false;preview_render(&lcd,&ui);
        if(!save_bmp("ui_cw_frequency_blink_off.bmp",&lcd))return 10;
        ui=saved;
    }
    ui.storage_index = 0u;
    ui.storage_confirm = false;
    ui.screen = CALCULATOR_UI_SCREEN_RESET;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_reset_options.bmp", &lcd)) return 10;
    ui.storage_confirm = true;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_reset_confirm.bmp", &lcd)) return 10;
    ui.app = CALCULATOR_UI_APP_CALCULATE;
    ui.catalog_kind = 12u;
    ui.catalog_index = (uint8_t)(calculator_ui_catalog_visible_count(&ui)-1u);
    ui.screen = CALCULATOR_UI_SCREEN_CATALOG;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_calculate_tools.bmp", &lcd)) return 10;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui.expression[0] = '\0';
    ui.fraction_simplification_manual = true;
    strcpy(ui.result, "\x1e" "234\x1f/\x1e" "678\x1f");
    ui.result_valid = true;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_manual_fraction.bmp", &lcd)) return 10;
    strcpy(ui.result, "F=2, 117/339");
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_manual_simp.bmp", &lcd)) return 10;
    ui.output = CALCULATOR_UI_OUTPUT_LINEAR;
    strcpy(ui.expression,
        "12345678901234567890+98765432109876543210+31415926535897932384+27182818284590452353+11235813213455891442+66778899001122334455");
    ui.cursor = (uint16_t)strlen(ui.expression);
    strcpy(ui.result, "12345");
    ui.result_valid = true;
    ui.small_multiline_font = false;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_multiline_normal.bmp", &lcd)) return 10;
    ui.small_multiline_font = true;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_multiline_small.bmp", &lcd)) return 10;
    ui.output = CALCULATOR_UI_OUTPUT_MATH;
    ui.app = CALCULATOR_UI_APP_MATRIX;
    {
        /* Fix 9 values are wider than a 4-column cell: they must be elided
           inside their own cell instead of running into the neighbour. */
        static const char *const wide_values[16] = {
            "-1.234567890", "1234567890123", "-9.87654321", "0.0001234567",
            "1.2345678901", "-12345.6789", "7.777777777", "-0.000000001",
            "9.999999999", "-1.111111111", "2.222222222", "-3.333333333",
            "4.444444444", "-5.555555555", "6.666666666", "-7.777777777"
        };
        ui.matrix_target = 0u;
        ui.matrix_rows = 4u;
        ui.matrix_columns = 4u;
        ui.matrix_row = 2u;
        ui.matrix_column = 1u;
        calculator_ui_set_matrix_snapshot(&ui, 4u, 4u, wide_values);
        strcpy(ui.matrix_cell_input, "-1.2345678901");
        ui.matrix_cell_input_dirty = true;
        ui.screen = CALCULATOR_UI_SCREEN_MATRIX_EDITOR;
        preview_render(&lcd, &ui);
        if (!save_bmp("ui_cw_matrix_editor_wide_values.bmp", &lcd)) return 10;
        {
            bool saved_cursor=ui.cursor_visible;
            ui.matrix_cell_input[0]='\0';ui.cursor_visible=false;
            preview_render(&lcd,&ui);
            if(!save_bmp("ui_cw_matrix_empty_blink_off.bmp",&lcd))return 10;
            ui.cursor_visible=true;preview_render(&lcd,&ui);
            if(!save_bmp("ui_cw_matrix_empty_blink_on.bmp",&lcd))return 10;
            ui.cursor_visible=saved_cursor;
            strcpy(ui.matrix_cell_input,"-1.2345678901");
        }
        ui.matrix_cell_input_dirty = false;
        ui.screen = CALCULATOR_UI_SCREEN_MATRIX_VIEWER;
        preview_render(&lcd, &ui);
        if (!save_bmp("ui_cw_matrix_viewer_wide_values.bmp", &lcd)) return 10;
    }
    ui.app = CALCULATOR_UI_APP_CALCULATE;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui.output = CALCULATOR_UI_OUTPUT_LINEAR;
    strcpy(ui.expression, "1+2");
    ui.cursor = (uint16_t)strlen(ui.expression);
    strcpy(ui.result, "-1.2345678901234567890123456789");
    ui.result_valid = true;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_linear_long_result.bmp", &lcd)) return 10;
    ui.output = CALCULATOR_UI_OUTPUT_MATH;
    strcpy(ui.expression,
        "sin(12345678901234567890)+cos(98765432109876543210)+tan(11223344556677889900)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_natural_long_expression.bmp", &lcd)) return 10;
    ui.screen = CALCULATOR_UI_SCREEN_STATISTICS_EDITOR;
    ui.app = CALCULATOR_UI_APP_STATISTICS;
    calculator_statistics_clear(&controller.engine.statistics, true);
    if (calculator_statistics_add(&controller.engine.statistics,
            1.23456789012345e-9, -9.87654321e12) != CALC_OK) return 12;
    ui.statistics_model = &controller.engine.statistics;
    ui.statistics_paired = true;
    ui.statistics_columns = 2u;
    ui.statistics_frequency_enabled = false;
    ui.statistics_visible_rows = 3u;
    ui.statistics_row = 0u;
    ui.statistics_column = 0u;
    ui.statistics_options = false;
    ui.statistics_action_menu = false;
    ui.statistics_edit_menu = false;
    ui.statistics_sort_menu = false;
    ui.statistics_cell_input[0] = '\0';
    ui.error = false;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_statistics_wide_values.bmp", &lcd)) return 10;
    ui.app = CALCULATOR_UI_APP_EQUATION;
    ui.screen = CALCULATOR_UI_SCREEN_EQUATION_COEFFICIENTS;
    ui.equation_size = 2u;
    ui.advanced_operation = 0u;
    ui.advanced_field_count = 3u;
    strcpy(ui.advanced_fields[0], "2");
    strcpy(ui.advanced_fields[1], "1,-1,1");
    strcpy(ui.advanced_fields[2], "1,1,1");
    ui.equation_coefficient_row = 0u;
    ui.equation_coefficient_column = 0u;
    ui.equation_coefficient_editing = true;
    strcpy(ui.equation_coefficient_input, "-1.2345678901");
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_equation_coefficient_wide.bmp", &lcd)) return 10;
    ui.equation_coefficient_editing = false;
    /* 排列/组合：nPr/nCr 渲染为粗体 P/C（差异#6），结果态不画光标（差异#7）。
       置于所有帧之后并完整重置状态，避免污染其它基线帧。 */
    ui.app = CALCULATOR_UI_APP_CALCULATE;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui.output = CALCULATOR_UI_OUTPUT_MATH;
    ui.fraction_simplification_manual = false;
    ui.advanced_result_valid = false;
    ui.verify_enabled = false;
    strcpy(ui.expression, "5!+5nPr3+5nCr3");
    ui.cursor = (uint16_t)strlen(ui.expression);
    strcpy(ui.result, "190");
    ui.result_valid = true;
    preview_render(&lcd, &ui);
    if (!save_bmp("ui_cw_permutation_combination.bmp", &lcd)) return 10;
    calculator_controller_deinit(&controller);
    if (check_i18n) {
        uint8_t count = calculator_ui_render_untranslated_count();
        uint8_t index;
        for (index = 0u; index < count; ++index)
            printf("untranslated: %s\n", calculator_ui_render_untranslated_text(index));
        if (calculator_ui_render_untranslated_overflow())
            printf("untranslated: <pool overflow, list incomplete>\n");
        printf("i18n: %u untranslated label(s)\n", (unsigned)count);
        return count == 0u && !calculator_ui_render_untranslated_overflow() ? 0 : 1;
    }
    return 0;
}
