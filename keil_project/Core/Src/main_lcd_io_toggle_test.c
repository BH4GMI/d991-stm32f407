/*
 * D991_LCD_IO_TOGGLE - screen interface signal reachability test.
 *
 * Purpose
 * -------
 * Toggle every MCU pin that drives the LCD interface (PD0-PD7 data, PE0-PE4
 * control) once every 3 seconds, while the level-shifter / transceiver pins
 * are held in their active state:
 *
 *   PE5 (data DIR)  = high -> MCU-to-LCD write direction
 *   PE6 (data OE)   = low  -> data transceiver enabled (active low)
 *   PE7 (CTL OE)    = low  -> control level shifter enabled (active low)
 *
 * With a scope or logic analyser on the LCD FPC connector you should see
 * 3 s square waves on D0-D7, CS, RD, WR, RS and RESET if the signals reach
 * the screen interface. PE5/PE6/PE7 stay at their fixed levels.
 */

#include "main.h"

#include <stdbool.h>

#define IO_TOGGLE_PERIOD_MS 3000u

#define LCD_DATA_GPIO_PORT  GPIOD
#define LCD_DATA_PINS       (GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_3 | \
                             GPIO_PIN_4 | GPIO_PIN_5 | GPIO_PIN_6 | GPIO_PIN_7)

#define LCD_CTRL_GPIO_PORT  GPIOE
#define LCD_CTRL_PINS       (GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_3 | \
                             GPIO_PIN_4)

#define LCD_DIR_GPIO_PORT   GPIOE
#define LCD_DIR_PIN         GPIO_PIN_5

#define LCD_DATA_OE_GPIO_PORT GPIOE
#define LCD_DATA_OE_PIN       GPIO_PIN_6

static void SystemClock_Config(void);
static void MX_LCD_IO_GPIO_Init(void);

int main(void)
{
    bool screen_level = false;

    HAL_Init();
    SystemClock_Config();
    MX_LCD_IO_GPIO_Init();

    for (;;) {
        HAL_GPIO_WritePin(LCD_DATA_GPIO_PORT, LCD_DATA_PINS,
                          screen_level ? GPIO_PIN_SET : GPIO_PIN_RESET);
        HAL_GPIO_WritePin(LCD_CTRL_GPIO_PORT, LCD_CTRL_PINS,
                          screen_level ? GPIO_PIN_SET : GPIO_PIN_RESET);

        HAL_Delay(IO_TOGGLE_PERIOD_MS);
        screen_level = !screen_level;
    }
}

static void SystemClock_Config(void)
{
    RCC_OscInitTypeDef oscillator = {0};
    RCC_ClkInitTypeDef clock = {0};

    /* HSI -> PLL = 84 MHz. The intended 168 MHz (PLLN=336, LATENCY_5)
     * HardFaults on this board, while 16 MHz HSI and 84 MHz PLL run fine;
     * the board supply is likely below the 2.7 V required for 168 MHz. */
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

static void MX_LCD_IO_GPIO_Init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();

    /* Screen data/control start at a known level (all low). */
    HAL_GPIO_WritePin(GPIOD, LCD_DATA_PINS, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(GPIOE, LCD_CTRL_PINS, GPIO_PIN_RESET);

    /* Level-shifter / transceiver configuration, fixed for the whole test:
       PE5 DIR = 1 -> MCU-to-LCD write direction
       PE6 OE  = 0 -> data transceiver enabled (active low)
       PE7 OE  = 0 -> control shifter enabled (active low) */
    HAL_GPIO_WritePin(LCD_DIR_GPIO_PORT, LCD_DIR_PIN, GPIO_PIN_SET);
    HAL_GPIO_WritePin(LCD_DATA_OE_GPIO_PORT, LCD_DATA_OE_PIN, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(D991_LCD_CTL_OE_GPIO_PORT, D991_LCD_CTL_OE_PIN, GPIO_PIN_RESET);

    gpio.Pin = LCD_DATA_PINS;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    HAL_GPIO_Init(GPIOD, &gpio);

    gpio.Pin = LCD_CTRL_PINS | LCD_DIR_PIN | LCD_DATA_OE_PIN | D991_LCD_CTL_OE_PIN;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    HAL_GPIO_Init(GPIOE, &gpio);
}

void Error_Handler(void)
{
    __disable_irq();
    /* Disable the control level shifter before halting. */
    HAL_GPIO_WritePin(D991_LCD_CTL_OE_GPIO_PORT, D991_LCD_CTL_OE_PIN, GPIO_PIN_SET);
    for (;;) {
        __WFI();
    }
}
