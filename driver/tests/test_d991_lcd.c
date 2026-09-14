#include "../d991_lcd.h"
#include "../calculator_ui.h"
#include "../calculator_controller.h"
#include "../calculator_ui_render.h"
#include "../calculator_ui_zh_font.h"
#include "../d991_keypad.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint8_t data;
    uint8_t read_value;
    bool output;
    bool cs;
    bool rd;
    bool wr;
    bool rs;
    bool reset;
    uint32_t delays[16];
    size_t delay_count;
    uint8_t written[20000];
    bool written_as_data[20000];
    size_t written_count;
} mock_t;

typedef struct {
    uint8_t selected_row;
    uint8_t sampled[D991_KEYPAD_ROWS];
    unsigned release_count;
    unsigned settle_count;
    unsigned event_count;
    uint8_t event_row;
    uint8_t event_column;
    bool event_pressed;
} keypad_mock_t;

static void keypad_select_row(void *context, uint8_t row)
{
    ((keypad_mock_t *)context)->selected_row = row;
}

static void keypad_release(void *context)
{
    ++((keypad_mock_t *)context)->release_count;
}

static uint8_t keypad_read(void *context)
{
    keypad_mock_t *mock = context;
    return mock->sampled[mock->selected_row];
}

static void keypad_settle(void *context)
{
    ++((keypad_mock_t *)context)->settle_count;
}

static void keypad_event(void *context, uint8_t row, uint8_t column, bool pressed)
{
    keypad_mock_t *mock = context;
    ++mock->event_count;
    mock->event_row = row;
    mock->event_column = column;
    mock->event_pressed = pressed;
}

static void write_data(void *context, uint8_t value)
{
    ((mock_t *)context)->data = value;
}

static uint8_t read_data(void *context)
{
    return ((mock_t *)context)->read_value;
}

static void set_output(void *context, bool output)
{
    ((mock_t *)context)->output = output;
}

static void set_cs(void *context, bool high) { ((mock_t *)context)->cs = high; }
static void set_rd(void *context, bool high) { ((mock_t *)context)->rd = high; }

static void set_wr(void *context, bool high)
{
    mock_t *mock = context;
    if (!mock->wr && high && !mock->cs && mock->reset &&
        mock->written_count < sizeof(mock->written)) {
        mock->written[mock->written_count] = mock->data;
        mock->written_as_data[mock->written_count] = mock->rs;
        ++mock->written_count;
    }
    mock->wr = high;
}

static void set_rs(void *context, bool data) { ((mock_t *)context)->rs = data; }
static void set_reset(void *context, bool high) { ((mock_t *)context)->reset = high; }

static void delay_ms(void *context, uint32_t ms)
{
    mock_t *mock = context;
    if (mock->delay_count < 16u) {
        mock->delays[mock->delay_count++] = ms;
    }
}

static void bus_delay(void *context) { (void)context; }

static d991_lcd_bus_t make_bus(mock_t *mock)
{
    d991_lcd_bus_t bus = {
        .context = mock,
        .write_data_bus = write_data,
        .read_data_bus = read_data,
        .set_data_bus_output = set_output,
        .set_cs = set_cs,
        .set_rd = set_rd,
        .set_wr = set_wr,
        .set_rs = set_rs,
        .set_reset = set_reset,
        .delay_ms = delay_ms,
        .bus_delay = bus_delay
    };
    return bus;
}

static void test_init_sequence(void)
{
    static const uint8_t expected_prefix[] = {
        0x88, 0x88, 0x88, 0x88, 0x93, 0xe3, 0xf8, 0x00, 0x2e, 0x81, 0x2a,
        0x81, 0x25, 0x84, 0x3f, 0x83, 0x10, 0x00, 0x32, 0xa0, 0xc8, 0xa4, 0xaf,
        0xb0, 0x10, 0x00
    };
    mock_t mock = {0};
    d991_lcd_t lcd;
    d991_lcd_bus_t bus = make_bus(&mock);
    size_t i;

    assert(d991_lcd_create(&lcd, &bus) == D991_LCD_OK);
    mock.written_count = 0u;
    mock.delay_count = 0u;
    assert(d991_lcd_init(&lcd) == D991_LCD_OK);
    assert(mock.written_count == sizeof(expected_prefix) + D991_LCD_FRAMEBUFFER_SIZE);
    assert(memcmp(mock.written, expected_prefix, sizeof(expected_prefix)) == 0);
    for (i = sizeof(expected_prefix); i < mock.written_count; ++i) {
        assert(mock.written[i] == 0u);
        assert(mock.written_as_data[i]);
    }
    assert(mock.delay_count == 7u);
    assert(mock.delays[0] == 20u && mock.delays[1] == 1u);
    assert(mock.delays[2] == 2u && mock.delays[3] == 2u);
    assert(mock.delays[4] == 100u && mock.delays[5] == 1u && mock.delays[6] == 1u);
}

static void test_pixels_and_icons(void)
{
    mock_t mock = {0};
    d991_lcd_t lcd;
    d991_lcd_bus_t bus = make_bus(&mock);

    assert(d991_lcd_create(&lcd, &bus) == D991_LCD_OK);
    d991_lcd_clear_buffer(&lcd, false);
    assert(d991_lcd_set_graphics_pixel(&lcd, 10u, 0u, true));
    assert((lcd.framebuffer[10] & 0x02u) != 0u);
    assert(d991_lcd_set_graphics_pixel(&lcd, 10u, 62u, true));
    assert((lcd.framebuffer[7u * 192u + 10u] & 0x80u) != 0u);
    assert(!d991_lcd_set_graphics_pixel(&lcd, 10u, 63u, true));
    assert(d991_lcd_set_icon(&lcd, D991_LCD_ICON_SOLAR, true));
    assert((lcd.framebuffer[183] & 0x01u) != 0u);
    assert(d991_lcd_get_icon(&lcd, D991_LCD_ICON_SOLAR));
}

static void test_sleep_sequence(void)
{
    mock_t mock = {0};
    d991_lcd_t lcd;
    d991_lcd_bus_t bus = make_bus(&mock);

    assert(d991_lcd_create(&lcd, &bus) == D991_LCD_OK);
    assert(d991_lcd_enter_sleep(&lcd) == D991_LCD_OK);
    assert(mock.written_count == 2u);
    assert(mock.written[0] == 0xaeu && mock.written[1] == 0xa9u);
    assert(!mock.written_as_data[0] && !mock.written_as_data[1]);
    assert(mock.delay_count == 1u && mock.delays[0] == 100u);
}

static void test_refresh_sizes(void)
{
    mock_t mock = {0};
    d991_lcd_t lcd;
    d991_lcd_bus_t bus = make_bus(&mock);
    size_t page_one_column_zero;
    size_t final_column;

    assert(d991_lcd_create(&lcd, &bus) == D991_LCD_OK);
    lcd.framebuffer[0u] = 0xa5u;
    lcd.framebuffer[1u] = 0x5au;
    lcd.framebuffer[D991_LCD_WIDTH] = 0x3cu;
    lcd.framebuffer[D991_LCD_FRAMEBUFFER_SIZE - 1u] = 0xc3u;
    mock.written_count = 0u;
    assert(d991_lcd_refresh_compatible(&lcd) == D991_LCD_OK);
    assert(mock.written_count == 2u + (D991_LCD_FRAMEBUFFER_SIZE * 4u));
    assert(mock.written[0u] == 0xe3u && !mock.written_as_data[0u]);
    assert(mock.written[1u] == 0xb0u && !mock.written_as_data[1u]);
    assert(mock.written[2u] == 0x10u && !mock.written_as_data[2u]);
    assert(mock.written[3u] == 0x00u && !mock.written_as_data[3u]);
    assert(mock.written[4u] == 0xa5u && mock.written_as_data[4u]);
    assert(mock.written[5u] == 0xb0u && !mock.written_as_data[5u]);
    assert(mock.written[6u] == 0x10u && !mock.written_as_data[6u]);
    assert(mock.written[7u] == 0x01u && !mock.written_as_data[7u]);
    assert(mock.written[8u] == 0x5au && mock.written_as_data[8u]);
    page_one_column_zero = 1u + (D991_LCD_WIDTH * 4u);
    assert(mock.written[page_one_column_zero] == 0xb1u);
    assert(mock.written[page_one_column_zero + 1u] == 0x10u);
    assert(mock.written[page_one_column_zero + 2u] == 0x00u);
    assert(mock.written[page_one_column_zero + 3u] == 0x3cu);
    assert(mock.written_as_data[page_one_column_zero + 3u]);
    final_column = 1u + ((D991_LCD_FRAMEBUFFER_SIZE - 1u) * 4u);
    assert(mock.written[final_column] == 0xb7u);
    assert(mock.written[final_column + 1u] == 0x1bu);
    assert(mock.written[final_column + 2u] == 0x0fu);
    assert(mock.written[final_column + 3u] == 0xc3u);
    assert(mock.written_as_data[final_column + 3u]);
    assert(mock.written[mock.written_count - 1u] == 0xe3u);
    assert(!mock.written_as_data[mock.written_count - 1u]);

    mock.written_count = 0u;
    assert(d991_lcd_refresh_contiguous(&lcd) == D991_LCD_OK);
    assert(mock.written_count == D991_LCD_FRAMEBUFFER_SIZE + (D991_LCD_PAGES * 3u));

    mock.written_count = 0u;
    assert(d991_lcd_refresh_region(&lcd, 10u, 1u, 5u, 9u,
                                   D991_LCD_REFRESH_COMPATIBLE) == D991_LCD_OK);
    assert(mock.written_count == 2u + (2u * 5u * 4u));
}

static void test_drawing(void)
{
    static const uint8_t bitmap[] = {0xa0u};
    mock_t mock = {0};
    d991_lcd_t lcd;
    d991_lcd_bus_t bus = make_bus(&mock);

    assert(d991_lcd_create(&lcd, &bus) == D991_LCD_OK);
    d991_lcd_clear_buffer(&lcd, false);
    d991_lcd_draw_line(&lcd, 0, 0, 3, 3, true);
    assert(d991_lcd_get_raw_pixel(&lcd, 0u, 1u));
    assert(d991_lcd_get_raw_pixel(&lcd, 3u, 4u));
    d991_lcd_fill_rect(&lcd, 10, 10, 2u, 2u, true);
    assert(d991_lcd_get_raw_pixel(&lcd, 11u, 12u));
    d991_lcd_blit_1bpp(&lcd, 20, 20, 3u, 1u, bitmap, 1u, false, true);
    assert(d991_lcd_get_raw_pixel(&lcd, 20u, 21u));
    assert(!d991_lcd_get_raw_pixel(&lcd, 21u, 21u));
    assert(d991_lcd_get_raw_pixel(&lcd, 22u, 21u));
}

static void test_calculator_ui_state(void)
{
    calculator_ui_t ui;

    calculator_ui_init(&ui);
    assert(strcmp(calculator_ui_app_name(&ui, 0u), "计算") == 0);
    assert(strcmp(calculator_ui_app_name(&ui, 6u), "表格") == 0);
    assert(strcmp(calculator_ui_app_name(&ui, 7u), "方程/函数") == 0);
    assert(strcmp(calculator_ui_app_name(&ui, 8u), "不等式") == 0);
    assert(strcmp(calculator_ui_app_name(&ui, 9u), "比例") == 0);
    assert(ui.screen == CALCULATOR_UI_SCREEN_CALCULATE);
    assert(ui.app == CALCULATOR_UI_APP_CALCULATE);
    assert(calculator_ui_handle_matrix_key(&ui, 7u, 0u));
    assert(calculator_ui_handle_matrix_key(&ui, 7u, 3u));
    assert(calculator_ui_handle_matrix_key(&ui, 7u, 1u));
    assert(strcmp(ui.expression, "1+2") == 0);
    assert(ui.cursor == 3u);

    assert(calculator_ui_handle_matrix_key(&ui, 0u, 2u));
    assert(calculator_ui_handle_matrix_key(&ui, 5u, 3u));
    assert(strcmp(ui.expression, "12") == 0);
    assert(ui.cursor == 1u);

    assert(calculator_ui_handle_matrix_key(&ui, 0u, 0u));
    assert(ui.shift && !ui.alpha);
    assert(calculator_ui_handle_matrix_key(&ui, 3u, 3u));
    assert(strcmp(ui.expression, "1asin(2") == 0);
    assert(!ui.shift);

    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(calculator_ui_take_action(&ui) == CALCULATOR_UI_ACTION_EVALUATE);
    assert(calculator_ui_take_action(&ui) == CALCULATOR_UI_ACTION_NONE);
    calculator_ui_set_result(&ui, "3");
    assert(ui.result_valid && strcmp(ui.result, "3") == 0);

    calculator_ui_init(&ui);
    assert(calculator_ui_handle_matrix_key(&ui, 0u, 1u));
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 2u));
    assert(strcmp(ui.expression, "e") == 0);
    assert(calculator_ui_handle_matrix_key(&ui, 0u, 0u));
    assert(calculator_ui_handle_matrix_key(&ui, 2u, 2u));
    assert(strcmp(ui.expression, "e^3") == 0);

    assert(calculator_ui_handle_matrix_key(&ui, 0u, 4u));
    assert(ui.screen == CALCULATOR_UI_SCREEN_MENU);
    assert(calculator_ui_handle_matrix_key(&ui, 6u, 0u));
    assert(ui.app == CALCULATOR_UI_APP_MATRIX);
    assert(ui.screen == CALCULATOR_UI_SCREEN_CALCULATE);
    assert(calculator_ui_take_action(&ui) == CALCULATOR_UI_ACTION_APP_CHANGED);

    calculator_ui_init(&ui);
    ui.screen = CALCULATOR_UI_SCREEN_MENU;
    ui.menu_index = CALCULATOR_UI_APP_VECTOR;
    assert(calculator_ui_handle_matrix_key(&ui, 0u, 2u));
    assert(ui.screen == CALCULATOR_UI_SCREEN_MENU);
    assert(ui.menu_index == CALCULATOR_UI_APP_MATRIX);
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;

    ui.app = CALCULATOR_UI_APP_BASE_N;
    ui.base = 2u;
    ui.expression[0] = '\0';
    ui.cursor = 0u;
    assert(calculator_ui_handle_matrix_key(&ui, 5u, 2u));
    assert(ui.expression[0] == '\0');
    assert(calculator_ui_handle_matrix_key(&ui, 7u, 0u));
    assert(strcmp(ui.expression, "1") == 0);
    assert(calculator_ui_handle_matrix_key(&ui, 1u, 0u));
    assert(ui.base_options);
    assert(calculator_ui_handle_matrix_key(&ui, 5u, 0u));
    assert(strcmp(ui.expression, "1and") == 0 && !ui.base_options);
    assert(calculator_ui_handle_matrix_key(&ui, 0u, 1u));
    assert(calculator_ui_handle_matrix_key(&ui, 2u, 3u));
    assert(ui.base == 16u);
    assert(calculator_ui_take_action(&ui) == CALCULATOR_UI_ACTION_BASE_CHANGED);

    calculator_ui_init(&ui);
    assert(calculator_ui_handle_matrix_key(&ui, 2u, 4u));
    assert(strcmp(ui.expression, "log(") == 0);
    assert(calculator_ui_handle_matrix_key(&ui, 5u, 3u));
    assert(ui.expression[0] == '\0' && ui.cursor == 0u);
    assert(calculator_ui_handle_matrix_key(&ui, 2u, 2u));
    assert(strcmp(ui.expression, "^2") == 0);
    assert(calculator_ui_handle_matrix_key(&ui, 5u, 3u));
    assert(ui.expression[0] == '\0');

    calculator_ui_init(&ui);
    ui.app = CALCULATOR_UI_APP_BASE_N;
    ui.base = 2u;
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 1u));
    assert(strcmp(ui.expression, ".") == 0);
    assert(ui.base == 10u);
    assert(calculator_ui_take_action(&ui) == CALCULATOR_UI_ACTION_BASE_CHANGED);

    assert(calculator_ui_handle_matrix_key(&ui, 0u, 0u));
    assert(calculator_ui_handle_matrix_key(&ui, 0u, 4u));
    assert(ui.screen == CALCULATOR_UI_SCREEN_SETUP);
    assert(calculator_ui_handle_matrix_key(&ui, 1u, 2u));
    assert(ui.setup_index == 1u);
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(ui.screen == CALCULATOR_UI_SCREEN_SETUP_DETAIL);
    assert(calculator_ui_handle_matrix_key(&ui, 1u, 3u));
    assert(ui.angle == CALCULATOR_UI_ANGLE_RAD);
    assert(calculator_ui_take_action(&ui) == CALCULATOR_UI_ACTION_SETUP_CHANGED);
    assert(calculator_ui_handle_matrix_key(&ui, 5u, 4u));
    assert(ui.screen == CALCULATOR_UI_SCREEN_SETUP);

    calculator_ui_init(&ui);
    ui.screen = CALCULATOR_UI_SCREEN_SETUP_DETAIL;
    ui.setup_index = CALCULATOR_UI_SETUP_FREQUENCY_INDEX;
    assert(ui.idle_frequency_mhz == 100u);
    assert(ui.compute_frequency_mhz == 160u);
    assert(calculator_ui_handle_matrix_key(&ui, 1u, 2u));
    assert(ui.frequency_field == 1u);
    assert(calculator_ui_handle_matrix_key(&ui, 0u, 2u));
    assert(ui.compute_frequency_mhz == 159u);
    assert(calculator_ui_take_action(&ui) ==
           CALCULATOR_UI_ACTION_FREQUENCY_CHANGED);
    assert(calculator_ui_handle_matrix_key(&ui, 0u, 3u));
    assert(ui.frequency_field == 0u);
    assert(calculator_ui_handle_matrix_key(&ui, 1u, 3u));
    assert(ui.idle_frequency_mhz == 101u);
    assert(ui.frequency_mhz == ui.idle_frequency_mhz);
    assert(calculator_ui_take_action(&ui) ==
           CALCULATOR_UI_ACTION_FREQUENCY_CHANGED);
    ui.app = CALCULATOR_UI_APP_MATRIX;
    ui.base = 16u;
    ui.expression[0] = '4';
    ui.expression[1] = '\0';
    ui.cursor = 1u;
    ui.shift = true;
    ui.matrix_options = true;
    calculator_ui_set_result(&ui, "4");
    assert(!calculator_ui_handle_matrix_key(&ui, 0u, 5u));
    assert(ui.app == CALCULATOR_UI_APP_MATRIX && ui.base == 16u);
    assert(ui.expression[0] == '4' && ui.cursor == 1u);
    assert(ui.shift && ui.matrix_options && ui.result_valid);

    calculator_ui_init(&ui);
    assert(calculator_ui_handle_matrix_key(&ui, 0u, 0u));
    assert(calculator_ui_handle_matrix_key(&ui, 5u, 4u));
    assert(!ui.display_enabled);
    assert(calculator_ui_take_action(&ui) == CALCULATOR_UI_ACTION_POWER_OFF);
    assert(calculator_ui_handle_matrix_key(&ui, 7u, 0u));
    assert(ui.expression[0] == '\0');
    assert(!calculator_ui_handle_matrix_key(&ui, 0u, 5u));
    assert(!ui.display_enabled);
}

static void test_keypad_scan_and_debounce(void)
{
    keypad_mock_t mock = {0};
    d991_keypad_t keypad;
    d991_keypad_bus_t bus = {
        .context = &mock,
        .select_row = keypad_select_row,
        .release_rows = keypad_release,
        .read_columns = keypad_read,
        .settle = keypad_settle
    };
    unsigned scan;

    assert(d991_keypad_create(&keypad, &bus));
    assert(d991_keypad_position_valid(0u, 0u));
    assert(d991_keypad_position_valid(8u, 4u));
    assert(!d991_keypad_position_valid(0u, 5u));
    assert(!d991_keypad_position_valid(5u, 5u));
    assert(!d991_keypad_position_valid(9u, 0u));

    mock.sampled[7] = (uint8_t)(1u << 2u);
    for (scan = 0u; scan < D991_KEYPAD_PRESS_SCANS - 1u; ++scan) {
        d991_keypad_scan(&keypad, keypad_event, &mock);
        assert(mock.event_count == 0u);
    }
    d991_keypad_scan(&keypad, keypad_event, &mock);
    assert(mock.event_count == 1u);
    assert(mock.event_row == 7u && mock.event_column == 2u && mock.event_pressed);

    mock.sampled[7] = 0u;
    for (scan = 0u; scan < D991_KEYPAD_RELEASE_SCANS; ++scan) {
        d991_keypad_scan(&keypad, keypad_event, &mock);
    }
    assert(mock.event_count == 2u && !mock.event_pressed);

    mock.sampled[0] = (uint8_t)(1u << 5u);
    for (scan = 0u; scan < D991_KEYPAD_PRESS_SCANS + 1u; ++scan) {
        d991_keypad_scan(&keypad, keypad_event, &mock);
    }
    assert(mock.event_count == 2u);
    mock.sampled[0] = 0u;

    mock.sampled[5] = (uint8_t)(1u << 5u);
    for (scan = 0u; scan < D991_KEYPAD_PRESS_SCANS + 1u; ++scan) {
        d991_keypad_scan(&keypad, keypad_event, &mock);
    }
    assert(mock.event_count == 2u);
}

static void test_keypad_release_bounce_no_double_press(void)
{
    keypad_mock_t mock = {0};
    d991_keypad_t keypad;
    const d991_keypad_bus_t bus = {
        .context = &mock,
        .select_row = keypad_select_row,
        keypad_release,
        keypad_read,
        keypad_settle
    };
    unsigned scan;

    assert(d991_keypad_create(&keypad, &bus));
    /* Press and confirm... */
    mock.sampled[7] = (uint8_t)(1u << 2u);
    for (scan = 0u; scan < D991_KEYPAD_PRESS_SCANS; ++scan) {
        d991_keypad_scan(&keypad, keypad_event, &mock);
    }
    assert(mock.event_count == 1u && mock.event_pressed);
    /* ...then bounce: released scans interleaved with a pressed blip must
       not produce a second press event before a stable release. */
    for (scan = 0u; scan < D991_KEYPAD_RELEASE_SCANS - 2u; ++scan) {
        mock.sampled[7] = 0u;
        d991_keypad_scan(&keypad, keypad_event, &mock);
        mock.sampled[7] = (uint8_t)(1u << 2u);
        d991_keypad_scan(&keypad, keypad_event, &mock);
    }
    assert(mock.event_count == 1u);
    mock.sampled[7] = 0u;
    for (scan = 0u; scan < D991_KEYPAD_RELEASE_SCANS; ++scan) {
        d991_keypad_scan(&keypad, keypad_event, &mock);
    }
    assert(mock.event_count == 2u && !mock.event_pressed);
}

static void test_keypad_long_press_repeat(void)
{
    keypad_mock_t mock = {0};
    d991_keypad_repeat_t repeat;
    unsigned index;
    uint32_t now;

    d991_keypad_repeat_init(&repeat);
    assert(d991_keypad_repeatable(0u, 2u));
    assert(d991_keypad_repeatable(0u, 3u));
    assert(d991_keypad_repeatable(1u, 2u));
    assert(d991_keypad_repeatable(1u, 3u));
    assert(!d991_keypad_repeatable(7u, 0u));

    d991_keypad_repeat_update(&repeat, 0u, 2u, true, 0u);
    assert(repeat.active && repeat.repeat_interval_ms ==
           D991_KEYPAD_REPEAT_INITIAL_MS);
    d991_keypad_repeat_poll(&repeat, D991_KEYPAD_LONG_PRESS_MS - 1u,
                            keypad_event, &mock);
    assert(mock.event_count == 0u);
    d991_keypad_repeat_poll(&repeat, D991_KEYPAD_LONG_PRESS_MS,
                            keypad_event, &mock);
    assert(mock.event_count == 1u && mock.event_row == 0u &&
           mock.event_column == 2u && mock.event_pressed);
    assert(repeat.repeat_interval_ms ==
           D991_KEYPAD_REPEAT_INITIAL_MS - D991_KEYPAD_REPEAT_ACCELERATION_MS);
    d991_keypad_repeat_poll(&repeat, repeat.next_repeat_ms - 1u,
                            keypad_event, &mock);
    assert(mock.event_count == 1u);
    now = repeat.next_repeat_ms;
    d991_keypad_repeat_poll(&repeat, now, keypad_event, &mock);
    assert(mock.event_count == 2u);

    for (index = 0u; index < 32u; ++index) {
        now = repeat.next_repeat_ms;
        d991_keypad_repeat_poll(&repeat, now, keypad_event, &mock);
        assert(repeat.repeat_interval_ms >= D991_KEYPAD_REPEAT_MIN_MS);
    }
    assert(repeat.repeat_interval_ms == D991_KEYPAD_REPEAT_MIN_MS);
    d991_keypad_repeat_update(&repeat, 0u, 2u, false, now);
    assert(!repeat.active);
    d991_keypad_repeat_poll(&repeat, now + 5000u, keypad_event, &mock);
    assert(mock.event_count == 34u);

    d991_keypad_repeat_update(&repeat, 7u, 0u, true, now + 6000u);
    assert(!repeat.active);
}

static void test_text_baseline_alignment(void)
{
    mock_t mock = {0};
    d991_lcd_t lcd;
    d991_lcd_bus_t bus = make_bus(&mock);
    const calculator_ui_font_provider_t *font = calculator_ui_builtin_zh_font();
    calculator_ui_text_metrics_t metrics;

    assert(d991_lcd_create(&lcd, &bus) == D991_LCD_OK);
    d991_lcd_clear_buffer(&lcd, false);
    assert(calculator_ui_text_measure("一", font,
                                      CALCULATOR_UI_TEXT_FONT_MIXED, false,
                                      &metrics));
    assert(metrics.advance == 13u && metrics.width == 13u && metrics.height == 12u);
    calculator_ui_text_draw(&lcd, 0, 20, "一", font,
                            CALCULATOR_UI_TEXT_FONT_MIXED, false, true, false);
    assert(d991_lcd_get_raw_pixel(&lcd, 1u, 16u));
    assert(!d991_lcd_get_raw_pixel(&lcd, 0u, 22u));

    d991_lcd_clear_buffer(&lcd, false);
    calculator_ui_text_draw(&lcd, 0, 20, "-", font,
                            CALCULATOR_UI_TEXT_FONT_MIXED, false, true, false);
    /* The midline sign sits on row 6 of the 11-row cell, centred on the
       Vonwaon digit ink band (rows 3-10). */
    assert(d991_lcd_get_raw_pixel(&lcd, 1u, 17u));
    assert(!d991_lcd_get_raw_pixel(&lcd, 1u, 22u));

    d991_lcd_clear_buffer(&lcd, false);
    assert(calculator_ui_text_measure("  1", font,
                                      CALCULATOR_UI_TEXT_FONT_MIXED, false,
                                      &metrics));
    assert(metrics.advance == 20u && metrics.width == 20u && metrics.height == 12u);
    calculator_ui_text_draw(&lcd, 0, 20, "  1", font,
                            CALCULATOR_UI_TEXT_FONT_MIXED, false, true, false);
    /* Mixed-mode digits share the Chinese baseline (graphics y=20,
       framebuffer y=21 after the LCD graphics-row offset). */
    assert(d991_lcd_get_raw_pixel(&lcd, 12u, 21u));

    d991_lcd_clear_buffer(&lcd, false);
    calculator_ui_text_draw(&lcd, 0, 20, "8", font,
                            CALCULATOR_UI_TEXT_FONT_MIXED, false, true, false);
    assert(d991_lcd_get_raw_pixel(&lcd, 1u, 21u));
}

static void test_calculator_ui_render(void)
{
    mock_t mock = {0};
    d991_lcd_t lcd;
    d991_lcd_bus_t bus = make_bus(&mock);
    calculator_ui_t ui;
    size_t index;
    size_t black_pixels = 0u;
    uint16_t x;
    uint16_t row_13_pixels = 0u;
    uint16_t row_37_pixels = 0u;

    assert(d991_lcd_create(&lcd, &bus) == D991_LCD_OK);
    calculator_ui_init(&ui);
    (void)calculator_ui_handle_matrix_key(&ui, 7u, 0u);
    (void)calculator_ui_handle_matrix_key(&ui, 7u, 3u);
    (void)calculator_ui_handle_matrix_key(&ui, 7u, 1u);
    calculator_ui_set_result(&ui, "3");
    calculator_ui_render(&lcd, &ui);
    for (index = 0u; index < sizeof(lcd.framebuffer); ++index) {
        if (lcd.framebuffer[index] != 0u) {
            ++black_pixels;
        }
    }
    assert(black_pixels > 20u);
    assert(d991_lcd_get_icon(&lcd, D991_LCD_ICON_DEGREE));
    assert(d991_lcd_get_icon(&lcd, D991_LCD_ICON_SOLAR));
    for (x = 0u; x < D991_LCD_WIDTH; ++x) {
        row_13_pixels += d991_lcd_get_raw_pixel(&lcd, x, 13u) ? 1u : 0u;
        row_37_pixels += d991_lcd_get_raw_pixel(&lcd, x, 37u) ? 1u : 0u;
    }
    assert(row_13_pixels < D991_LCD_WIDTH);
    assert(row_37_pixels < D991_LCD_WIDTH);

    (void)calculator_ui_handle_matrix_key(&ui, 0u, 4u);
    calculator_ui_render(&lcd, &ui);
    assert(ui.screen == CALCULATOR_UI_SCREEN_MENU);
    assert(d991_lcd_get_raw_pixel(&lcd, 2u, 2u));

    ui.menu_index = 1u;
    calculator_ui_render(&lcd, &ui);
    assert(d991_lcd_get_raw_pixel(&lcd, 48u, 2u));

    ui.screen = CALCULATOR_UI_SCREEN_SETUP;
    ui.setup_index = 0u;
    calculator_ui_render(&lcd, &ui);
    assert(d991_lcd_get_raw_pixel(&lcd, 188u, 6u));
    assert(!d991_lcd_get_raw_pixel(&lcd, 188u, 40u));
}

static void test_natural_layout_render(void)
{
    static const calculator_ui_layout_node_t a = {CALCULATOR_UI_LAYOUT_TEXT, "21x(5)", NULL, NULL, NULL};
    static const calculator_ui_layout_node_t b = {CALCULATOR_UI_LAYOUT_TEXT, "57", NULL, NULL, NULL};
    static const calculator_ui_layout_node_t fraction = {CALCULATOR_UI_LAYOUT_FRACTION, NULL, &a, &b, NULL};
    static const calculator_ui_layout_node_t one = {CALCULATOR_UI_LAYOUT_TEXT, "1", NULL, NULL, NULL};
    static const calculator_ui_layout_node_t integral = {CALCULATOR_UI_LAYOUT_INTEGRAL, NULL, &fraction, &one, &b};
    mock_t mock = {0};
    d991_lcd_t lcd;
    d991_lcd_bus_t bus = make_bus(&mock);
    calculator_ui_t ui;
    uint16_t x;
    uint8_t y;
    size_t upper_pixels = 0u;
    size_t result_pixels = 0u;
    size_t decimal_pixels = 0u;

    assert(d991_lcd_create(&lcd, &bus) == D991_LCD_OK);
    calculator_ui_init(&ui);
    calculator_ui_render_natural(&lcd, &ui, &integral, &fraction, &a);
    for (y = 9u; y < 48u; ++y) {
        for (x = 0u; x < 100u; ++x) {
            upper_pixels += d991_lcd_get_raw_pixel(&lcd, x, y) ? 1u : 0u;
        }
        for (x = 140u; x < 192u; ++x) {
            result_pixels += d991_lcd_get_raw_pixel(&lcd, x, y) ? 1u : 0u;
        }
    }
    for (y = 54u; y < 63u; ++y) {
        for (x = 80u; x < 192u; ++x) {
            decimal_pixels += d991_lcd_get_raw_pixel(&lcd, x, y) ? 1u : 0u;
        }
    }
    assert(upper_pixels > 40u);
    assert(result_pixels > 20u);
    assert(decimal_pixels > 20u);
}

static bool mock_external_font(void *context, uint32_t codepoint,
                               calculator_ui_glyph_t *glyph)
{
    uint8_t row;
    (void)context;
    if (codepoint != 0x8ba1u || glyph == NULL) {
        return false;
    }
    glyph->width = 16u;
    glyph->height = 16u;
    glyph->advance = 16u;
    glyph->x_offset = 0;
    glyph->y_offset = 0;
    for (row = 0u; row < 16u; ++row) {
        glyph->rows[row] = row == 0u || row == 15u ? 0xffffu : 0x8001u;
    }
    return true;
}

static bool mock_unavailable_font(void *context, uint32_t codepoint,
                                  calculator_ui_glyph_t *glyph)
{
    (void)context;
    (void)codepoint;
    (void)glyph;
    return false;
}

static bool mock_sparse_punctuation_font(void *context, uint32_t codepoint,
                                         calculator_ui_glyph_t *glyph)
{
    (void)context;
    if (glyph == NULL || (codepoint != 0xff0cu && codepoint != 0x3002u)) {
        return false;
    }
    memset(glyph, 0, sizeof(*glyph));
    glyph->width = 12u;
    glyph->height = 12u;
    glyph->advance = 12u;
    glyph->rows[0] = 0x0180u;
    glyph->rows[1] = 0x0180u;
    glyph->rows[2] = 0x0300u;
    glyph->rows[3] = 0x0300u;
    return true;
}

static void test_mixed_baseline_categories(void)
{
    mock_t mock = {0};
    d991_lcd_t lcd;
    d991_lcd_bus_t bus = make_bus(&mock);
    const calculator_ui_font_provider_t font = {
        .context = NULL,
        .read_glyph = mock_sparse_punctuation_font
    };

    assert(d991_lcd_create(&lcd, &bus) == D991_LCD_OK);
    d991_lcd_clear_buffer(&lcd, false);
    {
        calculator_ui_text_metrics_t metrics;
        assert(calculator_ui_text_measure("\xef\xbc\x8c\xe4\xb8\x80", &font,
                                          CALCULATOR_UI_TEXT_FONT_MIXED, false,
                                          &metrics));
        assert(metrics.advance == 20u);
    }
    calculator_ui_text_draw(&lcd, 0, 20, "\xef\xbc\x8c", &font,
                            CALCULATOR_UI_TEXT_FONT_MIXED, false,
                            true, false);
    /* The punctuation is horizontally compact and remains baseline-aligned. */
    assert(d991_lcd_get_raw_pixel(&lcd, 2u, 21u));
    assert(!d991_lcd_get_raw_pixel(&lcd, 2u, 14u));

    d991_lcd_clear_buffer(&lcd, false);
    calculator_ui_text_draw(&lcd, 20, 20, "2", &font,
                            CALCULATOR_UI_TEXT_FONT_MIXED, false,
                            true, false);
    assert(d991_lcd_get_raw_pixel(&lcd, 20u, 21u));
}

static void test_external_font_provider(void)
{
    mock_t mock = {0};
    d991_lcd_t lcd;
    d991_lcd_bus_t bus = make_bus(&mock);
    calculator_ui_t ui;
    const calculator_ui_font_provider_t font = {
        .context = NULL,
        .read_glyph = mock_external_font
    };

    assert(d991_lcd_create(&lcd, &bus) == D991_LCD_OK);
    calculator_ui_init(&ui);
    ui.screen = CALCULATOR_UI_SCREEN_MENU;
    calculator_ui_render_with_font(&lcd, &ui, &font);
    assert(d991_lcd_get_raw_pixel(&lcd, 1u, 1u));
    assert(d991_lcd_get_raw_pixel(&lcd, 16u, 1u));
    assert(d991_lcd_get_raw_pixel(&lcd, 1u, 16u));
}

static void test_ui_builtin_fallback_with_unavailable_external_font(void)
{
    mock_t mock = {0};
    d991_lcd_t lcd;
    d991_lcd_bus_t bus = make_bus(&mock);
    calculator_ui_t ui;
    const calculator_ui_font_provider_t font = {
        .context = NULL,
        .read_glyph = mock_unavailable_font
    };

    assert(d991_lcd_create(&lcd, &bus) == D991_LCD_OK);
    calculator_ui_init(&ui);
    calculator_ui_render_with_font(&lcd, &ui, &font);
    /* The empty editor is represented by its anchored caret; labels are
     * intentionally not dependent on the optional provider in this state. */
    assert(d991_lcd_count_on_pixels(&lcd) >= 12u);
    assert(d991_lcd_get_raw_pixel(&lcd, 4u, 10u));
}

static void test_storage_management_ui(void)
{
    calculator_ui_t ui;
    const uint32_t ids[] = {0x12345678u};
    const uint16_t bytes[] = {4u};
    const char *const names[] = {"测试程序"};
    uint8_t index;
    calculator_ui_init(&ui);
    calculator_ui_set_storage_status(&ui, true, true, false, NULL);
    assert(calculator_ui_set_storage_programs(&ui, ids, bytes, names, 1u));
    assert(calculator_ui_handle_matrix_key(&ui, 0u, 0u));
    assert(calculator_ui_handle_matrix_key(&ui, 0u, 4u));
    assert(ui.screen == CALCULATOR_UI_SCREEN_SETUP);
    for (index = 0u; index < 8u; ++index) {
        assert(calculator_ui_handle_matrix_key(&ui, 1u, 2u));
    }
    assert(ui.setup_index == 8u);
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(ui.screen == CALCULATOR_UI_SCREEN_STORAGE);
    assert(calculator_ui_take_action(&ui) == CALCULATOR_UI_ACTION_STORAGE_REFRESH);
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(ui.storage_confirm);
    assert(calculator_ui_take_action(&ui) == CALCULATOR_UI_ACTION_NONE);
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(calculator_ui_take_action(&ui) == CALCULATOR_UI_ACTION_STORAGE_CLEAR_CALCULATOR);
    assert(calculator_ui_handle_matrix_key(&ui, 1u, 2u));
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(ui.screen == CALCULATOR_UI_SCREEN_STORAGE_PROGRAMS);
    assert(calculator_ui_take_action(&ui) == CALCULATOR_UI_ACTION_STORAGE_PROGRAMS);
    assert(calculator_ui_selected_storage_program(&ui) == ids[0]);
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(ui.storage_program_confirm);
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(calculator_ui_take_action(&ui) == CALCULATOR_UI_ACTION_STORAGE_CLEAR_PROGRAM);
    assert(calculator_ui_set_storage_programs(&ui, NULL, NULL, NULL, 0u));
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(ui.screen == CALCULATOR_UI_SCREEN_STORAGE);
    assert(calculator_ui_handle_matrix_key(&ui, 1u, 2u));
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(calculator_ui_take_action(&ui) == CALCULATOR_UI_ACTION_STORAGE_CLEAR_EXTENSIONS);
    assert(calculator_ui_handle_matrix_key(&ui, 1u, 2u));
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(calculator_ui_take_action(&ui) == CALCULATOR_UI_ACTION_STORAGE_CLEAR_ALL);
    assert(calculator_ui_handle_matrix_key(&ui, 1u, 2u));
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(ui.screen == CALCULATOR_UI_SCREEN_SETUP);
}

static void test_packed_font_unpack(void)
{
    static const uint8_t packed_12x2[] = {
        0xa5u, 0xc0u,
        0x5au, 0x30u
    };
    calculator_ui_glyph_t glyph;

    assert(calculator_ui_unpack_msb_glyph(packed_12x2, 12u, 2u, 13u, &glyph));
    assert(glyph.width == 12u && glyph.height == 2u && glyph.advance == 13u);
    assert(glyph.rows[0] == 0xa5c0u);
    assert(glyph.rows[1] == 0x5a30u);
    assert(!calculator_ui_unpack_msb_glyph(packed_12x2, 17u, 2u, 17u, &glyph));
    assert(!calculator_ui_unpack_msb_glyph(packed_12x2, 12u, 2u, 11u, &glyph));
}

int main(void)
{
    test_init_sequence();
    test_pixels_and_icons();
    test_sleep_sequence();
    test_refresh_sizes();
    test_drawing();
    test_calculator_ui_state();
    test_keypad_scan_and_debounce();
    test_keypad_release_bounce_no_double_press();
    test_keypad_long_press_repeat();
    test_calculator_ui_render();
    test_natural_layout_render();
    test_external_font_provider();
    test_ui_builtin_fallback_with_unavailable_external_font();
    test_storage_management_ui();
    test_packed_font_unpack();
    test_text_baseline_alignment();
    test_mixed_baseline_categories();
    puts("d991_lcd tests passed");
    return 0;
}
