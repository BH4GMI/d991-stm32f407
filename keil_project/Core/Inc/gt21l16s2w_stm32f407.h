#ifndef GT21L16S2W_STM32F407_H
#define GT21L16S2W_STM32F407_H

#include "gt21l16s2w.h"
#include "stm32f4xx_hal.h"

typedef struct {
    SPI_HandleTypeDef *spi;
    GPIO_TypeDef *cs_port;
    uint16_t cs_pin;
    uint32_t timeout_ms;
} gt21l16s2w_stm32f407_t;

void gt21l16s2w_stm32f407_make_bus(gt21l16s2w_bus_t *bus,
                                    gt21l16s2w_stm32f407_t *hardware);

#endif
