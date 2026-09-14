#include "d991_lcd.h"
#include "d991_lcd_stm32f407_hal.h"

/* Functional reference wiring: D0-D7=PD0-PD7, controls and transceiver=PE0-PE6. */
static d991_lcd_stm32f407_hal_t lcd_hardware = {
    .data_port = GPIOD,
    .data_pin = {
        GPIO_PIN_0, GPIO_PIN_1, GPIO_PIN_2, GPIO_PIN_3,
        GPIO_PIN_4, GPIO_PIN_5, GPIO_PIN_6, GPIO_PIN_7
    },
    .cs_port = GPIOE,
    .cs_pin = GPIO_PIN_0,
    .rd_port = GPIOE,
    .rd_pin = GPIO_PIN_1,
    .wr_port = GPIOE,
    .wr_pin = GPIO_PIN_2,
    .rs_port = GPIOE,
    .rs_pin = GPIO_PIN_3,
    .reset_port = GPIOE,
    .reset_pin = GPIO_PIN_4,
    .data_dir_port = GPIOE,
    .data_dir_pin = GPIO_PIN_5,
    .data_dir_high_for_write = true,
    .data_oe_port = GPIOE,
    .data_oe_pin = GPIO_PIN_6,
    .data_oe_active_low = true
};

static d991_lcd_bus_t lcd_bus;
static d991_lcd_t lcd;

d991_lcd_result_t screen_init(void)
{
    d991_lcd_result_t result;

    d991_lcd_stm32f407_make_bus(&lcd_bus, &lcd_hardware);
    result = d991_lcd_create(&lcd, &lcd_bus);
    if (result != D991_LCD_OK) {
        return result;
    }
    return d991_lcd_init(&lcd);
}

d991_lcd_result_t screen_self_test(void)
{
    uint16_t x;
    uint8_t y;

    d991_lcd_clear_buffer(&lcd, false);
    for (y = 0u; y < D991_LCD_GRAPHICS_HEIGHT; ++y) {
        for (x = 0u; x < D991_LCD_WIDTH; ++x) {
            d991_lcd_set_graphics_pixel(&lcd, x, y,
                (((x >> 3u) + (y >> 3u)) & 1u) != 0u);
        }
    }
    d991_lcd_set_icon(&lcd, D991_LCD_ICON_SHIFT, true);
    d991_lcd_set_icon(&lcd, D991_LCD_ICON_ALPHA, true);
    d991_lcd_set_icon(&lcd, D991_LCD_ICON_SOLAR, true);
    return d991_lcd_refresh(&lcd, D991_LCD_REFRESH_COMPATIBLE);
}
