#ifndef D991_PSRAM_H
#define D991_PSRAM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define D991_PSRAM_CAPACITY (8u * 1024u * 1024u)
#define D991_PSRAM_PAGE_SIZE 1024u

typedef struct {
    void *context;
    bool (*transfer)(void *context, uint8_t transmit, uint8_t *receive);
    void (*select)(void *context, bool selected);
    void (*delay_us)(void *context, uint32_t microseconds);
} d991_psram_bus_t;

typedef enum {
    D991_PSRAM_OFF = 0,
    D991_PSRAM_PROBING,
    D991_PSRAM_READY,
    D991_PSRAM_FAILED,
    D991_PSRAM_QUIESCING
} d991_psram_state_t;

typedef struct {
    d991_psram_bus_t bus;
    d991_psram_state_t state;
    uint8_t id[8];
} d991_psram_t;

bool d991_psram_create(d991_psram_t *psram, const d991_psram_bus_t *bus);
bool d991_psram_probe(d991_psram_t *psram);
bool d991_psram_self_test(d991_psram_t *psram);
bool d991_psram_read(d991_psram_t *psram, uint32_t address,
                     uint8_t *data, size_t length);
bool d991_psram_write(d991_psram_t *psram, uint32_t address,
                      const uint8_t *data, size_t length);
void d991_psram_quiesce(d991_psram_t *psram);
bool d991_psram_ready(const d991_psram_t *psram);

#endif
