#ifndef D991_KEYPAD_STM32F407_HAL_H
#define D991_KEYPAD_STM32F407_HAL_H

#include "d991_keypad.h"
#include "stm32f4xx_hal.h"

typedef struct {
    GPIO_TypeDef *row_port;
    uint16_t row_pin[D991_KEYPAD_ROWS];
    uint16_t row_mask;
    GPIO_TypeDef *column_port; /* six contiguous inputs, pins 0 through 5 */
    bool idle_probe_armed;
} d991_keypad_stm32f407_hal_t;

void d991_keypad_stm32f407_make_bus(d991_keypad_bus_t *bus,
                                    d991_keypad_stm32f407_hal_t *hardware);

#endif
