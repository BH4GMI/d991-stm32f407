#include "d991_extension_vm.h"

static d991_program_vm_status_t push(d991_program_vm_t *vm, int32_t value)
{
    if (vm->stack_count >= vm->stack_capacity) {
        return D991_VM_ERROR_STACK;
    }
    vm->stack[vm->stack_count++] = value;
    return D991_VM_OK;
}

static d991_program_vm_status_t service_result(d991_extension_status_t status)
{
    if (status == D991_EXTENSION_OK) return D991_VM_OK;
    if (status == D991_EXTENSION_ERROR_IO) return D991_VM_ERROR_IO;
    if (status == D991_EXTENSION_ERROR_STATE) return D991_VM_ERROR_PERMISSION;
    return D991_VM_ERROR_FORMAT;
}

bool d991_extension_vm_handles(uint8_t call)
{
    return (call >= D991_VM_SYSTEM_GPIO_CONFIGURE &&
            call <= D991_VM_SYSTEM_CLOCK_GET) ||
           (call >= D991_VM_SYSTEM_SPI_CONFIGURE &&
            call <= D991_VM_SYSTEM_SPI_CLOSE);
}

d991_program_vm_status_t d991_extension_vm_call(
    d991_extension_service_t *service, d991_program_vm_t *vm, uint8_t call)
{
    d991_extension_status_t status;
    int32_t first;
    int32_t second;
    bool high;
    if (service == NULL || vm == NULL || !d991_extension_vm_handles(call)) {
        return D991_VM_ERROR_ARGUMENT;
    }
    if (call == D991_VM_SYSTEM_CLOCK_GET) {
        return push(vm, (int32_t)d991_extension_clock_hz(service));
    }
    if (call == D991_VM_SYSTEM_SPI_CLOSE) {
        status = d991_extension_spi_close(service);
        return status == D991_EXTENSION_OK ? push(vm, 1) : service_result(status);
    }
    if (call == D991_VM_SYSTEM_SPI_TRANSFER) {
        int32_t transmit_address;
        int32_t receive_address;
        int32_t length;
        const uint8_t *transmit = NULL;
        uint8_t *receive = NULL;
        if (vm->stack_count < 3u) return D991_VM_ERROR_STACK;
        length = vm->stack[--vm->stack_count];
        receive_address = vm->stack[--vm->stack_count];
        transmit_address = vm->stack[--vm->stack_count];
        if (length <= 0 || length > (int32_t)D991_EXTENSION_SPI_TRANSFER_MAX) {
            return D991_VM_ERROR_FORMAT;
        }
        if (transmit_address >= 0) {
            if ((uint32_t)length > vm->ram_size ||
                (uint32_t)transmit_address > vm->ram_size - (uint32_t)length) {
                return D991_VM_ERROR_FORMAT;
            }
            transmit = vm->ram + transmit_address;
        }
        if (receive_address >= 0) {
            if ((uint32_t)length > vm->ram_size ||
                (uint32_t)receive_address > vm->ram_size - (uint32_t)length) {
                return D991_VM_ERROR_FORMAT;
            }
            receive = vm->ram + receive_address;
        }
        status = d991_extension_spi_transfer(service, transmit, receive,
                                              (size_t)length);
        return status == D991_EXTENSION_OK ? push(vm, length) : service_result(status);
    }
    if (call == D991_VM_SYSTEM_SPI_CONFIGURE) {
        int32_t pin;
        int32_t mode;
        int32_t frequency;
        if (vm->stack_count < 3u) return D991_VM_ERROR_STACK;
        frequency = vm->stack[--vm->stack_count];
        mode = vm->stack[--vm->stack_count];
        pin = vm->stack[--vm->stack_count];
        if (pin < 0 || pin >= D991_EXTENSION_GPIO_COUNT || mode < 0 ||
            mode >= D991_EXTENSION_SPI_MODE_COUNT || frequency < 0) {
            return D991_VM_ERROR_FORMAT;
        }
        status = d991_extension_spi_configure(
            service, (d991_extension_gpio_t)pin,
            (d991_extension_spi_mode_t)mode, (uint32_t)frequency);
        return status == D991_EXTENSION_OK ? push(vm, 1) : service_result(status);
    }
    if (vm->stack_count == 0u) return D991_VM_ERROR_STACK;
    first = vm->stack[--vm->stack_count];
    if (call == D991_VM_SYSTEM_GPIO_CONFIGURE ||
        call == D991_VM_SYSTEM_GPIO_WRITE) {
        if (vm->stack_count == 0u) return D991_VM_ERROR_STACK;
        second = vm->stack[--vm->stack_count];
        if (second < 0 || second >= D991_EXTENSION_GPIO_COUNT) {
            return D991_VM_ERROR_FORMAT;
        }
        if (call == D991_VM_SYSTEM_GPIO_CONFIGURE) {
            if (first < 0 || first >= D991_EXTENSION_GPIO_MODE_COUNT) {
                return D991_VM_ERROR_FORMAT;
            }
            status = d991_extension_gpio_configure(
                service, (d991_extension_gpio_t)second,
                (d991_extension_gpio_mode_t)first);
        } else {
            if (first != 0 && first != 1) return D991_VM_ERROR_FORMAT;
            status = d991_extension_gpio_write(
                service, (d991_extension_gpio_t)second, first != 0);
        }
        if (status != D991_EXTENSION_OK) return service_result(status);
        return push(vm, 1);
    }
    if (call == D991_VM_SYSTEM_GPIO_READ) {
        if (first < 0 || first >= D991_EXTENSION_GPIO_COUNT) {
            return D991_VM_ERROR_FORMAT;
        }
        status = d991_extension_gpio_read(
            service, (d991_extension_gpio_t)first, &high);
        if (status != D991_EXTENSION_OK) return service_result(status);
        return push(vm, high ? 1 : 0);
    }
    if (first < 0 || first >= D991_EXTENSION_CLOCK_PROFILE_COUNT) {
        return D991_VM_ERROR_FORMAT;
    }
    status = d991_extension_clock_set(
        service, (d991_extension_clock_profile_t)first);
    if (status != D991_EXTENSION_OK) return service_result(status);
    return push(vm, (int32_t)d991_extension_clock_hz(service));
}
