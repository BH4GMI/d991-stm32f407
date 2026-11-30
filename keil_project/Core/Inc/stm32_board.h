#ifndef STM32_BOARD_H
#define STM32_BOARD_H

#include "d991_keypad.h"
#include "d991_lcd.h"
#include "d991_psram.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * STM32F407VGT6 board contract.
 *
 * This is the STM32 equivalent of the GD32 board contract used by the shared
 * bare-metal application main.c. Pin assignments follow the STM32_991 project
 * hardware baseline (see FIRMWARE_HARDWARE_PLAN.md / D991_HARDWARE_MANUAL.md):
 *
 *   LCD data/control : PD0-PD7 + PE0-PE4 via level shifters (PE5/PE6/PE7)
 *   Keypad rows      : PB0-PB2, PB5-PB10
 *   Keypad columns   : PC0-PC5
 *   User storage     : internal Flash sectors 1/2 (calculator state only)
 *
 * There is no TF card and no external EEPROM: the SPI2/SD, 24Cxx and GC433
 * extension backend formerly exposed here have been removed. Extensions are
 * ROM-resident built-in apps only.
 *
 * No PSRAM is fitted on this board; stm32_board_psram_bus() reports an
 * unavailable bus and the application falls back to the internal SRAM pool.
 */

#define STM32_BOARD_BOOT_MHZ 160u
#define STM32_BOARD_BASE_MHZ 100u
#define STM32_BOARD_QUIET_CORE_MHZ 4u

void stm32_board_init(void);
/* These two functions use the Cortex/AHB clock (HCLK) in MHz. */
bool stm32_board_set_sysclk(uint32_t mhz);
uint32_t stm32_board_sysclk_mhz(void);
void stm32_board_delay_ms(uint32_t milliseconds);
void stm32_board_delay_us(uint32_t microseconds);
uint32_t stm32_board_millis(void);
void stm32_board_idle(void);

void stm32_board_lcd_bus(d991_lcd_bus_t *bus);
void stm32_board_keypad_bus(d991_keypad_bus_t *bus);
void stm32_board_psram_bus(d991_psram_bus_t *bus);
void stm32_board_psram_release(void);
void stm32_board_system_reset(void);

/* Isolate the LCD and enter the deepest off state allowed by option bytes. */
_Noreturn void stm32_board_enter_standby(void);

#endif
