#include "main.h"

#include "d991_lcd.h"
#include "d991_lcd_stm32f407_hal.h"

#include <stdbool.h>
#include <stdint.h>

#define TEST_HOLD_MS 1500u

static d991_lcd_t lcd;
static d991_lcd_bus_t lcd_bus;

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

static void SystemClock_Config(void);
static void MX_LCD_GPIO_Init(void);
static void ShowFramebuffer(void);
static void DrawCheckerboard(void);
static void DrawDataBitBars(void);
static void DrawGeometry(void);

int main(void)
{
    HAL_Init();
    SystemClock_Config();
    MX_LCD_GPIO_Init();

    d991_lcd_stm32f407_make_bus(&lcd_bus, &lcd_hardware);
    if (d991_lcd_create(&lcd, &lcd_bus) != D991_LCD_OK) {
        Error_Handler();
    }

    /* Control outputs are stable before the active-low level shifter is enabled. */
    HAL_GPIO_WritePin(D991_LCD_CTL_OE_GPIO_PORT, D991_LCD_CTL_OE_PIN, GPIO_PIN_RESET);
    if (d991_lcd_init(&lcd) != D991_LCD_OK) {
        Error_Handler();
    }
    (void)d991_lcd_set_contrast(&lcd, 0x25u);

    for (;;) {
        /* Controller-only all-pixel mode verifies bias/segment drive independently of RAM. */
        (void)d991_lcd_set_all_pixels(&lcd, true);
        HAL_Delay(TEST_HOLD_MS);
        (void)d991_lcd_set_all_pixels(&lcd, false);

        d991_lcd_clear_buffer(&lcd, false);
        ShowFramebuffer();

        d991_lcd_clear_buffer(&lcd, true);
        ShowFramebuffer();

        DrawCheckerboard();
        ShowFramebuffer();

        DrawDataBitBars();
        ShowFramebuffer();

        DrawGeometry();
        ShowFramebuffer();
    }
}

static void ShowFramebuffer(void)
{
    if (d991_lcd_refresh(&lcd, D991_LCD_REFRESH_COMPATIBLE) != D991_LCD_OK) {
        Error_Handler();
    }
    HAL_Delay(TEST_HOLD_MS);
}

static void DrawCheckerboard(void)
{
    uint8_t y;
    uint16_t x;
    d991_lcd_clear_buffer(&lcd, false);
    for (y = 0u; y < D991_LCD_RAM_HEIGHT; ++y) {
        for (x = 0u; x < D991_LCD_WIDTH; ++x) {
            (void)d991_lcd_set_raw_pixel(&lcd, x, y, ((x >> 3u) ^ (y >> 3u)) & 1u);
        }
    }
}

static void DrawDataBitBars(void)
{
    uint8_t page;
    uint16_t x;
    d991_lcd_clear_buffer(&lcd, false);
    for (page = 0u; page < D991_LCD_PAGES; ++page) {
        for (x = 0u; x < D991_LCD_WIDTH; ++x) {
            lcd.framebuffer[(size_t)page * D991_LCD_WIDTH + x] =
                (uint8_t)(1u << ((x >> 3u) & 7u));
        }
    }
}

static void DrawGeometry(void)
{
    uint8_t icon;
    d991_lcd_clear_buffer(&lcd, false);
    d991_lcd_draw_line(&lcd, 0, 0, 191, 0, true);
    d991_lcd_draw_line(&lcd, 0, 62, 191, 62, true);
    d991_lcd_draw_line(&lcd, 0, 0, 0, 62, true);
    d991_lcd_draw_line(&lcd, 191, 0, 191, 62, true);
    d991_lcd_draw_line(&lcd, 0, 0, 191, 62, true);
    d991_lcd_draw_line(&lcd, 0, 62, 191, 0, true);
    d991_lcd_draw_line(&lcd, 96, 0, 96, 62, true);
    d991_lcd_draw_line(&lcd, 0, 31, 191, 31, true);
    for (icon = 0u; icon < D991_LCD_ICON_COUNT; ++icon) {
        (void)d991_lcd_set_icon(&lcd, (d991_lcd_icon_t)icon, true);
    }
}

static void SystemClock_Config(void)
{
    RCC_OscInitTypeDef oscillator = {0};
    RCC_ClkInitTypeDef clock = {0};

    /* HSI -> PLL = 84 MHz. 168 MHz (PLLN=336, FLASH_LATENCY_5) HardFaults on
     * this board; 84 MHz is verified working. */
    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);
    oscillator.OscillatorType = RCC_OSCILLATORTYPE_HSI;
    oscillator.HSIState = RCC_HSI_ON;
    oscillator.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
    oscillator.PLL.PLLState = RCC_PLL_ON;
    oscillator.PLL.PLLSource = RCC_PLLSOURCE_HSI;
    oscillator.PLL.PLLM = 16u;
    oscillator.PLL.PLLN = 168u;
    oscillator.PLL.PLLP = RCC_PLLP_DIV2;
    oscillator.PLL.PLLQ = 7u;
    if (HAL_RCC_OscConfig(&oscillator) != HAL_OK) {
        Error_Handler();
    }

    clock.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                      RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    clock.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    clock.AHBCLKDivider = RCC_SYSCLK_DIV1;
    clock.APB1CLKDivider = RCC_HCLK_DIV2;
    clock.APB2CLKDivider = RCC_HCLK_DIV1;
    if (HAL_RCC_ClockConfig(&clock, FLASH_LATENCY_2) != HAL_OK) {
        Error_Handler();
    }
}

static void MX_LCD_GPIO_Init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();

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
}

void Error_Handler(void)
{
    __disable_irq();
    HAL_GPIO_WritePin(D991_LCD_CTL_OE_GPIO_PORT, D991_LCD_CTL_OE_PIN, GPIO_PIN_SET);
    for (;;) {
        __WFI();
    }
}
