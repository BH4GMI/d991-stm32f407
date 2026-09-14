#ifndef D991_SD_SPI_H
#define D991_SD_SPI_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    D991_SD_OK = 0,
    D991_SD_ERROR_ARGUMENT,
    D991_SD_ERROR_NO_CARD,
    D991_SD_ERROR_IO,
    D991_SD_ERROR_TIMEOUT,
    D991_SD_ERROR_PROTOCOL
} d991_sd_status_t;

typedef struct {
    void *context;
    bool (*transfer)(void *context, uint8_t transmit, uint8_t *receive);
    bool (*transfer_bulk)(void *context, const uint8_t *transmit,
                          uint8_t *receive, uint16_t length);
    void (*select)(void *context, bool selected);
    void (*set_low_speed)(void *context, bool low_speed);
    uint32_t (*millis)(void *context);
    bool (*present)(void *context);
} d991_sd_spi_bus_t;

typedef struct {
    d991_sd_spi_bus_t bus;
    bool initialized;
    bool block_addressing;
    /* Set when a card rejects CMD18 at the command stage; multi-sector
     * reads then skip straight to the CMD17 fallback. Lives in the struct's
     * existing alignment padding (size unchanged). */
    bool cmd18_unusable;
    uint32_t sector_count;
} d991_sd_spi_t;

bool d991_sd_spi_init(d991_sd_spi_t *sd, const d991_sd_spi_bus_t *bus);
bool d991_sd_spi_present(const d991_sd_spi_t *sd);
d991_sd_status_t d991_sd_spi_mount(d991_sd_spi_t *sd);
void d991_sd_spi_unmount(d991_sd_spi_t *sd);
d991_sd_status_t d991_sd_spi_read(d991_sd_spi_t *sd, uint32_t sector,
                                  uint8_t *data, uint32_t count);
d991_sd_status_t d991_sd_spi_write(d991_sd_spi_t *sd, uint32_t sector,
                                   const uint8_t *data, uint32_t count);
uint32_t d991_sd_spi_sector_count(const d991_sd_spi_t *sd);
const char *d991_sd_spi_status_text(d991_sd_status_t status);

#endif
