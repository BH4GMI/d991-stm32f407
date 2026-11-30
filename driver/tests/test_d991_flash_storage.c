#include "../d991_flash_storage.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint8_t sector[2][D991_FLASH_STORAGE_SECTOR_SIZE];
    bool fail_next_program;
    uint8_t unreadable_sectors;
    uint32_t erase_count[2];
    uint32_t program_count;
} flash_mock_t;

static bool mock_read(void *context, uint32_t address, uint8_t *data,
                      size_t length)
{
    flash_mock_t *mock = context;
    uint32_t offset;
    unsigned sector;
    if (address < 0x08004000u || address + length > 0x0800c000u) return false;
    offset = address - 0x08004000u;
    sector = offset / D991_FLASH_STORAGE_SECTOR_SIZE;
    offset %= D991_FLASH_STORAGE_SECTOR_SIZE;
    if (sector >= 2u || offset + length > D991_FLASH_STORAGE_SECTOR_SIZE) return false;
    if ((mock->unreadable_sectors & (1u << sector)) != 0u) return false;
    memcpy(data, &mock->sector[sector][offset], length);
    return true;
}

static bool mock_erase(void *context, uint8_t slot)
{
    flash_mock_t *mock = context;
    if (slot >= 2u) return false;
    memset(mock->sector[slot], 0xff, sizeof(mock->sector[slot]));
    ++mock->erase_count[slot];
    return true;
}

static bool mock_program(void *context, uint32_t address,
                         const uint8_t *data, size_t length)
{
    flash_mock_t *mock = context;
    uint32_t offset;
    unsigned sector;
    ++mock->program_count;
    if (mock->fail_next_program) {
        mock->fail_next_program = false;
        size_t partial = (length / 2u) & ~(size_t)3u;
        uint32_t partial_offset = address - 0x08004000u;
        unsigned partial_sector = partial_offset / D991_FLASH_STORAGE_SECTOR_SIZE;
        partial_offset %= D991_FLASH_STORAGE_SECTOR_SIZE;
        if (address >= 0x08004000u && address + partial <= 0x0800c000u &&
            partial_sector < 2u &&
            partial_offset + partial <= D991_FLASH_STORAGE_SECTOR_SIZE) {
            for (size_t index = 0u; index < partial; ++index)
                mock->sector[partial_sector][partial_offset + index] &= data[index];
        }
        return false;
    }
    if (address < 0x08004000u || address + length > 0x0800c000u ||
        address % 4u != 0u || length % 4u != 0u) return false;
    offset = address - 0x08004000u;
    sector = offset / D991_FLASH_STORAGE_SECTOR_SIZE;
    offset %= D991_FLASH_STORAGE_SECTOR_SIZE;
    if (sector >= 2u || offset + length > D991_FLASH_STORAGE_SECTOR_SIZE) return false;
    for (size_t index = 0u; index < length; ++index) {
        uint8_t previous = mock->sector[sector][offset + index];
        if ((uint8_t)(previous | data[index]) != previous) return false;
        mock->sector[sector][offset + index] = data[index];
    }
    return true;
}

static void *scratch_alloc(void *context, size_t size)
{
    (void)context;
    return malloc(size);
}

static void scratch_free(void *context, void *memory, size_t size)
{
    (void)context;
    (void)size;
    free(memory);
}

static uint32_t find_snapshot_record(const flash_mock_t *mock,
                                     uint32_t generation)
{
    static const uint8_t main_magic[4] = {0x31u, 0x39u, 0x39u, 0x44u};
    for (uint32_t sector = 0u; sector < 2u; ++sector) {
        for (uint32_t snapshot = 0u; snapshot <
             D991_FLASH_STORAGE_SNAPSHOTS_PER_SECTOR; ++snapshot) {
            uint32_t base = sector * D991_FLASH_STORAGE_SECTOR_SIZE +
                snapshot * D991_FLASH_STORAGE_SNAPSHOT_SIZE +
                D991_FLASH_STORAGE_MAIN_OFFSET;
            const uint8_t *record = (const uint8_t *)mock->sector + base;
            uint32_t found_generation = (uint32_t)record[8] |
                ((uint32_t)record[9] << 8u) |
                ((uint32_t)record[10] << 16u) |
                ((uint32_t)record[11] << 24u);
            if (memcmp(record, main_magic, sizeof(main_magic)) == 0 &&
                found_generation == generation) return base;
        }
    }
    return UINT32_MAX;
}

static void make_v8_record(uint8_t *record)
{
    size_t length = (size_t)record[6] | ((size_t)record[7] << 8u);
    assert(length >= CALC_STORAGE_CLOCK_SETTINGS_BYTES);
    length -= CALC_STORAGE_CLOCK_SETTINGS_BYTES;
    record[4] = CALC_STORAGE_CONTRAST_FORMAT_VERSION;
    record[6] = (uint8_t)length;
    record[7] = (uint8_t)(length >> 8u);
    uint32_t crc = UINT32_MAX;
    for (size_t offset = 0; offset < length; ++offset) {
        crc ^= record[CALC_STORAGE_HEADER_SIZE + offset];
        for (unsigned bit = 0; bit < 8u; ++bit)
            crc = (crc >> 1u) ^ ((crc & 1u) != 0u ? 0xedb88320u : 0u);
    }
    for (unsigned byte = 0; byte < 4u; ++byte)
        record[12u + byte] = (uint8_t)(~crc >> (8u * byte));
}

int main(void)
{
    flash_mock_t physical;
    d991_flash_storage_t flash_storage;
    d991_flash_storage_ops_t flash_ops;
    calc_storage_backend_t backend;
    calc_storage_allocator_t allocator;
    calculator_storage_t storage;
    calculator_engine_t source;
    calculator_engine_t loaded;
    calc_storage_info_t info;
    char functions[2][CALC_STORAGE_FUNCTION_CAPACITY] = {{0}};
    char loaded_functions[2][CALC_STORAGE_FUNCTION_CAPACITY] = {{0}};
    calc_decimal_t vector_values[3];
    calc_decimal_t vector_value;
    calc_decimal_t committed_vector_value;
    memset(&physical, 0xff, sizeof(physical));
    physical.fail_next_program = false;
    physical.unreadable_sectors = 0u;
    physical.erase_count[0] = 0u;
    physical.erase_count[1] = 0u;
    physical.program_count = 0u;
    flash_ops.context = &physical;
    flash_ops.read = mock_read;
    flash_ops.erase_slot = mock_erase;
    flash_ops.program = mock_program;
    allocator.context = NULL;
    allocator.allocate = scratch_alloc;
    allocator.release = scratch_free;
    assert(d991_flash_storage_init(&flash_storage, &flash_ops, NULL, &backend));
    calculator_storage_init(&storage, &backend, &allocator);

    calculator_engine_init(&source);
    source.variable[0] = 11.0;
    source.display_settings.contrast = 21u;
    source.extra_variable[0] = 1.25;
    source.extra_variable[1] = -2.5;
    source.extra_variable[2] = 3.75;
    assert(calculator_engine_eval_simple_cw_decimal(&source,
        "1/3", &vector_values[0]) == CALC_OK);
    assert(calculator_engine_eval_simple_cw_decimal(&source,
        "2", &vector_values[1]) == CALC_OK);
    assert(calculator_engine_eval_simple_cw_decimal(&source,
        "0", &vector_values[2]) == CALC_OK);
    assert(calculator_engine_sync_vector_decimal_cw_v1(&source,
        0u, 2u, vector_values) == CALC_OK);
    strcpy(functions[0], "x^2+1");
    strcpy(functions[1], "sin(x)");
    assert(calculator_storage_save_with_functions(&storage, &source,
        &functions[0][0]) == CALC_STORAGE_OK);
    uint32_t legacy_offset = find_snapshot_record(&physical, storage.next_generation);
    assert(legacy_offset != UINT32_MAX);
    make_v8_record((uint8_t *)physical.sector + legacy_offset);
    calculator_storage_init(&storage, &backend, &allocator);
    calculator_engine_init(&loaded);
    assert(calculator_storage_load_with_functions(&storage, &loaded,
        &loaded_functions[0][0]) == CALC_STORAGE_OK);
    assert(loaded.variable[0] == 11.0 && loaded.extra_variable[0] == 1.25 &&
           loaded.extra_variable[1] == -2.5 && loaded.extra_variable[2] == 3.75);
    assert(loaded.display_settings.contrast == 21u);
    assert(calculator_engine_get_vector_component_decimal_cw_v1(
        &loaded, 0u, 0u, &vector_value) == CALC_OK);
    assert(memcmp(&vector_value, &vector_values[0], sizeof(vector_value)) == 0);
    assert(strcmp(loaded_functions[0], functions[0]) == 0 &&
           strcmp(loaded_functions[1], functions[1]) == 0);

    source.variable[0] = 22.0;
    assert(calculator_engine_eval_simple_cw_decimal(&source,
        "2/3", &vector_values[0]) == CALC_OK);
    committed_vector_value = vector_values[0];
    assert(calculator_engine_sync_vector_decimal_cw_v1(&source,
        0u, 2u, vector_values) == CALC_OK);
    assert(calculator_storage_save_with_functions(&storage, &source,
        &functions[0][0]) == CALC_STORAGE_OK);
    calculator_engine_init(&loaded);
    assert(calculator_storage_load_with_functions(&storage, &loaded,
        &loaded_functions[0][0]) == CALC_STORAGE_OK);
    assert(loaded.variable[0] == 22.0);
    assert(calculator_engine_get_vector_component_decimal_cw_v1(
        &loaded, 0u, 0u, &vector_value) == CALC_OK);
    assert(memcmp(&vector_value, &vector_values[0], sizeof(vector_value)) == 0);

    /* A torn write to the alternate sector leaves the latest committed slot. */
    source.variable[0] = 33.0;
    assert(calculator_engine_eval_simple_cw_decimal(&source,
        "1/7", &vector_values[0]) == CALC_OK);
    assert(calculator_engine_sync_vector_decimal_cw_v1(&source,
        0u, 2u, vector_values) == CALC_OK);
    physical.fail_next_program = true;
    assert(calculator_storage_save_with_functions(&storage, &source,
        &functions[0][0]) == CALC_STORAGE_ERROR_IO);
    calculator_engine_init(&loaded);
    assert(calculator_storage_load_with_functions(&storage, &loaded,
        &loaded_functions[0][0]) == CALC_STORAGE_OK);
    assert(loaded.variable[0] == 22.0);
    assert(calculator_engine_get_vector_component_decimal_cw_v1(
        &loaded, 0u, 0u, &vector_value) == CALC_OK);
    assert(memcmp(&vector_value, &committed_vector_value,
                  sizeof(vector_value)) == 0);
    assert(loaded.decimal_vector_valid_mask == 1u &&
           loaded.vector[0].dimension == 2u);

    calculator_statistics_clear(&source.statistics, true);
    for (size_t index = 0u; index < 129u; ++index)
        assert(calculator_statistics_add(&source.statistics, (double)index,
                                         (double)(index * 2u)) == CALC_OK);
    assert(calculator_storage_save_with_functions(&storage, &source,
        &functions[0][0]) == CALC_STORAGE_OK);
    calculator_engine_init(&loaded);
    assert(calculator_storage_load_with_functions(&storage, &loaded,
        &loaded_functions[0][0]) == CALC_STORAGE_OK);
    assert(loaded.statistics.count == 129u && loaded.statistics.x[128] == 128.0);
    assert(loaded.variable[0] == 33.0);

    for (uint32_t value = 44u; value <= 88u; value += 11u) {
        source.variable[0] = (double)value;
        assert(calculator_storage_save_with_functions(&storage, &source,
            &functions[0][0]) == CALC_STORAGE_OK);
        calculator_engine_init(&loaded);
        assert(calculator_storage_load_with_functions(&storage, &loaded,
            &loaded_functions[0][0]) == CALC_STORAGE_OK);
        assert(loaded.variable[0] == (double)value);
    }
    assert(physical.erase_count[0] == 2u && physical.erase_count[1] == 1u);

    /* An unreadable sector can hold the latest commit. Refuse to write until
     * both sectors have been inspected, then load the unchanged snapshot. */
    {
        uint32_t latest = find_snapshot_record(&physical, storage.next_generation);
        assert(latest != UINT32_MAX);
        physical.unreadable_sectors = (uint8_t)(1u << (latest / D991_FLASH_STORAGE_SECTOR_SIZE));
        uint32_t program_count = physical.program_count;
        assert(calculator_storage_save_with_functions(&storage, &source,
            &functions[0][0]) == CALC_STORAGE_ERROR_IO);
        assert(physical.erase_count[0] == 2u && physical.erase_count[1] == 1u);
        assert(physical.program_count == program_count);

        /* If boot recovered an older generation, a subsequent write must
         * also refuse to supersede a newer commit after reads recover. */
        calculator_storage_init(&storage, &backend, &allocator);
        assert(calculator_storage_load_with_functions(&storage, &loaded,
            &loaded_functions[0][0]) == CALC_STORAGE_OK);
        assert(loaded.variable[0] != 88.0);
        physical.unreadable_sectors = 0u;
        assert(calculator_storage_save_with_functions(&storage, &loaded,
            &loaded_functions[0][0]) == CALC_STORAGE_ERROR_IO);
        assert(physical.program_count == program_count);
        assert(calculator_storage_load_with_functions(&storage, &loaded,
            &loaded_functions[0][0]) == CALC_STORAGE_OK);
        assert(loaded.variable[0] == 88.0);
    }

    /* Corrupt the newest committed v7 payload. The storage scanner must
       reject its CRC and recover the prior same-parity snapshot, including
       the packed vector Decimal shadow. */
    {
        uint32_t newest_generation = storage.next_generation;
        uint32_t newest_record = find_snapshot_record(&physical,
                                                       newest_generation);
        uint16_t payload_length;
        uint32_t corrupt_offset;
        assert(newest_record != UINT32_MAX);
        {
            const uint8_t *record = (const uint8_t *)physical.sector +
                                    newest_record;
            payload_length = (uint16_t)record[6] |
                             ((uint16_t)record[7] << 8u);
        }
        assert(payload_length != 0u);
        corrupt_offset = newest_record + CALC_STORAGE_HEADER_SIZE +
                         payload_length - 1u;
        ((uint8_t *)physical.sector)[corrupt_offset] ^= 1u;
        calculator_engine_init(&loaded);
        assert(calculator_storage_load_with_functions(&storage, &loaded,
            &loaded_functions[0][0]) == CALC_STORAGE_OK);
        assert(loaded.variable[0] == 77.0);
        assert(calculator_engine_get_vector_component_decimal_cw_v1(
            &loaded, 0u, 0u, &vector_value) == CALC_OK);
        assert(memcmp(&vector_value, &vector_values[0], sizeof(vector_value)) == 0);
        assert(memcmp(&vector_value, &committed_vector_value,
                      sizeof(vector_value)) != 0);
    }

    assert(calculator_storage_erase(&storage, CALC_STORAGE_ERASE_CALCULATOR) ==
           CALC_STORAGE_OK);
    assert(calculator_storage_inspect(&storage, &info) == CALC_STORAGE_OK);
    assert(!info.calculator_data);
    return 0;
}
