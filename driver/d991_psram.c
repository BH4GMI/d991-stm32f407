#include "d991_psram.h"

#include <string.h>

#define PSRAM_COMMAND_READ       0x03u
#define PSRAM_COMMAND_WRITE      0x02u
#define PSRAM_COMMAND_READ_ID    0x9fu
#define PSRAM_COMMAND_RESET_EN   0x66u
#define PSRAM_COMMAND_RESET      0x99u
#define PSRAM_ID_MANUFACTURER    0x0du
#define PSRAM_ID_KGD             0x5du

static bool transfer(d991_psram_t *psram, uint8_t transmit, uint8_t *receive)
{
    return psram->bus.transfer(psram->bus.context, transmit, receive);
}

static bool command(d991_psram_t *psram, uint8_t value)
{
    bool ok;
    psram->bus.select(psram->bus.context, true);
    ok = transfer(psram, value, NULL);
    psram->bus.select(psram->bus.context, false);
    return ok;
}

static bool range_valid(uint32_t address, size_t length)
{
    return length <= D991_PSRAM_CAPACITY && address <= D991_PSRAM_CAPACITY &&
           length <= D991_PSRAM_CAPACITY - address;
}

bool d991_psram_create(d991_psram_t *psram, const d991_psram_bus_t *bus)
{
    if (psram == NULL || bus == NULL || bus->transfer == NULL ||
        bus->select == NULL || bus->delay_us == NULL) return false;
    memset(psram, 0, sizeof(*psram));
    psram->bus = *bus;
    psram->state = D991_PSRAM_OFF;
    psram->bus.select(psram->bus.context, false);
    return true;
}

bool d991_psram_probe(d991_psram_t *psram)
{
    size_t index;
    bool all_zero = true;
    bool all_ff = true;
    if (psram == NULL || psram->bus.transfer == NULL) return false;
    psram->state = D991_PSRAM_PROBING;
    psram->bus.select(psram->bus.context, false);
    psram->bus.delay_us(psram->bus.context, 1000u);
    if (!command(psram, PSRAM_COMMAND_RESET_EN) ||
        !command(psram, PSRAM_COMMAND_RESET)) goto failed;
    psram->bus.delay_us(psram->bus.context, 1000u);
    psram->bus.select(psram->bus.context, true);
    if (!transfer(psram, PSRAM_COMMAND_READ_ID, NULL)) goto deselect_failed;
    for (index = 0u; index < sizeof(psram->id); ++index) {
        if (!transfer(psram, 0xffu, &psram->id[index])) goto deselect_failed;
        if (psram->id[index] != 0u) all_zero = false;
        if (psram->id[index] != 0xffu) all_ff = false;
    }
    psram->bus.select(psram->bus.context, false);
    if (all_zero || all_ff || psram->id[0] != PSRAM_ID_MANUFACTURER ||
        psram->id[1] != PSRAM_ID_KGD) goto failed;
    psram->state = D991_PSRAM_READY;
    return true;

deselect_failed:
    psram->bus.select(psram->bus.context, false);
failed:
    psram->state = D991_PSRAM_FAILED;
    return false;
}

bool d991_psram_self_test(d991_psram_t *psram)
{
    uint8_t original[32];
    uint8_t pattern[32];
    uint8_t verify[32];
    size_t index;
    const uint32_t address = D991_PSRAM_CAPACITY - sizeof(original);
    if (!d991_psram_ready(psram) ||
        !d991_psram_read(psram, address, original, sizeof(original))) return false;
    for (index = 0u; index < sizeof(pattern); ++index) {
        pattern[index] = (uint8_t)(0x5au ^ (uint8_t)(index * 29u));
    }
    if (!d991_psram_write(psram, address, pattern, sizeof(pattern)) ||
        !d991_psram_read(psram, address, verify, sizeof(verify))) return false;
    if (!d991_psram_write(psram, address, original, sizeof(original)) ||
        memcmp(pattern, verify, sizeof(pattern)) != 0) {
        psram->state = D991_PSRAM_FAILED;
        return false;
    }
    return true;
}

static bool begin_addressed(d991_psram_t *psram, uint8_t opcode,
                            uint32_t address)
{
    return transfer(psram, opcode, NULL) &&
           transfer(psram, (uint8_t)(address >> 16u), NULL) &&
           transfer(psram, (uint8_t)(address >> 8u), NULL) &&
           transfer(psram, (uint8_t)address, NULL);
}

bool d991_psram_read(d991_psram_t *psram, uint32_t address,
                     uint8_t *data, size_t length)
{
    size_t index;
    if (psram == NULL || (length != 0u && data == NULL) ||
        psram->state != D991_PSRAM_READY || !range_valid(address, length)) {
        return false;
    }
    if (length == 0u) return true;
    while (length != 0u) {
        size_t chunk = D991_PSRAM_PAGE_SIZE -
                       (address % D991_PSRAM_PAGE_SIZE);
        if (chunk > length) chunk = length;
        psram->bus.select(psram->bus.context, true);
        if (!begin_addressed(psram, PSRAM_COMMAND_READ, address)) goto failed;
        for (index = 0u; index < chunk; ++index) {
            if (!transfer(psram, 0xffu, &data[index])) goto failed;
        }
        psram->bus.select(psram->bus.context, false);
        data += chunk;
        address += (uint32_t)chunk;
        length -= chunk;
    }
    return true;
failed:
    psram->bus.select(psram->bus.context, false);
    psram->state = D991_PSRAM_FAILED;
    return false;
}

bool d991_psram_write(d991_psram_t *psram, uint32_t address,
                      const uint8_t *data, size_t length)
{
    size_t index;
    if (psram == NULL || (length != 0u && data == NULL) ||
        psram->state != D991_PSRAM_READY || !range_valid(address, length)) {
        return false;
    }
    if (length == 0u) return true;
    while (length != 0u) {
        size_t chunk = D991_PSRAM_PAGE_SIZE -
                       (address % D991_PSRAM_PAGE_SIZE);
        if (chunk > length) chunk = length;
        psram->bus.select(psram->bus.context, true);
        if (!begin_addressed(psram, PSRAM_COMMAND_WRITE, address)) goto failed;
        for (index = 0u; index < chunk; ++index) {
            if (!transfer(psram, data[index], NULL)) goto failed;
        }
        psram->bus.select(psram->bus.context, false);
        data += chunk;
        address += (uint32_t)chunk;
        length -= chunk;
    }
    return true;
failed:
    psram->bus.select(psram->bus.context, false);
    psram->state = D991_PSRAM_FAILED;
    return false;
}

void d991_psram_quiesce(d991_psram_t *psram)
{
    if (psram == NULL) return;
    psram->state = D991_PSRAM_QUIESCING;
    psram->bus.select(psram->bus.context, false);
    psram->state = D991_PSRAM_OFF;
}

bool d991_psram_ready(const d991_psram_t *psram)
{
    return psram != NULL && psram->state == D991_PSRAM_READY;
}
