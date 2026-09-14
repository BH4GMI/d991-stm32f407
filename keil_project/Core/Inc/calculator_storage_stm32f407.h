#ifndef CALCULATOR_STORAGE_STM32F407_H
#define CALCULATOR_STORAGE_STM32F407_H

#include "calculator_storage_24cxx.h"

#include "stm32f4xx_hal.h"

typedef struct {
    I2C_HandleTypeDef *i2c;
    uint16_t device_address;
    uint32_t timeout_ms;
} calculator_storage_stm32f407_t;

void calculator_storage_stm32f407_make_24cxx(calculator_24cxx_t *eeprom,
                                              calculator_storage_stm32f407_t *hardware,
                                              uint16_t capacity_bytes,
                                              uint8_t page_size);

#endif
