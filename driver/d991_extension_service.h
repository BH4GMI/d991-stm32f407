#ifndef D991_EXTENSION_SERVICE_H
#define D991_EXTENSION_SERVICE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    D991_EXTENSION_GPIO_PB3 = 0,
    D991_EXTENSION_GPIO_PB4,
    D991_EXTENSION_GPIO_PB5,
    D991_EXTENSION_GPIO_PB6,
    D991_EXTENSION_GPIO_PB7,
    D991_EXTENSION_GPIO_COUNT
} d991_extension_gpio_t;

typedef enum {
    D991_EXTENSION_GPIO_INPUT_FLOATING = 0,
    D991_EXTENSION_GPIO_INPUT_PULL_UP,
    D991_EXTENSION_GPIO_INPUT_PULL_DOWN,
    D991_EXTENSION_GPIO_OUTPUT_PP_LOW,
    D991_EXTENSION_GPIO_OUTPUT_PP_HIGH,
    D991_EXTENSION_GPIO_OUTPUT_OD_LOW,
    D991_EXTENSION_GPIO_OUTPUT_OD_RELEASED,
    D991_EXTENSION_GPIO_MODE_COUNT
} d991_extension_gpio_mode_t;

typedef enum {
    D991_EXTENSION_CLOCK_60_MHZ = 0,
    D991_EXTENSION_CLOCK_120_MHZ,
    D991_EXTENSION_CLOCK_240_MHZ,
    D991_EXTENSION_CLOCK_30_MHZ,
    D991_EXTENSION_CLOCK_15_MHZ,
    D991_EXTENSION_CLOCK_PROFILE_COUNT
} d991_extension_clock_profile_t;

typedef enum {
    D991_EXTENSION_SPI_MODE_0 = 0,
    D991_EXTENSION_SPI_MODE_1,
    D991_EXTENSION_SPI_MODE_2,
    D991_EXTENSION_SPI_MODE_3,
    D991_EXTENSION_SPI_MODE_COUNT
} d991_extension_spi_mode_t;

#define D991_EXTENSION_SPI_MIN_HZ 1000u
#define D991_EXTENSION_SPI_MAX_HZ 500000u
#define D991_EXTENSION_SPI_TRANSFER_MAX 256u
#define D991_EXTENSION_SPI_TRANSFER_BUDGET_US 25000u

typedef enum {
    D991_EXTENSION_OK = 0,
    D991_EXTENSION_ERROR_ARGUMENT,
    D991_EXTENSION_ERROR_STATE,
    D991_EXTENSION_ERROR_IO
} d991_extension_status_t;

typedef struct {
    void *context;
    bool (*gpio_configure)(void *context, d991_extension_gpio_t pin,
                           d991_extension_gpio_mode_t mode);
    bool (*gpio_write)(void *context, d991_extension_gpio_t pin, bool high);
    bool (*gpio_read)(void *context, d991_extension_gpio_t pin, bool *high);
    bool (*clock_profile_set)(void *context,
                              d991_extension_clock_profile_t profile);
    uint32_t (*core_clock_hz)(void *context);
    bool (*spi_configure)(void *context, d991_extension_gpio_t chip_select,
                          d991_extension_spi_mode_t mode, uint32_t frequency_hz);
    bool (*spi_transfer)(void *context, const uint8_t *transmit,
                         uint8_t *receive, size_t length);
    bool (*spi_close)(void *context);
} d991_extension_backend_t;

typedef struct {
    d991_extension_backend_t backend;
    d991_extension_gpio_mode_t gpio_mode[D991_EXTENSION_GPIO_COUNT];
    uint8_t claimed_mask;
    uint8_t faulted_mask;
    d991_extension_clock_profile_t clock_profile;
    d991_extension_gpio_t spi_chip_select;
    d991_extension_spi_mode_t spi_mode;
    uint32_t spi_frequency_hz;
    bool spi_active;
    bool spi_faulted;
    bool initialized;
} d991_extension_service_t;

d991_extension_status_t d991_extension_service_init(
    d991_extension_service_t *service,
    const d991_extension_backend_t *backend);
d991_extension_status_t d991_extension_service_reset(
    d991_extension_service_t *service);
d991_extension_status_t d991_extension_gpio_configure(
    d991_extension_service_t *service, d991_extension_gpio_t pin,
    d991_extension_gpio_mode_t mode);
d991_extension_status_t d991_extension_gpio_write(
    d991_extension_service_t *service, d991_extension_gpio_t pin, bool high);
d991_extension_status_t d991_extension_gpio_read(
    d991_extension_service_t *service, d991_extension_gpio_t pin, bool *high);
d991_extension_status_t d991_extension_clock_set(
    d991_extension_service_t *service,
    d991_extension_clock_profile_t profile);
uint32_t d991_extension_clock_profile_hz(
    d991_extension_clock_profile_t profile);
uint32_t d991_extension_clock_hz(const d991_extension_service_t *service);
d991_extension_status_t d991_extension_spi_configure(
    d991_extension_service_t *service, d991_extension_gpio_t chip_select,
    d991_extension_spi_mode_t mode, uint32_t frequency_hz);
d991_extension_status_t d991_extension_spi_transfer(
    d991_extension_service_t *service, const uint8_t *transmit,
    uint8_t *receive, size_t length);
d991_extension_status_t d991_extension_spi_close(d991_extension_service_t *service);

#ifdef __cplusplus
}
#endif

#endif
