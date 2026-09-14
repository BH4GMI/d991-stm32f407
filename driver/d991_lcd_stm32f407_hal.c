#include "d991_lcd_stm32f407_hal.h"

/* IST3020 specifies a 300 ns minimum 8080 bus cycle.  The GPIO write path
 * has three separately delayed phases per byte, so a 300 ns phase remains
 * conservative while removing the former 500 ns bottleneck. */
#define D991_LCD_BUS_DELAY_DIVISOR 3333333u

static void write_pin(GPIO_TypeDef *port, uint16_t pin, bool high)
{
    /* Direct BSRR write: one STR instead of HAL_GPIO_WritePin overhead. */
    port->BSRR = high ? (uint32_t)pin : ((uint32_t)pin << 16u);
}

static void write_data_bus(void *context, uint8_t value)
{
    d991_lcd_stm32f407_hal_t *hardware = context;

    if (hardware->data_mask != 0u) {
        /* All 8 data pins are on one port: single BSRR write. */
        uint32_t set_bits = (uint32_t)value & hardware->data_mask;
        uint32_t reset_bits = (~(uint32_t)value) & hardware->data_mask;
        hardware->data_port->BSRR = set_bits | (reset_bits << 16u);
    } else {
        uint8_t bit;
        for (bit = 0u; bit < 8u; ++bit) {
            write_pin(hardware->data_port, hardware->data_pin[bit],
                      (value & (uint8_t)(1u << bit)) != 0u);
        }
    }
}

static uint8_t read_data_bus(void *context)
{
    d991_lcd_stm32f407_hal_t *hardware = context;
    uint8_t value = 0u;
    uint8_t bit;

    for (bit = 0u; bit < 8u; ++bit) {
        if (HAL_GPIO_ReadPin(hardware->data_port, hardware->data_pin[bit]) == GPIO_PIN_SET) {
            value |= (uint8_t)(1u << bit);
        }
    }
    return value;
}

static void set_data_bus_output(void *context, bool output)
{
    d991_lcd_stm32f407_hal_t *hardware = context;
    GPIO_InitTypeDef gpio = {0};
    uint8_t bit;

    /* Skipping repeats removes ~3000 HAL_GPIO_Init calls per full refresh. */
    if (hardware->data_output == output) {
        return;
    }
    hardware->data_output = output;

    if (hardware->data_oe_port != NULL) {
        write_pin(hardware->data_oe_port, hardware->data_oe_pin,
                  hardware->data_oe_active_low);
    }
    if (hardware->data_dir_port != NULL) {
        write_pin(hardware->data_dir_port, hardware->data_dir_pin,
                  output ? hardware->data_dir_high_for_write :
                           !hardware->data_dir_high_for_write);
    }
    for (bit = 0u; bit < 8u; ++bit) {
        gpio.Pin |= hardware->data_pin[bit];
    }
    gpio.Mode = output ? GPIO_MODE_OUTPUT_PP : GPIO_MODE_INPUT;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    HAL_GPIO_Init(hardware->data_port, &gpio);
    if (hardware->data_oe_port != NULL) {
        write_pin(hardware->data_oe_port, hardware->data_oe_pin,
                  !hardware->data_oe_active_low);
    }
}

static void set_cs(void *context, bool high)
{
    d991_lcd_stm32f407_hal_t *hardware = context;
    write_pin(hardware->cs_port, hardware->cs_pin, high);
}

static void set_rd(void *context, bool high)
{
    d991_lcd_stm32f407_hal_t *hardware = context;
    write_pin(hardware->rd_port, hardware->rd_pin, high);
}

static void set_wr(void *context, bool high)
{
    d991_lcd_stm32f407_hal_t *hardware = context;
    write_pin(hardware->wr_port, hardware->wr_pin, high);
}

static void set_rs(void *context, bool data_mode)
{
    d991_lcd_stm32f407_hal_t *hardware = context;
    write_pin(hardware->rs_port, hardware->rs_pin, data_mode);
}

static void set_reset(void *context, bool high)
{
    d991_lcd_stm32f407_hal_t *hardware = context;
    write_pin(hardware->reset_port, hardware->reset_pin, high);
}

static void delay_ms(void *context, uint32_t milliseconds)
{
    (void)context;
    HAL_Delay(milliseconds);
}

static void bus_delay(void *context)
{
    /* ~300 ns, independent of SYSCLK. DWT->CYCCNT is enabled during
     * stm32_board_init(), before the LCD bus is used. */
    uint32_t start = DWT->CYCCNT;
    uint32_t ticks = (SystemCoreClock / D991_LCD_BUS_DELAY_DIVISOR) + 1u;
    (void)context;
    while ((uint32_t)(DWT->CYCCNT - start) < ticks) {
        __NOP();
    }
}

void d991_lcd_stm32f407_make_bus(d991_lcd_bus_t *bus,
                                  d991_lcd_stm32f407_hal_t *hardware)
{
    uint8_t bit;

    if (bus == NULL || hardware == NULL) {
        return;
    }
    for (bit = 0u; bit < 8u; ++bit) {
        hardware->data_mask |= hardware->data_pin[bit];
    }
    hardware->data_output = false;
    bus->context = hardware;
    bus->write_data_bus = write_data_bus;
    bus->read_data_bus = read_data_bus;
    bus->set_data_bus_output = set_data_bus_output;
    bus->set_cs = set_cs;
    bus->set_rd = set_rd;
    bus->set_wr = set_wr;
    bus->set_rs = set_rs;
    bus->set_reset = set_reset;
    bus->delay_ms = delay_ms;
    bus->bus_delay = bus_delay;
}
