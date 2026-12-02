#include "../d991_lcd.h"
#include "../calculator_ui.h"
#include "../calculator_controller.h"
#include "../calculator_formula.h"
#include "../calculator_ui_render.h"
#include "../calculator_ui_zh_font.h"
#include "../calculator_ui_math_layout.h"
#include "../calculator_ui_small_ascii_font.h"
#include "../calculator_ui_view.h"
#include "../d991_keypad.h"
#include "../d991_lcd_diff.h"
#include "../d991_native_lcd_adapter.h"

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
    unsigned probe_count;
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

static bool keypad_probe(void *context)
{
    keypad_mock_t *mock = context;
    ++mock->probe_count;
    for (unsigned row = 0; row < D991_KEYPAD_ROWS; ++row)
        if (mock->sampled[row] != 0u) return true;
    return false;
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
        0x88, 0x88, 0x88, 0x88, 0x93, 0xe3, 0xf8, 0x00, 0x2c, 0x2e, 0x2f, 0x81, 0x15,
        0x84, 0x3f, 0x83, 0x10, 0x00, 0x32, 0xa0, 0xc8, 0xa4, 0xe3
    };
    mock_t mock = {0};
    d991_lcd_t lcd;
    d991_lcd_bus_t bus = make_bus(&mock);
    assert(d991_lcd_create(&lcd, &bus) == D991_LCD_OK);
    assert(d991_lcd_set_raw_pixel(&lcd, 0u, 0u, true));
    mock.written_count = 0u;
    mock.delay_count = 0u;
    assert(d991_lcd_init_at_contrast(&lcd, 21u) == D991_LCD_OK);
    assert(mock.written_count == sizeof(expected_prefix) + 4u * D991_LCD_FRAMEBUFFER_SIZE + 2u);
    assert(memcmp(mock.written, expected_prefix, sizeof(expected_prefix)) == 0);
    size_t i = sizeof(expected_prefix);
    for (unsigned page = 0u; page < D991_LCD_PAGES; ++page) {
        for (unsigned column = 0u; column < D991_LCD_WIDTH; ++column, i += 4u) {
            assert(mock.written[i] == (0xb0u | page));
            assert(mock.written[i+1u] == (0x10u | (column >> 4)));
            assert(mock.written[i+2u] == (column & 0x0fu));
            assert(mock.written_as_data[i+3u]);
            assert(mock.written[i+3u] == lcd.framebuffer[page * D991_LCD_WIDTH + column]);
        }
    }
    assert(mock.written[i] == 0xe3u && mock.written[i+1u] == 0xafu);
    assert(!mock.written_as_data[i+1u] && lcd.sent_framebuffer_valid);
    assert(mock.delay_count == 9u);
    assert(mock.delays[0] == 20u && mock.delays[1] == 1u);
    assert(mock.delays[2] == 1u && mock.delays[3] == 1u);
    assert(mock.delays[4] == 1u && mock.delays[5] == 1u);
    assert(mock.delays[6] == 20u && mock.delays[7] == 1u && mock.delays[8] == 1u);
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

static void test_text_baseline_preserves_top_row(void)
{
    mock_t mock = {0};
    d991_lcd_t lcd;
    uint8_t baseline_frame[D991_LCD_FRAMEBUFFER_SIZE];
    d991_lcd_bus_t bus = make_bus(&mock);
    const calculator_ui_font_provider_t *font =
        calculator_ui_builtin_zh_font();

    assert(d991_lcd_create(&lcd, &bus) == D991_LCD_OK);
    d991_lcd_clear_buffer(&lcd, false);
    calculator_ui_text_draw(&lcd, 2, 10, "双", font,
        CALCULATOR_UI_TEXT_FONT_AUTO, false, true, false);
    /* Text at the top edge must retain its entire cap, with a two-row guard
       so the LCD glass/controller edge cannot shave the first glyph row. */
    for (uint16_t x = 0u; x < D991_LCD_WIDTH; ++x) {
        assert((lcd.framebuffer[x] & 0x03u) == 0u);
    }
    memcpy(baseline_frame, lcd.framebuffer, sizeof(baseline_frame));

    d991_lcd_clear_buffer(&lcd, false);
    calculator_ui_text_draw(&lcd, 2, 13, "双", font,
        CALCULATOR_UI_TEXT_FONT_AUTO, false, true, false);
    assert(memcmp(baseline_frame, lcd.framebuffer,
                  sizeof(baseline_frame)) == 0);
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

/* Interpret the actual bus stream as controller RAM; do not trust the cache
   or planner to prove that the intended pixels were transferred. */
static size_t apply_lcd_bus(const mock_t *mock,uint8_t *ram)
{
    size_t i,data=0;unsigned page=0,column=0;
    for(i=0;i<mock->written_count;++i) {
        uint8_t b=mock->written[i];
        if(mock->written_as_data[i]) {
            assert(page<8 && column<192);
            ram[page*192+column++]=b;++data;
        } else if((b&0xf8u)==0xb0u)page=b&7u;
        else if((b&0xf0u)==0x10u)column=(column&15u)|((b&15u)<<4u);
        else if((b&0xf0u)==0)column=(column&0xf0u)|(b&15u);
    }
    return data;
}

static void test_dirty_page_bus_pixels_and_volume(void)
{
    unsigned mode,round,i;
    for(mode=0;mode<2;++mode) {
        mock_t mock={0};
        d991_lcd_t lcd;
        uint8_t ram[1536]={0};
        uint32_t random=17;
        d991_lcd_bus_t bus=make_bus(&mock);
        assert(d991_lcd_create(&lcd,&bus)==D991_LCD_OK);
        assert(d991_lcd_refresh_changed(&lcd,(d991_lcd_refresh_mode_t)mode)==D991_LCD_OK);
        assert(apply_lcd_bus(&mock,ram)==1536);
        mock.written_count=0;
        lcd.framebuffer[0]=1;lcd.framebuffer[1535]=0x80;
        assert(d991_lcd_refresh_changed(&lcd,(d991_lcd_refresh_mode_t)mode)==D991_LCD_OK);
        assert(apply_lcd_bus(&mock,ram)==2); /* old bounding rectangle sent 1536 */
        assert(mock.written_count==(mode==0?12u:8u));
        assert(memcmp(ram,lcd.framebuffer,1536)==0);
        for(round=0;round<65;++round) {
            unsigned minx=192,maxx=0,minpage=8,maxpage=0;
            size_t old_bytes=0;
            if(round==0)memset(lcd.framebuffer,0xff,1536);
            else for(i=0;i<1536;++i) {
                random=random*1664525u+1013904223u;
                if((random&63u)==0)lcd.framebuffer[i]^=(uint8_t)(random>>16);
            }
            for(i=0;i<1536;++i)if(lcd.framebuffer[i]!=lcd.sent_framebuffer[i]) {
                unsigned px=i%192,pg=i/192;
                if(px<minx)minx=px;
                if(px>maxx)maxx=px;
                if(pg<minpage)minpage=pg;
                if(pg>maxpage)maxpage=pg;
            }
            if(minpage<8)old_bytes=mode==0?
                2u+(maxpage-minpage+1u)*(maxx-minx+1u)*4u:
                (maxpage-minpage+1u)*(maxx-minx+4u);
            mock.written_count=0;
            assert(d991_lcd_refresh_changed(&lcd,(d991_lcd_refresh_mode_t)mode)==D991_LCD_OK);
            (void)apply_lcd_bus(&mock,ram);
            assert(memcmp(ram,lcd.framebuffer,1536)==0);
            assert(memcmp(lcd.sent_framebuffer,lcd.framebuffer,1536)==0);
            assert(mock.written_count<=old_bytes);
            if(round==0)assert(mock.written_count==(mode==0?6146u:1560u));
            mock.written_count=0;
            assert(d991_lcd_refresh_changed(&lcd,(d991_lcd_refresh_mode_t)mode)==D991_LCD_OK);
            assert(mock.written_count==0);
        }
        lcd.sent_framebuffer_valid=false;mock.written_count=0;
        assert(d991_lcd_refresh_changed(&lcd,(d991_lcd_refresh_mode_t)mode)==D991_LCD_OK);
        assert(apply_lcd_bus(&mock,ram)==1536);
        assert(memcmp(ram,lcd.framebuffer,1536)==0);
    }
    puts("LCD dirty-page bus: sparse corner data 1536 -> 2 bytes; dense command count unchanged");
}

static void test_native_canvas_diff_and_partial_present(void)
{
    mock_t mock={0};
    d991_lcd_t lcd;
    uint8_t ram[1536]={0};
    d991_native_lcd_adapter_t adapter;
    d991_native_api_t api;
    d991_native_canvas_t canvas;
    d991_lcd_bus_t bus=make_bus(&mock);
    assert(d991_lcd_create(&lcd,&bus)==D991_LCD_OK);
    d991_native_lcd_adapter_bind(&adapter,&lcd,&api,&canvas);
    assert(api.canvas_present(api.context,0,0,192,64));
    assert(apply_lcd_bus(&mock,ram)==1536);
    mock.written_count=0;
    assert(api.canvas_present(api.context,0,0,192,64));
    assert(mock.written_count==0);
    /* A late curve slice and a progress badge touch separate LCD pages. */
    lcd.framebuffer[192+165]=0x31;
    lcd.framebuffer[4*192+90]=0x54;
    assert(api.canvas_present(api.context,0,0,192,64));
    assert(apply_lcd_bus(&mock,ram)==2);
    assert(mock.written_count==12); /* formerly 6146 writes */
    assert(memcmp(ram,lcd.framebuffer,sizeof(ram))==0);
    mock.written_count=0;
    lcd.framebuffer[4*192+90]=0x21;
    assert(api.canvas_present(api.context,90,32,1,8));
    assert(apply_lcd_bus(&mock,ram)==1);
    assert(memcmp(ram,lcd.framebuffer,sizeof(ram))==0);
    mock.written_count=0;
    assert(!api.canvas_present(api.context,0,256,192,64));
    assert(!api.canvas_present(api.context,0,0,192,256));
    assert(!api.canvas_present(api.context,191,0,2,1));
    assert(mock.written_count==0);
    memset(lcd.framebuffer,0,sizeof(lcd.framebuffer));
    assert(d991_lcd_refresh_changed(&lcd,D991_LCD_REFRESH_COMPATIBLE)==D991_LCD_OK);
    (void)apply_lcd_bus(&mock,ram);
    assert(memcmp(ram,lcd.framebuffer,sizeof(ram))==0);
    puts("Native canvas: identical frame 0 writes; two changed bytes 12 vs 6146 writes; partial cache coherent");
}

/* Native/VM apps present canvas rectangles straight to the panel, bypassing
   d991_lcd_refresh_changed. The driver's dirty cache must still track those
   bytes, otherwise the next ordinary screen cannot erase the app's pixels:
   the diff sees no change and the panel keeps the stale app image. */
static void test_direct_present_keeps_dirty_cache_coherent(void)
{
    unsigned mode;
    for (mode = 0u; mode < 2u; ++mode) {
        mock_t mock = {0};
        d991_lcd_t lcd;
        uint8_t ram[1536] = {0};
        d991_lcd_bus_t bus = make_bus(&mock);
        const d991_lcd_refresh_mode_t refresh_mode = (d991_lcd_refresh_mode_t)mode;

        assert(d991_lcd_create(&lcd, &bus) == D991_LCD_OK);
        assert(d991_lcd_refresh_changed(&lcd, refresh_mode) == D991_LCD_OK);
        assert(apply_lcd_bus(&mock, ram) == D991_LCD_FRAMEBUFFER_SIZE);

        /* A native page: three full-width bands plus a partial band. */
        memset(lcd.framebuffer, 0, sizeof(lcd.framebuffer));
        memset(lcd.framebuffer + 2u * D991_LCD_WIDTH, 0xa5,
               3u * D991_LCD_WIDTH);
        lcd.framebuffer[6u * D991_LCD_WIDTH + 17u] = 0x3cu;
        mock.written_count = 0u;
        assert(d991_lcd_refresh_region(&lcd, 0u, 0u, D991_LCD_WIDTH,
                                       D991_LCD_RAM_HEIGHT, refresh_mode) ==
               D991_LCD_OK);
        (void)apply_lcd_bus(&mock, ram);
        assert(memcmp(ram, lcd.framebuffer, sizeof(ram)) == 0);

        /* The app closes; the ordinary UI clears the canvas and draws only a
           tiny caret. A correct cache makes the diff erase the whole page. */
        memset(lcd.framebuffer, 0, sizeof(lcd.framebuffer));
        lcd.framebuffer[0] = 0x80u;
        mock.written_count = 0u;
        assert(d991_lcd_refresh_changed(&lcd, refresh_mode) == D991_LCD_OK);
        (void)apply_lcd_bus(&mock, ram);
        assert(memcmp(ram, lcd.framebuffer, sizeof(ram)) == 0);
        assert(memcmp(lcd.sent_framebuffer, lcd.framebuffer,
                      sizeof(lcd.framebuffer)) == 0);
    }
    puts("LCD direct present: subsequent differential refresh erases app pixels");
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
    assert(CALCULATOR_UI_MATRIX_MAX_SIZE == 4u);
    ui.screen = CALCULATOR_UI_SCREEN_MATRIX_DIMENSIONS;
    ui.matrix_rows = 4u;
    ui.matrix_columns = 4u;
    ui.matrix_dimension_field = 0u;
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u)); /* confirm rows only */
    assert(ui.screen == CALCULATOR_UI_SCREEN_MATRIX_DIMENSIONS && ui.matrix_dimension_field == 1u);
    assert(calculator_ui_handle_matrix_key(&ui, 0u, 2u)); /* return to rows */
    assert(calculator_ui_handle_matrix_key(&ui, 6u, 1u)); /* 5 is outside the CW grid. */
    assert(ui.matrix_rows == 4u);
    assert(calculator_ui_handle_matrix_key(&ui, 6u, 0u)); /* 4 is valid. */
    assert(ui.matrix_rows == 4u);
    assert(calculator_ui_handle_matrix_key(&ui, 5u, 2u)); /* 9 remains rejected. */
    assert(ui.matrix_rows == 4u);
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
    assert(ui.shift);
    assert(calculator_ui_handle_matrix_key(&ui, 3u, 3u));
    assert(strcmp(ui.expression, "1asin(2") == 0);
    assert(!ui.shift);

    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(calculator_ui_take_action(&ui) == CALCULATOR_UI_ACTION_EVALUATE);
    assert(calculator_ui_take_action(&ui) == CALCULATOR_UI_ACTION_NONE);
    calculator_ui_set_result(&ui, "3");
    assert(ui.result_valid && strcmp(ui.result, "3") == 0);

    calculator_ui_init(&ui);
    assert(calculator_ui_insert_text(&ui, "e"));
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
    ui.app = CALCULATOR_UI_APP_COMPLEX;
    ui.screen = CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
    calculator_ui_open_catalog(&ui, 0u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_CATALOG);
    assert(calculator_ui_handle_matrix_key(&ui, 5u, 4u)); /* AC = back */
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT);

    calculator_ui_init(&ui);
    ui.screen = CALCULATOR_UI_SCREEN_MENU;
    ui.menu_index = 8u;
    assert(calculator_ui_handle_matrix_key(&ui, 0u, 2u));
    assert(ui.screen == CALCULATOR_UI_SCREEN_MENU);
    assert(ui.menu_index == 7u);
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
    assert(ui.screen == CALCULATOR_UI_SCREEN_CATALOG &&
           ui.catalog_kind == 13u);
    for (unsigned index = 0u; index < 4u; ++index)
        assert(calculator_ui_handle_matrix_key(&ui, 1u, 2u));
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(ui.base_options);
    assert(calculator_ui_handle_matrix_key(&ui, 7u, 0u));
    assert(strcmp(ui.expression, "1and") == 0 && !ui.base_options);
    ui.expression[0] = '\0';
    ui.cursor = 0u;
    assert(calculator_ui_handle_matrix_key(&ui, 1u, 0u));
    for (unsigned index = 0u; index < 5u; ++index)
        assert(calculator_ui_handle_matrix_key(&ui, 1u, 2u));
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(ui.base_options && ui.base_options_page == 1u);
    assert(calculator_ui_handle_matrix_key(&ui, 7u, 1u));
    assert(strcmp(ui.expression, "h") == 0 && !ui.base_options);
    assert(calculator_ui_handle_matrix_key(&ui, 1u, 0u));
    for (unsigned index = 0u; index < 3u; ++index)
        assert(calculator_ui_handle_matrix_key(&ui, 1u, 2u));
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(ui.base == 16u);
    assert(calculator_ui_take_action(&ui) == CALCULATOR_UI_ACTION_BASE_CHANGED);
    ui.base = 10u;
    ui.expression[0] = '\0';
    ui.cursor = 0u;
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 1u)); /* decimal point is invalid */
    assert(ui.base == 10u && ui.expression[0] == '\0');
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 2u)); /* exponent is invalid */
    assert(ui.base == 10u && ui.expression[0] == '\0');
    strcpy(ui.expression, "h");
    ui.cursor = 1u;
    assert(calculator_ui_handle_matrix_key(&ui, 1u, 0u)); /* CATALOG */
    for (unsigned index = 0u; index < 6u; ++index)
        assert(calculator_ui_handle_matrix_key(&ui, 1u, 2u)); /* A */
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(strcmp(ui.expression, "hA") == 0 && ui.base == 10u);
    assert(calculator_ui_handle_matrix_key(&ui, 3u, 3u)); /* SIN has the hexadecimal D legend */
    assert(strcmp(ui.expression, "hAD") == 0 && ui.base == 10u);
    strcpy(ui.expression, "b");
    ui.cursor = 1u;
    assert(calculator_ui_handle_matrix_key(&ui, 5u, 0u)); /* 7 is invalid after b */
    assert(strcmp(ui.expression, "b") == 0);
    assert(calculator_ui_handle_matrix_key(&ui, 7u, 0u)); /* 1 is valid after b */
    assert(strcmp(ui.expression, "b1") == 0);

    calculator_ui_init(&ui);
    assert(calculator_ui_handle_matrix_key(&ui, 2u, 4u));
    assert(strcmp(ui.expression, "logbase(\x1e\x1f,\x1e\x1f)") == 0);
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
    assert(ui.expression[0] == '\0');
    assert(ui.base == 2u);
    assert(calculator_ui_take_action(&ui) == CALCULATOR_UI_ACTION_NONE);

    assert(calculator_ui_handle_matrix_key(&ui, 0u, 0u));
    assert(calculator_ui_handle_matrix_key(&ui, 0u, 4u));
    assert(ui.screen == CALCULATOR_UI_SCREEN_SETUP_ROOT);
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u)); /* 1 calculation */
    assert(ui.screen == CALCULATOR_UI_SCREEN_SETUP);
    assert(ui.setup_group == CALCULATOR_UI_SETUP_GROUP_CALC);
    assert(calculator_ui_handle_matrix_key(&ui, 1u, 2u));
    assert(ui.setup_index == 1u);
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(ui.screen == CALCULATOR_UI_SCREEN_SETUP_DETAIL);
    assert(calculator_ui_handle_matrix_key(&ui, 7u, 1u)); /* 2: radian */
    assert(ui.angle == CALCULATOR_UI_ANGLE_RAD);
    assert(calculator_ui_take_action(&ui) == CALCULATOR_UI_ACTION_SETUP_CHANGED);
    assert(ui.screen == CALCULATOR_UI_SCREEN_SETUP);
    assert(calculator_ui_handle_matrix_key(&ui, 5u, 4u));
    assert(ui.screen == CALCULATOR_UI_SCREEN_SETUP_ROOT);
    assert(calculator_ui_handle_matrix_key(&ui, 1u, 2u));
    assert(calculator_ui_handle_matrix_key(&ui, 1u, 2u));
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(ui.screen == CALCULATOR_UI_SCREEN_RESET);
    assert(calculator_ui_handle_matrix_key(&ui, 5u, 4u));
    assert(ui.screen == CALCULATOR_UI_SCREEN_SETUP_ROOT);
    assert(calculator_ui_handle_matrix_key(&ui, 5u, 4u));
    assert(ui.screen == CALCULATOR_UI_SCREEN_CALCULATE);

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
    /* The frequency range is continuous from 16 to 168 MHz: the old jump from
     * 48 to 16 is gone, and values below 48 are reachable one step at a time. */
    ui.idle_frequency_mhz = 16u;
    assert(calculator_ui_handle_matrix_key(&ui, 1u, 3u));
    assert(ui.idle_frequency_mhz == 17u);
    assert(calculator_ui_handle_matrix_key(&ui, 0u, 2u));
    assert(ui.idle_frequency_mhz == 16u);
    assert(calculator_ui_handle_matrix_key(&ui, 0u, 2u));
    assert(ui.idle_frequency_mhz == 4u);
    assert(calculator_ui_handle_matrix_key(&ui, 1u, 3u));
    assert(ui.idle_frequency_mhz == 16u);
    ui.idle_frequency_mhz = 47u;
    assert(calculator_ui_handle_matrix_key(&ui, 1u, 3u));
    assert(ui.idle_frequency_mhz == 48u);
    assert(calculator_ui_take_action(&ui) ==
           CALCULATOR_UI_ACTION_FREQUENCY_CHANGED);
    ui.idle_frequency_mhz = 100u;
    ui.frequency_editing = true;
    strcpy(ui.frequency_input, "24");
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(ui.idle_frequency_mhz == 24u);
    assert(calculator_ui_take_action(&ui) ==
           CALCULATOR_UI_ACTION_FREQUENCY_CHANGED);
    assert(ui.quiet_frequency_mhz == 4u);
    assert(calculator_ui_handle_matrix_key(&ui, 1u, 2u));
    assert(calculator_ui_handle_matrix_key(&ui, 1u, 2u));
    assert(ui.frequency_field == 2u);
    assert(calculator_ui_handle_matrix_key(&ui, 1u, 3u));
    assert(ui.quiet_frequency_mhz == 16u);
    assert(calculator_ui_handle_matrix_key(&ui, 0u, 2u));
    assert(ui.quiet_frequency_mhz == 4u);
    ui.frequency_editing = true;
    strcpy(ui.frequency_input, "5");
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(ui.frequency_editing && ui.quiet_frequency_mhz == 4u);
    strcpy(ui.frequency_input, "36");
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(!ui.frequency_editing && ui.quiet_frequency_mhz == 36u);
    assert(ui.idle_frequency_mhz == 24u && ui.compute_frequency_mhz == 159u);
    assert(calculator_ui_take_action(&ui) == CALCULATOR_UI_ACTION_FREQUENCY_CHANGED);
    ui.screen = CALCULATOR_UI_SCREEN_SETUP_DETAIL;
    ui.setup_index = CALCULATOR_UI_SETUP_DECIMAL_POINT_INDEX;
    assert(!ui.decimal_comma);
    assert(calculator_ui_handle_matrix_key(&ui, 1u, 3u));
    assert(ui.decimal_comma);
    assert(calculator_ui_take_action(&ui) ==
           CALCULATOR_UI_ACTION_SETUP_CHANGED);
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

static bool extension_test_name(void *context, uint32_t index, char *name,
                               size_t capacity)
{
    static const char *const names[] = {"扩展甲", "控制工程"};
    const char *value;
    size_t length;
    (void)context;
    if (index >= sizeof(names) / sizeof(names[0]) || name == NULL ||
        capacity == 0u) return false;
    value = names[index];
    length = strlen(value);
    if (length >= capacity) return false;
    memcpy(name, value, length + 1u);
    return true;
}

static void test_d991_extension_launcher(void)
{
    calculator_ui_t ui;
    /* The firmware links at most one ROM-resident extension; the old
     * multi-app chooser page no longer exists. */
    calculator_ui_init(&ui);
    assert(!calculator_ui_set_extension_provider(&ui, 2u,
        extension_test_name, NULL));
    assert(ui.app_count == CALCULATOR_UI_BUILTIN_APP_COUNT);

    assert(calculator_ui_set_extension_provider(&ui, 0u, NULL, NULL));
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    assert(calculator_ui_handle_matrix_key(&ui, 0u, 0u));
    assert(calculator_ui_handle_matrix_key(&ui, 0u, 1u));
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(ui.screen == CALCULATOR_UI_SCREEN_CALCULATE);
    assert(calculator_ui_take_action(&ui) == CALCULATOR_UI_ACTION_NONE);

    calculator_ui_init(&ui);
    assert(calculator_ui_set_extension_provider(&ui, 1u,
        extension_test_name, NULL));
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    assert(calculator_ui_handle_matrix_key(&ui, 0u, 1u)); /* ALPHA */
    assert(calculator_ui_handle_matrix_key(&ui, 0u, 0u)); /* SHIFT */
    assert(ui.shift && ui.alpha);
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u)); /* EXE */
    assert(!ui.shift && !ui.alpha);
    assert(ui.app == CALCULATOR_UI_BUILTIN_APP_COUNT);
    assert(ui.screen == CALCULATOR_UI_SCREEN_CALCULATE);
    assert(calculator_ui_take_action(&ui) ==
           CALCULATOR_UI_ACTION_APP_CHANGED);

    /* SHIFT and ALPHA stay independent latches on the menu page. */
    calculator_ui_init(&ui);
    assert(calculator_ui_set_extension_provider(&ui, 1u,
        extension_test_name, NULL));
    ui.screen = CALCULATOR_UI_SCREEN_MENU;
    assert(calculator_ui_handle_matrix_key(&ui, 0u, 1u));
    assert(ui.alpha && !ui.shift);
    assert(calculator_ui_handle_matrix_key(&ui, 0u, 0u));
    assert(ui.alpha && ui.shift && ui.screen == CALCULATOR_UI_SCREEN_MENU);
    assert(calculator_ui_handle_matrix_key(&ui, 0u, 0u));
    assert(ui.alpha && !ui.shift && ui.screen == CALCULATOR_UI_SCREEN_MENU);
}

static void test_matrix_operation_catalog(void)
{
    calculator_ui_t ui;
    calculator_ui_init(&ui);
    ui.app = CALCULATOR_UI_APP_MATRIX;
    assert(calculator_ui_handle_matrix_key(&ui, 1u, 1u)); /* D991 matrix tools */
    assert(ui.matrix_options && ui.matrix_options_stage == 0u);
    assert(calculator_ui_handle_matrix_key(&ui, 5u, 2u)); /* determinant */
    assert(ui.matrix_options && ui.matrix_options_stage == 4u);
    assert(calculator_ui_handle_matrix_key(&ui, 5u, 1u)); /* MatB */
    assert(!ui.matrix_options && strcmp(ui.expression, "Det(MatB)") == 0);

    ui.expression[0] = '\0';
    ui.cursor = 0u;
    assert(calculator_ui_handle_matrix_key(&ui, 1u, 1u));
    assert(calculator_ui_handle_matrix_key(&ui, 6u, 0u)); /* inverse */
    assert(ui.matrix_options_stage == 5u);
    assert(calculator_ui_handle_matrix_key(&ui, 5u, 2u)); /* MatC */
    assert(strcmp(ui.expression, "Inv(MatC)") == 0);

    ui.expression[0] = '\0';
    ui.cursor = 0u;
    assert(calculator_ui_handle_matrix_key(&ui, 1u, 1u));
    assert(calculator_ui_handle_matrix_key(&ui, 6u, 1u)); /* transpose */
    assert(ui.matrix_options_stage == 6u);
    assert(calculator_ui_handle_matrix_key(&ui, 6u, 0u)); /* MatD */
    assert(strcmp(ui.expression, "Trn(MatD)") == 0);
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
        .settle = keypad_settle,
        .probe_pressed = keypad_probe
    };
    unsigned scan;

    assert(d991_keypad_create(&keypad, &bus));
    assert(d991_keypad_position_valid(0u, 0u));
    assert(d991_keypad_position_valid(8u, 4u));
    assert(!d991_keypad_position_valid(0u, 5u));
    assert(!d991_keypad_position_valid(5u, 5u));
    assert(!d991_keypad_position_valid(9u, 0u));

    for (scan = 0u; scan < 1000u; ++scan)
        d991_keypad_scan(&keypad, keypad_event, &mock);
    assert(mock.probe_count == 1000u && mock.settle_count == 0u);

    mock.sampled[7] = (uint8_t)(1u << 2u);
    for (scan = 0u; scan < D991_KEYPAD_PRESS_SCANS - 1u; ++scan) {
        d991_keypad_scan(&keypad, keypad_event, &mock);
        assert(mock.event_count == 0u);
    }
    d991_keypad_scan(&keypad, keypad_event, &mock);
    assert(mock.event_count == 1u);
    assert(mock.event_row == 7u && mock.event_column == 2u && mock.event_pressed);
    assert(mock.probe_count == 1001u);

    mock.sampled[7] = 0u;
    for (scan = 0u; scan < D991_KEYPAD_RELEASE_SCANS - 1u; ++scan) {
        d991_keypad_scan(&keypad, keypad_event, &mock);
        assert(mock.event_count == 1u);
    }
    d991_keypad_scan(&keypad, keypad_event, &mock);
    assert(mock.event_count == 2u && !mock.event_pressed);
    assert(mock.probe_count == 1001u);
    d991_keypad_scan(&keypad, keypad_event, &mock);
    assert(mock.probe_count == 1002u);
    assert(mock.settle_count ==
           D991_KEYPAD_ROWS * (D991_KEYPAD_PRESS_SCANS + D991_KEYPAD_RELEASE_SCANS));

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
        .release_rows = keypad_release,
        .read_columns = keypad_read,
        .settle = keypad_settle,
        .probe_pressed = keypad_probe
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
           D991_KEYPAD_REPEAT_INTERVAL_MS);
    d991_keypad_repeat_poll(&repeat, D991_KEYPAD_LONG_PRESS_MS - 1u,
                            keypad_event, &mock);
    assert(mock.event_count == 0u);
    d991_keypad_repeat_poll(&repeat, D991_KEYPAD_LONG_PRESS_MS,
                            keypad_event, &mock);
    assert(mock.event_count == 1u && mock.event_row == 0u &&
           mock.event_column == 2u && mock.event_pressed);
    /* 固定间隔:连发是反复单击,间隔不再逐次缩短。 */
    assert(repeat.repeat_interval_ms == D991_KEYPAD_REPEAT_INTERVAL_MS);
    assert(repeat.next_repeat_ms ==
           D991_KEYPAD_LONG_PRESS_MS + D991_KEYPAD_REPEAT_INTERVAL_MS);
    d991_keypad_repeat_poll(&repeat, repeat.next_repeat_ms - 1u,
                            keypad_event, &mock);
    assert(mock.event_count == 1u);
    now = repeat.next_repeat_ms;
    d991_keypad_repeat_poll(&repeat, now, keypad_event, &mock);
    assert(mock.event_count == 2u);

    /* 1.5 s 长按只产生 5 次连发(600/800/1000/1200/1400),再加首发共 6 格。 */
    for (index = 0u; index < 3u; ++index) {
        now = repeat.next_repeat_ms;
        assert(now <= 1500u);
        d991_keypad_repeat_poll(&repeat, now, keypad_event, &mock);
        assert(repeat.repeat_interval_ms == D991_KEYPAD_REPEAT_INTERVAL_MS);
    }
    assert(repeat.next_repeat_ms == 1600u);
    assert(mock.event_count == 5u);
    d991_keypad_repeat_update(&repeat, 0u, 2u, false, now);
    assert(!repeat.active);
    d991_keypad_repeat_poll(&repeat, now + 5000u, keypad_event, &mock);
    assert(mock.event_count == 5u);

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
    /* Baseline 20, math axis four rows above it, raw icon-row offset one. */
    assert(d991_lcd_get_raw_pixel(&lcd, 1u, 17u));
    assert(!d991_lcd_get_raw_pixel(&lcd, 1u, 22u));

    d991_lcd_clear_buffer(&lcd, false);
    assert(calculator_ui_text_measure("  1", font,
                                      CALCULATOR_UI_TEXT_FONT_MIXED, false,
                                      &metrics));
    assert(metrics.advance == 18u && metrics.width == 18u && metrics.height == 12u);
    calculator_ui_text_draw(&lcd, 0, 20, "  1", font,
                            CALCULATOR_UI_TEXT_FONT_MIXED, false, true, false);
    /* Mixed-mode digits share the Chinese baseline (graphics y=20,
       framebuffer y=21 after the LCD graphics-row offset). */
    assert(d991_lcd_get_raw_pixel(&lcd, 14u, 21u));

    d991_lcd_clear_buffer(&lcd, false);
    calculator_ui_text_draw(&lcd, 0, 20, "8", font,
                            CALCULATOR_UI_TEXT_FONT_MIXED, false, true, false);
    assert(d991_lcd_get_raw_pixel(&lcd, 1u, 21u));

    d991_lcd_clear_buffer(&lcd, false);
    assert(calculator_ui_text_measure("x=1", font,
        CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII, false, &metrics));
    assert(metrics.advance == 18u && metrics.width == 18u &&
           metrics.height == 10u);
    calculator_ui_text_draw(&lcd, 0, 20, "x=1", font,
        CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII, false, true, false);
    /* Compact summation bounds use one consistent 6x10 alphabet. */
    assert(calculator_ui_text_ink_height("x=1", font,
        CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII) <= 10u);
    assert(calculator_ui_text_measure("x=1.5", font,
        CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII, false, &metrics));
    assert(metrics.advance == 30u && metrics.height == 10u);
    {
        uint8_t reference[D991_LCD_FRAMEBUFFER_SIZE];
        unsigned digit, mode;
        static const char face_sample[]="0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
        for (digit = 0; face_sample[digit]; ++digit) {
            char text[2] = {face_sample[digit], 0};
            for (mode = 0; mode < 3; ++mode) {
                d991_lcd_clear_buffer(&lcd, false);
                assert(calculator_ui_text_measure(text, font,
                    (calculator_ui_text_font_t)mode, false, &metrics));
                assert(metrics.advance == 6u && metrics.width == 6u);
                calculator_ui_text_draw_clipped(&lcd, 5, 20, text, font,
                    (calculator_ui_text_font_t)mode, false, true);
                if (mode == 0) memcpy(reference, lcd.framebuffer, sizeof(reference));
                else assert(memcmp(reference, lcd.framebuffer, sizeof(reference)) == 0);
            }
        }
    }
}

static void test_exponent_caret_tracks_ink(void)
{
    mock_t mock = {0};
    d991_lcd_t lcd;
    d991_lcd_bus_t bus = make_bus(&mock);
    calculator_ui_t ui;
    uint8_t reference[D991_LCD_FRAMEBUFFER_SIZE];
    unsigned cursor, x, y, variant;
    static const char *const expressions[]={"9^123","9^-123","logbase(123,9)"};
    static const unsigned starts[]={2,2,8}, ends[]={5,6,11};
    static const unsigned expected[][5]={{12,18,24,30},{12,18,24,30,36},{24,30,36,42}};
    assert(d991_lcd_create(&lcd, &bus) == D991_LCD_OK);
    calculator_ui_init(&ui);
    ui.large_formula_font = false; /* Isolate the standard face's script geometry. */
    for(variant=0;variant<4;++variant) {
    if (variant==3) {
        /* Long exponents must pan the same content with or without the caret. */
        strcpy(ui.expression,"9^1234567890123456789012345678901234");
    } else
    strcpy(ui.expression, expressions[variant]);
    for (cursor=variant==3 ? (unsigned)strlen(ui.expression) : starts[variant];
         cursor<=(variant==3 ? (unsigned)strlen(ui.expression) : ends[variant]); ++cursor) {
        unsigned first_x=192, last_x=0, ink=0;
        ui.cursor=(uint16_t)cursor;
        ui.cursor_visible=false;
        calculator_ui_render(&lcd,&ui);
        memcpy(reference,lcd.framebuffer,sizeof(reference));
        ui.cursor_visible=true;
        calculator_ui_render(&lcd,&ui);
        for(y=0;y<64;++y)for(x=0;x<192;++x) {
            unsigned index=(y/8)*192+x;
            if(((lcd.framebuffer[index]^reference[index])&(1u<<(y%8)))!=0) {
                if(x<first_x)first_x=x;
                if(x>last_x)last_x=x;
                ++ink;
            }
        }
        /* Four-pixel input margin, six-pixel base and matching script pens. */
        assert(ink>0 && first_x==(variant==3 ? 184u : expected[variant][cursor-starts[variant]]) && last_x==first_x+1u);
    }
    }
    /* The base caret must use the painted base origin, including the
     * numeric exponent's six-pixel rise in MIXED mode. */
    strcpy(ui.expression, "9^123");
    ui.cursor=0;
    ui.cursor_visible=false;
    calculator_ui_render(&lcd, &ui);
    memcpy(reference, lcd.framebuffer, sizeof(reference));
    ui.cursor_visible=true;
    calculator_ui_render(&lcd, &ui);
    {
        unsigned top=64;
        for (y=0; y<64; ++y) {
            unsigned index=(y/8)*192+4;
            if (((lcd.framebuffer[index]^reference[index])&(1u<<(y%8)))!=0 && y<top)
                top=y;
        }
        /* Actual 8-row exponent gives a four-row rise above the base. */
        assert(top==6u);
    }
}

static void test_large_math_scripts_share_the_base_baseline(void)
{
    const calculator_ui_text_font_t large = CALCULATOR_UI_TEXT_FONT_FORMULA_LARGE;
    const calculator_ui_layout_node_t base = {.type = CALCULATOR_UI_LAYOUT_TEXT, .text = "x"};
    const calculator_ui_layout_node_t exponent = {.type = CALCULATOR_UI_LAYOUT_TEXT, .text = "-2"};
    const calculator_ui_layout_node_t number = {.type = CALCULATOR_UI_LAYOUT_TEXT, .text = "9"};
    const calculator_ui_layout_node_t log = {.type = CALCULATOR_UI_LAYOUT_TEXT, .text = "log"};
    const calculator_ui_layout_node_t argument = {.type = CALCULATOR_UI_LAYOUT_TEXT, .text = "z"};
    const calculator_ui_layout_node_t power = {
        .type = CALCULATOR_UI_LAYOUT_POWER, .first = &base, .second = &exponent};
    const calculator_ui_layout_node_t subscript = {
        .type = CALCULATOR_UI_LAYOUT_SUBSCRIPT, .first = &log, .second = &argument};
    const calculator_ui_layout_node_t row = {
        .type = CALCULATOR_UI_LAYOUT_ROW, .first = &power, .second = &number};
    calculator_ui_document_metrics_t script, line, digit;
    calculator_ui_script_geometry_t upper, lower;
    calculator_formula_t parsed;
    assert(calculator_formula_parse(&parsed, "9^-3"));
    const calculator_ui_layout_node_t *actual = calculator_formula_root(&parsed);
    assert(actual->type == CALCULATOR_UI_LAYOUT_POWER);
    assert(strcmp(actual->second->text, "-3") == 0);
    assert(calculator_formula_parse(&parsed, "9^(-3)"));
    actual = calculator_formula_root(&parsed);
    assert(actual->type == CALCULATOR_UI_LAYOUT_POWER);
    assert(actual->second->type == CALCULATOR_UI_LAYOUT_ROW);
    assert(strcmp(actual->second->first->text, "-") == 0);
    assert(strcmp(actual->second->second->text, "3") == 0);

    calculator_ui_script_geometry(&power, NULL, large, &upper);
    assert(upper.script_font == CALCULATOR_UI_TEXT_FONT_SCRIPT && upper.base_y > 0u);
    assert(calculator_ui_document_measure(&exponent, NULL, upper.script_font, &script));
    assert(script.height == 5u);
    assert(upper.script_y + script.baseline == upper.size.baseline - 7);
    assert(calculator_ui_document_measure(&row, NULL, large, &line));
    assert(calculator_ui_document_measure(&number, NULL, large, &digit));
    assert(calculator_ui_document_row_child_y(line, upper.size, large) + upper.size.baseline ==
           calculator_ui_document_row_child_y(line, digit, large) + digit.baseline);
    assert(line.height >= upper.size.height && line.height >= digit.height);

    calculator_ui_script_geometry(&subscript, NULL, large, &lower);
    assert(lower.script_font == CALCULATOR_UI_TEXT_FONT_SCRIPT && lower.base_y == 0u);
    assert(calculator_ui_document_measure(&argument, NULL, lower.script_font, &script));
    assert(lower.script_y + script.baseline == lower.size.baseline + 4);
    assert(lower.size.height == lower.script_y + script.height);
}

static void test_vm_power_shared_font(void)
{
    mock_t mock = {0};
    d991_lcd_t lcd;
    d991_lcd_bus_t bus = make_bus(&mock);
    calculator_ui_document_metrics_t size;
    unsigned digit, mode, row, column;
    assert(d991_lcd_create(&lcd, &bus) == D991_LCD_OK);
    for (mode=0; mode<3; ++mode) for (digit=0; digit<10; ++digit) {
        char exponent[3] = {'-', (char)('0'+digit), 0};
        const calculator_ui_small_glyph_t *glyph =
            calculator_ui_small_ascii_glyph((uint32_t)exponent[1]);
        calculator_ui_text_font_t face = (calculator_ui_text_font_t)mode;
        assert(calculator_ui_math_power_measure("9", exponent, NULL, face, &size));
        assert(size.width == 19u && size.height == 12u);
        d991_lcd_clear_buffer(&lcd, false);
        calculator_ui_math_power_draw(&lcd, 20, (int16_t)(6u+size.height-1u),
                                      "9", exponent, NULL, face, true);
        /* Six-pixel base and minus pens; exponent uses the primary
         * 5x8 bitmap at the exact top, not the retired VM 3x5 face. */
        for (row=0; row<8; ++row) for (column=0; column<5; ++column)
            assert(d991_lcd_get_raw_pixel(&lcd, 34u+column, 7u+row) ==
                ((glyph->rows[row] & (1u << (4u-column))) != 0u));
        for (row=0; row<64; ++row) for (column=0; column<192; ++column)
            if (d991_lcd_get_raw_pixel(&lcd, column, row))
                assert(column>=20 && column<20u+size.width && row>=7 && row<7u+size.height);
    }
    assert(!calculator_ui_math_power_measure("9", "", NULL, 0, &size));
    assert(!calculator_ui_math_power_measure("9", "x", NULL, 0, &size));
    assert(!calculator_ui_math_power_measure("9", NULL, NULL, 0, &size));
    assert(!calculator_ui_math_power_measure(NULL, "2", NULL, 0, &size));
    assert(!calculator_ui_math_power_measure("9", "2", NULL, 0, NULL));
    d991_lcd_clear_buffer(&lcd, false);
    calculator_ui_math_power_draw(&lcd, 0, 20, "9", "x", NULL, 0, true);
    for (row=0; row<sizeof(lcd.framebuffer); ++row) assert(lcd.framebuffer[row]==0);
}

static void test_caret_blink_redraw(void)
{
    mock_t mock = {0};
    d991_lcd_t lcd;
    d991_lcd_bus_t bus = make_bus(&mock);
    calculator_ui_t ui;
    const calculator_ui_font_provider_t *font = calculator_ui_builtin_zh_font();
    uint8_t shown[D991_LCD_FRAMEBUFFER_SIZE];

    assert(d991_lcd_create(&lcd, &bus) == D991_LCD_OK);
    calculator_ui_init(&ui);
    for (unsigned state = 0; state < 5; ++state) {
        if (state == 1) calculator_ui_set_result(&ui, "3");
        if (state == 2) ui.screen = CALCULATOR_UI_SCREEN_MENU;
        if (state == 3) {
            ui.screen = CALCULATOR_UI_SCREEN_MATRIX_EDITOR;
            ui.matrix_rows = 1;
            ui.matrix_columns = 1;
        }
        if (state == 4) ui.matrix_cell_input_dirty = true;
        bool blinks = state == 0 || state == 4;
        calculator_ui_set_cursor_visible(&ui, true);
        assert(calculator_ui_render_with_font(&lcd, &ui, font) == blinks);
        memcpy(shown, lcd.framebuffer, sizeof(shown));
        calculator_ui_set_cursor_visible(&ui, false);
        assert(calculator_ui_render_with_font(&lcd, &ui, font) == blinks);
        assert((memcmp(shown, lcd.framebuffer, sizeof(shown)) != 0) == blinks);
    }
}

static void test_calculator_ui_render(void)
{
    mock_t mock = {0};
    d991_lcd_t lcd;
    d991_lcd_bus_t bus = make_bus(&mock);
    calculator_ui_t ui;
    size_t index;
    size_t black_pixels = 0u;
    uint8_t dot_frame[D991_LCD_FRAMEBUFFER_SIZE];
    uint16_t x;
    uint16_t row_13_pixels = 0u;
    uint16_t row_37_pixels = 0u;

    assert(d991_lcd_create(&lcd, &bus) == D991_LCD_OK);
    calculator_ui_init(&ui);
    (void)calculator_ui_handle_matrix_key(&ui, 7u, 0u);
    (void)calculator_ui_handle_matrix_key(&ui, 7u, 3u);
    (void)calculator_ui_handle_matrix_key(&ui, 7u, 1u);
    calculator_ui_set_result(&ui, "3");
    ui.history_count = 2u;
    (void)snprintf(ui.history[0], sizeof(ui.history[0]), "%s", ui.expression);
    calculator_ui_render(&lcd, &ui);
    for (index = 0u; index < sizeof(lcd.framebuffer); ++index) {
        if (lcd.framebuffer[index] != 0u) {
            ++black_pixels;
        }
    }
    assert(black_pixels > 20u);
    assert(d991_lcd_get_icon(&lcd, D991_LCD_ICON_DEGREE));
    assert(d991_lcd_get_icon(&lcd, D991_LCD_ICON_SOLAR));
    assert(d991_lcd_get_icon(&lcd, D991_LCD_ICON_UP));
    assert(!d991_lcd_get_icon(&lcd, D991_LCD_ICON_DOWN));
    /* Option C: `01` is the ALPHA letter layer, so the A icon must follow it
       and the layer must insert the key cap letter and drop itself. */
    assert(!d991_lcd_get_icon(&lcd, D991_LCD_ICON_ALPHA));
    (void)calculator_ui_handle_matrix_key(&ui, 0u, 1u);
    assert(ui.alpha);
    calculator_ui_render(&lcd, &ui);
    assert(d991_lcd_get_icon(&lcd, D991_LCD_ICON_ALPHA));
    (void)calculator_ui_handle_matrix_key(&ui, 3u, 2u);
    assert(strchr(ui.expression, 'C') != NULL);
    assert(!ui.alpha);
    calculator_ui_render(&lcd, &ui);
    assert(!d991_lcd_get_icon(&lcd, D991_LCD_ICON_ALPHA));
    ui.history_position = 1u;
    calculator_ui_render(&lcd, &ui);
    assert(d991_lcd_get_icon(&lcd, D991_LCD_ICON_DOWN));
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

    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui.output = CALCULATOR_UI_OUTPUT_MATH_DECIMAL;
    calculator_ui_set_result(&ui, "1.25");
    calculator_ui_render(&lcd, &ui);
    memcpy(dot_frame, lcd.framebuffer, sizeof(dot_frame));
    ui.decimal_comma = true;
    calculator_ui_render(&lcd, &ui);
    assert(memcmp(dot_frame, lcd.framebuffer, sizeof(dot_frame)) != 0);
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
    assert(d991_lcd_get_raw_pixel(&lcd, 4u, 11u));
    assert(!d991_lcd_get_raw_pixel(&lcd, 4u, 12u));
}

static void test_storage_management_ui(void)
{
    calculator_ui_t ui;
    calculator_ui_init(&ui);
    calculator_ui_set_storage_status(&ui, true, true, NULL);
    /* Device tools now live at the bottom of the system settings list. */
    ui.screen = CALCULATOR_UI_SCREEN_SETUP_ROOT;
    ui.setup_root_index = 1u;
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(ui.setup_group == CALCULATOR_UI_SETUP_GROUP_SYSTEM);
    ui.setup_index = 4u;
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(ui.screen == CALCULATOR_UI_SCREEN_D991_TOOLS);
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u)); /* storage */
    assert(ui.screen == CALCULATOR_UI_SCREEN_STORAGE);
    assert(calculator_ui_take_action(&ui) == CALCULATOR_UI_ACTION_STORAGE_REFRESH);
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(ui.storage_confirm);
    assert(calculator_ui_take_action(&ui) == CALCULATOR_UI_ACTION_NONE);
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(calculator_ui_take_action(&ui) == CALCULATOR_UI_ACTION_STORAGE_CLEAR_CALCULATOR);
    assert(calculator_ui_handle_matrix_key(&ui, 1u, 2u));
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(ui.storage_confirm);
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(calculator_ui_take_action(&ui) == CALCULATOR_UI_ACTION_STORAGE_CLEAR_ALL);
    /* The third row is "back": it returns to the D991 tools page instead of
     * erasing anything (there is no TF extension list to clear any more). */
    assert(calculator_ui_handle_matrix_key(&ui, 1u, 2u));
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    assert(ui.screen == CALCULATOR_UI_SCREEN_D991_TOOLS);
}

static bool mock_oversized_han(void *context,uint32_t codepoint,calculator_ui_glyph_t *glyph)
{
    return codepoint>=0x3000u&&codepoint<=0x9fffu?
        mock_external_font(context,0x8ba1u,glyph):false;
}

static void test_chrome_font_invariance(void)
{
    static d991_lcd_t normal,external;
    calculator_ui_t ui;
    const calculator_ui_font_provider_t font={NULL,mock_oversized_han};
    calculator_ui_init(&ui);
    ui.screen=CALCULATOR_UI_SCREEN_SETUP_ROOT;
    calculator_ui_render(&normal,&ui);
    calculator_ui_render_with_font(&external,&ui,&font);
    assert(memcmp(normal.framebuffer,external.framebuffer,sizeof(normal.framebuffer))==0);
    calculator_ui_open_catalog(&ui,14u);
    calculator_ui_render(&normal,&ui);
    calculator_ui_render_with_font(&external,&ui,&font);
    assert(memcmp(normal.framebuffer,external.framebuffer,sizeof(normal.framebuffer))==0);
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

static void test_linear_ink_and_caret_share_top(void)
{
    mock_t mock={0};
    d991_lcd_t lcd;
    d991_lcd_bus_t bus=make_bus(&mock);
    calculator_ui_t ui;
    uint8_t reference[D991_LCD_FRAMEBUFFER_SIZE];
    unsigned x,y,text_top=64,caret_top=64,caret_bottom=0;
    assert(d991_lcd_create(&lcd,&bus)==D991_LCD_OK);
    calculator_ui_init(&ui);
    ui.output=CALCULATOR_UI_OUTPUT_LINEAR;
    strcpy(ui.expression,"1E\x1d+1");
    ui.cursor=(uint16_t)strlen(ui.expression);
    ui.cursor_visible=false;
    calculator_ui_render(&lcd,&ui);
    memcpy(reference,lcd.framebuffer,sizeof(reference));
    for(y=1;y<20;++y)for(x=4;x<28;++x)
        if(d991_lcd_get_raw_pixel(&lcd,x,y)&&y<text_top)text_top=y;
    ui.cursor_visible=true;
    calculator_ui_render(&lcd,&ui);
    for(y=1;y<20;++y)for(x=4;x<40;++x)
        if((lcd.framebuffer[(y/8)*192+x]^reference[(y/8)*192+x])&(1u<<(y%8))) {
            if(y<caret_top)caret_top=y;
            if(y>caret_bottom)caret_bottom=y;
        }
    assert(text_top >= 2 && caret_top == text_top && caret_bottom < 16);
    assert(caret_bottom-caret_top+1==10);
    unsigned digit_top = caret_top;
    {
        int16_t top,bottom;
        assert(calculator_ui_text_caret_bounds("1+2",1,NULL,CALCULATOR_UI_TEXT_FONT_MIXED,&top,&bottom));
        assert(bottom-top+1==5); /* plus is shorter and centered on the axis */
    }
    ui.cursor=3;ui.cursor_visible=false;
    calculator_ui_render(&lcd,&ui);memcpy(reference,lcd.framebuffer,sizeof(reference));
    ui.cursor_visible=true;calculator_ui_render(&lcd,&ui);
    caret_top=64;caret_bottom=0;
    for(y=1;y<20;++y)for(x=4;x<40;++x)
        if((lcd.framebuffer[(y/8)*192+x]^reference[(y/8)*192+x])&(1u<<(y%8))) {
            if(y<caret_top)caret_top=y;
            if(y>caret_bottom)caret_bottom=y;
        }
    assert(caret_top > digit_top && caret_bottom < 16 && caret_bottom-caret_top+1==7);
}

static void test_linear_ascii_wrap_matches_prefix_measurement(void)
{
    const char *text = "1234567890*cos(123.5) / 2E\x1d+10+Ans";
    const calculator_ui_text_font_t modes[] = {
        CALCULATOR_UI_TEXT_FONT_MIXED, CALCULATOR_UI_TEXT_FONT_COMPACT_ASCII,
        CALCULATOR_UI_TEXT_FONT_FORMULA_LARGE
    };
    for (unsigned mode = 0; mode < sizeof(modes)/sizeof(*modes); ++mode) {
        for (uint16_t width = 0; width <= 200; ++width) {
            uint16_t expected = 0;
            while (text[expected] != '\0') {
                uint16_t advance = calculator_ui_text_prefix_advance(
                    text, (uint16_t)(expected + 1u), NULL, modes[mode], false);
                if (advance > width && expected != 0u) break;
                ++expected;
                if (advance > width) break;
            }
            assert(calculator_ui_text_fit_ascii(text,width,NULL,modes[mode]) == expected);
        }
    }
}

static void test_empty_power_slot_carets(void)
{
    mock_t mock={0};
    d991_lcd_t lcd;
    d991_lcd_bus_t bus=make_bus(&mock);
    calculator_ui_t ui;
    uint8_t reference[D991_LCD_FRAMEBUFFER_SIZE];
    unsigned slot,x,y;
    assert(d991_lcd_create(&lcd,&bus)==D991_LCD_OK);
    calculator_ui_init(&ui);
    assert(calculator_ui_handle_matrix_key(&ui,2,3));
    assert(strcmp(ui.expression,"\x1e\x1f^\x1e\x1f")==0 && ui.cursor==1);
    for(slot=0;slot<2;++slot) {
        unsigned bx=slot?14:4,by=slot?2:5,w=slot?5:8,h=slot?7:11;
        unsigned changed=0;
        ui.cursor=slot?4:1;ui.cursor_visible=false;
        calculator_ui_render(&lcd,&ui);
        memcpy(reference,lcd.framebuffer,sizeof(reference));
        for(x=bx;x<bx+w;++x) {
            assert(d991_lcd_get_raw_pixel(&lcd,x,by));
            assert(d991_lcd_get_raw_pixel(&lcd,x,by+h-1));
        }
        for(y=by;y<by+h;++y) {
            assert(d991_lcd_get_raw_pixel(&lcd,bx,y));
            assert(d991_lcd_get_raw_pixel(&lcd,bx+w-1,y));
        }
        ui.cursor_visible=true;calculator_ui_render(&lcd,&ui);
        for(y=0;y<64;++y)for(x=0;x<192;++x)
            if((lcd.framebuffer[(y/8)*192+x]^reference[(y/8)*192+x])&(1u<<(y%8))) {
                assert(x>=bx+1 && x<=bx+2 && y>by && y<by+h-1);
                ++changed;
            }
        assert(changed==2*(h-2));
    }
    ui.cursor=1;
    assert(calculator_ui_insert_text(&ui,"9"));
    ui.cursor_visible=false;calculator_ui_render(&lcd,&ui);
    memcpy(reference,lcd.framebuffer,sizeof(reference));
    ui.cursor_visible=true;calculator_ui_render(&lcd,&ui);
    {
        unsigned changed=0;
        for(y=0;y<64;++y)for(x=0;x<192;++x)
            if((lcd.framebuffer[(y/8)*192+x]^reference[(y/8)*192+x])&(1u<<(y%8))) {
                assert(x>=12 && x<=13 && y>=5 && y<=14);
                ++changed;
            }
        assert(changed==20); /* The 2x10 large caret stays clear of the exponent. */
    }
}

static void test_verify_menu_uses_actual_han_ink(void)
{
    mock_t mock={0};
    d991_lcd_t lcd,expected;
    d991_lcd_bus_t bus=make_bus(&mock);
    calculator_ui_t ui;
    const char *labels[]={"输入解","无解","无数解"};
    unsigned i,x,y;
    assert(d991_lcd_create(&lcd,&bus)==D991_LCD_OK);
    assert(d991_lcd_create(&expected,&bus)==D991_LCD_OK);
    calculator_ui_init(&ui);
    ui.app=CALCULATOR_UI_APP_EQUATION;ui.verify_enabled=true;
    ui.table_tools_page=CALCULATOR_UI_EQ_VERIFY_SYSTEM_MENU;
    ui.screen=CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
    strcpy(ui.advanced_result,"输入解\n无解\n无数解");
    ui.format_selection=0;
    calculator_ui_render(&lcd,&ui);
    d991_lcd_clear_buffer(&expected,false);
    for(i=0;i<3;++i) {
        int top=14+16*(int)i;
        if(i==0)d991_lcd_fill_rect(&expected,0,(int16_t)top,192,14,true);
        calculator_ui_text_draw_clipped(&expected,2,(int16_t)(top+12),labels[i],
            calculator_ui_builtin_zh_font(),CALCULATOR_UI_TEXT_FONT_AUTO,false,i!=0);
        for(y=(unsigned)top+1;y<=(unsigned)top+14;++y)for(x=0;x<192;++x)
            assert(d991_lcd_get_raw_pixel(&lcd,x,y)==d991_lcd_get_raw_pixel(&expected,x,y));
    }
}

static void test_numeric_cells_clip_and_blink_without_reflow(void)
{
    static const char *const entries[]={"","1","-4.5","1E+99","1E+","123456789012345"};
    mock_t mock={0};
    d991_lcd_t lcd;
    d991_lcd_bus_t bus=make_bus(&mock);
    calculator_ui_t ui;
    uint8_t reference[D991_LCD_FRAMEBUFFER_SIZE];
    unsigned scenario,value,x,y;
    assert(d991_lcd_create(&lcd,&bus)==D991_LCD_OK);
    for(scenario=0;scenario<6;++scenario)for(value=0;value<(scenario>=3?3u:6u);++value) {
        unsigned minx=192,maxx=0,miny=64,maxy=0,changed=0;
        unsigned caret_height = scenario == 2 ? (value == 4 ? 7u : 10u) :
            (scenario < 2 && value == 4 ? 5u : 8u);
        calculator_ui_init(&ui);
        if(scenario==0) {
            ui.app=CALCULATOR_UI_APP_TABLE;ui.screen=CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
            ui.table_count=1;ui.table_type=1;ui.table_cell_editing=true;
            strcpy(ui.advanced_fields[1],"x");
            strcpy(ui.advanced_result,"0:0,0");
            strcpy(ui.table_cell_input,"12345678901234567890123");
        } else if(scenario==1) {
            ui.app=CALCULATOR_UI_APP_STATISTICS;ui.screen=CALCULATOR_UI_SCREEN_STATISTICS_EDITOR;
            ui.statistics_paired=true;ui.statistics_columns=2;ui.statistics_column=1;
            strcpy(ui.statistics_cell_input,"123456789012345");
        } else if(scenario==2) {
            ui.app=CALCULATOR_UI_APP_MATRIX;ui.screen=CALCULATOR_UI_SCREEN_MATRIX_EDITOR;
            ui.matrix_rows=4;ui.matrix_columns=4;
            ui.matrix_cell_input_dirty=true;
            strcpy(ui.matrix_cell_input,"123456789012345");
        } else {
            ui.screen=CALCULATOR_UI_SCREEN_SETUP_DETAIL;
            for(ui.setup_index=0;ui.setup_index<calculator_ui_setup_item_count(&ui);++ui.setup_index)
                if(calculator_ui_setup_setting_index(&ui,ui.setup_index)==CALCULATOR_UI_SETUP_FREQUENCY_INDEX)break;
            assert(ui.setup_index<calculator_ui_setup_item_count(&ui));
            ui.frequency_editing=true;ui.frequency_field=(uint8_t)(scenario-3);
        }
        if(scenario==0)strcpy(ui.table_cell_input,entries[value]);
        if(scenario==1)strcpy(ui.statistics_cell_input,entries[value]);
        if(scenario==2)strcpy(ui.matrix_cell_input,entries[value]);
        if(scenario>=3)strcpy(ui.frequency_input,value==0?"":value==1?"1":"168");
        ui.cursor_visible=false;calculator_ui_render(&lcd,&ui);
        memcpy(reference,lcd.framebuffer,sizeof(reference));
        ui.cursor_visible=true;calculator_ui_render(&lcd,&ui);
        for(y=0;y<64;++y)for(x=0;x<192;++x)
            if((lcd.framebuffer[(y/8)*192+x]^reference[(y/8)*192+x])&(1u<<(y%8))) {
                if(x<minx)minx=x;
                if(x>maxx)maxx=x;
                if(y<miny)miny=y;
                if(y>maxy)maxy=y;
                ++changed;
            }
        /* Empty statistics input denotes selection, not an active edit. */
        if(scenario==1&&value==0) {assert(changed==0);continue;}
        if(changed!=2*caret_height||maxx-minx+1!=2||maxy-miny+1!=caret_height)
            fprintf(stderr,"numeric cell scenario=%u value=%u blink=%u bounds=%u,%u..%u,%u expected height=%u\n",
                scenario,value,changed,minx,miny,maxx,maxy,caret_height);
        assert(changed==2*caret_height && maxx-minx+1==2 && maxy-miny+1==caret_height);
        if(scenario==0)assert(minx>=27 && maxx<78 && miny>=13 && maxy<24);
        if(scenario==1)assert(minx>=109 && maxx<192 && miny>=28 && maxy<39);
        if(scenario==2)assert(minx>=2 && maxx<190 && miny>=52 && maxy<64);
        if(scenario>=3) {
            unsigned row_top=15+12*(scenario-3);
            assert(minx>=95 && maxx<155 && miny>=row_top && maxy<row_top+12);
        }
    }
}

static void assert_cell_ink_center(const d991_lcd_t *lcd,calculator_ui_rect_t box,
    bool black,bool horizontal)
{
    int left=192,right=-1,top=64,bottom=-1,x,y;
    for(y=box.y;y<box.y+box.height;++y)for(x=box.x;x<box.x+box.width;++x)
        if(d991_lcd_get_raw_pixel(lcd,(unsigned)x,(unsigned)y+1)==black) {
            if(x<left)left=x;
            if(x>right)right=x;
            if(y<top)top=y;
            if(y>bottom)bottom=y;
        }
    assert(right>=left&&bottom>=top);
    {
        int dx=(left-box.x)-(box.x+box.width-1-right);
        int dy=(top-box.y)-(box.y+box.height-1-bottom);
        assert(dy>=-1&&dy<=1);
        if(horizontal)assert(dx>=-1&&dx<=1);
    }
}

static void test_table_headers_and_values_share_cell_regions(void)
{
    mock_t mock={0};d991_lcd_t lcd;d991_lcd_bus_t bus=make_bus(&mock);
    calculator_ui_t ui;calc_statistics_t statistics={0};unsigned scenario,column;
    assert(d991_lcd_create(&lcd,&bus)==D991_LCD_OK);
    statistics.count=3;
    for(unsigned i=0;i<3;++i) {statistics.x[i]=1;statistics.y[i]=2;statistics.frequency[i]=3;}
    for(scenario=0;scenario<7;++scenario) {
        unsigned columns,top;
        calculator_ui_init(&ui);ui.cursor_visible=false;
        if(scenario<4) {
            ui.app=CALCULATOR_UI_APP_STATISTICS;ui.screen=CALCULATOR_UI_SCREEN_STATISTICS_EDITOR;
            ui.statistics_paired=(scenario&2u)!=0;ui.statistics_frequency_enabled=(scenario&1u)!=0;
            columns=(ui.statistics_paired?2u:1u)+(ui.statistics_frequency_enabled?1u:0u);
            ui.statistics_columns=(uint8_t)columns;ui.statistics_model=&statistics;ui.statistics_row=2;
            top=14;
        } else {
            ui.app=CALCULATOR_UI_APP_TABLE;ui.screen=CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
            ui.table_count=3;ui.table_type=(uint8_t)(scenario-4);columns=ui.table_type==1?3u:2u;
            if (ui.table_type == 1u) strcpy(ui.advanced_fields[1], "x");
            strcpy(ui.advanced_result,"0:1,2\n1:3,4\n2:5,6");top=0;
        }
        calculator_ui_render(&lcd,&ui);
        if(scenario==2) {
            /* Whole statistics page: both the English key name and its Han
               caption must centre in the header's 12px text band. */
            assert_cell_ink_center(&lcd,calculator_ui_rect(2,2,65,12),true,false);
            assert_cell_ink_center(&lcd,calculator_ui_rect(85,2,24,12),true,false);
            assert_cell_ink_center(&lcd,calculator_ui_rect(109,2,26,12),true,false);
            assert_cell_ink_center(&lcd,calculator_ui_rect(135,2,30,12),true,false);
            assert_cell_ink_center(&lcd,calculator_ui_rect(165,2,26,12),true,false);
        }
        /* Expected interiors are defined by the visible grid, independently
           of the production table geometry and font metrics. */
        unsigned header_pitch = scenario < 4u ? 12u : 11u;
        assert_cell_ink_center(&lcd,
            calculator_ui_rect(1,(int16_t)(top+header_pitch+1),23,11),true,true);
        for(column=0;column<columns;++column) {
            unsigned left=24+column*168/columns,right=24+(column+1)*168/columns;
            calculator_ui_rect_t header=calculator_ui_rect((int16_t)(left+1),(int16_t)(top+1),
                (uint16_t)(right-left-1),(uint16_t)(header_pitch-1));
            calculator_ui_rect_t value=header;value.y+=(int16_t)header_pitch;value.height=11;
            assert_cell_ink_center(&lcd,header,true,true);
            if (scenario >= 4u && column == 0u) {
                ++value.x;
                value.width -= 2u;
            }
            assert_cell_ink_center(&lcd,value,!(scenario>=4&&column==0),false);
        }
        if (scenario >= 4u) {
            for (unsigned x = 0u; x < D991_LCD_WIDTH; ++x) {
                assert(d991_lcd_get_raw_pixel(&lcd,x,48u));
                assert(!d991_lcd_get_raw_pixel(&lcd,x,49u));
            }
        }
    }
}

int main(void)
{
    test_init_sequence();
    test_pixels_and_icons();
    test_text_baseline_preserves_top_row();
    test_sleep_sequence();
    test_refresh_sizes();
    test_dirty_page_bus_pixels_and_volume();
    test_native_canvas_diff_and_partial_present();
    test_direct_present_keeps_dirty_cache_coherent();
    test_drawing();
    test_calculator_ui_state();
    test_d991_extension_launcher();
    test_matrix_operation_catalog();
    test_keypad_scan_and_debounce();
    test_keypad_release_bounce_no_double_press();
    test_keypad_long_press_repeat();
    test_calculator_ui_render();
    test_caret_blink_redraw();
    test_natural_layout_render();
    test_external_font_provider();
    test_ui_builtin_fallback_with_unavailable_external_font();
    test_storage_management_ui();
    test_chrome_font_invariance();
    test_packed_font_unpack();
    test_text_baseline_alignment();
    test_exponent_caret_tracks_ink();
    test_large_math_scripts_share_the_base_baseline();
    test_vm_power_shared_font();
    test_mixed_baseline_categories();
    test_linear_ink_and_caret_share_top();
    test_linear_ascii_wrap_matches_prefix_measurement();
    test_empty_power_slot_carets();
    test_verify_menu_uses_actual_han_ink();
    test_numeric_cells_clip_and_blink_without_reflow();
    test_table_headers_and_values_share_cell_regions();
    puts("d991_lcd tests passed");
    return 0;
}
