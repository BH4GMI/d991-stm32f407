#ifndef CALCULATOR_STORAGE_TF_H
#define CALCULATOR_STORAGE_TF_H

#include "calculator_storage_24cxx.h"

#include <stdint.h>

/*
 * TF-card-backed 24Cxx EEPROM emulation.
 *
 * The STM32 board has no EEPROM fitted. The calculator storage file lives at
 * `0:/Data/STORAGE.BIN` on the TF card and looks like a 32 KiB linear EEPROM.
 * A missing file reads back as zeros (blank EEPROM); the file is created on
 * the first write. This keeps the TF card Windows-manageable: `Program/`
 * holds extension .bin packages and `Data/` holds calculator-generated state.
 */

#define CALCULATOR_STORAGE_TF_CAPACITY 32768u
#define CALCULATOR_STORAGE_TF_PAGE_SIZE 64u
#define CALCULATOR_STORAGE_TF_DIRECTORY "0:/Data"
#define CALCULATOR_STORAGE_TF_PATH "0:/Data/STORAGE.BIN"

typedef struct {
    const char *path;
    uint16_t capacity_bytes;
    uint8_t page_size;
} calculator_storage_tf_t;

void calculator_storage_tf_make_24cxx(calculator_24cxx_t *eeprom,
                                      calculator_storage_tf_t *hardware);

#endif
