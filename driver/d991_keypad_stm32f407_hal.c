#include "d991_keypad_stm32f407_hal.h"

/* SWD-visible keypad samples make physical matrix faults distinguishable
 * from VM/input-queue faults without adding a UART dependency. */
uint32_t d991_debug_keypad_read_count;
uint32_t d991_debug_keypad_idle_probe_count;
uint32_t d991_debug_keypad_last_row;
uint32_t d991_debug_keypad_last_columns;
uint32_t d991_debug_keypad_last_idr;
uint32_t d991_debug_keypad_sampled_rows[ D991_KEYPAD_ROWS ];

static void release_rows(void *context)
{
    d991_keypad_stm32f407_hal_t *hardware = context;
    hardware->row_port->BSRR = hardware->row_mask;
    hardware->idle_probe_armed = false;
}

static void select_row(void *context, uint8_t selected)
{
    d991_keypad_stm32f407_hal_t *hardware = context;
    d991_debug_keypad_last_row = selected;
    uint32_t pin = hardware->row_pin[selected];
    hardware->row_port->BSRR = (pin << 16) | (hardware->row_mask & ~pin);
}

static uint8_t read_columns(void *context)
{
    d991_keypad_stm32f407_hal_t *hardware = context;
    uint32_t idr = hardware->column_port->IDR;
    uint8_t columns = (uint8_t)(~idr & 0x3fu);
    ++d991_debug_keypad_read_count;
    d991_debug_keypad_last_idr = idr;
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

static bool probe_pressed(void *context)
{
    d991_keypad_stm32f407_hal_t *hardware = context;
    /* The rows are all open-drain. A closed switch can pull a column down
     * through any row, which is enough to decide whether to decode the matrix. */
    if (!hardware->idle_probe_armed) {
        hardware->row_port->BSRR = (uint32_t)hardware->row_mask << 16;
        settle(context);
        hardware->idle_probe_armed = true;
    }
    uint32_t idr = hardware->column_port->IDR;
    bool pressed = (~idr & 0x3fu) != 0u;
    if (pressed) release_rows(context);
    ++d991_debug_keypad_idle_probe_count;
    return pressed;
}

void d991_keypad_stm32f407_make_bus(d991_keypad_bus_t *bus,
                                    d991_keypad_stm32f407_hal_t *hardware)
{
    if (bus == NULL || hardware == NULL) {
        return;
    }
    hardware->row_mask = 0u;
    hardware->idle_probe_armed = false;
    for (unsigned row = 0; row < D991_KEYPAD_ROWS; ++row) {
        hardware->row_mask |= hardware->row_pin[row];
    }
    bus->context = hardware;
    bus->select_row = select_row;
    bus->release_rows = release_rows;
    bus->read_columns = read_columns;
    bus->settle = settle;
    bus->probe_pressed = probe_pressed;
}
