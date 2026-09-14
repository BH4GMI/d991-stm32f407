#include "d991_keypad_stm32f407_hal.h"

/* SWD-visible keypad samples make physical matrix faults distinguishable
 * from VM/input-queue faults without adding a UART dependency. */
uint32_t d991_debug_keypad_read_count;
uint32_t d991_debug_keypad_last_row;
uint32_t d991_debug_keypad_last_columns;
uint32_t d991_debug_keypad_last_idr;
uint32_t d991_debug_keypad_sampled_rows[ D991_KEYPAD_ROWS ];

static void release_rows(void *context)
{
    d991_keypad_stm32f407_hal_t *hardware = context;
    uint8_t row;
    for (row = 0u; row < D991_KEYPAD_ROWS; ++row) {
        HAL_GPIO_WritePin(hardware->row_port[row], hardware->row_pin[row],
                          GPIO_PIN_SET);
    }
}

static void select_row(void *context, uint8_t selected)
{
    d991_keypad_stm32f407_hal_t *hardware = context;
    d991_debug_keypad_last_row = selected;
    release_rows(context);
    if (selected < D991_KEYPAD_ROWS) {
        HAL_GPIO_WritePin(hardware->row_port[selected], hardware->row_pin[selected],
                          GPIO_PIN_RESET);
    }
}

static uint8_t read_columns(void *context)
{
    d991_keypad_stm32f407_hal_t *hardware = context;
    uint8_t columns = 0u;
    uint8_t column;
    ++d991_debug_keypad_read_count;
    d991_debug_keypad_last_idr = GPIOC->IDR;
    for (column = 0u; column < D991_KEYPAD_COLUMNS; ++column) {
        if (HAL_GPIO_ReadPin(hardware->column_port[column],
                            hardware->column_pin[column]) == GPIO_PIN_RESET) {
            columns |= (uint8_t)(1u << column);
        }
    }
    d991_debug_keypad_last_columns = columns;
    d991_debug_keypad_sampled_rows[d991_debug_keypad_last_row] = columns;
    return columns;
}

static void settle(void *context)
{
    /* Use DWT so the matrix settle time stays constant across CPU frequencies.
     * The old fixed NOP count became unnecessarily long at low frequencies. */
    uint32_t start = DWT->CYCCNT;
    uint32_t ticks = (SystemCoreClock / 1000000u) * 10u;
    (void)context;
    while ((DWT->CYCCNT - start) < ticks) {
        __NOP();
    }
}

void d991_keypad_stm32f407_make_bus(d991_keypad_bus_t *bus,
                                    d991_keypad_stm32f407_hal_t *hardware)
{
    if (bus == NULL || hardware == NULL) {
        return;
    }
    bus->context = hardware;
    bus->select_row = select_row;
    bus->release_rows = release_rows;
    bus->read_columns = read_columns;
    bus->settle = settle;
}
