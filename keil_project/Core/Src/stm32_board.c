#include "stm32_board.h"

#include "calculator_storage_tf.h"
#include "d991_keypad_stm32f407_hal.h"
#include "d991_lcd_stm32f407_hal.h"
#include "main.h"

#include "stm32f4xx_hal.h"

#include <stddef.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Hardware instances                                                  */
/* ------------------------------------------------------------------ */

static SPI_HandleTypeDef board_spi2;
static bool board_spi2_initialized;
static UART_HandleTypeDef board_usart6;
static bool board_usart6_active;

static calculator_storage_tf_t storage_tf_hardware = {
    .path = CALCULATOR_STORAGE_TF_PATH,
    .capacity_bytes = CALCULATOR_STORAGE_TF_CAPACITY,
    .page_size = CALCULATOR_STORAGE_TF_PAGE_SIZE
};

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

/* ------------------------------------------------------------------ */
/* Clock                                                               */
/* ------------------------------------------------------------------ */

/* System clock is runtime-adjustable. To speed up boot, the board switches to
 * 160 MHz PLL immediately after HAL_Init. If no saved frequency is found on the
 * TF card, startup drops to the 100 MHz base frequency. Supported range:
 * 16 MHz (HSI direct) or 48..168 MHz (PLL from HSI, PLLM=16, PLLP=2,
 * PLLN=2*MHz). 168 MHz is the STM32F407 max. The LCD bus delay is DWT-based so
 * panel timing stays constant across clocks. */
#define D991_SYSCLK_BOOT_MHZ      160u
#define D991_SYSCLK_BASE_MHZ      100u
#define D991_SYSCLK_DEFAULT_MHZ   16u
#define D991_SYSCLK_MIN_PLL_MHZ   48u
#define D991_SYSCLK_MAX_MHZ       168u

static uint32_t board_sysclk_mhz;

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

    if (mhz < D991_SYSCLK_DEFAULT_MHZ || mhz > D991_SYSCLK_MAX_MHZ) return false;
    if (mhz != D991_SYSCLK_DEFAULT_MHZ && mhz < D991_SYSCLK_MIN_PLL_MHZ) return false;

    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

    latency = flash_latency_for(mhz);

    if (mhz == D991_SYSCLK_DEFAULT_MHZ) {
        /* HSI direct. HAL switches SYSCLK first and lowers flash latency after,
         * so this is safe even when coming down from 168 MHz. */
        clock.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                          RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
        clock.SYSCLKSource = RCC_SYSCLKSOURCE_HSI;
        clock.AHBCLKDivider = RCC_SYSCLK_DIV1;
        clock.APB1CLKDivider = RCC_HCLK_DIV1;
        clock.APB2CLKDivider = RCC_HCLK_DIV1;
        return HAL_RCC_ClockConfig(&clock, latency) == HAL_OK;
    }

    /* PLL path (48..168 MHz). The PLL registers can only be changed while the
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

    oscillator.OscillatorType = RCC_OSCILLATORTYPE_HSI;
    oscillator.HSIState = RCC_HSI_ON;
    oscillator.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
    oscillator.PLL.PLLState = RCC_PLL_ON;
    oscillator.PLL.PLLSource = RCC_PLLSOURCE_HSI;
    oscillator.PLL.PLLM = 16u;
    oscillator.PLL.PLLN = mhz * 2u;
    oscillator.PLL.PLLP = RCC_PLLP_DIV2;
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

static bool reinitialize_spi2_after_clock_change(void)
{
    if (!board_spi2_initialized) return true;
    /* SPI2 is clocked from APB1. Changing SYSCLK changes both PCLK1 and the
     * SPI kernel clock; reapply CR1 so the peripheral is not left with a
     * stale state after a live frequency change. CS is inactive while the
     * foreground clock switch runs, so this does not reset the card protocol. */
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_12, GPIO_PIN_SET);
    if (HAL_SPI_DeInit(&board_spi2) != HAL_OK ||
        HAL_SPI_Init(&board_spi2) != HAL_OK) {
        return false;
    }
    return true;
}

bool stm32_board_set_sysclk(uint32_t mhz)
{
    if (mhz == board_sysclk_mhz) return true;
    if (!configure_sysclk(mhz)) return false;
    if (!reinitialize_spi2_after_clock_change()) return false;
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

    /* TF CS (PB12) as GPIO, pulled high idle. */
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_12, GPIO_PIN_SET);
    gpio.Pin = GPIO_PIN_12;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    HAL_GPIO_Init(GPIOB, &gpio);

    /* Extension / GC433 pins start floating (PA4/PA5/PA6, PC6/PC7). */
    gpio.Pin = GPIO_PIN_4 | GPIO_PIN_5 | GPIO_PIN_6;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOA, &gpio);
    gpio.Pin = GPIO_PIN_6 | GPIO_PIN_7;
    HAL_GPIO_Init(GPIOC, &gpio);
}

static void MX_SPI2_Init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_SPI2_CLK_ENABLE();

    gpio.Pin = GPIO_PIN_13 | GPIO_PIN_14 | GPIO_PIN_15;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF5_SPI2;
    HAL_GPIO_Init(GPIOB, &gpio);

    board_spi2.Instance = SPI2;
    board_spi2.Init.Mode = SPI_MODE_MASTER;
    board_spi2.Init.Direction = SPI_DIRECTION_2LINES;
    board_spi2.Init.DataSize = SPI_DATASIZE_8BIT;
    board_spi2.Init.CLKPolarity = SPI_POLARITY_LOW;
    board_spi2.Init.CLKPhase = SPI_PHASE_1EDGE;
    board_spi2.Init.NSS = SPI_NSS_SOFT;
    board_spi2.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_256;
    board_spi2.Init.FirstBit = SPI_FIRSTBIT_MSB;
    board_spi2.Init.TIMode = SPI_TIMODE_DISABLE;
    board_spi2.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
    board_spi2.Init.CRCPolynomial = 7u;
    if (HAL_SPI_Init(&board_spi2) != HAL_OK) Error_Handler();
    board_spi2_initialized = true;
}

void stm32_board_init(void)
{
    HAL_Init();
    if (!stm32_board_set_sysclk(D991_SYSCLK_BOOT_MHZ)) {
        Error_Handler();
    }
    MX_GPIO_Init();
    MX_SPI2_Init();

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
    HAL_Delay(milliseconds);
}

void stm32_board_idle(void)
{
    __DSB();
    __WFI();
}

/* ------------------------------------------------------------------ */
/* LCD / keypad / EEPROM / SD                                          */
/* ------------------------------------------------------------------ */

void stm32_board_lcd_bus(d991_lcd_bus_t *bus)
{
    d991_lcd_stm32f407_make_bus(bus, &lcd_hardware);
}

void stm32_board_keypad_bus(d991_keypad_bus_t *bus)
{
    d991_keypad_stm32f407_make_bus(bus, &keypad_hardware);
}

void stm32_board_eeprom(calculator_24cxx_t *eeprom)
{
    calculator_storage_tf_make_24cxx(eeprom, &storage_tf_hardware);
}

/* ---- SD SPI (SPI2 PB12 CS / PB13 SCK / PB14 MISO / PB15 MOSI) ---- */

static bool sd_transfer(void *context, uint8_t transmit, uint8_t *receive)
{
    uint8_t tx = transmit;
    HAL_StatusTypeDef status;
    (void)context;
    status = HAL_SPI_TransmitReceive(&board_spi2, &tx, receive, 1u, 50u);
    if (status == HAL_OK) return true;

    /* A timed-out SPI2 transfer can leave BSY/RXNE latched on F4.  FatFs
     * performs cleanup I/O after a failed read, so leave the bus in a known
     * idle state and make the next command recoverable instead of spinning
     * in HAL's end-of-transaction wait. */
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_12, GPIO_PIN_SET);
    (void)HAL_SPI_Abort(&board_spi2);
    (void)HAL_SPI_DeInit(&board_spi2);
    (void)HAL_SPI_Init(&board_spi2);
    return false;
}

static bool sd_transfer_bulk(void *context, const uint8_t *transmit,
                             uint8_t *receive, uint16_t length)
{
    static uint8_t dummy_tx[64];
    uint16_t offset = 0u;
    (void)context;
    memset(dummy_tx, 0xff, sizeof(dummy_tx));
    while (offset < length) {
        uint16_t chunk = (uint16_t)(length - offset);
        HAL_StatusTypeDef status;
        if (chunk > sizeof(dummy_tx)) chunk = sizeof(dummy_tx);
        if (transmit != NULL && receive != NULL) {
            status = HAL_SPI_TransmitReceive(&board_spi2,
                (uint8_t *)transmit + offset, receive + offset, chunk, 50u);
        } else if (transmit != NULL) {
            status = HAL_SPI_Transmit(&board_spi2,
                (uint8_t *)transmit + offset, chunk, 50u);
        } else {
            status = receive != NULL ?
                HAL_SPI_TransmitReceive(&board_spi2, dummy_tx,
                                        receive + offset, chunk, 50u) :
                HAL_SPI_Transmit(&board_spi2, dummy_tx, chunk, 50u);
        }
        if (status != HAL_OK) {
            HAL_GPIO_WritePin(GPIOB, GPIO_PIN_12, GPIO_PIN_SET);
            (void)HAL_SPI_Abort(&board_spi2);
            (void)HAL_SPI_DeInit(&board_spi2);
            (void)HAL_SPI_Init(&board_spi2);
            return false;
        }
        offset = (uint16_t)(offset + chunk);
    }
    return true;
}

static void sd_select(void *context, bool selected)
{
    (void)context;
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_12,
                      selected ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

static void sd_set_low_speed(void *context, bool low_speed)
{
    (void)context;
    board_spi2.Init.BaudRatePrescaler =
        /* SPI2 is clocked from APB1: at the 160 MHz system clock the kernel
         * clock is 40 MHz (APB1 DIV4), so DIV16 gives 2.5 MHz. The next
         * step up (DIV8 = 5 MHz) can pass short reads but occasionally
         * returns a plausible, corrupted byte during the multi-megabyte
         * video stream. Keep the command phase slow and use 2.5 MHz
         * (DIV16) for every card data read; this is still fast enough for
         * a 30 FPS 192x63 frame. */
        low_speed ? SPI_BAUDRATEPRESCALER_256 : SPI_BAUDRATEPRESCALER_16;
    (void)HAL_SPI_Init(&board_spi2);
}

static uint32_t sd_millis(void *context)
{
    (void)context;
    return stm32_board_millis();
}

static bool sd_present(void *context)
{
    (void)context;
    return true; /* No card-detect line on this board. */
}

void stm32_board_sd_bus(d991_sd_spi_bus_t *bus)
{
    if (bus == NULL) return;
    bus->context = NULL;
    bus->transfer = sd_transfer;
    bus->transfer_bulk = sd_transfer_bulk;
    bus->select = sd_select;
    bus->set_low_speed = sd_set_low_speed;
    bus->millis = sd_millis;
    bus->present = sd_present;
}

void stm32_board_sd_release(void)
{
    GPIO_InitTypeDef gpio = {0};

    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_12, GPIO_PIN_SET);
    HAL_SPI_DeInit(&board_spi2);
    __HAL_RCC_SPI2_CLK_DISABLE();
    gpio.Pin = GPIO_PIN_12 | GPIO_PIN_13 | GPIO_PIN_14 | GPIO_PIN_15;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOB, &gpio);
    board_spi2_initialized = false;
}

bool stm32_board_sd_reinit(void)
{
    GPIO_InitTypeDef gpio = {0};

    if (board_spi2_initialized) return true;
    __HAL_RCC_GPIOB_CLK_ENABLE();
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_12, GPIO_PIN_SET);
    gpio.Pin = GPIO_PIN_12;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    HAL_GPIO_Init(GPIOB, &gpio);
    MX_SPI2_Init();
    return board_spi2_initialized;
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
/* Extension backend: GC433 pins PA4/PA5/PA6, PC6/PC7 + USART6         */
/* ------------------------------------------------------------------ */

static GPIO_TypeDef *extension_port(d991_extension_gpio_t pin)
{
    switch (pin) {
    case D991_EXTENSION_GPIO_PB3: return GPIOA; /* PA4 */
    case D991_EXTENSION_GPIO_PB4: return GPIOA; /* PA5 */
    case D991_EXTENSION_GPIO_PB5: return GPIOA; /* PA6 */
    case D991_EXTENSION_GPIO_PB6: return GPIOC; /* PC6 */
    case D991_EXTENSION_GPIO_PB7: return GPIOC; /* PC7 */
    default: return NULL;
    }
}

static uint16_t extension_pin(d991_extension_gpio_t pin)
{
    switch (pin) {
    case D991_EXTENSION_GPIO_PB3: return GPIO_PIN_4;
    case D991_EXTENSION_GPIO_PB4: return GPIO_PIN_5;
    case D991_EXTENSION_GPIO_PB5: return GPIO_PIN_6;
    case D991_EXTENSION_GPIO_PB6: return GPIO_PIN_6;
    case D991_EXTENSION_GPIO_PB7: return GPIO_PIN_7;
    default: return 0u;
    }
}

static bool extension_gpio_configure(void *context, d991_extension_gpio_t pin,
                                     d991_extension_gpio_mode_t mode)
{
    GPIO_TypeDef *port = extension_port(pin);
    uint16_t gpio_pin = extension_pin(pin);
    GPIO_InitTypeDef gpio = {0};
    (void)context;

    if (port == NULL || gpio_pin == 0u ||
        mode >= D991_EXTENSION_GPIO_MODE_COUNT) return false;

    gpio.Pin = gpio_pin;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;

    switch (mode) {
    case D991_EXTENSION_GPIO_INPUT_FLOATING:
        gpio.Mode = GPIO_MODE_INPUT;
        gpio.Pull = GPIO_NOPULL;
        break;
    case D991_EXTENSION_GPIO_INPUT_PULL_UP:
        gpio.Mode = GPIO_MODE_INPUT;
        gpio.Pull = GPIO_PULLUP;
        break;
    case D991_EXTENSION_GPIO_INPUT_PULL_DOWN:
        gpio.Mode = GPIO_MODE_INPUT;
        gpio.Pull = GPIO_PULLDOWN;
        break;
    case D991_EXTENSION_GPIO_OUTPUT_PP_LOW:
        HAL_GPIO_WritePin(port, gpio_pin, GPIO_PIN_RESET);
        gpio.Mode = GPIO_MODE_OUTPUT_PP;
        gpio.Pull = GPIO_NOPULL;
        break;
    case D991_EXTENSION_GPIO_OUTPUT_PP_HIGH:
        HAL_GPIO_WritePin(port, gpio_pin, GPIO_PIN_SET);
        gpio.Mode = GPIO_MODE_OUTPUT_PP;
        gpio.Pull = GPIO_NOPULL;
        break;
    case D991_EXTENSION_GPIO_OUTPUT_OD_LOW:
        HAL_GPIO_WritePin(port, gpio_pin, GPIO_PIN_RESET);
        gpio.Mode = GPIO_MODE_OUTPUT_OD;
        gpio.Pull = GPIO_NOPULL;
        break;
    case D991_EXTENSION_GPIO_OUTPUT_OD_RELEASED:
        HAL_GPIO_WritePin(port, gpio_pin, GPIO_PIN_SET);
        gpio.Mode = GPIO_MODE_OUTPUT_OD;
        gpio.Pull = GPIO_NOPULL;
        break;
    default:
        return false;
    }
    HAL_GPIO_Init(port, &gpio);
    return true;
}

static bool extension_gpio_write(void *context, d991_extension_gpio_t pin,
                                 bool high)
{
    GPIO_TypeDef *port = extension_port(pin);
    uint16_t gpio_pin = extension_pin(pin);
    (void)context;
    if (port == NULL || gpio_pin == 0u) return false;
    HAL_GPIO_WritePin(port, gpio_pin, high ? GPIO_PIN_SET : GPIO_PIN_RESET);
    return true;
}

static bool extension_gpio_read(void *context, d991_extension_gpio_t pin,
                                bool *high)
{
    GPIO_TypeDef *port = extension_port(pin);
    uint16_t gpio_pin = extension_pin(pin);
    (void)context;
    if (port == NULL || gpio_pin == 0u || high == NULL) return false;
    *high = HAL_GPIO_ReadPin(port, gpio_pin) == GPIO_PIN_SET;
    return true;
}

static bool extension_clock_profile_set(void *context,
                                        d991_extension_clock_profile_t profile)
{
    uint32_t mhz;
    (void)context;
    /* GD32 exposes 15/30/60/120/240 MHz AHB profiles. F407 cannot reproduce
     * the two low profiles or 240 MHz, so use the nearest safe clocks and
     * report the actual SystemCoreClock to the VM. */
    switch (profile) {
    case D991_EXTENSION_CLOCK_60_MHZ:
        mhz = 60u;
        break;
    case D991_EXTENSION_CLOCK_120_MHZ:
        mhz = 120u;
        break;
    case D991_EXTENSION_CLOCK_240_MHZ:
        /* The board has been verified at 160 MHz; the LCD test target
         * HardFaults at 168 MHz, so never use the nominal F407 maximum for
         * the VM's temporary compute boost. */
        mhz = D991_SYSCLK_BOOT_MHZ;
        break;
    case D991_EXTENSION_CLOCK_30_MHZ:
    case D991_EXTENSION_CLOCK_15_MHZ:
        mhz = D991_SYSCLK_DEFAULT_MHZ;
        break;
    default:
        return false;
    }
    return stm32_board_set_sysclk(mhz);
}

static uint32_t extension_core_clock_hz(void *context)
{
    (void)context;
    return SystemCoreClock;
}

static d991_extension_gpio_t extension_spi_chip_select;
static d991_extension_spi_mode_t extension_spi_mode;
static uint32_t extension_spi_half_period_us;

#define EXT_SPI_SCK  D991_EXTENSION_GPIO_PB3 /* PA4 */
#define EXT_SPI_MISO D991_EXTENSION_GPIO_PB4 /* PA5 */
#define EXT_SPI_MOSI D991_EXTENSION_GPIO_PB5 /* PA6 */

static bool extension_spi_configure(void *context,
                                    d991_extension_gpio_t chip_select,
                                    d991_extension_spi_mode_t mode,
                                    uint32_t frequency_hz)
{
    (void)context;
    if (chip_select >= D991_EXTENSION_GPIO_COUNT ||
        mode >= D991_EXTENSION_SPI_MODE_COUNT ||
        frequency_hz < D991_EXTENSION_SPI_MIN_HZ ||
        frequency_hz > D991_EXTENSION_SPI_MAX_HZ) return false;

    extension_spi_chip_select = chip_select;
    extension_spi_mode = mode;
    extension_spi_half_period_us =
        500000u / frequency_hz == 0u ? 1u : 500000u / frequency_hz;

    (void)extension_gpio_configure(NULL, EXT_SPI_SCK,
                                   D991_EXTENSION_GPIO_OUTPUT_PP_LOW);
    (void)extension_gpio_configure(NULL, EXT_SPI_MISO,
                                   D991_EXTENSION_GPIO_INPUT_FLOATING);
    (void)extension_gpio_configure(NULL, EXT_SPI_MOSI,
                                   D991_EXTENSION_GPIO_OUTPUT_PP_LOW);
    (void)extension_gpio_configure(NULL, chip_select,
                                   D991_EXTENSION_GPIO_OUTPUT_PP_HIGH);
    return true;
}

static uint8_t extension_spi_byte(uint8_t transmit, bool *ok)
{
    uint8_t receive = 0u;
    uint8_t bit;
    bool cpol = extension_spi_mode == D991_EXTENSION_SPI_MODE_2 ||
                extension_spi_mode == D991_EXTENSION_SPI_MODE_3;
    bool cpha = extension_spi_mode == D991_EXTENSION_SPI_MODE_1 ||
                extension_spi_mode == D991_EXTENSION_SPI_MODE_3;
    bool miso;

    (void)extension_gpio_write(NULL, EXT_SPI_SCK, cpol);
    for (bit = 0u; bit < 8u; ++bit) {
        bool mosi = (transmit & (uint8_t)(0x80u >> bit)) != 0u;
        (void)extension_gpio_write(NULL, EXT_SPI_MOSI, mosi);
        stm32_board_delay_us(extension_spi_half_period_us);
        if (!cpha) {
            if (!extension_gpio_read(NULL, EXT_SPI_MISO, &miso)) {
                *ok = false;
                return 0u;
            }
            receive = (uint8_t)(receive << 1u) | (miso ? 1u : 0u);
        }
        (void)extension_gpio_write(NULL, EXT_SPI_SCK, !cpol);
        stm32_board_delay_us(extension_spi_half_period_us);
        if (cpha) {
            if (!extension_gpio_read(NULL, EXT_SPI_MISO, &miso)) {
                *ok = false;
                return 0u;
            }
            receive = (uint8_t)(receive << 1u) | (miso ? 1u : 0u);
        }
        (void)extension_gpio_write(NULL, EXT_SPI_SCK, cpol);
    }
    *ok = true;
    return receive;
}

static bool extension_spi_transfer(void *context, const uint8_t *transmit,
                                   uint8_t *receive, size_t length)
{
    size_t index;
    (void)context;
    if (length == 0u || length > D991_EXTENSION_SPI_TRANSFER_MAX) return false;

    (void)extension_gpio_write(NULL, extension_spi_chip_select, false);
    for (index = 0u; index < length; ++index) {
        bool ok = false;
        uint8_t value = extension_spi_byte(
            transmit != NULL ? transmit[index] : 0xffu, &ok);
        if (!ok) {
            (void)extension_gpio_write(NULL, extension_spi_chip_select, true);
            return false;
        }
        if (receive != NULL) receive[index] = value;
    }
    (void)extension_gpio_write(NULL, extension_spi_chip_select, true);
    return true;
}

static bool extension_spi_close(void *context)
{
    (void)context;
    (void)extension_gpio_configure(NULL, EXT_SPI_SCK,
                                   D991_EXTENSION_GPIO_INPUT_FLOATING);
    (void)extension_gpio_configure(NULL, EXT_SPI_MISO,
                                   D991_EXTENSION_GPIO_INPUT_FLOATING);
    (void)extension_gpio_configure(NULL, EXT_SPI_MOSI,
                                   D991_EXTENSION_GPIO_INPUT_FLOATING);
    (void)extension_gpio_configure(NULL, extension_spi_chip_select,
                                   D991_EXTENSION_GPIO_INPUT_FLOATING);
    return true;
}

void stm32_board_extension_backend(d991_extension_backend_t *backend)
{
    if (backend == NULL) return;
    backend->context = NULL;
    backend->gpio_configure = extension_gpio_configure;
    backend->gpio_write = extension_gpio_write;
    backend->gpio_read = extension_gpio_read;
    backend->clock_profile_set = extension_clock_profile_set;
    backend->core_clock_hz = extension_core_clock_hz;
    backend->spi_configure = extension_spi_configure;
    backend->spi_transfer = extension_spi_transfer;
    backend->spi_close = extension_spi_close;
}

/* ------------------------------------------------------------------ */
/* UART (USART6: PC6 TX, PC7 RX)                                       */
/* ------------------------------------------------------------------ */

static void uart_release_pins(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_USART6_CLK_DISABLE();
    gpio.Pin = GPIO_PIN_6 | GPIO_PIN_7;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOC, &gpio);
}

bool stm32_board_uart_configure(uint32_t baudrate)
{
    GPIO_InitTypeDef gpio = {0};
    HAL_StatusTypeDef status;

    if (baudrate < 1200u || baudrate > 1000000u) return false;
    if (board_usart6_active) stm32_board_uart_close();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_USART6_CLK_ENABLE();

    gpio.Pin = GPIO_PIN_6 | GPIO_PIN_7;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF8_USART6;
    HAL_GPIO_Init(GPIOC, &gpio);

    board_usart6.Instance = USART6;
    board_usart6.Init.BaudRate = baudrate;
    board_usart6.Init.WordLength = UART_WORDLENGTH_8B;
    board_usart6.Init.StopBits = UART_STOPBITS_1;
    board_usart6.Init.Parity = UART_PARITY_NONE;
    board_usart6.Init.Mode = UART_MODE_TX_RX;
    board_usart6.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    board_usart6.Init.OverSampling = UART_OVERSAMPLING_16;
    status = HAL_UART_Init(&board_usart6);
    if (status != HAL_OK) {
        board_usart6.Instance = NULL;
        uart_release_pins();
        return false;
    }
    board_usart6_active = true;
    return true;
}

bool stm32_board_uart_write(uint8_t value)
{
    if (!board_usart6_active) return false;
    return HAL_UART_Transmit(&board_usart6, &value, 1u, 2u) == HAL_OK;
}

bool stm32_board_uart_read(uint8_t *value)
{
    if (!board_usart6_active || value == NULL) return false;
    return HAL_UART_Receive(&board_usart6, value, 1u, 0u) == HAL_OK;
}

void stm32_board_uart_close(void)
{
    if (!board_usart6_active) return;
    HAL_UART_DeInit(&board_usart6);
    board_usart6_active = false;
    board_usart6.Instance = NULL;
    uart_release_pins();
}

/* ------------------------------------------------------------------ */
/* Reset / standby                                                     */
/* ------------------------------------------------------------------ */

void stm32_board_system_reset(void)
{
    NVIC_SystemReset();
}

void stm32_board_enter_standby(void)
{
    __HAL_RCC_PWR_CLK_ENABLE();
    HAL_PWR_DisableWakeUpPin(PWR_WAKEUP_PIN1);
    HAL_PWR_EnterSTANDBYMode();
}

void Error_Handler(void)
{
    __disable_irq();
    for (;;) {
    }
}
