#include "stm32_board.h"

#include "d991_keypad_stm32f407_hal.h"
#include "d991_lcd_stm32f407_hal.h"
#include "main.h"

#include "stm32f4xx_hal.h"

#include <stddef.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Hardware instances                                                  */
/* ------------------------------------------------------------------ */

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
    .row_port = GPIOB,
    .row_pin = {
        GPIO_PIN_0, GPIO_PIN_1, GPIO_PIN_2, GPIO_PIN_5, GPIO_PIN_6,
        GPIO_PIN_7, GPIO_PIN_8, GPIO_PIN_9, GPIO_PIN_10
    },
    .column_port = GPIOC
};

/* ------------------------------------------------------------------ */
/* Clock                                                               */
/* ------------------------------------------------------------------ */

/* System clock is runtime-adjustable. To speed up boot, the board switches to
 * 160 MHz PLL immediately after HAL_Init; startup then drops to the 100 MHz
 * base idle frequency (there is no TF card to persist a custom scene).
 * Interactive/compute range: 16..168 MHz. Quiet is HSI with AHB /4.
 * 16 MHz runs directly from HSI; every higher frequency
 * value uses the PLL from HSI with a 2 MHz or 1 MHz PLL input and the output
 * divider chosen so the VCO stays inside 100..432 MHz:
 *   17..24 MHz: PLLM=8, PLLP=8, PLLN=4*MHz (VCO 136..192 MHz)
 *   25..49 MHz: PLLM=8, PLLP=4, PLLN=2*MHz (VCO 100..196 MHz)
 *   50..168 MHz: PLLM=16, PLLP=2, PLLN=2*MHz (VCO 100..336 MHz)
 * PLLQ stays 7; USB/SDIO are not used. The LCD bus delay is DWT-based so panel
 * timing stays constant across clocks. */
#define D991_SYSCLK_BOOT_MHZ      160u
#define D991_SYSCLK_BASE_MHZ      100u
#define D991_SYSCLK_MIN_MHZ       16u
#define D991_SYSCLK_MAX_MHZ       168u

static uint32_t board_sysclk_mhz;
static bool board_clock_configured;
volatile uint32_t d991_debug_boot_from_standby;

static uint32_t flash_latency_for(uint32_t mhz)
{
    if (mhz <= 30u) return FLASH_LATENCY_0;
    if (mhz <= 60u) return FLASH_LATENCY_1;
    if (mhz <= 90u) return FLASH_LATENCY_2;
    if (mhz <= 120u) return FLASH_LATENCY_3;
    if (mhz <= 150u) return FLASH_LATENCY_4;
    return FLASH_LATENCY_5;
}

static bool configure_sysclk(uint32_t mhz)
{
    RCC_ClkInitTypeDef clock = {0};
    RCC_OscInitTypeDef oscillator = {0};
    uint32_t latency;
    uint32_t apb1_divider;
    uint32_t apb2_divider;
    uint32_t pll_m;
    uint32_t pll_n;
    uint32_t pll_p;

    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

    latency = flash_latency_for(mhz);

    if (mhz <= D991_SYSCLK_MIN_MHZ) {
        /* HSI direct or prescaled. HAL lowers flash latency after the switch
         * and reloads SysTick from the new HCLK. */
        clock.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                          RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
        clock.SYSCLKSource = RCC_SYSCLKSOURCE_HSI;
        clock.AHBCLKDivider = mhz == STM32_BOARD_QUIET_CORE_MHZ ?
                              RCC_SYSCLK_DIV4 : RCC_SYSCLK_DIV1;
        clock.APB1CLKDivider = RCC_HCLK_DIV1;
        clock.APB2CLKDivider = RCC_HCLK_DIV1;
        if (HAL_RCC_ClockConfig(&clock, latency) != HAL_OK) return false;
        /* HSI is now SYSCLK. USB/SDIO/RNG are unused, so no consumer needs
         * PLLQ either; leaving the PLL enabled wastes power during WFI. */
        oscillator.OscillatorType = RCC_OSCILLATORTYPE_NONE;
        oscillator.PLL.PLLState = RCC_PLL_OFF;
        return HAL_RCC_OscConfig(&oscillator) == HAL_OK;
    }

    /* PLL path (17..168 MHz). The PLL registers can only be changed while the
     * PLL is not the system clock, so drop to HSI first if needed. */
    if (__HAL_RCC_GET_SYSCLK_SOURCE() == RCC_CFGR_SWS_PLL) {
        clock.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                          RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
        clock.SYSCLKSource = RCC_SYSCLKSOURCE_HSI;
        clock.AHBCLKDivider = RCC_SYSCLK_DIV1;
        clock.APB1CLKDivider = RCC_HCLK_DIV1;
        clock.APB2CLKDivider = RCC_HCLK_DIV1;
        if (HAL_RCC_ClockConfig(&clock, FLASH_LATENCY_5) != HAL_OK) return false;
    }

    if (mhz <= 24u) {
        pll_m = 8u;
        pll_n = mhz * 4u;
        pll_p = RCC_PLLP_DIV8;
    } else if (mhz <= 49u) {
        pll_m = 8u;
        pll_n = mhz * 2u;
        pll_p = RCC_PLLP_DIV4;
    } else {
        pll_m = 16u;
        pll_n = mhz * 2u;
        pll_p = RCC_PLLP_DIV2;
    }

    oscillator.OscillatorType = RCC_OSCILLATORTYPE_HSI;
    oscillator.HSIState = RCC_HSI_ON;
    oscillator.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
    oscillator.PLL.PLLState = RCC_PLL_ON;
    oscillator.PLL.PLLSource = RCC_PLLSOURCE_HSI;
    oscillator.PLL.PLLM = pll_m;
    oscillator.PLL.PLLN = pll_n;
    oscillator.PLL.PLLP = pll_p;
    oscillator.PLL.PLLQ = 7u;
    if (HAL_RCC_OscConfig(&oscillator) != HAL_OK) return false;

    /* Keep PCLK1 <= 42 MHz and PCLK2 <= 84 MHz for the F407. */
    apb1_divider = mhz <= 42u ? RCC_HCLK_DIV1 :
                   mhz <= 84u ? RCC_HCLK_DIV2 : RCC_HCLK_DIV4;
    apb2_divider = mhz <= 84u ? RCC_HCLK_DIV1 : RCC_HCLK_DIV2;

    clock.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                      RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    clock.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    clock.AHBCLKDivider = RCC_SYSCLK_DIV1;
    clock.APB1CLKDivider = apb1_divider;
    clock.APB2CLKDivider = apb2_divider;
    return HAL_RCC_ClockConfig(&clock, latency) == HAL_OK;
}

bool stm32_board_set_sysclk(uint32_t mhz)
{
    if ((mhz < D991_SYSCLK_MIN_MHZ && mhz != STM32_BOARD_QUIET_CORE_MHZ) ||
        mhz > D991_SYSCLK_MAX_MHZ) return false;
    if (board_clock_configured && mhz == board_sysclk_mhz) return true;
    board_clock_configured = configure_sysclk(mhz);
    if (!board_clock_configured) {
        /* HAL can return after changing the active clock or AHB divider.
         * Resync the keyboard tick and DWT delays to the actual HCLK. */
        SystemCoreClockUpdate();
        (void)HAL_InitTick(HAL_GetTickPrio());
        board_sysclk_mhz = SystemCoreClock / 1000000u;
        return false;
    }
    board_sysclk_mhz = mhz;
    return true;
}

uint32_t stm32_board_sysclk_mhz(void)
{
    return board_sysclk_mhz;
}

/* ------------------------------------------------------------------ */
/* GPIO / peripheral init                                              */
/* ------------------------------------------------------------------ */

static void MX_GPIO_Init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();

    /* LCD data and control idle high; level-shifter pins PE5/PE6/PE7 are
     * configured by the LCD bus adapter, PE7 is enabled after init below. */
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

    /* Keypad rows: open-drain, deselected high. */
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

    /* Keypad columns: internal pull-up inputs. */
    gpio.Pin = GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 |
               GPIO_PIN_3 | GPIO_PIN_4 | GPIO_PIN_5;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOC, &gpio);
}

void stm32_board_init(void)
{
    HAL_Init();
    __HAL_RCC_PWR_CLK_ENABLE();
    d991_debug_boot_from_standby = __HAL_PWR_GET_FLAG(PWR_FLAG_SB) ? 1u : 0u;
    __HAL_PWR_CLEAR_FLAG(PWR_FLAG_SB);
    if (!stm32_board_set_sysclk(D991_SYSCLK_BOOT_MHZ) &&
        !stm32_board_set_sysclk(D991_SYSCLK_MIN_MHZ)) {
        Error_Handler();
    }
    MX_GPIO_Init();

    /* GPIO levels hold during shallow Sleep. Core SysTick wakes the MCU
     * before the keypad ISR accesses the GPIO registers. */
    CLEAR_BIT(RCC->AHB1LPENR, RCC_AHB1LPENR_GPIOALPEN | RCC_AHB1LPENR_GPIOBLPEN |
              RCC_AHB1LPENR_GPIOCLPEN | RCC_AHB1LPENR_GPIODLPEN | RCC_AHB1LPENR_GPIOELPEN);
    __HAL_RCC_PWR_CLK_SLEEP_DISABLE();

    /* Enable the 3.3 V -> LCD_LV control level shifter (active low). */
    HAL_GPIO_WritePin(D991_LCD_CTL_OE_GPIO_PORT, D991_LCD_CTL_OE_PIN,
                      GPIO_PIN_RESET);

    /* Enable DWT cycle counter for microsecond delays. */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0u;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

/* ------------------------------------------------------------------ */
/* Time / idle                                                         */
/* ------------------------------------------------------------------ */

uint32_t stm32_board_millis(void)
{
    return HAL_GetTick();
}

void stm32_board_delay_us(uint32_t microseconds)
{
    uint32_t start = DWT->CYCCNT;
    uint32_t ticks = microseconds * (SystemCoreClock / 1000000u);
    while ((DWT->CYCCNT - start) < ticks) {
        __NOP();
    }
}

void stm32_board_delay_ms(uint32_t milliseconds)
{
    const uint32_t start = HAL_GetTick();
    /* The extra tick preserves HAL_Delay's minimum physical wait when called
     * just before a tick. This board only calls the wait from foreground. */
    uint32_t wait = milliseconds;
    if (wait < HAL_MAX_DELAY) wait += (uint32_t)HAL_GetTickFreq();
    while ((uint32_t)(HAL_GetTick() - start) < wait) stm32_board_idle();
}

void stm32_board_idle(void)
{
    __DSB();
    __WFI();
}

/* ------------------------------------------------------------------ */
/* LCD / keypad                                                        */
/* ------------------------------------------------------------------ */

static void lcd_delay_ms(void *context, uint32_t milliseconds)
{
    (void)context;
    stm32_board_delay_ms(milliseconds);
}

void stm32_board_lcd_bus(d991_lcd_bus_t *bus)
{
    d991_lcd_stm32f407_make_bus(bus, &lcd_hardware);
    if (bus != NULL) bus->delay_ms = lcd_delay_ms;
}

void stm32_board_keypad_bus(d991_keypad_bus_t *bus)
{
    d991_keypad_stm32f407_make_bus(bus, &keypad_hardware);
}

/* ---- PSRAM (not fitted on this board) ---- */

void stm32_board_psram_bus(d991_psram_bus_t *bus)
{
    if (bus == NULL) return;
    bus->context = NULL;
    bus->transfer = NULL;
    bus->select = NULL;
    bus->delay_us = NULL;
}

void stm32_board_psram_release(void)
{
}

/* ------------------------------------------------------------------ */
/* Reset / standby                                                     */
/* ------------------------------------------------------------------ */

void stm32_board_system_reset(void)
{
    NVIC_SystemReset();
}

_Noreturn void stm32_board_enter_standby(void)
{
    /* The external /OE pull-ups hold both LCD interfaces disabled after
     * the GPIOs become high impedance in Standby. */
    HAL_GPIO_WritePin(lcd_hardware.data_oe_port, lcd_hardware.data_oe_pin, GPIO_PIN_SET);
    HAL_GPIO_WritePin(D991_LCD_CTL_OE_GPIO_PORT, D991_LCD_CTL_OE_PIN, GPIO_PIN_SET);

    uint32_t options = FLASH->OPTCR;
    if ((options & (FLASH_OPTCR_nRST_STDBY | FLASH_OPTCR_nRST_STOP)) == 0u)
        (void)stm32_board_set_sysclk(STM32_BOARD_QUIET_CORE_MHZ);
    SysTick->CTRL = 0u;
    SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk;
    __HAL_RCC_PWR_CLK_ENABLE();
    HAL_PWR_DisableWakeUpPin(PWR_WAKEUP_PIN1);
    HAL_DBGMCU_DisableDBGSleepMode();
    HAL_DBGMCU_DisableDBGStopMode();
    HAL_DBGMCU_DisableDBGStandbyMode();
    if ((options & FLASH_OPTCR_nRST_STDBY) != 0u) {
        SET_BIT(PWR->CR, PWR_CR_PDDS);
        SET_BIT(SCB->SCR, SCB_SCR_SLEEPDEEP_Msk);
    } else if ((options & FLASH_OPTCR_nRST_STOP) != 0u) {
        /* STOP retains the isolated bus and accepts NRST. Avoid an immediate
         * reset on boards configured to reset when entering Standby. */
        MODIFY_REG(PWR->CR, PWR_CR_PDDS, PWR_CR_LPDS | PWR_CR_FPDS);
        SET_BIT(SCB->SCR, SCB_SCR_SLEEPDEEP_Msk);
    }
    for (;;) {
        __HAL_PWR_CLEAR_FLAG(PWR_FLAG_WU);
        __DSB();
        __WFI();
    }
}

void Error_Handler(void)
{
    __disable_irq();
    for (;;) {
    }
}
