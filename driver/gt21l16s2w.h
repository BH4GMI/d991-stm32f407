#ifndef GT21L16S2W_H
#define GT21L16S2W_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GT21L16S2W_LAST_ADDRESS      0x7ffffu
#define GT21L16S2W_SIGNATURE_ADDRESS 0x0000c0u
#define GT21L16S2W_SIGNATURE_SIZE    16u

typedef bool (*gt21l16s2w_exchange_fn)(void *context, const uint8_t *transmit,
                                       uint8_t *receive, size_t length);
typedef void (*gt21l16s2w_select_fn)(void *context, bool selected);
typedef void (*gt21l16s2w_delay_us_fn)(void *context, uint32_t microseconds);

typedef struct {
    void *context;
    gt21l16s2w_exchange_fn exchange;
    gt21l16s2w_select_fn select;
    gt21l16s2w_delay_us_fn delay_us;
} gt21l16s2w_bus_t;

typedef struct {
    gt21l16s2w_bus_t bus;
    bool present;
    bool sleeping;
} gt21l16s2w_t;

bool gt21l16s2w_create(gt21l16s2w_t *device, const gt21l16s2w_bus_t *bus);
bool gt21l16s2w_read(gt21l16s2w_t *device, uint32_t address,
                     uint8_t *data, size_t length);
bool gt21l16s2w_fast_read(gt21l16s2w_t *device, uint32_t address,
                          uint8_t *data, size_t length);
bool gt21l16s2w_probe(gt21l16s2w_t *device);
bool gt21l16s2w_sleep(gt21l16s2w_t *device);
bool gt21l16s2w_wake(gt21l16s2w_t *device);
bool gt21l16s2w_is_present(const gt21l16s2w_t *device);

#ifdef __cplusplus
}
#endif

#endif
