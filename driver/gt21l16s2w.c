#include "gt21l16s2w.h"

#include <string.h>

#define GT21L16S2W_COMMAND_READ       0x03u
#define GT21L16S2W_COMMAND_FAST_READ  0x0bu
#define GT21L16S2W_COMMAND_SLEEP      0xb9u
#define GT21L16S2W_COMMAND_WAKE       0xabu
#define GT21L16S2W_COMMAND_DELAY_US   25u
#define GT21L16S2W_TRANSFER_CHUNK     32u

static const uint8_t signature[GT21L16S2W_SIGNATURE_SIZE] = {
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x0cu, 0x60u,
    0x0cu, 0x60u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u
};

static bool range_valid(uint32_t address, const uint8_t *data, size_t length)
{
    if (length == 0u) {
        return address <= GT21L16S2W_LAST_ADDRESS;
    }
    return data != NULL && address <= GT21L16S2W_LAST_ADDRESS &&
           length <= (size_t)(GT21L16S2W_LAST_ADDRESS - address + 1u);
}

static bool exchange_bytes(gt21l16s2w_t *device, const uint8_t *transmit,
                           uint8_t *receive, size_t length)
{
    return length == 0u || device->bus.exchange(device->bus.context, transmit,
                                                 receive, length);
}

static bool read_internal(gt21l16s2w_t *device, uint8_t command,
                          uint32_t address, uint8_t *data, size_t length)
{
    uint8_t header[5];
    uint8_t ignored[5];
    uint8_t dummy[GT21L16S2W_TRANSFER_CHUNK];
    size_t header_size = command == GT21L16S2W_COMMAND_FAST_READ ? 5u : 4u;
    size_t offset = 0u;
    bool success;

    if (device == NULL || !range_valid(address, data, length)) {
        return false;
    }
    if (length == 0u) {
        return true;
    }
    header[0] = command;
    header[1] = (uint8_t)(address >> 16u);
    header[2] = (uint8_t)(address >> 8u);
    header[3] = (uint8_t)address;
    header[4] = 0x00u;
    memset(dummy, 0x00, sizeof(dummy));

    device->bus.select(device->bus.context, true);
    success = exchange_bytes(device, header, ignored, header_size);
    while (success && offset < length) {
        size_t chunk = length - offset;
        if (chunk > sizeof(dummy)) {
            chunk = sizeof(dummy);
        }
        success = exchange_bytes(device, dummy, data + offset, chunk);
        offset += chunk;
    }
    device->bus.select(device->bus.context, false);
    return success;
}

static bool send_command(gt21l16s2w_t *device, uint8_t command)
{
    uint8_t ignored = 0u;
    bool success;
    if (device == NULL) {
        return false;
    }
    device->bus.select(device->bus.context, true);
    success = exchange_bytes(device, &command, &ignored, 1u);
    device->bus.select(device->bus.context, false);
    if (success) {
        device->bus.delay_us(device->bus.context, GT21L16S2W_COMMAND_DELAY_US);
    }
    return success;
}

bool gt21l16s2w_create(gt21l16s2w_t *device, const gt21l16s2w_bus_t *bus)
{
    if (device == NULL || bus == NULL || bus->exchange == NULL ||
        bus->select == NULL || bus->delay_us == NULL) {
        return false;
    }
    memset(device, 0, sizeof(*device));
    device->bus = *bus;
    device->bus.select(device->bus.context, false);
    return true;
}

bool gt21l16s2w_read(gt21l16s2w_t *device, uint32_t address,
                     uint8_t *data, size_t length)
{
    return read_internal(device, GT21L16S2W_COMMAND_READ, address, data, length);
}

bool gt21l16s2w_fast_read(gt21l16s2w_t *device, uint32_t address,
                          uint8_t *data, size_t length)
{
    return read_internal(device, GT21L16S2W_COMMAND_FAST_READ, address, data, length);
}

bool gt21l16s2w_probe(gt21l16s2w_t *device)
{
    uint8_t data[GT21L16S2W_SIGNATURE_SIZE];
    if (device == NULL) {
        return false;
    }
    device->present = gt21l16s2w_read(device, GT21L16S2W_SIGNATURE_ADDRESS,
                                      data, sizeof(data)) &&
                      memcmp(data, signature, sizeof(signature)) == 0;
    return device->present;
}

bool gt21l16s2w_sleep(gt21l16s2w_t *device)
{
    if (device == NULL || !device->present) {
        return false;
    }
    if (device->sleeping) {
        return true;
    }
    if (!send_command(device, GT21L16S2W_COMMAND_SLEEP)) {
        device->present = false;
        return false;
    }
    device->sleeping = true;
    return true;
}

bool gt21l16s2w_wake(gt21l16s2w_t *device)
{
    if (!send_command(device, GT21L16S2W_COMMAND_WAKE)) {
        if (device != NULL) {
            device->present = false;
        }
        return false;
    }
    device->sleeping = false;
    return true;
}

bool gt21l16s2w_is_present(const gt21l16s2w_t *device)
{
    return device != NULL && device->present;
}
