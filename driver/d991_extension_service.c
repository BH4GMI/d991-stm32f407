#include "d991_extension_service.h"

#include <string.h>

static bool valid_service(const d991_extension_service_t *service)
{
    return service != NULL && service->initialized;
}

static bool output_mode(d991_extension_gpio_mode_t mode)
{
    return mode >= D991_EXTENSION_GPIO_OUTPUT_PP_LOW &&
           mode <= D991_EXTENSION_GPIO_OUTPUT_OD_RELEASED;
}

static uint8_t pin_mask(d991_extension_gpio_t pin)
{
    return (uint8_t)(1u << (uint8_t)pin);
}

static uint8_t spi_pin_mask(d991_extension_gpio_t chip_select)
{
    return (uint8_t)(pin_mask(D991_EXTENSION_GPIO_PB3) |
                     pin_mask(D991_EXTENSION_GPIO_PB4) |
                     pin_mask(D991_EXTENSION_GPIO_PB5) |
                     pin_mask(chip_select));
}

static bool set_gpio_floating(d991_extension_service_t *service,
                              d991_extension_gpio_t pin)
{
    uint8_t mask = pin_mask(pin);
    if (!service->backend.gpio_configure(
            service->backend.context, pin,
            D991_EXTENSION_GPIO_INPUT_FLOATING)) {
        service->claimed_mask |= mask;
        service->faulted_mask |= mask;
        return false;
    }
    service->claimed_mask &= (uint8_t)~mask;
    service->faulted_mask &= (uint8_t)~mask;
    service->gpio_mode[pin] = D991_EXTENSION_GPIO_INPUT_FLOATING;
    return true;
}

static bool release_gpio_claims(d991_extension_service_t *service)
{
    uint8_t pin;
    uint8_t pending = (uint8_t)(service->claimed_mask | service->faulted_mask);
    bool ok = true;
    for (pin = 0u; pin < D991_EXTENSION_GPIO_COUNT; ++pin) {
        if ((pending & (uint8_t)(1u << pin)) != 0u &&
            !set_gpio_floating(service, (d991_extension_gpio_t)pin)) ok = false;
    }
    return ok;
}

static void clear_spi_state(d991_extension_service_t *service)
{
    service->spi_active = false;
    service->spi_faulted = false;
    service->spi_chip_select = D991_EXTENSION_GPIO_PB6;
    service->spi_mode = D991_EXTENSION_SPI_MODE_0;
    service->spi_frequency_hz = 0u;
}

d991_extension_status_t d991_extension_service_init(
    d991_extension_service_t *service,
    const d991_extension_backend_t *backend)
{
    if (service == NULL || backend == NULL || backend->gpio_configure == NULL ||
        backend->gpio_write == NULL || backend->gpio_read == NULL ||
        backend->clock_profile_set == NULL || backend->core_clock_hz == NULL ||
        backend->spi_configure == NULL || backend->spi_transfer == NULL ||
        backend->spi_close == NULL) {
        return D991_EXTENSION_ERROR_ARGUMENT;
    }
    memset(service, 0, sizeof(*service));
    service->backend = *backend;
    service->clock_profile = D991_EXTENSION_CLOCK_30_MHZ;
    service->spi_chip_select = D991_EXTENSION_GPIO_PB6;
    service->initialized = true;
    {
        d991_extension_status_t status = d991_extension_service_reset(service);
        if (status != D991_EXTENSION_OK) service->initialized = false;
        return status;
    }
}

d991_extension_status_t d991_extension_service_reset(
    d991_extension_service_t *service)
{
    uint8_t pin;
    bool ok = true;
    bool spi_ok = true;
    if (!valid_service(service)) return D991_EXTENSION_ERROR_ARGUMENT;
    if (service->spi_active || service->spi_faulted) {
        spi_ok = d991_extension_spi_close(service) == D991_EXTENSION_OK;
        if (!spi_ok) ok = false;
    }
    for (pin = 0u; pin < D991_EXTENSION_GPIO_COUNT; ++pin) {
        if (!set_gpio_floating(service, (d991_extension_gpio_t)pin)) ok = false;
    }
    if (spi_ok) {
        if (!service->backend.clock_profile_set(
                service->backend.context, D991_EXTENSION_CLOCK_30_MHZ)) {
            ok = false;
        } else {
            service->clock_profile = D991_EXTENSION_CLOCK_30_MHZ;
        }
    }
    return ok ? D991_EXTENSION_OK : D991_EXTENSION_ERROR_IO;
}

d991_extension_status_t d991_extension_gpio_configure(
    d991_extension_service_t *service, d991_extension_gpio_t pin,
    d991_extension_gpio_mode_t mode)
{
    if (!valid_service(service) || pin >= D991_EXTENSION_GPIO_COUNT ||
        mode >= D991_EXTENSION_GPIO_MODE_COUNT) {
        return D991_EXTENSION_ERROR_ARGUMENT;
    }
    if ((service->spi_active || service->spi_faulted) &&
        d991_extension_spi_close(service) != D991_EXTENSION_OK) {
        return D991_EXTENSION_ERROR_IO;
    }
    if (!service->backend.gpio_configure(service->backend.context, pin, mode)) {
        service->claimed_mask |= pin_mask(pin);
        service->faulted_mask |= pin_mask(pin);
        return D991_EXTENSION_ERROR_IO;
    }
    service->gpio_mode[pin] = mode;
    service->faulted_mask &= (uint8_t)~pin_mask(pin);
    if (mode == D991_EXTENSION_GPIO_INPUT_FLOATING) {
        service->claimed_mask &= (uint8_t)~pin_mask(pin);
    } else {
        service->claimed_mask |= pin_mask(pin);
    }
    return D991_EXTENSION_OK;
}

d991_extension_status_t d991_extension_gpio_write(
    d991_extension_service_t *service, d991_extension_gpio_t pin, bool high)
{
    if (!valid_service(service) || pin >= D991_EXTENSION_GPIO_COUNT) {
        return D991_EXTENSION_ERROR_ARGUMENT;
    }
    if ((service->faulted_mask & pin_mask(pin)) != 0u) {
        return D991_EXTENSION_ERROR_IO;
    }
    if ((service->claimed_mask & pin_mask(pin)) == 0u ||
        !output_mode(service->gpio_mode[pin])) {
        return D991_EXTENSION_ERROR_STATE;
    }
    return service->backend.gpio_write(service->backend.context, pin, high) ?
           D991_EXTENSION_OK : D991_EXTENSION_ERROR_IO;
}

d991_extension_status_t d991_extension_gpio_read(
    d991_extension_service_t *service, d991_extension_gpio_t pin, bool *high)
{
    if (!valid_service(service) || pin >= D991_EXTENSION_GPIO_COUNT ||
        high == NULL) {
        return D991_EXTENSION_ERROR_ARGUMENT;
    }
    if ((service->faulted_mask & pin_mask(pin)) != 0u) {
        return D991_EXTENSION_ERROR_IO;
    }
    if ((service->claimed_mask & pin_mask(pin)) == 0u) {
        return D991_EXTENSION_ERROR_STATE;
    }
    return service->backend.gpio_read(service->backend.context, pin, high) ?
           D991_EXTENSION_OK : D991_EXTENSION_ERROR_IO;
}

d991_extension_status_t d991_extension_clock_set(
    d991_extension_service_t *service,
    d991_extension_clock_profile_t profile)
{
    if (!valid_service(service) ||
        d991_extension_clock_profile_hz(profile) == 0u) {
        return D991_EXTENSION_ERROR_ARGUMENT;
    }
    if ((service->spi_active || service->spi_faulted) &&
        d991_extension_spi_close(service) != D991_EXTENSION_OK) {
        return D991_EXTENSION_ERROR_IO;
    }
    if (!service->backend.clock_profile_set(service->backend.context, profile)) {
        return D991_EXTENSION_ERROR_IO;
    }
    service->clock_profile = profile;
    return D991_EXTENSION_OK;
}

uint32_t d991_extension_clock_profile_hz(
    d991_extension_clock_profile_t profile)
{
    static const uint32_t frequencies[D991_EXTENSION_CLOCK_PROFILE_COUNT] = {
        60000000u, 120000000u, 240000000u, 30000000u, 15000000u
    };
    if ((unsigned)profile >= D991_EXTENSION_CLOCK_PROFILE_COUNT) return 0u;
    return frequencies[profile];
}

uint32_t d991_extension_clock_hz(const d991_extension_service_t *service)
{
    if (!valid_service(service)) return 0u;
    return service->backend.core_clock_hz(service->backend.context);
}

d991_extension_status_t d991_extension_spi_configure(
    d991_extension_service_t *service, d991_extension_gpio_t chip_select,
    d991_extension_spi_mode_t mode, uint32_t frequency_hz)
{
    uint8_t mask;
    if (!valid_service(service) ||
        (chip_select != D991_EXTENSION_GPIO_PB6 &&
         chip_select != D991_EXTENSION_GPIO_PB7) ||
        mode >= D991_EXTENSION_SPI_MODE_COUNT ||
        frequency_hz < D991_EXTENSION_SPI_MIN_HZ ||
        frequency_hz > D991_EXTENSION_SPI_MAX_HZ) {
        return D991_EXTENSION_ERROR_ARGUMENT;
    }
    if ((service->spi_active || service->spi_faulted) &&
        d991_extension_spi_close(service) != D991_EXTENSION_OK) {
        return D991_EXTENSION_ERROR_IO;
    }
    if (!release_gpio_claims(service)) return D991_EXTENSION_ERROR_IO;
    if (!service->backend.spi_configure(service->backend.context, chip_select,
                                         mode, frequency_hz)) {
        uint8_t recovery_mask = spi_pin_mask(chip_select);
        uint8_t pin;
        bool closed = service->backend.spi_close(service->backend.context);
        service->spi_chip_select = chip_select;
        service->spi_mode = mode;
        service->spi_frequency_hz = frequency_hz;
        service->spi_active = !closed;
        service->spi_faulted = !closed;
        for (pin = 0u; pin < D991_EXTENSION_GPIO_COUNT; ++pin) {
            if ((recovery_mask & (uint8_t)(1u << pin)) != 0u) {
                (void)set_gpio_floating(service, (d991_extension_gpio_t)pin);
            }
        }
        return D991_EXTENSION_ERROR_IO;
    }
    mask = spi_pin_mask(chip_select);
    service->claimed_mask = mask;
    service->faulted_mask &= (uint8_t)~mask;
    service->gpio_mode[D991_EXTENSION_GPIO_PB3] =
        D991_EXTENSION_GPIO_OUTPUT_PP_LOW;
    service->gpio_mode[D991_EXTENSION_GPIO_PB4] =
        D991_EXTENSION_GPIO_INPUT_FLOATING;
    service->gpio_mode[D991_EXTENSION_GPIO_PB5] =
        D991_EXTENSION_GPIO_OUTPUT_PP_LOW;
    service->gpio_mode[chip_select] = D991_EXTENSION_GPIO_OUTPUT_PP_HIGH;
    service->spi_chip_select = chip_select;
    service->spi_mode = mode;
    service->spi_frequency_hz = frequency_hz;
    service->spi_active = true;
    service->spi_faulted = false;
    return D991_EXTENSION_OK;
}

d991_extension_status_t d991_extension_spi_transfer(
    d991_extension_service_t *service, const uint8_t *transmit,
    uint8_t *receive, size_t length)
{
    if (!valid_service(service) || !service->spi_active) {
        return D991_EXTENSION_ERROR_STATE;
    }
    if (service->spi_faulted ||
        (service->faulted_mask & spi_pin_mask(service->spi_chip_select)) != 0u) {
        return D991_EXTENSION_ERROR_IO;
    }
    if (length == 0u || length > D991_EXTENSION_SPI_TRANSFER_MAX ||
        (uint64_t)length * 8u * 1000000u >
            (uint64_t)service->spi_frequency_hz *
                D991_EXTENSION_SPI_TRANSFER_BUDGET_US ||
        (transmit == NULL && receive == NULL)) {
        return D991_EXTENSION_ERROR_ARGUMENT;
    }
    return service->backend.spi_transfer(service->backend.context, transmit,
                                          receive, length) ?
           D991_EXTENSION_OK : D991_EXTENSION_ERROR_IO;
}

d991_extension_status_t d991_extension_spi_close(d991_extension_service_t *service)
{
    uint8_t mask;
    if (!valid_service(service)) return D991_EXTENSION_ERROR_ARGUMENT;
    if (!service->spi_active && !service->spi_faulted) return D991_EXTENSION_OK;
    mask = spi_pin_mask(service->spi_chip_select);
    if (!service->backend.spi_close(service->backend.context)) {
        service->claimed_mask |= mask;
        service->faulted_mask |= mask;
        service->spi_active = true;
        service->spi_faulted = true;
        return D991_EXTENSION_ERROR_IO;
    }
    service->claimed_mask &= (uint8_t)~mask;
    service->faulted_mask &= (uint8_t)~mask;
    service->gpio_mode[D991_EXTENSION_GPIO_PB3] =
        D991_EXTENSION_GPIO_INPUT_FLOATING;
    service->gpio_mode[D991_EXTENSION_GPIO_PB4] =
        D991_EXTENSION_GPIO_INPUT_FLOATING;
    service->gpio_mode[D991_EXTENSION_GPIO_PB5] =
        D991_EXTENSION_GPIO_INPUT_FLOATING;
    service->gpio_mode[service->spi_chip_select] =
        D991_EXTENSION_GPIO_INPUT_FLOATING;
    clear_spi_state(service);
    return D991_EXTENSION_OK;
}
