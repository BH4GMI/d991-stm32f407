#ifndef STM32_BOARD_H
#define STM32_BOARD_H

#include "calculator_storage_24cxx.h"
#include "d991_extension_service.h"
#include "d991_keypad.h"
#include "d991_lcd.h"
#include "d991_psram.h"
#include "d991_sd_spi.h"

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
 *   User storage     : TF-backed Data/STORAGE.BIN (no external EEPROM)
 *   TF/microSD       : SPI2 on PB12-PB15
 *   Extension/GC433  : PA4=CE, PA5=MRST, PA6=I/O, PC6/PC7=USART6
 *
 * No PSRAM is fitted on this board; stm32_board_psram_bus() reports an
 * unavailable bus and the application falls back to the internal SRAM pool.
 */

#define STM32_BOARD_BOOT_MHZ 160u
#define STM32_BOARD_BASE_MHZ 100u

void stm32_board_init(void);
bool stm32_board_set_sysclk(uint32_t mhz);
uint32_t stm32_board_sysclk_mhz(void);
void stm32_board_delay_ms(uint32_t milliseconds);
void stm32_board_delay_us(uint32_t microseconds);
uint32_t stm32_board_millis(void);
void stm32_board_idle(void);

void stm32_board_lcd_bus(d991_lcd_bus_t *bus);
void stm32_board_keypad_bus(d991_keypad_bus_t *bus);
void stm32_board_eeprom(calculator_24cxx_t *eeprom);
void stm32_board_sd_bus(d991_sd_spi_bus_t *bus);
bool stm32_board_sd_reinit(void);
void stm32_board_sd_release(void);
void stm32_board_psram_bus(d991_psram_bus_t *bus);
void stm32_board_psram_release(void);
void stm32_board_extension_backend(d991_extension_backend_t *backend);
bool stm32_board_uart_configure(uint32_t baudrate);
bool stm32_board_uart_write(uint8_t value);
bool stm32_board_uart_read(uint8_t *value);
void stm32_board_uart_close(void);
void stm32_board_system_reset(void);

/* No peripheral power switch exists on this board; standby only stops MCU. */
void stm32_board_enter_standby(void);

#endif
