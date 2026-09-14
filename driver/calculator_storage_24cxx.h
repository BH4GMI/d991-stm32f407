#ifndef CALCULATOR_STORAGE_24CXX_H
#define CALCULATOR_STORAGE_24CXX_H

#include "calculator_storage.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef bool (*calculator_24cxx_read_fn)(void *context, uint16_t address,
                                         uint8_t *data, uint16_t length);
typedef bool (*calculator_24cxx_write_fn)(void *context, uint16_t address,
                                          const uint8_t *data, uint16_t length);
typedef void (*calculator_24cxx_delay_fn)(void *context, uint32_t milliseconds);

typedef struct {
    void *context;
    uint16_t capacity_bytes;
    uint8_t page_size;
    uint8_t write_cycle_ms;
    calculator_24cxx_read_fn read;
    calculator_24cxx_write_fn write;
    calculator_24cxx_delay_fn delay;
} calculator_24cxx_t;

void calculator_24cxx_make_storage_backend(calc_storage_backend_t *backend,
                                           calculator_24cxx_t *eeprom);

#ifdef __cplusplus
}
#endif

#endif
