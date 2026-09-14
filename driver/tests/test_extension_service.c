#include "d991_extension_service.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    bool level[D991_EXTENSION_GPIO_COUNT];
    d991_extension_clock_profile_t clock;
    bool spi_open;
} fake_t;

static bool configure(void *context, d991_extension_gpio_t pin,
                      d991_extension_gpio_mode_t mode)
{
    (void)context;
    return pin < D991_EXTENSION_GPIO_COUNT &&
           mode < D991_EXTENSION_GPIO_MODE_COUNT;
}

static bool write_pin(void *context, d991_extension_gpio_t pin, bool high)
{
    fake_t *fake = context;
    if (fake == NULL || pin >= D991_EXTENSION_GPIO_COUNT) return false;
    fake->level[pin] = high;
    return true;
}

static bool read_pin(void *context, d991_extension_gpio_t pin, bool *high)
{
    fake_t *fake = context;
    if (fake == NULL || high == NULL || pin >= D991_EXTENSION_GPIO_COUNT) {
        return false;
    }
    *high = fake->level[pin];
    return true;
}

static bool set_clock(void *context, d991_extension_clock_profile_t profile)
{
    fake_t *fake = context;
    if (fake == NULL || profile >= D991_EXTENSION_CLOCK_PROFILE_COUNT) {
        return false;
    }
    fake->clock = profile;
    return true;
}

static uint32_t clock_hz(void *context)
{
    fake_t *fake = context;
    return fake == NULL ? 0u : d991_extension_clock_profile_hz(fake->clock);
}

static bool spi_configure(void *context, d991_extension_gpio_t chip_select,
                          d991_extension_spi_mode_t mode, uint32_t frequency)
{
    fake_t *fake = context;
    if (fake == NULL || chip_select >= D991_EXTENSION_GPIO_COUNT ||
        mode >= D991_EXTENSION_SPI_MODE_COUNT ||
        frequency < D991_EXTENSION_SPI_MIN_HZ ||
        frequency > D991_EXTENSION_SPI_MAX_HZ) return false;
    fake->spi_open = true;
    return true;
}

static bool spi_transfer(void *context, const uint8_t *transmit,
                         uint8_t *receive, size_t length)
{
    fake_t *fake = context;
    if (fake == NULL || !fake->spi_open || transmit == NULL || receive == NULL) {
        return false;
    }
    memcpy(receive, transmit, length);
    return true;
}

static bool spi_close(void *context)
{
    fake_t *fake = context;
    if (fake == NULL) return false;
    fake->spi_open = false;
    return true;
}

int main(void)
{
    fake_t fake = {0};
    d991_extension_service_t service;
    d991_extension_backend_t backend = {
        .context = &fake,
        .gpio_configure = configure,
        .gpio_write = write_pin,
        .gpio_read = read_pin,
        .clock_profile_set = set_clock,
        .core_clock_hz = clock_hz,
        .spi_configure = spi_configure,
        .spi_transfer = spi_transfer,
        .spi_close = spi_close
    };
    const uint8_t tx[2] = {0x12u, 0x34u};
    uint8_t rx[2] = {0u};
    bool high = false;

    assert(d991_extension_service_init(&service, &backend) ==
           D991_EXTENSION_OK);
    assert(d991_extension_gpio_configure(
               &service, D991_EXTENSION_GPIO_PB3,
               D991_EXTENSION_GPIO_OUTPUT_PP_HIGH) == D991_EXTENSION_OK);
    assert(d991_extension_gpio_write(&service, D991_EXTENSION_GPIO_PB3, true) ==
           D991_EXTENSION_OK);
    assert(d991_extension_gpio_read(&service, D991_EXTENSION_GPIO_PB3, &high) ==
           D991_EXTENSION_OK && high);
    assert(d991_extension_clock_set(&service, D991_EXTENSION_CLOCK_120_MHZ) ==
           D991_EXTENSION_OK);
    assert(d991_extension_clock_hz(&service) == 120000000u);
    assert(d991_extension_spi_configure(
               &service, D991_EXTENSION_GPIO_PB6, D991_EXTENSION_SPI_MODE_0,
               100000u) == D991_EXTENSION_OK);
    assert(d991_extension_spi_transfer(&service, tx, rx, sizeof(tx)) ==
           D991_EXTENSION_OK);
    assert(memcmp(tx, rx, sizeof(tx)) == 0);
    assert(d991_extension_spi_close(&service) == D991_EXTENSION_OK);
    puts("extension service tests passed");
    return 0;
}
