/*
 * D991_CONTRAST_TEST - arrow-key LCD contrast finder.
 *
 * - Up    (R0C3): contrast +1
 * - Down  (R1C2): contrast -1
 * - Left  (R0C2): contrast -8
 * - Right (R1C3): contrast +8
 *
 * The current value (0x00..0x3F) is shown on the LCD together with a bar,
 * and is applied to the IST3020-compatible controller immediately.
 */

#include "main.h"

#include "d991_lcd.h"
#include "d991_lcd_stm32f407_hal.h"
#include "d991_keypad.h"
#include "d991_keypad_stm32f407_hal.h"
#include "fonts.h"

#include <stdbool.h>
#include <stdint.h>

#define CONTRAST_MIN 0x00u
#define CONTRAST_MAX 0x3Fu
#define CONTRAST_STEP_FINE 1u
#define CONTRAST_STEP_COARSE 8u

static d991_lcd_t lcd;
static d991_lcd_bus_t lcd_bus;
static d991_keypad_t keypad;
static d991_keypad_bus_t keypad_bus;
static uint8_t contrast = 0x00u;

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

static d991_keypad_stm32f407_hal_t keypad_hardware = {
    .row_port = {GPIOB, GPIOB, GPIOB, GPIOB, GPIOB, GPIOB, GPIOB, GPIOB, GPIOB},
    .row_pin = {
        GPIO_PIN_0, GPIO_PIN_1, GPIO_PIN_2, GPIO_PIN_5, GPIO_PIN_6,
        GPIO_PIN_7, GPIO_PIN_8, GPIO_PIN_9, GPIO_PIN_10
    },
    .column_port = {GPIOC, GPIOC, GPIOC, GPIOC, GPIOC, GPIOC},
    .column_pin = {
        GPIO_PIN_0, GPIO_PIN_1, GPIO_PIN_2,
        GPIO_PIN_3, GPIO_PIN_4, GPIO_PIN_5
    }
};

static void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void RenderScreen(bool full);
static void DrawText(d991_lcd_t *lcd, int16_t x, uint8_t y, uint8_t scale,
                     const char *text);
static void DrawGlyph(d991_lcd_t *lcd, int16_t x, uint8_t y, uint8_t scale,
                      char c);
static void HexStr(uint8_t value, char *text);
static void KeypadEvent(void *context, uint8_t row, uint8_t column, bool pressed);

int main(void)
{
    HAL_Init();
    SystemClock_Config();
    MX_GPIO_Init();

    d991_lcd_stm32f407_make_bus(&lcd_bus, &lcd_hardware);
    if (d991_lcd_create(&lcd, &lcd_bus) != D991_LCD_OK) {
        Error_Handler();
    }
    /* Enable the control-level shifter before touching the LCD. */
    HAL_GPIO_WritePin(D991_LCD_CTL_OE_GPIO_PORT, D991_LCD_CTL_OE_PIN, GPIO_PIN_RESET);
    if (d991_lcd_init(&lcd) != D991_LCD_OK) {
        Error_Handler();
    }
    (void)d991_lcd_set_contrast(&lcd, contrast);

    d991_keypad_stm32f407_make_bus(&keypad_bus, &keypad_hardware);
    if (!d991_keypad_create(&keypad, &keypad_bus)) {
        Error_Handler();
    }

    RenderScreen(true);

    for (;;) {
        d991_keypad_scan(&keypad, KeypadEvent, NULL);
        HAL_Delay(1u);
    }
}

static void KeypadEvent(void *context, uint8_t row, uint8_t column, bool pressed)
{
    bool changed = false;
    (void)context;

    if (!pressed) {
        return;
    }

    if (row == 0u && column == 3u) { /* Up */
        if (contrast + CONTRAST_STEP_FINE <= CONTRAST_MAX) {
            contrast += CONTRAST_STEP_FINE;
            changed = true;
        }
    } else if (row == 1u && column == 2u) { /* Down */
        if (contrast >= CONTRAST_STEP_FINE) {
            contrast -= CONTRAST_STEP_FINE;
            changed = true;
        }
    } else if (row == 0u && column == 2u) { /* Left */
        if (contrast >= CONTRAST_STEP_COARSE) {
            contrast -= CONTRAST_STEP_COARSE;
            changed = true;
        }
    } else if (row == 1u && column == 3u) { /* Right */
        if (contrast + CONTRAST_STEP_COARSE <= CONTRAST_MAX) {
            contrast += CONTRAST_STEP_COARSE;
            changed = true;
        }
    }

    if (changed) {
        (void)d991_lcd_set_contrast(&lcd, contrast);
        RenderScreen(false);
    }
}

static void RenderScreen(bool full)
{
    char text[6];

    if (full) {
        d991_lcd_clear_buffer(&lcd, false);
        DrawText(&lcd, 6, 10, 2, "CONTRAST");
    } else {
        /* Only the value text and the bar change after boot. */
        d991_lcd_fill_rect(&lcd, 16, 27, 84, 26, false);
        d991_lcd_fill_rect(&lcd, 0, 55, 192, 8, false);
    }

    HexStr(contrast, text);
    DrawText(&lcd, 22, 28, 3, text);
    d991_lcd_draw_line(&lcd, 0, 58, 191, 58, true);
    d991_lcd_fill_rect(&lcd, 0, 56, (uint16_t)contrast * 3u, 5, true);

    if (full) {
        (void)d991_lcd_refresh(&lcd, D991_LCD_REFRESH_COMPATIBLE);
    } else {
        (void)d991_lcd_refresh_region(&lcd, 16, 27, 84, 26,
                                      D991_LCD_REFRESH_COMPATIBLE);
        (void)d991_lcd_refresh_region(&lcd, 0, 55, 192, 8,
                                      D991_LCD_REFRESH_COMPATIBLE);
    }
}

static void DrawText(d991_lcd_t *lcd, int16_t x, uint8_t y, uint8_t scale,
                     const char *text)
{
    while (*text != '\0') {
        DrawGlyph(lcd, x, y, scale, *text);
        x += (int16_t)(Font8.Width + 1u) * scale;
        ++text;
    }
}

static void DrawGlyph(d991_lcd_t *lcd, int16_t x, uint8_t y, uint8_t scale,
                      char c)
{
    uint8_t row;
    uint8_t column;
    const uint8_t *glyph;

    if ((uint8_t)c < 0x20u || (uint8_t)c > 0x7eu) {
        c = '?';
    }
    glyph = &Font8.table[((uint8_t)c - 0x20u) * 8u];

    for (row = 0u; row < Font8.Height; ++row) {
        for (column = 0u; column < Font8.Width; ++column) {
            if ((glyph[row] & (uint8_t)(0x80u >> column)) != 0u) {
                d991_lcd_fill_rect(lcd, x + (int16_t)column * scale,
                                   y + row * scale, scale, scale, true);
            }
        }
    }
}

static void HexStr(uint8_t value, char *text)
{
    static const char digits[] = "0123456789ABCDEF";
    text[0] = '0';
    text[1] = 'x';
    text[2] = digits[(value >> 4u) & 0x0fu];
    text[3] = digits[value & 0x0fu];
    text[4] = '\0';
}

static void SystemClock_Config(void)
{
    RCC_ClkInitTypeDef clock = {0};

    /* Stay on HSI 16 MHz: this board is not reliable at 84 MHz. */
    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

    clock.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                      RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    clock.SYSCLKSource = RCC_SYSCLKSOURCE_HSI;
    clock.AHBCLKDivider = RCC_SYSCLK_DIV1;
    clock.APB1CLKDivider = RCC_HCLK_DIV1;
    clock.APB2CLKDivider = RCC_HCLK_DIV1;
    if (HAL_RCC_ClockConfig(&clock, FLASH_LATENCY_0) != HAL_OK) {
        Error_Handler();
    }
}

static void MX_GPIO_Init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();

    /* LCD data and control start high (idle). */
    HAL_GPIO_WritePin(GPIOD, GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 |
                              GPIO_PIN_3 | GPIO_PIN_4 | GPIO_PIN_5 |
                              GPIO_PIN_6 | GPIO_PIN_7, GPIO_PIN_SET);
    HAL_GPIO_WritePin(GPIOE, GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 |
                              GPIO_PIN_3 | GPIO_PIN_4 | GPIO_PIN_5 |
                              GPIO_PIN_6 | GPIO_PIN_7, GPIO_PIN_SET);

    gpio.Pin = GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_3 |
               GPIO_PIN_4 | GPIO_PIN_5 | GPIO_PIN_6 | GPIO_PIN_7;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    HAL_GPIO_Init(GPIOD, &gpio);
    HAL_GPIO_Init(GPIOE, &gpio);

    /* Keypad rows: open-drain, deselected (high). */
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 |
                              GPIO_PIN_5 | GPIO_PIN_6 | GPIO_PIN_7 |
                              GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10,
                      GPIO_PIN_SET);
    gpio.Pin = GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_5 |
               GPIO_PIN_6 | GPIO_PIN_7 | GPIO_PIN_8 | GPIO_PIN_9 |
               GPIO_PIN_10;
    gpio.Mode = GPIO_MODE_OUTPUT_OD;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOB, &gpio);

    /* Keypad columns: pull-up inputs. */
    gpio.Pin = GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 |
               GPIO_PIN_3 | GPIO_PIN_4 | GPIO_PIN_5;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOC, &gpio);
}

void Error_Handler(void)
{
    __disable_irq();
    HAL_GPIO_WritePin(D991_LCD_CTL_OE_GPIO_PORT, D991_LCD_CTL_OE_PIN, GPIO_PIN_SET);
    for (;;) {
        __WFI();
    }
}
