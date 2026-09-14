#ifndef D991_LCD_STM32F407_HAL_H
#define D991_LCD_STM32F407_HAL_H

#include "d991_lcd.h"
#include "stm32f4xx_hal.h"

typedef struct {
    GPIO_TypeDef *data_port;
    uint16_t data_pin[8];
    GPIO_TypeDef *cs_port;
    uint16_t cs_pin;
    GPIO_TypeDef *rd_port;
    uint16_t rd_pin;
    GPIO_TypeDef *wr_port;
    uint16_t wr_pin;
    GPIO_TypeDef *rs_port;
    uint16_t rs_pin;
    GPIO_TypeDef *reset_port;
    uint16_t reset_pin;
    GPIO_TypeDef *data_dir_port;
    uint16_t data_dir_pin;
    bool data_dir_high_for_write;
    GPIO_TypeDef *data_oe_port;
    uint16_t data_oe_pin;
    bool data_oe_active_low;
    /* Fast-path state, maintained by the HAL driver. */
    uint16_t data_mask;
    bool data_output;
} d991_lcd_stm32f407_hal_t;

void d991_lcd_stm32f407_make_bus(d991_lcd_bus_t *bus,
                                  d991_lcd_stm32f407_hal_t *hardware);

#endif
