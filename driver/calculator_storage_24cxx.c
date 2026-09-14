#include "calculator_storage_24cxx.h"

static bool read_pages(void *context, uint32_t address, uint8_t *data, size_t length)
{
    calculator_24cxx_t *eeprom = context;
    if (eeprom == NULL || eeprom->read == NULL || address + length > eeprom->capacity_bytes) return false;
    /* Real I2C EEPROM sequential reads have no page boundary, and the
     * TF-backed backend pays a full file open per callback, so the read path
     * issues a single call for the whole request. The capacity guard above
     * keeps length within the uint16_t of the callback. Page constraints
     * remain a write-side concern (see write_pages). */
    if (length == 0u) return true;
    return eeprom->read(eeprom->context, (uint16_t)address, data, (uint16_t)length);
}

static bool write_pages(void *context, uint32_t address, const uint8_t *data, size_t length)
{
    calculator_24cxx_t *eeprom = context;
    if (eeprom == NULL || eeprom->write == NULL || eeprom->page_size == 0u ||
        address + length > eeprom->capacity_bytes) return false;
    while (length != 0u) {
        uint16_t page_remaining = (uint16_t)(eeprom->page_size - (address % eeprom->page_size));
        uint16_t chunk = length < page_remaining ? (uint16_t)length : page_remaining;
        if (!eeprom->write(eeprom->context, (uint16_t)address, data, chunk)) return false;
        if (eeprom->delay != NULL && eeprom->write_cycle_ms != 0u) {
            eeprom->delay(eeprom->context, eeprom->write_cycle_ms);
        }
        address += chunk; data += chunk; length -= chunk;
    }
    return true;
}

void calculator_24cxx_make_storage_backend(calc_storage_backend_t *backend,
                                           calculator_24cxx_t *eeprom)
{
    if (backend == NULL) return;
    backend->context = eeprom;
    backend->size = eeprom == NULL ? 0u : eeprom->capacity_bytes;
    backend->read = read_pages;
    backend->write = write_pages;
}
