#ifndef MAIN_H
#define MAIN_H

#include "stm32f4xx_hal.h"

/* Active-low output enable for the MCU-to-LCD control level shifter. */
#define D991_LCD_CTL_OE_GPIO_PORT GPIOE
#define D991_LCD_CTL_OE_PIN GPIO_PIN_7

void Error_Handler(void);
void D991_UI_KeyPressed(uint8_t row, uint8_t column);

#endif
