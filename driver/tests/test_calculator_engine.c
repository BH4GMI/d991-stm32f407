#include "../calculator_engine.h"
#include "../calculator_storage.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int near(double a, double b, double tolerance)
{
    return fabs(a - b) <= tolerance * (1.0 + fabs(b));
}

typedef struct {
    uint8_t bytes[32768u];
    bool fail_read;
    bool fail_write;
    uint32_t read_calls;
    uint32_t read_bytes;
} memory_storage_t;

typedef struct {
    size_t active_bytes;
    size_t peak_bytes;
    uint32_t allocations;
    uint32_t releases;
    bool released_zeroed;
    bool fail_allocate;
} scratch_tracker_t;

static void *scratch_allocate(void *context, size_t size)
{
    scratch_tracker_t *tracker = context;
    if (tracker->fail_allocate) return NULL;
    uint8_t *memory = malloc(size);
    if (memory == NULL) return NULL;
    memset(memory, 0xa5, size);
    tracker->active_bytes += size;
    if (tracker->active_bytes > tracker->peak_bytes) tracker->peak_bytes = tracker->active_bytes;
    ++tracker->allocations;
    return memory;
}

static void scratch_release(void *context, void *memory, size_t size)
{
    scratch_tracker_t *tracker = context;
    size_t index;
    for (index = 0u; index < size; ++index) {
        if (((const uint8_t *)memory)[index] != 0u) tracker->released_zeroed = false;
    }
    assert(tracker->active_bytes >= size);
    tracker->active_bytes -= size;
    ++tracker->releases;
    free(memory);
}

static bool memory_storage_read(void *context, uint32_t address, uint8_t *data, size_t length)
{
    memory_storage_t *memory = context;
    if (memory->fail_read) return false;
    if ((size_t)address + length > sizeof(memory->bytes)) return false;
    ++memory->read_calls;
    memory->read_bytes += (uint32_t)length;
    memcpy(data, memory->bytes + address, length);
    return true;
}

static bool memory_storage_write(void *context, uint32_t address, const uint8_t *data, size_t length)
{
    memory_storage_t *memory = context;
    if (memory->fail_write) return false;
    if ((size_t)address + length > sizeof(memory->bytes)) return false;
    memcpy(memory->bytes + address, data, length);
    return true;
}

static uint32_t storage_test_crc32(const uint8_t *data, size_t length)
{
    uint32_t crc = 0xffffffffu;
    for (size_t index = 0u; index < length; ++index) {
        crc ^= data[index];
        for (unsigned bit = 0u; bit < 8u; ++bit)
            crc = (crc >> 1u) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static size_t storage_test_expand_v7_matrix_payload(const uint8_t *payload,
    size_t payload_length, uint8_t *legacy)
{
    size_t source = 81u;      /* v8 matrix start: 5-byte display header */
    size_t destination = 80u; /* v5 matrix start: 4-byte display header */
    size_t body_end;
    if (payload_length < 645u + CALC_STORAGE_CLOCK_SETTINGS_BYTES) return 0u;
    body_end = payload_length - 645u - CALC_STORAGE_CLOCK_SETTINGS_BYTES;
    if (body_end < source) return 0u;
    /* v5 predates the contrast byte: copy the 4-byte display header, then the
     * binary64 block, skipping the current format's contrast byte at [4]. */
    memcpy(legacy, payload, 4u);
    memcpy(legacy + 4u, payload + 5u, source - 5u);
    for (size_t matrix = 0u; matrix < CALC_ENGINE_MATRIX_SLOTS + 1u;
         ++matrix) {
        uint8_t rows = payload[source++];
        uint8_t columns = payload[source++];
        if (rows > CALC_ENGINE_MAX_MATRIX_SIZE ||
            columns > CALC_ENGINE_MAX_MATRIX_SIZE ||
            source + (size_t)rows * columns * sizeof(double) > body_end)
            return 0u;
        legacy[destination++] = rows;
        legacy[destination++] = columns;
        for (size_t row = 0u; row < CALC_ENGINE_MAX_MATRIX_SIZE; ++row) {
            for (size_t column = 0u; column < CALC_ENGINE_MAX_MATRIX_SIZE;
                 ++column) {
                if (row < rows && column < columns) {
                    size_t value = source +
                        (row * columns + column) * sizeof(double);
                    memcpy(legacy + destination, payload + value, sizeof(double));
                } else {
                    memset(legacy + destination, 0, sizeof(double));
                }
                destination += sizeof(double);
            }
        }
        source += (size_t)rows * columns * sizeof(double);
    }
    if (source > body_end || destination + body_end - source >
        CALC_STORAGE_PAYLOAD_CAPACITY) return 0u;
    memcpy(legacy + destination, payload + source, body_end - source);
    return destination + body_end - source;
}

static void test_persistent_storage(void)
{
    memory_storage_t memory;
    calc_storage_backend_t backend;
    calc_storage_allocator_t allocator;
    calculator_storage_t storage;
    calculator_storage_t absent_storage;
    scratch_tracker_t tracker = {0u, 0u, 0u, 0u, true, false};
    calculator_engine_t source;
    calculator_engine_t loaded;
    char functions[2][CALC_STORAGE_FUNCTION_CAPACITY] = {{0}};
    char loaded_functions[2][CALC_STORAGE_FUNCTION_CAPACITY] = {{0}};
    calc_storage_info_t info;
    const double values[] = {1.0, 2.0, 3.0, 4.0};
    memset(&memory, 0xff, sizeof(memory));
    memory.fail_read = false;
    memory.fail_write = false;
    backend.context = &memory; backend.size = sizeof(memory.bytes);
    backend.read = memory_storage_read; backend.write = memory_storage_write;
    allocator.context = &tracker;
    allocator.allocate = scratch_allocate;
    allocator.release = scratch_release;
    calculator_engine_init(&source);
    assert(calculator_engine_sync_decimal_ans(&source, 1.0) == CALC_OK);
    source.display_settings.number_format = 20u;
    source.display_settings.flags = CALC_DISPLAY_FLAG_FRACTION_FORMAT |
        CALC_DISPLAY_FLAG_ENGINEERING | CALC_DISPLAY_FLAG_DIGIT_SEPARATOR |
        CALC_DISPLAY_FLAG_DECIMAL_COMMA | CALC_DISPLAY_FLAG_MANUAL_SIMPLIFY |
        CALC_DISPLAY_FLAG_SMALL_MULTILINE_FONT | CALC_DISPLAY_FLAG_ENGLISH;
    source.display_settings.output = 3u | CALC_DISPLAY_OUTPUT_COMPLEX_POLAR |
        CALC_DISPLAY_OUTPUT_LARGE_FONT;
    source.display_settings.idle_frequency_mhz = 88u;
    source.display_settings.compute_frequency_mhz = 168u;
    source.display_settings.quiet_frequency_mhz = 16u;
    assert(calculator_engine_set_variable(&source, 'X', 17.25) == CALC_OK);
    assert(calculator_engine_set_variable(&source, 'Y', -3.5) == CALC_OK);
    assert(calculator_engine_set_variable(&source, 'Z', 99.0) == CALC_OK);
    memset(functions[0], 'x', CALC_STORAGE_FUNCTION_CAPACITY - 1u);
    functions[0][CALC_STORAGE_FUNCTION_CAPACITY - 1u] = '\0';
    strcpy(functions[1], "sin(x)");
    calculator_storage_init(&absent_storage, NULL, &allocator);
    assert(calculator_storage_save(&absent_storage, &source) == CALC_STORAGE_ERROR_ARGUMENT);
    assert(tracker.allocations == 0u && tracker.active_bytes == 0u);
    calculator_storage_init(&storage, &backend, &allocator);
    {
        char unterminated[2u * CALC_STORAGE_FUNCTION_CAPACITY];
        memset(unterminated, 'x', sizeof(unterminated));
        assert(calculator_storage_save_with_functions(&storage, &source,
            unterminated) == CALC_STORAGE_ERROR_ARGUMENT);
    }
    source.angle = CALC_ANGLE_RAD;
    assert(calculator_engine_set_variable(&source, 'A', 12.5) == CALC_OK);
    assert(calculator_matrix_set(&source.matrix[0], 2u, 2u, values) == CALC_OK);
    source.matrix_ans = source.matrix[0];
    assert(calculator_storage_save_with_functions(&storage, &source,
        &functions[0][0]) == CALC_STORAGE_OK);
    {
        static const uint8_t one_little_endian[sizeof(double)] =
            {0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0xf0u, 0x3fu};
        size_t ans_offset = CALC_STORAGE_SLOT_SIZE +
            CALC_STORAGE_HEADER_SIZE + 5u;
        assert(memcmp(&memory.bytes[ans_offset], one_little_endian,
                      sizeof(one_little_endian)) == 0);
    }
    calculator_engine_init(&loaded);
    assert(calculator_storage_load_with_functions(&storage, &loaded,
        &loaded_functions[0][0]) == CALC_STORAGE_OK);
    assert(loaded.angle == CALC_ANGLE_RAD && near(loaded.variable[0], 12.5, 1e-12));
    assert(loaded.display_settings.number_format == 20u);
    assert(loaded.display_settings.flags == source.display_settings.flags);
    assert(loaded.display_settings.output == source.display_settings.output);
    assert(loaded.display_settings.idle_frequency_mhz == 88u);
    assert(loaded.display_settings.compute_frequency_mhz == 168u);
    assert(loaded.display_settings.quiet_frequency_mhz == 16u);
    assert(loaded.extra_variable[0] == 17.25 &&
           loaded.extra_variable[1] == -3.5 &&
           loaded.extra_variable[2] == 99.0);
    assert((loaded.decimal_valid_mask & 0x03ffu) == 0x03ffu &&
           loaded.decimal_variable[0].exponent == 1 &&
           loaded.decimal_variable[0].digits[0] == 1u &&
           loaded.decimal_variable[0].digits[1] == 2u &&
           loaded.decimal_variable[0].digits[2] == 5u &&
           loaded.decimal_extra_variable[0].exponent == 1 &&
           loaded.decimal_extra_variable[0].digits[0] == 1u &&
           loaded.decimal_extra_variable[0].digits[1] == 7u &&
           loaded.decimal_extra_variable[0].digits[2] == 2u &&
           loaded.decimal_extra_variable[0].digits[3] == 5u);
    assert(strlen(loaded_functions[0]) == CALC_STORAGE_FUNCTION_CAPACITY - 1u &&
           strcmp(loaded_functions[0], functions[0]) == 0 &&
           strcmp(loaded_functions[1], functions[1]) == 0);
    assert(loaded.matrix[0].rows == 2u && near(loaded.matrix[0].value[1][1], 4.0, 1e-12));
    {
        size_t legacy_record = CALC_STORAGE_SLOT_SIZE;
        size_t payload = legacy_record + CALC_STORAGE_HEADER_SIZE;
        size_t payload_length = (size_t)memory.bytes[legacy_record + 6u] |
            ((size_t)memory.bytes[legacy_record + 7u] << 8u);
        uint8_t legacy_payload[CALC_STORAGE_PAYLOAD_CAPACITY];
        size_t v5_payload_length = storage_test_expand_v7_matrix_payload(
            &memory.bytes[payload], payload_length, legacy_payload);
        size_t v3_payload_length = v5_payload_length -
            2u * CALC_STORAGE_FUNCTION_CAPACITY;
        size_t v2_payload_length = v3_payload_length - 3u * sizeof(double);
        uint32_t crc;
        assert(v5_payload_length != 0u &&
               v5_payload_length <= CALC_STORAGE_PAYLOAD_CAPACITY);
        memcpy(&memory.bytes[payload], legacy_payload, v5_payload_length);

        /* v5 predates decimal shadows but contains current settings. Old
           binary64 state migrates into the decimal fields on load. */
        memory.bytes[legacy_record + 4u] = 5u;
        memory.bytes[legacy_record + 5u] = 0u;
        memory.bytes[legacy_record + 6u] = (uint8_t)v5_payload_length;
        memory.bytes[legacy_record + 7u] = (uint8_t)(v5_payload_length >> 8u);
        crc = storage_test_crc32(&memory.bytes[payload], v5_payload_length);
        for (unsigned byte = 0u; byte < 4u; ++byte)
            memory.bytes[legacy_record + 12u + byte] = (uint8_t)(crc >> (8u * byte));
        assert(calculator_storage_load_with_functions(&storage, &loaded,
            &loaded_functions[0][0]) == CALC_STORAGE_OK);
        assert((loaded.decimal_valid_mask & 0x03ffu) == 0x03ffu &&
               loaded.decimal_variable[0].digits[0] == 1u &&
               loaded.decimal_variable[0].digits[1] == 2u &&
               loaded.decimal_variable[0].digits[2] == 5u);

        /* v4 already contains f/g and X/Y/Z, but predates the new settings
           meanings for the reserved display flag/output bits. */
        memory.bytes[legacy_record + 4u] = 4u;
        memory.bytes[legacy_record + 5u] = 0u;
        memory.bytes[legacy_record + 6u] = (uint8_t)v5_payload_length;
        memory.bytes[legacy_record + 7u] = (uint8_t)(v5_payload_length >> 8u);
        memory.bytes[payload + 2u] &= 0x3fu;
        memory.bytes[payload + 3u] &= CALC_DISPLAY_OUTPUT_MODE_MASK;
        crc = storage_test_crc32(&memory.bytes[payload], v5_payload_length);
        for (unsigned byte = 0u; byte < 4u; ++byte)
            memory.bytes[legacy_record + 12u + byte] = (uint8_t)(crc >> (8u * byte));
        assert(calculator_storage_load_with_functions(&storage, &loaded,
            &loaded_functions[0][0]) == CALC_STORAGE_OK);
        assert((loaded.decimal_valid_mask & 0x03ffu) == 0x03ffu &&
               loaded.decimal_variable[0].digits[2] == 5u);
        assert(loaded.display_settings.flags ==
                   (source.display_settings.flags & 0x3fu) &&
               loaded.display_settings.output == (3u | CALC_DISPLAY_OUTPUT_LARGE_FONT) &&
               strcmp(loaded_functions[0], functions[0]) == 0 &&
               strcmp(loaded_functions[1], functions[1]) == 0);

        /* v3 stores the extra memories but predates persistent f/g strings. */
        memory.bytes[legacy_record + 4u] = 3u;
        memory.bytes[legacy_record + 5u] = 0u;
        memory.bytes[legacy_record + 6u] = (uint8_t)v3_payload_length;
        memory.bytes[legacy_record + 7u] = (uint8_t)(v3_payload_length >> 8u);
        memory.bytes[payload + 2u] &= 0x3fu; /* v3 predates language persistence. */
        memory.bytes[payload + 3u] &= CALC_DISPLAY_OUTPUT_MODE_MASK;
        crc = storage_test_crc32(&memory.bytes[payload], v3_payload_length);
        for (unsigned byte = 0u; byte < 4u; ++byte)
            memory.bytes[legacy_record + 12u + byte] = (uint8_t)(crc >> (8u * byte));
        assert(calculator_storage_load_with_functions(&storage, &loaded,
            &loaded_functions[0][0]) == CALC_STORAGE_OK);
        assert(loaded.extra_variable[0] == 17.25 &&
               loaded.extra_variable[1] == -3.5 &&
               loaded.extra_variable[2] == 99.0);
        assert(loaded_functions[0][0] == '\0' && loaded_functions[1][0] == '\0');

        /* A v2 record remains readable and defaults the newly persisted
           X/Y/Z memories and f/g strings to zero. */
        memory.bytes[legacy_record + 4u] = 2u;
        memory.bytes[legacy_record + 5u] = 0u;
        memory.bytes[legacy_record + 6u] = (uint8_t)v2_payload_length;
        memory.bytes[legacy_record + 7u] = (uint8_t)(v2_payload_length >> 8u);
        memory.bytes[payload + 2u] &= 0x0fu;
        memory.bytes[payload + 3u] &= CALC_DISPLAY_OUTPUT_MODE_MASK;
        crc = storage_test_crc32(&memory.bytes[payload], v2_payload_length);
        for (unsigned byte = 0u; byte < 4u; ++byte)
            memory.bytes[legacy_record + 12u + byte] = (uint8_t)(crc >> (8u * byte));
        assert(calculator_storage_load_with_functions(&storage, &loaded,
            &loaded_functions[0][0]) == CALC_STORAGE_OK);
        assert(loaded.display_settings.number_format == 20u &&
               loaded.display_settings.flags ==
                   (source.display_settings.flags & 0x0fu) &&
               loaded.display_settings.output == (3u | CALC_DISPLAY_OUTPUT_LARGE_FONT));
        assert(loaded.extra_variable[0] == 0.0 &&
               loaded.extra_variable[1] == 0.0 &&
               loaded.extra_variable[2] == 0.0);
        assert(loaded_functions[0][0] == '\0' && loaded_functions[1][0] == '\0');

        /* v1 still uses three reserved bytes and its original payload size. */
        memory.bytes[legacy_record + 4u] = 1u;
        memory.bytes[legacy_record + 5u] = 0u;
        memory.bytes[payload + 1u] = 0u;
        memory.bytes[payload + 2u] = 0u;
        memory.bytes[payload + 3u] = 0u;
        crc = storage_test_crc32(&memory.bytes[payload], v2_payload_length);
        for (unsigned byte = 0u; byte < 4u; ++byte)
            memory.bytes[legacy_record + 12u + byte] = (uint8_t)(crc >> (8u * byte));
        assert(calculator_storage_load_with_functions(&storage, &loaded,
            &loaded_functions[0][0]) == CALC_STORAGE_OK);
        assert(loaded.angle == CALC_ANGLE_RAD && loaded.display_settings.number_format == 0u &&
               loaded.display_settings.flags == 0u &&
               loaded.display_settings.output == CALC_DISPLAY_OUTPUT_LARGE_FONT);
    }
    {
        /* Older v6 firmware could omit decimal shadows when its base payload
           filled the fixed slot. Keep that existing layout readable while
           the new writer refuses to create such incomplete records. */
        size_t record_offset;
        size_t payload_length;
        size_t legacy_v6_length;
        size_t legacy_v6_without_scalar_length;
        const size_t decimal_state_bytes = 10u * sizeof(calc_decimal_t) +
                                           2u * sizeof(uint16_t);
        const size_t vector_decimal_state_bytes = 1u +
            CALC_ENGINE_VECTOR_SLOTS * 3u * sizeof(calc_decimal_compact_t);
        uint32_t crc;
        assert(calculator_storage_save_with_functions(&storage, &source,
            &functions[0][0]) == CALC_STORAGE_OK);
        record_offset = (size_t)(storage.next_generation & 1u) *
                        CALC_STORAGE_SLOT_SIZE;
        payload_length = (size_t)memory.bytes[record_offset + 6u] |
            ((size_t)memory.bytes[record_offset + 7u] << 8u);
        assert(payload_length > decimal_state_bytes + vector_decimal_state_bytes);
        /* A normal v6 record retains scalar decimal shadows but predates the
           vector-shadow tail. Loading it must preserve scalar precision and
           leave vectors explicitly marked as binary64-origin values. */
        legacy_v6_length = payload_length - vector_decimal_state_bytes -
                           CALC_STORAGE_CLOCK_SETTINGS_BYTES;
        /* v6 predates the contrast byte at payload[4]; strip it so the
           truncated record really is a v6 layout. */
        memmove(&memory.bytes[record_offset + CALC_STORAGE_HEADER_SIZE + 4u],
                &memory.bytes[record_offset + CALC_STORAGE_HEADER_SIZE + 5u],
                legacy_v6_length - 5u);
        legacy_v6_length -= 1u;
        memory.bytes[record_offset + 4u] = 6u;
        memory.bytes[record_offset + 5u] = 0u;
        memory.bytes[record_offset + 6u] = (uint8_t)legacy_v6_length;
        memory.bytes[record_offset + 7u] =
            (uint8_t)(legacy_v6_length >> 8u);
        crc = storage_test_crc32(&memory.bytes[record_offset +
            CALC_STORAGE_HEADER_SIZE], legacy_v6_length);
        for (unsigned byte = 0u; byte < 4u; ++byte)
            memory.bytes[record_offset + 12u + byte] =
                (uint8_t)(crc >> (8u * byte));
        calculator_engine_init(&loaded);
        assert(calculator_storage_load_with_functions(&storage, &loaded,
            &loaded_functions[0][0]) == CALC_STORAGE_OK);
        assert((loaded.decimal_valid_mask & 0x03ffu) == 0x03ffu &&
               loaded.decimal_vector_valid_mask == 0u &&
               memcmp(&loaded.decimal_ans, &source.decimal_ans,
                      sizeof(source.decimal_ans)) == 0 &&
               loaded.decimal_variable[0].digits[0] == 1u &&
               loaded.decimal_variable[0].digits[1] == 2u &&
               loaded.decimal_variable[0].digits[2] == 5u &&
               strcmp(loaded_functions[0], functions[0]) == 0);

        /* Also retain readability for the short-lived incomplete v6 writer
           that omitted the scalar tail when its payload was full. */
        legacy_v6_without_scalar_length = legacy_v6_length - decimal_state_bytes;
        memory.bytes[record_offset + 6u] =
            (uint8_t)legacy_v6_without_scalar_length;
        memory.bytes[record_offset + 7u] =
            (uint8_t)(legacy_v6_without_scalar_length >> 8u);
        crc = storage_test_crc32(&memory.bytes[record_offset +
            CALC_STORAGE_HEADER_SIZE], legacy_v6_without_scalar_length);
        for (unsigned byte = 0u; byte < 4u; ++byte)
            memory.bytes[record_offset + 12u + byte] =
                (uint8_t)(crc >> (8u * byte));
        calculator_engine_init(&loaded);
        assert(calculator_storage_load_with_functions(&storage, &loaded,
            &loaded_functions[0][0]) == CALC_STORAGE_OK);
        assert(loaded.decimal_vector_valid_mask == 0u &&
               (loaded.decimal_valid_mask & 0x03ffu) == 0x03ffu &&
               loaded.variable[0] == source.variable[0]);

    }
    source.variable[0] = 99.0;
    assert(calculator_storage_save(&storage, &source) == CALC_STORAGE_OK);
    memory.bytes[(size_t)(storage.next_generation & 1u) *
        CALC_STORAGE_SLOT_SIZE + CALC_STORAGE_HEADER_SIZE + 5u] ^= 0x5au;
    assert(calculator_storage_load(&storage, &loaded) == CALC_STORAGE_OK);
    assert(near(loaded.variable[0], 12.5, 1e-12));
    assert(calculator_storage_inspect(&storage, &info) == CALC_STORAGE_OK);
    assert(info.available && info.calculator_data && !info.extension_data);
    /* There is no TF card and no key/value extension log any more: the
     * extension range stays reserved by the flash layout but inspect never
     * reports data there. */
    memory.bytes[CALC_STORAGE_EXTENSION_BASE + 17u] = 0x5au;
    assert(calculator_storage_inspect(&storage, &info) == CALC_STORAGE_OK);
    assert(info.calculator_data && !info.extension_data);
    assert(calculator_storage_erase(&storage, CALC_STORAGE_ERASE_ALL) == CALC_STORAGE_OK);
    assert(calculator_storage_inspect(&storage, &info) == CALC_STORAGE_OK);
    assert(!info.calculator_data && !info.extension_data);
    memory.fail_write = true;
    assert(calculator_storage_save(&storage, &source) == CALC_STORAGE_ERROR_IO);
    memory.fail_write = false;
    /* A committed record is needed before the read-failure path can be
     * exercised: the erase above left no generation to load. */
    assert(calculator_storage_save(&storage, &source) == CALC_STORAGE_OK);
    memory.fail_read = true;
    /* A backend read failure is skipped per slot, so an unreadable store is
     * reported as "no valid record" rather than a distinct IO error. */
    assert(calculator_storage_load(&storage, &loaded) == CALC_STORAGE_ERROR_FORMAT);
    memory.fail_read = false;
    calculator_statistics_clear(&source.statistics, true);
    for (size_t index = 0u; index < CALC_ENGINE_STAT_CAPACITY; ++index) {
        assert(calculator_statistics_add(&source.statistics, (double)index,
                                         (double)(index * 2u)) == CALC_OK);
    }
    source.statistics.frequency[159] = 7u;
    assert(calculator_storage_save(&storage, &source) == CALC_STORAGE_OK);
    {
        uint32_t committed_generation = storage.next_generation;
        calc_decimal_t saved_decimal = source.decimal_ans;
        calc_decimal_t saved_variable_decimal = source.decimal_variable[0];
        uint16_t saved_decimal_mask = source.decimal_valid_mask;
        uint8_t saved_vector_mask = source.decimal_vector_valid_mask;
        calc_decimal_compact_t saved_vector_decimal[3];
        calc_vector_t saved_vector = source.vector[0];
        source.decimal_ans.reserved = 1u;
        assert(calculator_storage_save(&storage, &source) ==
               CALC_STORAGE_ERROR_CAPACITY);
        assert(storage.next_generation == committed_generation);
        source.decimal_ans = saved_decimal;
        memset(&source.decimal_variable[0], 0,
               sizeof(source.decimal_variable[0]));
        source.decimal_variable[0].sign = 1u;
        source.decimal_variable[0].exponent = 99;
        memset(source.decimal_variable[0].digits, 9,
               sizeof(source.decimal_variable[0].digits));
        source.decimal_valid_mask |= (uint16_t)(1u << 1u);
        assert(calculator_storage_save(&storage, &source) ==
               CALC_STORAGE_ERROR_CAPACITY);
        assert(storage.next_generation == committed_generation);
        source.decimal_variable[0] = saved_variable_decimal;
        source.decimal_valid_mask = saved_decimal_mask;
        memcpy(saved_vector_decimal, source.decimal_vector[0],
               sizeof(saved_vector_decimal));
        source.vector[0].dimension = 2u;
        source.vector[0].value[0] = 1.0;
        source.vector[0].value[1] = 2.0;
        source.decimal_vector_valid_mask |= 1u;
        memset(&source.decimal_vector[0][0], 0,
               sizeof(source.decimal_vector[0][0]));
        source.decimal_vector[0][0].sign = 1u; /* Noncanonical zero digits. */
        assert(calculator_storage_save(&storage, &source) ==
               CALC_STORAGE_ERROR_CAPACITY);
        assert(storage.next_generation == committed_generation);
        source.decimal_vector_valid_mask = saved_vector_mask;
        memcpy(source.decimal_vector[0], saved_vector_decimal,
               sizeof(saved_vector_decimal));
        {
            calc_decimal_t valid_vector[3];
            assert(calculator_engine_decimal_from_f64(1.0,
                                                       &valid_vector[0]) == CALC_OK);
            assert(calculator_engine_decimal_from_f64(2.0,
                                                       &valid_vector[1]) == CALC_OK);
            assert(calculator_engine_decimal_from_f64(0.0,
                                                       &valid_vector[2]) == CALC_OK);
            assert(calculator_engine_sync_vector_decimal_cw_v1(&source,
                0u, 2u, valid_vector) == CALC_OK);
            source.vector[0].value[0] = 0.5; /* Break the compatibility mirror. */
            assert(calculator_storage_save(&storage, &source) ==
                   CALC_STORAGE_ERROR_CAPACITY);
            assert(storage.next_generation == committed_generation);
            source.vector[0] = saved_vector;
            source.decimal_vector_valid_mask = saved_vector_mask;
            memcpy(source.decimal_vector[0], saved_vector_decimal,
                   sizeof(saved_vector_decimal));
        }
        {
            double saved_ans = source.ans;
            source.ans = NAN;
            assert(calculator_storage_save(&storage, &source) ==
                   CALC_STORAGE_ERROR_CAPACITY);
            assert(storage.next_generation == committed_generation);
            source.ans = saved_ans;
        }
        calculator_engine_init(&loaded);
        assert(calculator_storage_load(&storage, &loaded) == CALC_STORAGE_OK &&
               memcmp(&loaded.decimal_ans, &saved_decimal,
                      sizeof(saved_decimal)) == 0);
    }
    calculator_engine_init(&loaded);
    assert(calculator_storage_load(&storage, &loaded) == CALC_STORAGE_OK);
    assert(loaded.statistics.count == CALC_ENGINE_STAT_CAPACITY);
    assert(loaded.statistics.x[159] == 159.0 && loaded.statistics.y[159] == 318.0);
    assert(loaded.statistics.frequency[159] == 7u);
    {
        double matrix_values[CALC_ENGINE_MAX_MATRIX_SIZE *
                             CALC_ENGINE_MAX_MATRIX_SIZE];
        uint32_t committed_generation = storage.next_generation;
        for (size_t index = 0u; index <
             sizeof(matrix_values) / sizeof(matrix_values[0]); ++index)
            matrix_values[index] = (double)(index + 1u);
        for (size_t index = 0u; index < CALC_ENGINE_MATRIX_SLOTS; ++index)
            assert(calculator_matrix_set(&source.matrix[index],
                CALC_ENGINE_MAX_MATRIX_SIZE, CALC_ENGINE_MAX_MATRIX_SIZE,
                matrix_values) == CALC_OK);
        source.matrix_ans = source.matrix[0];
        for (size_t index = 0u; index < CALC_ENGINE_VECTOR_SLOTS; ++index) {
            source.vector[index].dimension = 3u;
            source.vector[index].value[0] = 1.25 + (double)index;
            source.vector[index].value[1] = -2.5 - (double)index;
            source.vector[index].value[2] = 3.75 + (double)index;
        }
        assert(calculator_storage_save_with_functions(&storage, &source,
            &functions[0][0]) == CALC_STORAGE_ERROR_CAPACITY);
        assert(storage.next_generation == committed_generation);
        /* The expanded extension-only matrix set plus all statistics exceeds
           the fixed legacy record. A v7 save must fail explicitly instead of
           emitting a record that silently loses decimal shadows. The previous
           committed slot remains loadable. */
        calculator_engine_init(&loaded);
        assert(calculator_storage_load_with_functions(&storage, &loaded,
            &loaded_functions[0][0]) == CALC_STORAGE_OK);
        assert(loaded.statistics.count == CALC_ENGINE_STAT_CAPACITY &&
               loaded.matrix[0].rows == 2u &&
               loaded.matrix[0].columns == 2u &&
               loaded.vector[3].dimension == 0u &&
               loaded.decimal_valid_mask == source.decimal_valid_mask &&
               memcmp(&loaded.decimal_ans, &source.decimal_ans,
                      sizeof(source.decimal_ans)) == 0 &&
               loaded_functions[0][0] == '\0' &&
               loaded_functions[1][0] == '\0');

        /* The complete advertised CW state (4x4 matrices, 160 statistics
           rows, vectors, functions and Decimal shadows) must fit and round
           trip. The capacity rejection above is only for larger generic
           extension matrices. */
        {
            calculator_engine_t cw_source = source;
            double cw_values[16];
            calc_decimal_t vector_values[3];
            calc_decimal_t loaded_vector_value;
            static const char *const vector_expressions[3] = {
                "1/3", "-2.5", "7/3"
            };
            for (size_t index = 0u; index < 16u; ++index)
                cw_values[index] = (double)(index + 1u);
            for (size_t index = 0u; index < CALC_ENGINE_MATRIX_SLOTS; ++index)
                assert(calculator_matrix_set(&cw_source.matrix[index], 4u,
                    4u, cw_values) == CALC_OK);
            cw_source.matrix_ans = cw_source.matrix[0];
            for (size_t index = 0u; index < 3u; ++index)
                assert(calculator_engine_eval_simple_cw_decimal(&cw_source,
                    vector_expressions[index], &vector_values[index]) == CALC_OK);
            assert(calculator_engine_sync_vector_decimal_cw_v1(&cw_source,
                0u, 3u, vector_values) == CALC_OK);
            assert(calculator_storage_save_with_functions(&storage,
                &cw_source, &functions[0][0]) == CALC_STORAGE_OK);
            calculator_engine_init(&loaded);
            assert(calculator_storage_load_with_functions(&storage, &loaded,
                &loaded_functions[0][0]) == CALC_STORAGE_OK);
            assert(loaded.statistics.count == CALC_ENGINE_STAT_CAPACITY &&
                   loaded.statistics.frequency[159] == 7u &&
                   loaded.matrix[3].rows == 4u &&
                   loaded.matrix[3].columns == 4u &&
                   loaded.matrix[3].value[3][3] == 16.0 &&
                   loaded.vector[3].dimension == 3u &&
                   loaded.vector[3].value[2] == 6.75 &&
                   loaded.decimal_vector_valid_mask == 1u &&
                   memcmp(loaded.decimal_vector[0], cw_source.decimal_vector[0],
                          sizeof(cw_source.decimal_vector[0])) == 0 &&
                   loaded.decimal_valid_mask == cw_source.decimal_valid_mask &&
                   memcmp(&loaded.decimal_ans, &cw_source.decimal_ans,
                          sizeof(cw_source.decimal_ans)) == 0 &&
                   strcmp(loaded_functions[0], functions[0]) == 0 &&
                   strcmp(loaded_functions[1], functions[1]) == 0);
            assert(calculator_engine_get_vector_component_decimal_cw_v1(
                &loaded, 0u, 0u, &loaded_vector_value) == CALC_OK);
            assert(memcmp(&loaded_vector_value, &vector_values[0],
                          sizeof(loaded_vector_value)) == 0);
        }
    }
    tracker.fail_allocate = true;
    assert(calculator_storage_save(&storage, &source) == CALC_STORAGE_ERROR_MEMORY);
    tracker.fail_allocate = false;
    assert(tracker.active_bytes == 0u);
    assert(tracker.allocations == tracker.releases);
    assert(tracker.released_zeroed);
    /* One scratch block carries the main slot and the extended statistics
     * tail; neither record may be built on the 192-word Storage stack. */
    assert(tracker.peak_bytes ==
           CALC_STORAGE_SLOT_SIZE + CALC_STORAGE_STAT_EXTRA_RECORD_SIZE);
}

/* The 24Cxx adapter used to be a TF-era storage backend; the internal Flash
 * store is the only backend now. Pin the remaining batching contract: one
 * read per dual-slot record for load, 512-byte scan chunks for inspect. */
static void test_storage_read_batching(void)
{
    memory_storage_t memory;
    calc_storage_backend_t backend;
    calc_storage_allocator_t allocator;
    calculator_storage_t storage;
    scratch_tracker_t tracker = {0u, 0u, 0u, 0u, true, false};
    calculator_engine_t engine;
    calc_storage_info_t info;
    memset(&memory, 0xff, sizeof(memory));
    memory.fail_read = false;
    memory.fail_write = false;
    memory.read_calls = 0u;
    memory.read_bytes = 0u;
    backend.context = &memory; backend.size = sizeof(memory.bytes);
    backend.read = memory_storage_read; backend.write = memory_storage_write;
    allocator.context = &tracker;
    allocator.allocate = scratch_allocate;
    allocator.release = scratch_release;
    calculator_engine_init(&engine);
    calculator_storage_init(&storage, &backend, &allocator);

    /* load: one read per dual-slot record, never page-split. */
    assert(calculator_storage_load(&storage, &engine) == CALC_STORAGE_ERROR_FORMAT);
    assert(memory.read_calls == 2u);
    assert(memory.read_bytes == CALC_STORAGE_REQUIRED_BYTES);

    /* inspect reports the calculator record only: without a TF extension
     * store there is no extension range to scan, so it performs no reads. */
    memory.read_calls = 0u;
    memory.read_bytes = 0u;
    assert(calculator_storage_inspect(&storage, &info) == CALC_STORAGE_OK);
    assert(info.available && !info.calculator_data && !info.extension_data);
    assert(memory.read_calls == 0u);
    assert(memory.read_bytes == 0u);
    assert(tracker.active_bytes == 0u && tracker.allocations == tracker.releases);
}

static void test_comp_and_complex(void)
{
    calculator_engine_t engine;
    calc_complex_t complex_value;
    double value;
    char text[40];
    int32_t random_integer;
    calculator_engine_init(&engine);
    assert(calculator_engine_eval_real(&engine, "1e20+1-1e20", false, 0.0,
        &value) == CALC_OK && value == 1.0);
    assert(engine.decimal_ans.sign == 1u && engine.decimal_ans.exponent == 0 &&
           engine.decimal_ans.digits[0] == 1u &&
           (engine.decimal_valid_mask & 1u) != 0u);
    assert(calculator_engine_eval_real(&engine, "Ans+2", false, 0.0,
        &value) == CALC_OK && value == 3.0);
    assert(calculator_engine_set_variable(&engine, 'A', 1.0e20) == CALC_OK);
    assert(calculator_engine_eval_real(&engine, "A+1-1e20", false, 0.0,
        &value) == CALC_OK && value == 1.0);
    assert(calculator_engine_eval_real(&engine, "10!", false, 0.0,
        &value) == CALC_OK && value == 3628800.0);
    assert(calculator_engine_eval_real(&engine, "1e22+10!-1e22", false, 0.0,
        &value) == CALC_OK && value == 3628800.0);
    assert(calculator_engine_eval_real(&engine, "sqrt(2)", false, 0.0,
        &value) == CALC_OK && near(value, sqrt(2.0), 1e-15));
    assert(calculator_engine_eval_real(&engine, "cbrt(27)", false, 0.0,
        &value) == CALC_OK && value == 3.0);
    assert(calculator_engine_eval_real(&engine, "exp(ln(2))", false, 0.0,
        &value) == CALC_OK && near(value, 2.0, 1e-14));
    assert(calculator_engine_eval_real(&engine, "log(100)", false, 0.0,
        &value) == CALC_OK && near(value, 2.0, 1e-14));
    assert(calculator_engine_eval_real(&engine, "log(2,8)", false, 0.0,
        &value) == CALC_OK && near(value, 3.0, 1e-14));
    assert(calculator_engine_eval_real(&engine, "logbase(10,1000)", false, 0.0,
        &value) == CALC_OK && near(value, 3.0, 1e-14));
    assert(calculator_engine_eval_real(&engine, "deg(180)", false, 0.0,
        &value) == CALC_OK && value == 180.0);
    assert(calculator_engine_eval_real(&engine, "rad(pi)", false, 0.0,
        &value) == CALC_OK && near(value, 180.0, 1e-14));
    assert(calculator_engine_eval_real(&engine, "grad(200)", false, 0.0,
        &value) == CALC_OK && near(value, 180.0, 1e-14));
    engine.angle = CALC_ANGLE_RAD;
    assert(calculator_engine_eval_real(&engine, "deg(180)", false, 0.0,
        &value) == CALC_OK && near(value, M_PI, 1e-14));
    engine.angle = CALC_ANGLE_DEG;
    assert(calculator_engine_eval_real(&engine, "mod(-5.5,2)", false, 0.0,
        &value) == CALC_OK && value == -1.5);
    assert(calculator_engine_eval_real(&engine, "mod(1e20+1,3)", false, 0.0,
        &value) == CALC_OK && value == 2.0);
    assert(calculator_engine_eval_real(&engine, "fact(10)", false, 0.0,
        &value) == CALC_OK && value == 3628800.0);
    assert(calculator_engine_eval_real(&engine, "Abs(-12.5)", false, 0.0,
        &value) == CALC_OK && value == 12.5);
    assert(calculator_engine_eval_real(&engine, "root(3,-8)", false, 0.0,
        &value) == CALC_OK && value == -2.0);
    assert(calculator_engine_eval_real(&engine, "root(-3,8)", false, 0.0,
        &value) == CALC_OK && value == 0.5);
    assert(calculator_engine_eval_real(&engine, "1e16+root(3,1728)-1e16",
        false, 0.0, &value) == CALC_OK && value == 12.0);
    assert(calculator_engine_eval_real(&engine, "Int(-1.5)", false, 0.0,
        &value) == CALC_OK && value == -1.0);
    assert(calculator_engine_eval_real(&engine, "Intg(-1.5)", false, 0.0,
        &value) == CALC_OK && value == -2.0);
    assert(calculator_engine_eval_real(&engine, "Frac(-1.5)", false, 0.0,
        &value) == CALC_OK && value == -0.5);
    assert(calculator_engine_eval_real(&engine, "dms(-12,30,0)", false, 0.0,
        &value) == CALC_OK && value == -12.5);
    assert(calculator_engine_eval_real(&engine, "mix(-2,1,3)", false, 0.0,
        &value) == CALC_OK && near(value, -2.0 - 1.0 / 3.0, 1e-14));
    assert(calculator_engine_eval_real(&engine, "1e16+dms(0,0,43.2)-1e16",
        false, 0.0, &value) == CALC_OK && near(value, 0.012, 1e-14));
    assert(calculator_engine_eval_real(&engine, "1e100", false, 0.0,
        &value) == CALC_ERROR_OVERFLOW);
    assert(calculator_engine_eval_real(&engine, "1/0", false, 0.0,
        &value) == CALC_ERROR_DIVIDE_BY_ZERO);
    assert(calculator_engine_eval_real(&engine, "2+3*4^2", false, 0.0, &value) == CALC_OK);
    assert(near(value, 50.0, 1e-12));
    assert(calculator_engine_eval_real(&engine, "-2^2+2^-2", false, 0.0, &value) == CALC_OK);
    assert(near(value, -3.75, 1e-12));
    assert(calculator_engine_eval_real(&engine, "sin(30)+log(100)+cbrt(27)", false, 0.0, &value) == CALC_OK);
    assert(near(value, 5.5, 1e-9));
    assert(calculator_engine_eval_real(&engine, "asin(0.5)", false, 0.0, &value) == CALC_OK &&
           near(value, 30.0, 1e-12));
    assert(calculator_engine_eval_real(&engine, "acos(0.5)", false, 0.0, &value) == CALC_OK &&
           near(value, 60.0, 1e-12));
    assert(calculator_engine_eval_real(&engine, "atan(1)", false, 0.0, &value) == CALC_OK &&
           near(value, 45.0, 1e-12));
    assert(calculator_engine_eval_real(&engine, "asinh(0)", false, 0.0, &value) == CALC_OK &&
           value == 0.0);
    assert(calculator_engine_eval_real(&engine, "acosh(1)", false, 0.0, &value) == CALC_OK &&
           value == 0.0);
    assert(calculator_engine_eval_real(&engine, "atanh(0)", false, 0.0, &value) == CALC_OK &&
           value == 0.0);
    assert(calculator_engine_eval_real(&engine, "asin(2)", false, 0.0, &value) ==
           CALC_ERROR_DOMAIN);
    assert(calculator_engine_eval_real(&engine, "2^0.5", false, 0.0, &value) == CALC_OK &&
           near(value, sqrt(2.0), 1e-14));
    assert(calculator_engine_eval_real(&engine, "4^-0.5", false, 0.0, &value) == CALC_OK &&
           near(value, 0.5, 1e-14));
    assert(calculator_engine_eval_real(&engine, "(-2)^0.5", false, 0.0, &value) ==
           CALC_ERROR_DOMAIN);
    assert(calculator_engine_eval_real(&engine, "0^-0.5", false, 0.0, &value) != CALC_OK);
    assert(calculator_engine_eval_real(&engine, "0^0.5", false, 0.0, &value) == CALC_OK &&
           value == 0.0);
    assert(calculator_engine_eval_real(&engine, "5 nPr 2+5 nCr 2", false, 0.0, &value) == CALC_OK);
    assert(near(value, 30.0, 1e-12));
    assert(calculator_engine_eval_real(&engine, "5nPr2", false, 0.0, &value) == CALC_OK &&
           value == 20.0);
    assert(calculator_engine_eval_real(&engine, "5 nCr 2", false, 0.0, &value) == CALC_OK &&
           value == 10.0);
    assert(calculator_engine_permutation(UINT32_MAX, UINT32_MAX, &value) == CALC_ERROR_OVERFLOW);
    assert(calculator_engine_combination(UINT32_MAX, UINT32_MAX / 2u, &value) == CALC_ERROR_OVERFLOW);
    assert(calculator_engine_solve(&engine, "x^2=2", 1.0, &value) == CALC_OK);
    assert(near(value, sqrt(2.0), 1e-9));
    {
        double root;
        double residual;
        assert(calculator_engine_set_variable(&engine, 'x', 5.0) == CALC_OK);
        assert(calculator_engine_solve_variable(&engine, "x^3-1", 'x', 0.0,
                                                 &root, &residual) ==
               CALC_ERROR_NOT_CONVERGED);
        assert(root == 0.0 && residual == -1.0);
        assert(calculator_engine_get_variable(&engine, 'x', &value) == CALC_OK &&
               value == 5.0);
        assert(calculator_engine_set_variable(&engine, 'x', 5.0) == CALC_OK);
        assert(calculator_engine_solve_variable(&engine, "A^2+x-27", 'A', 4.0,
                                                 &root, &residual) == CALC_OK);
        assert(near(root, sqrt(22.0), 1e-9));
        assert(fabs(residual) < 1e-9);
        assert(calculator_engine_get_variable(&engine, 'x', &value) == CALC_OK &&
               value == 5.0);
        assert(calculator_engine_get_variable(&engine, 'A', &value) == CALC_OK &&
               near(value, sqrt(22.0), 1e-9));
        assert(calculator_engine_set_variable(&engine, 'A', 3.0) == CALC_OK);
        assert(calculator_engine_solve_variable(&engine, "A^2+1=0", 'A', 1.0,
                                                 &root, &residual) != CALC_OK);
        assert(calculator_engine_get_variable(&engine, 'A', &value) == CALC_OK &&
               value == 3.0);
    }
    assert(calculator_engine_solve(&engine, "x=sin(", 1.0, &value) == CALC_ERROR_SYNTAX);
    assert(calculator_engine_integrate(&engine, "sin(x)", 0.0, 180.0, &value) == CALC_OK);
    assert(near(value, 360.0 / M_PI, 1e-8));
    assert(calculator_engine_derivative(&engine, "x^3", 2.0, &value) == CALC_OK);
    assert(near(value, 12.0, 1e-7));
    assert(calculator_engine_integrate_tolerance(&engine, "x^2", 0.0, 1.0,
        1e-8, &value) == CALC_OK && near(value, 1.0 / 3.0, 1e-8));
    assert(calculator_engine_integrate_tolerance(&engine, "x^2", 0.0, 1.0,
        1e-23, &value) == CALC_ERROR_ARGUMENT);
    assert(calculator_engine_derivative_tolerance(&engine, "x^3", 2.0,
        1e-8, &value) == CALC_OK && near(value, 12.0, 1e-7));
    engine.angle = CALC_ANGLE_RAD;
    assert(calculator_engine_derivative_tolerance(&engine, "sin(x)", M_PI / 2.0,
        1e-8, &value) == CALC_OK && fabs(value) < 1e-8);
    engine.angle = CALC_ANGLE_DEG;
    assert(calculator_engine_derivative_tolerance(&engine, "x^3", 2.0,
        1e-23, &value) == CALC_ERROR_ARGUMENT);
    assert(calculator_engine_eval_real(&engine, "d/dx(x^3,2,1e-8)",
        false, 0.0, &value) == CALC_ERROR_SYNTAX);
    engine.display_settings.output = 1u; /* LinearI / LineO permits tol input. */
    assert(calculator_engine_eval_real(&engine, "int(x^2,0,1,1e-8)",
        false, 0.0, &value) == CALC_OK && near(value, 1.0 / 3.0, 1e-8));
    assert(calculator_engine_eval_real(&engine, "d/dx(x^3,2,1e-8)",
        false, 0.0, &value) == CALC_OK && near(value, 12.0, 1e-7));
    assert(calculator_engine_eval_real(&engine, "d/dx(x,2,1e-23)",
        false, 0.0, &value) == CALC_ERROR_ARGUMENT);
    engine.display_settings.output = 0u;
    assert(calculator_engine_eval_real(&engine, "7", false, 0.0, &value) == CALC_OK);
    assert(calculator_engine_eval_real(&engine, "d/dx(x^2,2)+Ans", false,
        0.0, &value) == CALC_OK && near(value, 11.0, 1e-7));
    assert(calculator_engine_eval_real(&engine, "7", false, 0.0, &value) == CALC_OK);
    assert(calculator_engine_eval_real(&engine, "int(x,0,2)+Ans", false,
        0.0, &value) == CALC_OK && near(value, 9.0, 1e-8));
    assert(calculator_engine_eval_real(&engine, "7", false, 0.0, &value) == CALC_OK);
    engine.display_settings.output = 1u;
    assert(calculator_engine_eval_real(&engine, "d/dx(x,2,1e-23)", false,
        0.0, &value) == CALC_ERROR_ARGUMENT && engine.ans == 7.0);
    engine.display_settings.output = 0u;
    assert(calculator_engine_random_integer(&engine, -3, 3, &random_integer) == CALC_OK);
    assert(random_integer >= -3 && random_integer <= 3);

    /* CW Rnd uses the current Fix/Sci/Norm setting for internal rounding. */
    engine.display_settings.number_format = 3u; /* Fix 3 */
    assert(calculator_engine_eval_real(&engine, "Rnd(10/3)*3", false, 0.0,
        &value) == CALC_OK && near(value, 9.999, 1e-12));
    engine.display_settings.number_format = 12u; /* Sci 3 */
    assert(calculator_engine_eval_real(&engine, "Rnd(10/3)*3", false, 0.0,
        &value) == CALC_OK && near(value, 9.99, 1e-12));
    engine.display_settings.number_format = 0u; /* Norm 1: ten significant digits */
    assert(calculator_engine_eval_real(&engine, "Rnd(10/3)*3", false, 0.0,
        &value) == CALC_OK && near(value, 9.999999999, 1e-12));
    engine.display_settings.number_format = 21u; /* Norm 2 */
    assert(calculator_engine_eval_real(&engine, "Rnd(10/3)*3", false, 0.0,
        &value) == CALC_OK && near(value, 9.999999999, 1e-12));
    engine.display_settings.number_format = 19u; /* Fix 0 */
    assert(calculator_engine_eval_real(&engine, "Rnd(1.5)", false, 0.0,
        &value) == CALC_OK && value == 2.0);
    assert(calculator_engine_eval_real(&engine, "Rnd(1.5,0)", false, 0.0,
        &value) == CALC_OK && value == 2.0);
    assert(calculator_engine_eval_real(&engine, "Rnd(1.5,10)", false, 0.0,
        &value) == CALC_ERROR_ARGUMENT);
    engine.display_settings.number_format = 0u;

    /* FX-991 base functions restored in batch one. */
    assert(calculator_engine_eval_real(&engine, "GCD(24,36)", false, 0.0, &value) == CALC_OK);
    assert(value == 12.0);
    assert(calculator_engine_eval_real(&engine, "LCM(4,6)", false, 0.0, &value) == CALC_OK);
    assert(value == 12.0);
    assert(calculator_engine_eval_real(&engine, "GCD(LCM(4,6),GCD(12,18))",
        false, 0.0, &value) == CALC_OK && value == 6.0);
    assert(calculator_engine_eval_real(&engine, "1e20+GCD(24,36)-1e20",
        false, 0.0, &value) == CALC_OK && value == 12.0);
    assert(calculator_engine_eval_real(&engine, "Int(-2.5)", false, 0.0, &value) == CALC_OK);
    assert(value == -2.0);
    assert(calculator_engine_eval_real(&engine, "Intg(-2.5)", false, 0.0, &value) == CALC_OK);
    assert(value == -3.0);
    assert(calculator_engine_eval_real(&engine, "Frac(-2.5)", false, 0.0, &value) == CALC_OK);
    assert(near(value, -0.5, 1e-12));
    assert(calculator_engine_eval_real(&engine, "fact(5)", false, 0.0, &value) == CALC_OK);
    assert(value == 120.0);
    assert(calculator_engine_eval_real(&engine, "mix(2,1,3)", false, 0.0, &value) == CALC_OK);
    assert(near(value, 2.0 + 1.0 / 3.0, 1e-12));
    assert(calculator_engine_eval_real(&engine, "dms(1,30,0)", false, 0.0, &value) == CALC_OK);
    assert(near(value, 1.5, 1e-12));

    /* CN CW engineering symbols are numeric postfix scale factors. */
    assert(calculator_engine_eval_real(&engine, "500k", false, 0.0, &value) == CALC_OK);
    assert(value == 500000.0);
    assert(calculator_engine_eval_real(&engine, "999k+25k", false, 0.0, &value) == CALC_OK);
    assert(value == 1024000.0);
    assert(calculator_engine_eval_real(&engine, "1m+1μ+1n+1p+1f", false, 0.0, &value) == CALC_OK);
    assert(near(value, 0.001001001001001001, 1e-15));
    assert(calculator_engine_eval_real(&engine, "1G+1T+1P+1E", false, 0.0, &value) == CALC_OK);
    assert(value == 1.001001001e18);
    assert(calculator_engine_eval_real(&engine, "1µ", false, 0.0, &value) == CALC_OK);
    assert(value == 1.0e-6);
    assert(calculator_engine_eval_real(&engine, "5E2", false, 0.0, &value) == CALC_OK);
    assert(value == 500.0);
    assert(calculator_engine_eval_real(&engine, "2^3^2", false, 0.0, &value) == CALC_OK);
    assert(near(value, 512.0, 1e-12)); /* MathI power template is right nested */
    engine.display_settings.output = 1u; /* LineI/LineO */
    assert(calculator_engine_eval_real(&engine, "2^3^2", false, 0.0, &value) == CALC_OK);
    assert(near(value, 64.0, 1e-12)); /* LineI evaluates left to right */
    assert(calculator_engine_eval_real(&engine, "2^3k", false, 0.0, &value) == CALC_OK);
    assert(near(value, 8000.0, 1e-12)); /* power then engineering suffix */
    assert(calculator_engine_eval_real(&engine, "2^3!", false, 0.0, &value) == CALC_OK);
    assert(near(value, 40320.0, 1e-12)); /* factorial shares the priority level */
    assert(calculator_engine_eval_real(&engine, "3!^2", false, 0.0, &value) == CALC_OK);
    assert(near(value, 36.0, 1e-12));
    assert(calculator_engine_eval_real(&engine, "-2^2", false, 0.0, &value) == CALC_OK);
    assert(value == -4.0);
    assert(calculator_engine_eval_real(&engine, "2^-2", false, 0.0, &value) == CALC_OK);
    assert(near(value, 0.25, 1e-12));
    engine.display_settings.output = 0u;

    /* Extra memories X, Y, M evaluate like A-F. */
    assert(calculator_engine_set_variable(&engine, 'X', 4.0) == CALC_OK);
    assert(calculator_engine_set_variable(&engine, 'M', 9.0) == CALC_OK);
    assert(calculator_engine_eval_real(&engine, "X*M", false, 0.0, &value) == CALC_OK);
    assert(value == 36.0);
    assert(calculator_engine_eval_real(&engine, "M+", false, 0.0, &value) == CALC_ERROR_SYNTAX);

    /* SCI display format. */
    assert(calculator_engine_format_real_sci(12345.678, 4u, text, sizeof(text)) == CALC_OK);
    assert(strcmp(text, "1.2346e+4") == 0);
    assert(calculator_engine_format_real_sci(-0.00025, 2u, text, sizeof(text)) == CALC_OK);
    assert(strcmp(text, "-2.50e-4") == 0);

    assert(calculator_engine_eval_complex(&engine, "(1+2i)*(3-4i)", &complex_value) == CALC_OK);
    assert(near(complex_value.real, 11.0, 1e-10));
    assert(near(complex_value.imag, 2.0, 1e-10));
    assert(calculator_engine_eval_complex(&engine, "conj(3+4i)+arg(1+i)", &complex_value) == CALC_OK);
    assert(near(complex_value.real, 48.0, 1e-9));
    assert(near(complex_value.imag, -4.0, 1e-9));
    engine.angle = CALC_ANGLE_RAD;
    assert(calculator_engine_eval_complex(&engine, "ln(-1)", &complex_value) == CALC_OK);
    assert(near(complex_value.real, 0.0, 1e-12) &&
           near(complex_value.imag, 3.14159265358979323846, 1e-15));
    assert(calculator_engine_eval_complex(&engine, "arg(-1)", &complex_value) == CALC_OK);
    assert(near(complex_value.real, 3.14159265358979323846, 1e-15) &&
           complex_value.imag == 0.0);
    engine.angle = CALC_ANGLE_DEG;
    {
        static const char *const real_only[] = {
            "GCD(4+2i,2)", "LCM(4,2+i)", "Int(2+3i)",
            "Intg(2+3i)", "Frac(2+3i)", "fact(2+3i)",
            "mix(1+2i,1,3)", "dms(1+2i,30,0)", "Pol(3+4i,2)",
            "Rec(5,30+1i)", "deg(2+1i)"
        };
        for (size_t index = 0u; index < sizeof(real_only) / sizeof(real_only[0]); ++index) {
            calc_status_t status = calculator_engine_eval_complex(&engine,
                real_only[index], &complex_value);
            if (status != CALC_ERROR_DOMAIN)
                fprintf(stderr, "real-only complex case %s returned %d\n",
                        real_only[index], (int)status);
            assert(status == CALC_ERROR_DOMAIN);
        }
    }
    complex_value = calculator_engine_polar_to_rect(2.0, 60.0, CALC_ANGLE_DEG);
    assert(near(complex_value.real, 1.0, 1e-10));
    assert(near(complex_value.imag, sqrt(3.0), 1e-10));
    {
        double radius = 0.0;
        double theta = 0.0;
        calc_complex_t negative_axis = {-1.0, -0.0};
        calculator_engine_rect_to_polar(negative_axis, CALC_ANGLE_DEG,
                                        &radius, &theta);
        assert(radius == 1.0 && theta == 180.0);
        calculator_engine_rect_to_polar(negative_axis, CALC_ANGLE_RAD,
                                        &radius, &theta);
        assert(near(theta, 3.14159265358979323846, 1e-15));
        calculator_engine_rect_to_polar(negative_axis, CALC_ANGLE_GRA,
                                        &radius, &theta);
        assert(theta == 200.0);
        assert(calculator_engine_format_complex(negative_axis, CALC_ANGLE_DEG,
            true, text, sizeof(text)) == CALC_OK && strcmp(text, "1<180") == 0);
    }
}

static void test_cw_complex_numeric_range(void)
{
    calculator_engine_t engine;
    calc_complex_t value;
    calc_error_info_t error;
    calc_complex_t previous_complex = {3.0, 4.0};

    calculator_engine_init(&engine);
    engine.ans = 7.0;
    engine.complex_ans = previous_complex;
    assert(calculator_engine_eval_complex_cw_detailed(&engine, "1E100+i",
        &value, &error, false) == CALC_ERROR_OVERFLOW);
    assert(error.status == CALC_ERROR_OVERFLOW && engine.ans == 7.0 &&
           engine.complex_ans.real == 3.0 && engine.complex_ans.imag == 4.0);
    assert(calculator_engine_eval_complex_cw_detailed(&engine, "1E-100+i",
        &value, &error, false) == CALC_ERROR_OVERFLOW);
    assert(calculator_engine_eval_complex_cw_detailed(&engine, "1E-99+i",
        &value, &error, false) == CALC_OK);
    /* The reusable general evaluator stays unrestricted; the CW rule is an
       explicit front-end policy rather than a global engine limit. */
    assert(calculator_engine_eval_complex(&engine, "1E100+i", &value) == CALC_OK);
    assert(value.real == 1.0e100 && value.imag == 1.0);

    calculator_engine_init(&engine);
    assert(calculator_engine_eval_complex_cw_detailed(&engine, "9E99+9E99i",
        &value, &error, false) == CALC_OK);
    calculator_engine_init(&engine);
    engine.ans = 11.0;
    assert(calculator_engine_eval_complex_cw_detailed(&engine, "9E99+9E99i",
        &value, &error, true) == CALC_ERROR_OVERFLOW);
    assert(error.status == CALC_ERROR_OVERFLOW && engine.ans == 11.0);
    assert(calculator_engine_eval_complex_cw_detailed(&engine, "9E99*10/10",
        &value, &error, false) == CALC_ERROR_OVERFLOW);
    assert(error.status == CALC_ERROR_OVERFLOW && engine.ans == 11.0);
    assert(calculator_engine_eval_complex(&engine, "9E99*10/10", &value) == CALC_OK);
    assert(near(value.real, 9.0e99, 1e-14) && value.imag == 0.0);
    assert(calculator_engine_eval_complex_cw_detailed(&engine,
        "9.999999999E99", &value, &error, false) == CALC_OK);
    assert(near(value.real, 9.999999999e99, 1e-15) && value.imag == 0.0);

    {
        calc_decimal_t expected;
        calculator_engine_init(&engine);
        assert(calculator_engine_eval_simple_cw_decimal(&engine,
            "1/3", &expected) == CALC_OK);
        assert(calculator_engine_eval_complex_cw_detailed(&engine,
            "1/3", &value, &error, false) == CALC_OK);
        assert(value.imag == 0.0 &&
               memcmp(&engine.decimal_ans, &expected, sizeof(expected)) == 0 &&
               (engine.decimal_valid_mask & 1u) != 0u);
        /* Domain errors in the real-only Decimal subset must still reach the
           complex parser when the expression has a valid complex result. */
        engine.angle = CALC_ANGLE_RAD;
        assert(calculator_engine_eval_complex_cw_detailed(&engine,
            "ln(-1)", &value, &error, false) == CALC_OK);
        assert(value.real == 0.0 && near(value.imag, 3.141592653589793, 1e-15));
    }
}

static void test_cw_real_numeric_range(void)
{
    calculator_engine_t engine;
    calc_error_info_t error;
    double value = 0.0;

    calculator_engine_init(&engine);
    engine.ans = 17.0;
    assert(calculator_engine_eval_real_cw_detailed(&engine, "1E99", false,
        0.0, &value, &error) == CALC_OK);
    assert(value == 1.0e99);
    assert(calculator_engine_eval_real_cw_detailed(&engine, "1E-99", false,
        0.0, &value, &error) == CALC_OK);
    assert(value == 1.0e-99);
    assert(calculator_engine_eval_real_cw_detailed(&engine, "9.999999999E99",
        false, 0.0, &value, &error) == CALC_OK);
    engine.ans = 17.0;
    assert(calculator_engine_eval_real_cw_detailed(&engine, "9.9999999999E99",
        false, 0.0, &value, &error) == CALC_ERROR_OVERFLOW);
    assert(calculator_engine_eval_real_cw_detailed(&engine,
        "9.999999999E99*1.0000000001", false, 0.0, &value, &error) ==
        CALC_ERROR_OVERFLOW);
    assert(calculator_engine_eval_real_cw_detailed(&engine,
        "9.999999999E99*1.0000000001/1.0000000001", false, 0.0,
        &value, &error) == CALC_ERROR_OVERFLOW);
    assert(calculator_engine_eval_real_cw_detailed(&engine, "1E100", false,
        0.0, &value, &error) == CALC_ERROR_OVERFLOW);
    assert(error.status == CALC_ERROR_OVERFLOW && engine.ans != 1.0e100);
    assert(calculator_engine_eval_real_cw_detailed(&engine, "1E-100", false,
        0.0, &value, &error) == CALC_ERROR_OVERFLOW);
    assert(calculator_engine_eval_real_cw_detailed(&engine, "1E99*10/10",
        false, 0.0, &value, &error) == CALC_ERROR_OVERFLOW);
    assert(calculator_engine_eval_real_cw_detailed(&engine, "1E-99*0.1",
        false, 0.0, &value, &error) == CALC_ERROR_OVERFLOW);
    assert(calculator_engine_eval_real_cw_detailed(&engine, "1/0", false,
        0.0, &value, &error) == CALC_ERROR_DIVIDE_BY_ZERO);
    assert(error.status == CALC_ERROR_DIVIDE_BY_ZERO);
    assert(engine.ans == 17.0);

}

static void test_cw_numeric_result_node(void)
{
    calculator_engine_t engine;
    calc_error_info_t error;
    const char expression[] = "2*int(x,0,1)+3";
    const char failing[] = "int(x,0,1)+1/0";
    const char *node;
    double value = 0.0;
    size_t start;
    size_t end;
    calculator_engine_init(&engine);

    node = strstr(expression, "int(x,0,1)");
    assert(node != NULL);
    start = (size_t)(node - expression);
    end = start + strlen("int(x,0,1)");
    assert(calculator_engine_eval_real_cw_result_node(0u, &engine, expression,
        (uint16_t)start, (uint16_t)end, 4.0, &value, &error) ==
        CALC_ERROR_ARGUMENT);
    {
        const char invalid_marker[] = {'1', 0x1d, '+', '2', '\0'};
        assert(calculator_engine_eval_real_cw_detailed(&engine,
            invalid_marker, false, 0.0, &value, &error) == CALC_ERROR_SYNTAX);
    }
    assert(calculator_engine_eval_real_cw_result_node(CALC_RESULT_NODE_ABI_VERSION,
        &engine, expression,
        (uint16_t)start, (uint16_t)end, 4.0, &value, &error) == CALC_OK);
    assert(value == 11.0 && engine.ans == 11.0);

    {
        const char implicit[] = "2int(x,0,1)";
        node = strstr(implicit, "int(x,0,1)");
        assert(node != NULL);
        start = (size_t)(node - implicit);
        end = start + strlen("int(x,0,1)");
        assert(calculator_engine_eval_real_cw_result_node(CALC_RESULT_NODE_ABI_VERSION,
            &engine, implicit,
            (uint16_t)start, (uint16_t)end, 4.0, &value, &error) == CALC_OK);
        assert(value == 8.0);
    }
    {
        const char nested[] = "sqrt(int(x,0,1))";
        node = strstr(nested, "int(x,0,1)");
        assert(node != NULL);
        start = (size_t)(node - nested);
        end = start + strlen("int(x,0,1)");
        assert(calculator_engine_eval_real_cw_result_node(
            CALC_RESULT_NODE_ABI_VERSION, &engine, nested,
            (uint16_t)start, (uint16_t)end, 9.0, &value, &error) == CALC_OK);
        assert(value == 3.0);
    }

    engine.ans = 42.0;
    node = strstr(failing, "int(x,0,1)");
    assert(node != NULL);
    start = (size_t)(node - failing);
    end = start + strlen("int(x,0,1)");
    assert(calculator_engine_eval_real_cw_result_node(CALC_RESULT_NODE_ABI_VERSION,
        &engine, failing,
        (uint16_t)start, (uint16_t)end, 1.0, &value, &error) ==
        CALC_ERROR_DIVIDE_BY_ZERO);
    assert(error.status == CALC_ERROR_DIVIDE_BY_ZERO);
    assert(error.position >= (size_t)(strstr(failing, "1/0") - failing));
    assert(engine.ans == 42.0);

    assert(calculator_engine_eval_real_cw_result_node(CALC_RESULT_NODE_ABI_VERSION,
        &engine, expression,
        (uint16_t)end, (uint16_t)start, 1.0, &value, &error) ==
        CALC_ERROR_ARGUMENT);
}

static void test_expression_stack_and_numeric_limits(void)
{
    calculator_engine_t engine;
    calc_error_info_t error;
    calc_complex_t complex;
    double value = 17.0;
    calculator_engine_init(&engine);
    assert(calculator_engine_eval_real_cw_detailed(&engine, "Rnd(Rnd(1))",
        false, 0.0, &value, &error) == CALC_OK && value == 1.0);
    assert(calculator_engine_eval_real_cw_detailed(&engine, "Rnd(Rnd(Rnd(1)))",
        false, 0.0, &value, &error) == CALC_ERROR_CAPACITY);
    assert(calculator_engine_eval_real_cw_detailed(&engine,
        "((((((((((((((((2))))))))))))))))", false, 0.0, &value, &error) == CALC_OK && value == 2.0);
    assert(calculator_engine_eval_complex_cw_detailed(&engine,
        "((((((((((((((((i))))))))))))))))", &complex, &error, false) == CALC_ERROR_CAPACITY);
    assert(calculator_engine_eval_complex_cw_detailed(&engine,
        "1/((((((((((((((((i))))))))))))))))", &complex, &error, false) == CALC_ERROR_CAPACITY);
    assert(calculator_engine_eval_complex_cw_detailed(&engine, "1E4294967296i",
        &complex, &error, false) == CALC_ERROR_OVERFLOW);
    assert(calculator_engine_eval_complex_cw_detailed(&engine, "1E-4294967296i",
        &complex, &error, false) == CALC_ERROR_OVERFLOW);
    assert(calculator_engine_eval_complex_cw_detailed(&engine, "(5+i-i) nCr 1.5",
        &complex, &error, false) == CALC_ERROR_DOMAIN);
    assert(engine.ans == 2.0);
    const uint32_t random_state = engine.random_state;
    assert(calculator_engine_eval_real_cw_detailed(&engine, "Ran#/0", false,
        0.0, &value, &error) == CALC_ERROR_DIVIDE_BY_ZERO);
    assert(engine.random_state == random_state && engine.ans == 2.0);
    assert(calculator_engine_eval_real_cw_detailed(&engine, "Ans+1", false,
        0.0, &value, &error) == CALC_OK && value == 3.0);
}

static void test_cw_multiple_numeric_result_nodes(void)
{
    calculator_engine_t engine;
    calc_error_info_t error;
    const char expression[] = "2+sum(x,1,3)*prod(x,1,3)";
    const char failing[] = "sum(x,1,2)+1/0+prod(x,1,2)";
    uint16_t starts[2];
    uint16_t ends[2];
    double nodes[2] = {6.0, 6.0};
    double value = 0.0;
    const char *first;
    const char *second;
    calculator_engine_init(&engine);
    first = strstr(expression, "sum(x,1,3)");
    second = strstr(expression, "prod(x,1,3)");
    assert(first != NULL && second != NULL);
    starts[0] = (uint16_t)(first - expression);
    ends[0] = (uint16_t)(starts[0] + strlen("sum(x,1,3)"));
    starts[1] = (uint16_t)(second - expression);
    ends[1] = (uint16_t)(starts[1] + strlen("prod(x,1,3)"));
    assert(calculator_engine_eval_real_cw_result_nodes(0u, &engine,
        expression, starts, ends, nodes, 2u, &value, &error) ==
        CALC_ERROR_ARGUMENT);
    assert(calculator_engine_eval_real_cw_result_nodes(
        CALC_RESULT_NODE_ABI_VERSION, &engine, expression,
        starts, ends, nodes, 2u, &value, &error) == CALC_OK);
    assert(value == 38.0 && engine.ans == 38.0);
    nodes[0] = 0.0;
    assert(calculator_engine_eval_real_cw_result_nodes(
        CALC_RESULT_NODE_ABI_VERSION, &engine, expression,
        starts, ends, nodes, 2u, &value, &error) == CALC_OK);
    assert(value == 2.0 && engine.ans == 2.0);

    engine.ans = 41.0;
    first = strstr(failing, "sum(x,1,2)");
    second = strstr(failing, "prod(x,1,2)");
    assert(first != NULL && second != NULL);
    starts[0] = (uint16_t)(first - failing);
    ends[0] = (uint16_t)(starts[0] + strlen("sum(x,1,2)"));
    starts[1] = (uint16_t)(second - failing);
    ends[1] = (uint16_t)(starts[1] + strlen("prod(x,1,2)"));
    nodes[0] = 3.0;
    nodes[1] = 2.0;
    assert(calculator_engine_eval_real_cw_result_nodes(
        CALC_RESULT_NODE_ABI_VERSION, &engine, failing,
        starts, ends, nodes, 2u, &value, &error) ==
        CALC_ERROR_DIVIDE_BY_ZERO);
    assert(error.status == CALC_ERROR_DIVIDE_BY_ZERO &&
        error.position == (size_t)(strstr(failing, "/0") - failing) &&
        engine.ans == 41.0);

    starts[1] = ends[0] - 1u;
    assert(calculator_engine_eval_real_cw_result_nodes(
        CALC_RESULT_NODE_ABI_VERSION, &engine, failing,
        starts, ends, nodes, 2u, &value, &error) == CALC_ERROR_ARGUMENT);

    {
        char dense[192];
        uint16_t dense_starts[19];
        uint16_t dense_ends[19];
        double dense_values[19];
        size_t used = 0u;
        for (uint8_t index = 0u; index < 19u; ++index) {
            static const char token[] = "sum(0,0,0)";
            dense_starts[index] = (uint16_t)used;
            memcpy(dense + used, token, sizeof(token) - 1u);
            used += sizeof(token) - 1u;
            dense_ends[index] = (uint16_t)used;
            dense_values[index] = 2.0;
        }
        dense[used] = '\0';
        assert(used == 190u);
        assert(calculator_engine_eval_real_cw_result_nodes(
            CALC_RESULT_NODE_ABI_VERSION, &engine, dense,
            dense_starts, dense_ends, dense_values, 19u, &value,
            &error) == CALC_OK);
        assert(value == 524288.0);
        assert(calculator_engine_eval_real_cw_result_nodes(
            CALC_RESULT_NODE_ABI_VERSION, &engine, dense,
            dense_starts, dense_ends, dense_values, 20u, &value,
            &error) == CALC_ERROR_ARGUMENT);
    }
    {
        char maximum[192];
        uint16_t start = 0u;
        uint16_t end = 1u;
        double node = 1.0;
        memset(maximum, '1', sizeof(maximum) - 1u);
        maximum[sizeof(maximum) - 1u] = '\0';
        assert(calculator_engine_eval_real_cw_result_nodes(
            CALC_RESULT_NODE_ABI_VERSION, &engine, maximum,
            &start, &end, &node, 1u, &value, &error) ==
            CALC_ERROR_CAPACITY);
        assert(error.status == CALC_ERROR_CAPACITY && engine.ans == value);
    }
    {
        char dense[192];
        uint16_t starts[21];
        uint16_t ends[21];
        double nodes[21];
        size_t used = 0u;
        for (uint8_t index = 0u; index < 21u; ++index) {
            static const char token[] = "d/dx(x,0)";
            starts[index] = (uint16_t)used;
            memcpy(dense + used, token, sizeof(token) - 1u);
            used += sizeof(token) - 1u;
            ends[index] = (uint16_t)used;
            nodes[index] = 2.0;
        }
        dense[used] = '\0';
        assert(used == 189u);
        assert(calculator_engine_eval_real_cw_result_nodes(
            CALC_RESULT_NODE_ABI_VERSION, &engine, dense,
            starts, ends, nodes, 21u, &value, &error) == CALC_OK);
        assert(value == 2097152.0);
        assert(calculator_engine_eval_real_cw_result_nodes(
            CALC_RESULT_NODE_ABI_VERSION, &engine, dense,
            starts, ends, nodes, 22u, &value, &error) ==
            CALC_ERROR_ARGUMENT);
    }
    {
        const char ans_expression[] = "Ans+int(x,0,1)";
        const char *node = strstr(ans_expression, "int(x,0,1)");
        uint16_t start;
        uint16_t end;
        calc_decimal_t decimal_node;
        assert(node != NULL);
        start = (uint16_t)(node - ans_expression);
        end = (uint16_t)(start + strlen("int(x,0,1)"));
        engine.ans = 7.0;
        assert(calculator_engine_sync_decimal_ans(&engine, 7.0) == CALC_OK);
        assert(calculator_engine_decimal_from_f64(0.5, &decimal_node) == CALC_OK);
        assert(calculator_engine_eval_real_cw_decimal_result_nodes(
            CALC_RESULT_NODE_ABI_VERSION, &engine, ans_expression,
            &start, &end, &decimal_node, 1u, &value, &error) == CALC_OK);
        assert(value == 7.5 && engine.ans == 7.5);
        decimal_node.digits[0] = 10u;
        assert(calculator_engine_eval_real_cw_decimal_result_nodes(
            CALC_RESULT_NODE_ABI_VERSION, &engine, ans_expression,
            &start, &end, &decimal_node, 1u, &value, &error) ==
            CALC_ERROR_ARGUMENT);
        assert(engine.ans == 7.5);
    }
}

static void test_cw_solve_obeys_real_exponent_range(void)
{
    calculator_engine_t engine;
    double root = 123.0;
    double residual = 456.0;

    calculator_engine_init(&engine);
    engine.ans = 19.0;
    assert(calculator_engine_solve_variable_cw(&engine,
        "A^2+1E100=0", 'A', 1.0, &root, &residual) ==
        CALC_ERROR_OVERFLOW);
    assert(root == 123.0 && residual == 456.0 && engine.ans == 19.0);
    assert(calculator_engine_solve_variable_cw(&engine,
        "A^2+1E99=0", 'A', 1.0, &root, &residual) ==
        CALC_ERROR_NOT_CONVERGED);
    assert(engine.ans == 19.0);
}

static void test_statistics_and_base(void)
{
    calc_statistics_t statistics;
    calc_statistics_summary_t summary;
    calc_regression_t regression;
    int32_t value;
    char text[40];
    calculator_statistics_clear(&statistics, true);
    for (unsigned index = 0u; index < CALC_ENGINE_STAT_CAPACITY; ++index) {
        assert(calculator_statistics_add(&statistics, (double)index,
                                         (double)(index * 2u)) == CALC_OK);
    }
    assert(statistics.count == 160u);
    assert(calculator_statistics_add(&statistics, 160.0, 320.0) ==
           CALC_ERROR_CAPACITY);
    /* Frequency data is weighted in place; it is not expanded to a 160-row
       temporary sample array.  Exercise the full editor row count at the
       largest representable frequency. */
    for (unsigned index = 0u; index < statistics.count; ++index)
        statistics.frequency[index] = UINT16_MAX;
    assert(calculator_statistics_summarize(&statistics, &summary) == CALC_OK);
    assert(summary.n == 160u * (size_t)UINT16_MAX);
    assert(near(summary.mean_x, 79.5, 1e-12));
    assert(calculator_statistics_regression(&statistics, CALC_REGRESSION_LINEAR,
                                             &regression) == CALC_OK);
    assert(near(regression.a, 0.0, 1e-9) && near(regression.b, 2.0, 1e-12));
    {
        double median = 0.0;
        assert(calculator_statistics_quantile(&statistics, 0.5, false,
                                              &median) == CALC_OK);
        assert(near(median, 79.5, 1e-12));
    }
    calculator_statistics_clear(&statistics, true);
    assert(calculator_statistics_add(&statistics, 1.0, 3.0) == CALC_OK);
    assert(calculator_statistics_add(&statistics, 2.0, 5.0) == CALC_OK);
    assert(calculator_statistics_add(&statistics, 3.0, 7.0) == CALC_OK);
    assert(calculator_statistics_summarize(&statistics, &summary) == CALC_OK);
    assert(summary.n == 3u && near(summary.mean_x, 2.0, 1e-12));
    assert(near(summary.population_variance_x, 2.0 / 3.0, 1e-12));
    assert(calculator_statistics_regression(&statistics, CALC_REGRESSION_LINEAR, &regression) == CALC_OK);
    assert(near(regression.a, 1.0, 1e-12) && near(regression.b, 2.0, 1e-12));
    assert(calculator_statistics_remove(&statistics, 1u) == CALC_OK && statistics.count == 2u);

    calculator_statistics_clear(&statistics, true);
    assert(calculator_statistics_add(&statistics, 0.0, 3.0) == CALC_OK);
    assert(calculator_statistics_add(&statistics, 1.0, 6.0) == CALC_OK);
    assert(calculator_statistics_add(&statistics, 2.0, 12.0) == CALC_OK);
    assert(calculator_statistics_regression(&statistics,
        CALC_REGRESSION_EXPONENTIAL_BASE, &regression) == CALC_OK);
    assert(near(regression.a, 3.0, 1e-12) && near(regression.b, 2.0, 1e-12));
    {
        double prediction = 0.0;
        double roots[2] = {0.0, 0.0};
        size_t root_count = 0u;
        assert(calculator_statistics_predict_y(&regression,
            CALC_REGRESSION_EXPONENTIAL_BASE, 3.0, &prediction) == CALC_OK);
        assert(near(prediction, 24.0, 1e-12));
        assert(calculator_statistics_predict_x(&regression,
            CALC_REGRESSION_EXPONENTIAL_BASE, 24.0, roots,
            &root_count) == CALC_OK);
        assert(root_count == 1u && near(roots[0], 3.0, 1e-12));
    }

    assert(calculator_base_parse("7FFFFFFF", 16u, &value) == CALC_OK && value == INT32_MAX);
    assert(calculator_base_calculate(0x0F, CALC_BASE_XNOR, 0x33, &value) == CALC_OK);
    assert(value == ~(0x0F ^ 0x33));
    assert(calculator_base_format(255, 2u, text, sizeof(text)) == CALC_OK);
    assert(strcmp(text, "11111111") == 0);
    assert(calculator_base_evaluate("1101 and 1011", 2u, &value) == CALC_OK);
    assert(value == 9);
    assert(calculator_base_evaluate("1101and1011", 2u, &value) == CALC_OK);
    assert(value == 9);
    assert(calculator_base_evaluate("Aand3", 16u, &value) == CALC_OK &&
           value == 2);
    assert(calculator_base_evaluate("b1010andb1100", 10u, &value) ==
           CALC_OK && value == 8);
    assert(calculator_base_evaluate("(A+5)*2 xor 3", 16u, &value) == CALC_OK);
    assert(value == 0x1D);
    assert(calculator_base_evaluate("Not(0)", 16u, &value) == CALC_OK && value == -1);
    assert(calculator_base_format(value, 16u, text, sizeof(text)) == CALC_OK &&
           strcmp(text, "FFFFFFFF") == 0);
    assert(calculator_base_evaluate("7FFFFFFF+1", 16u, &value) ==
           CALC_ERROR_OVERFLOW);
    assert(calculator_base_evaluate("Neg(1)", 2u, &value) == CALC_OK &&
           value == -1);
    assert(calculator_base_format(value, 2u, text, sizeof(text)) == CALC_OK &&
           strcmp(text, "11111111111111111111111111111111") == 0);
    assert(calculator_base_evaluate("d10+h10+b10+o10", 10u, &value) ==
           CALC_OK && value == 36);
    assert(calculator_base_evaluate("hFFFFFFFF", 10u, &value) ==
           CALC_OK && value == -1);
    assert(calculator_base_evaluate("D10", 16u, &value) ==
           CALC_OK && value == 0xD10);
    assert(calculator_base_parse("1111111111", 2u, &value) == CALC_OK && value == 1023);
    assert(calculator_base_parse("11111111111111111111111111111111", 2u,
                                 &value) == CALC_OK && value == -1);
    assert(calculator_base_parse("10000000000000000000000000000000", 2u,
                                 &value) == CALC_OK && value == INT32_MIN);
    assert(calculator_base_parse("100000000000000000000000000000000", 2u,
                                 &value) == CALC_ERROR_OVERFLOW);
    assert(calculator_base_parse("37777777777", 8u, &value) == CALC_OK &&
           value == -1);
    assert(calculator_base_parse("17777777777", 8u, &value) == CALC_OK &&
           value == INT32_MAX);
    assert(calculator_base_parse("40000000000", 8u, &value) ==
           CALC_ERROR_OVERFLOW);
    assert(calculator_base_parse("FFFFFFFF", 16u, &value) == CALC_OK &&
           value == -1);
    assert(calculator_base_parse("-1", 16u, &value) == CALC_ERROR_SYNTAX);
    assert(calculator_base_format(-1, 2u, text, sizeof(text)) == CALC_OK);
    assert(strcmp(text, "11111111111111111111111111111111") == 0);
    assert(calculator_base_format(-1, 8u, text, sizeof(text)) == CALC_OK);
    assert(strcmp(text, "37777777777") == 0);
    assert(calculator_base_format(INT32_MIN, 2u, text, sizeof(text)) == CALC_OK);
    assert(strcmp(text, "10000000000000000000000000000000") == 0);
}

static void test_equations_matrix_table_vector(void)
{
    const double coefficients[4][4] = {{2, 1}, {1, -1}};
    const double constants[4] = {5, 1};
    double solution[4] = {0};
    const double polynomial[5] = {1, 0, -5, 0, 4};
    const double repeated[5] = {1, -4, 6, -4, 1};
    calc_complex_t roots[4];
    calc_matrix_t a, inverse, product;
    const double matrix_values[4] = {4, 7, 2, 6};
    calculator_engine_t engine;
    calc_table_row_t rows[8];
    size_t count;
    calc_vector_t u, v, cross, unit;
    const double uv[3] = {1, 0, 0};
    const double vv[3] = {0, 1, 0};
    double scalar;
    calc_equation_solution_t equation;
    char equation_text[192];
    const char *linear_equations[4] = {
        "2*x+y=5",
        "x-1=y"
    };
    const char linear_variables[4] = {'x', 'y', 'z', 'w'};

    calculator_engine_init(&engine);
    assert(calculator_engine_solve_equation(&engine, "2*x^2=5*x-2", 0.0,
                                            &equation) == CALC_OK);
    assert(equation.polynomial && equation.degree == 2u && equation.root_count == 2u);
    assert(near(equation.roots[0].real, 0.5, 1e-7));
    assert(near(equation.roots[1].real, 2.0, 1e-7));
    assert(calculator_engine_format_equation_solution(&equation, CALC_ANGLE_DEG,
                                                      equation_text,
                                                      sizeof(equation_text)) == CALC_OK);
    assert(strstr(equation_text, "x1=0.50000000") != NULL);
    assert(strstr(equation_text, "\nx2=") != NULL);
    assert(strstr(equation_text, "x2=2") != NULL);
    assert(calculator_engine_solve_equation(&engine, "x^2-5*x+6", 0.0,
                                            &equation) == CALC_OK);
    assert(equation.root_count == 2u);
    assert(near(equation.roots[0].real, 2.0, 1e-7));
    assert(near(equation.roots[1].real, 3.0, 1e-7));
    assert(calculator_engine_solve_equation(&engine,
        "(x-1)*(x+2)+x^3=2*x^2-x+7", 1.0, &equation) == CALC_OK);
    assert(equation.polynomial && equation.degree == 3u);
    assert(calculator_engine_solve_equation(&engine, "(x+1)^2=x^2+2*x+1",
                                            0.0, &equation) == CALC_OK);
    assert(equation.type == CALC_EQUATION_ALL_REAL);
    assert(calculator_engine_solve_equation(&engine, "x+1=x+2", 0.0,
                                            &equation) == CALC_OK);
    assert(equation.type == CALC_EQUATION_NO_SOLUTION);
    engine.angle = CALC_ANGLE_RAD;
    assert(calculator_engine_solve_equation(&engine, "cos(x)=x", 0.7,
                                            &equation) == CALC_OK);
    assert(!equation.polynomial && equation.root_count == 1u);
    assert(near(equation.roots[0].real, 0.7390851332, 1e-8));
    assert(calculator_engine_solve_linear_system(&engine, linear_equations,
                                                 linear_variables, 2u,
                                                 solution) == CALC_OK);
    assert(near(solution[0], 2.0, 1e-12));
    assert(near(solution[1], 1.0, 1e-12));
    assert(calculator_engine_set_variable(&engine, 'A', 2.0) == CALC_OK);
    assert(calculator_engine_set_variable(&engine, 'B', 5.0) == CALC_OK);
    assert(calculator_engine_set_variable(&engine, 'C', 2.0) == CALC_OK);
    assert(calculator_engine_solve_equation(&engine, "Ax^2=Bx-C", 0.0,
                                            &equation) == CALC_OK);
    assert(near(equation.roots[0].real, 0.5, 1e-7));
    assert(near(equation.roots[1].real, 2.0, 1e-7));

    assert(calculator_solve_linear(2u, coefficients, constants, solution) == CALC_OK);
    assert(near(solution[0], 2.0, 1e-12) && near(solution[1], 1.0, 1e-12));
    assert(calculator_polynomial_roots(4u, polynomial, roots) == CALC_OK);
    assert(near(roots[0].real, -2.0, 1e-7));
    assert(near(roots[1].real, -1.0, 1e-7));
    assert(near(roots[2].real, 1.0, 1e-7));
    assert(near(roots[3].real, 2.0, 1e-7));
    assert(calculator_polynomial_roots(4u, repeated, roots) == CALC_OK);
    assert(near(roots[0].real, 1.0, 1e-3));
    assert(near(roots[3].real, 1.0, 1e-3));

    assert(calculator_matrix_set(&a, 2u, 2u, matrix_values) == CALC_OK);
    assert(calculator_matrix_inverse(&a, &inverse) == CALC_OK);
    assert(calculator_matrix_multiply(&a, &inverse, &product) == CALC_OK);
    assert(near(product.value[0][0], 1.0, 1e-10));
    assert(near(product.value[1][1], 1.0, 1e-10));
    assert(calculator_matrix_determinant(&a, &scalar) == CALC_OK && near(scalar, 10.0, 1e-12));

    calculator_engine_init(&engine);
    assert(calculator_table_generate(&engine, "x^2", "x+1", -1, 1, 0.5,
                                     rows, 8u, &count) == CALC_OK);
    assert(count == 5u && near(rows[2].f, 0.0, 1e-12) && near(rows[4].g, 2.0, 1e-12));

    assert(calculator_vector_set(&u, 3u, uv) == CALC_OK);
    assert(calculator_vector_set(&v, 3u, vv) == CALC_OK);
    assert(calculator_vector_cross(&u, &v, &cross) == CALC_OK && near(cross.value[2], 1.0, 1e-12));
    assert(calculator_vector_dot(&u, &v, &scalar) == CALC_OK && near(scalar, 0.0, 1e-12));
    assert(calculator_vector_angle(&u, &v, CALC_ANGLE_DEG, &scalar) == CALC_OK && near(scalar, 90.0, 1e-12));
    assert(calculator_vector_normalize(&cross, &unit) == CALC_OK && near(unit.value[2], 1.0, 1e-12));
}

static void test_inequality_and_ratio(void)
{
    double polynomial[5] = {1, 0, -1, 0, 0};
    calc_inequality_solution_t intervals;
    double x;
    assert(calculator_solve_inequality(2u, polynomial, CALC_RELATION_LESS_EQUAL,
                                       &intervals) == CALC_OK);
    assert(intervals.count == 1u);
    assert(near(intervals.interval[0].lower, -1.0, 1e-8));
    assert(near(intervals.interval[0].upper, 1.0, 1e-8));
    assert(intervals.interval[0].lower_closed && intervals.interval[0].upper_closed);
    polynomial[0] = 1.0;
    polynomial[1] = -2.0;
    polynomial[2] = 1.0; /* (x - 1)^2 has one isolated non-strict root. */
    assert(calculator_solve_inequality(2u, polynomial, CALC_RELATION_LESS_EQUAL,
                                       &intervals) == CALC_OK);
    assert(intervals.count == 1u && !intervals.empty && !intervals.all_real &&
           intervals.interval[0].lower == 1.0 &&
           intervals.interval[0].upper == 1.0 &&
           intervals.interval[0].lower_closed &&
           intervals.interval[0].upper_closed);
    assert(calculator_solve_inequality(2u, polynomial, CALC_RELATION_LESS,
                                       &intervals) == CALC_OK);
    assert(intervals.count == 0u && intervals.empty);

    polynomial[0] = 1.0;
    polynomial[1] = -2.00000001;
    polynomial[2] = 1.00000001;
    assert(calculator_solve_inequality(2u, polynomial, CALC_RELATION_LESS_EQUAL,
                                       &intervals) == CALC_OK);
    assert(intervals.count == 1u &&
           intervals.interval[0].upper - intervals.interval[0].lower > 0.0 &&
           intervals.interval[0].upper - intervals.interval[0].lower < 2e-8);

    polynomial[0] = 1.0;
    polynomial[1] = 0.0;
    polynomial[2] = -5.0;
    polynomial[3] = 0.0;
    polynomial[4] = 4.0; /* (x^2 - 1)(x^2 - 4) <= 0. */
    assert(calculator_solve_inequality(4u, polynomial, CALC_RELATION_LESS_EQUAL,
                                       &intervals) == CALC_OK);
    assert(intervals.count == 2u &&
           near(intervals.interval[0].lower, -2.0, 1e-10) &&
           near(intervals.interval[0].upper, -1.0, 1e-10) &&
           near(intervals.interval[1].lower, 1.0, 1e-10) &&
           near(intervals.interval[1].upper, 2.0, 1e-10));

    polynomial[0] = 1.0;
    polynomial[1] = 0.0;
    polynomial[2] = -2.0;
    polynomial[3] = 0.0;
    polynomial[4] = 1.0; /* (x^2 - 1)^2 <= 0: two isolated endpoints. */
    assert(calculator_solve_inequality(4u, polynomial, CALC_RELATION_LESS_EQUAL,
                                       &intervals) == CALC_OK);
    assert(intervals.count == 2u &&
           intervals.interval[0].lower == -1.0 &&
           intervals.interval[0].upper == -1.0 &&
           intervals.interval[1].lower == 1.0 &&
           intervals.interval[1].upper == 1.0);

    polynomial[0] = 0.0;
    polynomial[1] = 0.0;
    polynomial[2] = 0.0;
    polynomial[3] = 2.0;
    polynomial[4] = -4.0; /* Degree reduction: 2x - 4 <= 0. */
    assert(calculator_solve_inequality(4u, polynomial, CALC_RELATION_LESS_EQUAL,
                                       &intervals) == CALC_OK);
    assert(intervals.count == 1u && intervals.interval[0].lower_infinite &&
           near(intervals.interval[0].upper, 2.0, 1e-12) &&
           intervals.interval[0].upper_closed);

    memset(polynomial, 0, sizeof(polynomial));
    assert(calculator_solve_inequality(2u, polynomial, CALC_RELATION_LESS,
                                       &intervals) == CALC_OK);
    assert(intervals.empty && !intervals.all_real);
    assert(calculator_solve_inequality(2u, polynomial, CALC_RELATION_GREATER_EQUAL,
                                       &intervals) == CALC_OK);
    assert(intervals.all_real && !intervals.empty);

    polynomial[0] = 1.0;
    polynomial[1] = 0.0;
    polynomial[2] = 1.0;
    assert(calculator_solve_inequality(2u, polynomial, CALC_RELATION_GREATER_EQUAL,
                                       &intervals) == CALC_OK);
    assert(intervals.all_real && !intervals.empty);
    assert(calculator_ratio_solve_x_over_d(2, 3, 12, &x) == CALC_OK && near(x, 8, 1e-12));
    assert(calculator_ratio_solve_c_over_x(2, 3, 8, &x) == CALC_OK && near(x, 12, 1e-12));
    assert(calculator_ratio_solve_x_over_d(0.0, 2.0, 12.0, &x) == CALC_OK &&
           x == 0.0);
    assert(calculator_ratio_solve_x_over_d(2.0, 1e-20, 12.0, &x) == CALC_OK &&
           near(x / 2.4e21, 1.0, 1e-12));
    assert(calculator_ratio_solve_x_over_d(2.0, 0.0, 12.0, &x) ==
           CALC_ERROR_DIVIDE_BY_ZERO);
    assert(calculator_ratio_solve_c_over_x(1.0, 0.0, 3.0, &x) == CALC_OK &&
           x == 0.0);
    assert(calculator_ratio_solve_c_over_x(1e-20, 3.0, 8.0, &x) == CALC_OK &&
           near(x / 2.4e21, 1.0, 1e-12));
    assert(calculator_ratio_solve_c_over_x(0.0, 3.0, 8.0, &x) ==
           CALC_ERROR_DIVIDE_BY_ZERO);
    assert(calculator_ratio_solve_x_over_d(NAN, 2.0, 12.0, &x) ==
           CALC_ERROR_ARGUMENT);
    assert(calculator_ratio_solve_c_over_x(1.0, 2.0, INFINITY, &x) ==
           CALC_ERROR_ARGUMENT);
}

static void test_fixed_extension_format(void)
{
    char text[32];
    assert(calculator_engine_format_real_fixed(1.25, 6u, text,
                                               sizeof(text)) == CALC_OK);
    assert(strcmp(text, "1.250000") == 0);
    assert(calculator_engine_format_real_fixed(-0.125, 3u, text,
                                               sizeof(text)) == CALC_OK);
    assert(strcmp(text, "-0.125") == 0);
}

static void test_cw_basics(void)
{
    calculator_engine_t engine;
    char text[192];
    double value;
    unsigned index;
    calculator_engine_init(&engine);
    assert(calculator_engine_eval_real(&engine, "logbase(2,32)+mod(17,5)", false, 0, &value) == CALC_OK);
    assert(near(value, 7, 1e-12));
    assert(calculator_engine_eval_real(&engine, "2+sum(x^2,1,3)", false, 0, &value) == CALC_OK && near(value,16,1e-12));
    assert(calculator_engine_eval_real(&engine, "2+prod(x,1,4)", false, 0, &value) == CALC_OK && near(value,26,1e-12));
    assert(calculator_engine_eval_real(&engine, "2+d/dx(x^3,2)", false, 0, &value) == CALC_OK && near(value,14,1e-7));
    assert(calculator_engine_eval_real(&engine, "2+int(x,0,2)", false, 0, &value) == CALC_OK && near(value,4,1e-8));
    assert(calculator_engine_eval_real(&engine, "root(3,-8)", false, 0, &value) == CALC_OK && near(value, -2, 1e-12));
    assert(calculator_engine_eval_real(&engine, "mix(-1,2,3)", false, 0, &value) == CALC_OK && near(value, -5.0/3.0, 1e-12));
    assert(calculator_engine_eval_real(&engine, "dms(-12,30,0)", false, 0, &value) == CALC_OK && near(value, -12.5, 1e-12));
    assert(calculator_engine_eval_real(&engine, "dms(85,12)", false, 0, &value) == CALC_OK && near(value, 85.2, 1e-12));
    assert(calculator_engine_eval_real(&engine, "dms(85,60,0)", false, 0, &value) == CALC_ERROR_DOMAIN);
    assert(calculator_engine_eval_real(&engine, "dms(85,12,60)", false, 0, &value) == CALC_ERROR_DOMAIN);
    assert(calculator_engine_is_dms_angle_sum("(dms(85,12,0)-dms(17,24,36))+dms(0,0,43)"));
    assert(calculator_engine_is_dms_angle_sum("-dms(85,12)"));
    assert(!calculator_engine_is_dms_angle_sum("sin(dms(30,0,0))"));
    assert(!calculator_engine_is_dms_angle_sum("dms(sin(30),0,0)"));
    assert(!calculator_engine_is_dms_angle_sum("dms(1,0,0)/dms(2,0,0)"));
    assert(!calculator_engine_is_dms_angle_sum("fooddms(1,0,0)"));
    assert(calculator_engine_set_variable(&engine, 'Y', 7.0) == CALC_OK);
    assert(calculator_engine_set_variable(&engine, 'Z', 4.0) == CALC_OK);
    assert(calculator_engine_eval_real(&engine, "y+z", false, 0, &value) == CALC_OK && value == 11.0);
    for (index = 1u; index <= 47u; ++index) {
        (void)snprintf(text, sizeof(text), "const(%u)", index);
        assert(calculator_engine_eval_real(&engine, text, false, 0, &value) == CALC_OK);
        assert(value != 0.0 && isfinite(value));
        assert(calculator_engine_format_real(value, text, sizeof(text)) == CALC_OK);
        assert(strcmp(text, "0") != 0);
    }
    assert(calculator_engine_eval_real(&engine, "const(1)", false, 0, &value) == CALC_OK);
    assert(fabs(value / 6.62607015e-34 - 1.0) < 1e-14);
    assert(calculator_engine_eval_real(&engine, "const(0)", false, 0, &value) == CALC_ERROR_ARGUMENT);
    assert(calculator_engine_eval_real(&engine, "const(1.5)", false, 0, &value) == CALC_ERROR_ARGUMENT);
    for (index = 1u; index <= 39u; index += 2u) {
        (void)snprintf(text, sizeof(text), "conv(conv(-12.5,%u),%u)", index, index + 1u);
        assert(calculator_engine_eval_real(&engine, text, false, 0, &value) == CALC_OK && near(value, -12.5, 1e-12));
    }
    assert(calculator_engine_eval_real(&engine, "conv(32,39)", false, 0, &value) == CALC_OK && value == 0.0);
    assert(calculator_engine_eval_real(&engine, "conv(100,40)", false, 0, &value) == CALC_OK && value == 212.0);
    assert(calculator_engine_format_exact("sqrt(2)+sqrt(8)", text, sizeof(text)) == CALC_OK && strcmp(text, "3sqrt(2)") == 0);
    assert(calculator_engine_format_standard_mode("sin(60)+tan(75)", CALC_ANGLE_DEG,
        true, text, sizeof(text)) == CALC_OK &&
        strcmp(text, "\x1e" "3sqrt(3)+4\x1f/\x1e" "2\x1f") == 0);
    assert(calculator_engine_format_standard_mode("sin(15)", CALC_ANGLE_DEG,
        true, text, sizeof(text)) == CALC_OK &&
        strcmp(text, "\x1e" "sqrt(6)-sqrt(2)\x1f/\x1e" "4\x1f") == 0);
    assert(calculator_engine_format_standard_mode("sin(-15)", CALC_ANGLE_DEG,
        true, text, sizeof(text)) == CALC_OK &&
        strcmp(text, "\x1e" "-sqrt(6)+sqrt(2)\x1f/\x1e" "4\x1f") == 0);
    assert(calculator_engine_format_standard_mode("sin(165)", CALC_ANGLE_DEG,
        true, text, sizeof(text)) == CALC_OK &&
        strcmp(text, "\x1e" "sqrt(6)-sqrt(2)\x1f/\x1e" "4\x1f") == 0);
    assert(calculator_engine_format_standard_mode("sin(195)", CALC_ANGLE_DEG,
        true, text, sizeof(text)) == CALC_OK &&
        strcmp(text, "\x1e" "-sqrt(6)+sqrt(2)\x1f/\x1e" "4\x1f") == 0);
    assert(calculator_engine_format_standard_mode("sin(375)", CALC_ANGLE_DEG,
        true, text, sizeof(text)) == CALC_OK &&
        strcmp(text, "\x1e" "sqrt(6)-sqrt(2)\x1f/\x1e" "4\x1f") == 0);
    assert(calculator_engine_format_standard_mode("cos(15)", CALC_ANGLE_DEG,
        true, text, sizeof(text)) == CALC_OK &&
        strcmp(text, "\x1e" "sqrt(6)+sqrt(2)\x1f/\x1e" "4\x1f") == 0);
    assert(calculator_engine_format_standard_mode("tan(15)", CALC_ANGLE_DEG,
        true, text, sizeof(text)) == CALC_OK && strcmp(text, "2-sqrt(3)") == 0);
    assert(calculator_engine_format_standard_mode("sin(pi/12)", CALC_ANGLE_RAD,
        true, text, sizeof(text)) == CALC_OK &&
        strcmp(text, "\x1e" "sqrt(6)-sqrt(2)\x1f/\x1e" "4\x1f") == 0);
    assert(calculator_engine_format_standard_mode("sin(50/3)", CALC_ANGLE_GRA,
        true, text, sizeof(text)) == CALC_OK &&
        strcmp(text, "\x1e" "sqrt(6)-sqrt(2)\x1f/\x1e" "4\x1f") == 0);
    assert(calculator_engine_format_standard_mode("tan(90)", CALC_ANGLE_DEG,
        true, text, sizeof(text)) == CALC_ERROR_DOMAIN);
    assert(calculator_engine_format_exact("sin(16)", text, sizeof(text)) == CALC_ERROR_DOMAIN);
    assert(calculator_engine_eval_real(&engine, "sin(16)", false, 0.0,
        &value) == CALC_OK && near(value, sin(16.0 * M_PI / 180.0), 1e-12));
    assert(calculator_engine_format_exact("(1+sqrt(2))^2", text, sizeof(text)) == CALC_OK && strcmp(text, "3+2sqrt(2)") == 0);
    assert(calculator_engine_format_exact("pi/6", text, sizeof(text)) == CALC_OK && strcmp(text, "\x1e" "1\x1f/\x1e" "6\x1f" "pi") == 0);
    assert(calculator_engine_format_exact("0.5", text, sizeof(text)) == CALC_OK &&
        strcmp(text, "\x1e" "1\x1f/\x1e" "2\x1f") == 0);
    assert(calculator_engine_format_exact(".1+.2", text, sizeof(text)) == CALC_OK &&
        strcmp(text, "\x1e" "3\x1f/\x1e" "10\x1f") == 0);
    assert(calculator_engine_format_exact("sqrt(0.25)", text, sizeof(text)) == CALC_OK &&
        strcmp(text, "\x1e" "1\x1f/\x1e" "2\x1f") == 0);
    assert(calculator_engine_format_exact("cbrt(8)", text, sizeof(text)) == CALC_OK &&
        strcmp(text, "2") == 0);
    assert(calculator_engine_format_exact("cbrt(-8)", text, sizeof(text)) == CALC_OK &&
        strcmp(text, "-2") == 0);
    assert(calculator_engine_format_exact("cbrt(8/27)", text, sizeof(text)) == CALC_OK &&
        strcmp(text, "\x1e" "2\x1f/\x1e" "3\x1f") == 0);
    assert(calculator_engine_format_exact("cbrt(2)", text, sizeof(text)) == CALC_ERROR_DOMAIN);
    assert(calculator_engine_format_exact("2^(1/2)", text, sizeof(text)) == CALC_OK &&
        strcmp(text, "sqrt(2)") == 0);
    assert(calculator_engine_format_exact("2^(3/2)", text, sizeof(text)) == CALC_OK &&
        strcmp(text, "2sqrt(2)") == 0);
    assert(calculator_engine_format_exact("2^(-1/2)", text, sizeof(text)) == CALC_OK &&
        strcmp(text, "\x1e" "sqrt(2)\x1f/\x1e" "2\x1f") == 0);
    assert(calculator_engine_format_exact("9^(1/2)", text, sizeof(text)) == CALC_OK &&
        strcmp(text, "3") == 0);
    assert(calculator_engine_format_standard_mode("2^(2/4)", CALC_ANGLE_DEG,
        false, text, sizeof(text)) == CALC_OK && strcmp(text, "sqrt(2)") == 0);
    assert(calculator_engine_format_exact("8^(1/3)", text, sizeof(text)) == CALC_OK &&
        strcmp(text, "2") == 0);
    assert(calculator_engine_format_exact("16^(1/4)", text, sizeof(text)) == CALC_OK &&
        strcmp(text, "2") == 0);
    assert(calculator_engine_format_exact("64^(1/6)", text, sizeof(text)) == CALC_OK &&
        strcmp(text, "2") == 0);
    assert(calculator_engine_format_exact("(-8)^(1/3)", text, sizeof(text)) == CALC_OK &&
        strcmp(text, "-2") == 0);
    assert(calculator_engine_format_exact("2^(1/3)", text, sizeof(text)) == CALC_ERROR_DOMAIN);
    assert(calculator_engine_format_exact("1/(sqrt(2)+sqrt(3))",
        text, sizeof(text)) == CALC_OK && strcmp(text, "-sqrt(2)+sqrt(3)") == 0);
    assert(calculator_engine_format_exact("1/(sqrt(3)+sqrt(2))",
        text, sizeof(text)) == CALC_OK && strcmp(text, "sqrt(3)-sqrt(2)") == 0);
    assert(calculator_engine_format_exact("1.", text, sizeof(text)) == CALC_OK &&
        strcmp(text, "1") == 0);
    assert(calculator_engine_format_exact("1.25E2", text, sizeof(text)) == CALC_OK &&
        strcmp(text, "125") == 0);
    assert(calculator_engine_format_exact("1.25E-1", text, sizeof(text)) == CALC_OK &&
        strcmp(text, "\x1e" "1\x1f/\x1e" "8\x1f") == 0);
    assert(calculator_engine_format_standard_mode("234/678", CALC_ANGLE_DEG,
        false, text, sizeof(text)) == CALC_OK &&
        strcmp(text, "\x1e" "234\x1f/\x1e" "678\x1f") == 0);
    assert(calculator_engine_format_standard_mode("234/678", CALC_ANGLE_DEG,
        true, text, sizeof(text)) == CALC_OK &&
        strcmp(text, "\x1e" "39\x1f/\x1e" "113\x1f") == 0);
    {
        double simplified;
        int64_t factor;
        assert(calculator_engine_simplify_fraction("234/678", CALC_ANGLE_DEG,
            0, text, sizeof(text), &simplified, &factor) == CALC_OK);
        assert(factor == 2 && fabs(simplified - 117.0 / 339.0) < 1e-15);
        assert(strstr(text, "F=2") != NULL && strstr(text, "117") != NULL &&
               strstr(text, "339") != NULL);
        assert(calculator_engine_simplify_fraction("234/678", CALC_ANGLE_DEG,
            3, text, sizeof(text), &simplified, &factor) == CALC_OK);
        assert(factor == 3 && fabs(simplified - 78.0 / 226.0) < 1e-15);
        assert(calculator_engine_simplify_fraction("5/12", CALC_ANGLE_DEG,
            0, text, sizeof(text), &simplified, &factor) == CALC_ERROR_DOMAIN);
    }
    assert(calculator_engine_format_exact("0.333333333333", text, sizeof(text)) == CALC_ERROR_DOMAIN);
    assert(calculator_engine_format_exact("sqrt(2)", text, 3u) == CALC_ERROR_CAPACITY);
    assert(calculator_engine_format_special(360, 5u, text, sizeof(text)) == CALC_OK && strcmp(text, "2^3*3^2*5") == 0);
    assert(calculator_engine_format_special(-7.0/3.0, 3u, text, sizeof(text)) == CALC_OK && strcmp(text, "-2 \x1e" "1\x1f/\x1e" "3\x1f") == 0);
    assert(calculator_engine_format_special(-12.5, 4u, text, sizeof(text)) == CALC_OK && strstr(text, "12°30'0\"") != NULL);
    assert(calculator_engine_format_norm(1.0/200.0,false,text,sizeof(text)) == CALC_OK && strcmp(text,"5e-3") == 0);
    assert(calculator_engine_format_norm(1.0/200.0,true,text,sizeof(text)) == CALC_OK && strcmp(text,"0.005") == 0);
    assert(calculator_engine_format_norm(1.0/3.0,false,text,sizeof(text)) == CALC_OK && strcmp(text,"0.3333333333") == 0);
    assert(calculator_engine_format_norm(1.23456789e-9,true,text,sizeof(text)) == CALC_OK && strcmp(text,"0.00000000123456789") == 0);
    assert(calculator_engine_format_norm(0.01,false,text,sizeof(text)) == CALC_OK && strcmp(text,"0.01") == 0);
    assert(calculator_engine_format_norm(0.00999999999,false,text,sizeof(text)) == CALC_OK && strcmp(text,"9.99999999e-3") == 0);
    assert(calculator_engine_format_norm(0.001,true,text,sizeof(text)) == CALC_OK && strcmp(text,"0.001") == 0);
    assert(calculator_engine_format_norm(0.000999999999,true,text,sizeof(text)) == CALC_OK && strcmp(text,"0.000999999999") == 0);
    assert(calculator_engine_format_norm(1.0e-9,true,text,sizeof(text)) == CALC_OK && strcmp(text,"0.000000001") == 0);
    assert(calculator_engine_format_norm(0.999999999e-9,true,text,sizeof(text)) == CALC_OK && strcmp(text,"9.99999999e-10") == 0);
    assert(calculator_engine_format_norm(9999999999.0,false,text,sizeof(text)) == CALC_OK && strcmp(text,"9999999999") == 0);
    assert(calculator_engine_format_norm(1.0e10,false,text,sizeof(text)) == CALC_OK && strcmp(text,"1e+10") == 0);
    assert(calculator_engine_format_norm(-1.0e10,false,text,sizeof(text)) == CALC_OK && strcmp(text,"-1e+10") == 0);
    assert(calculator_engine_format_standard("sin(pi/6)",CALC_ANGLE_RAD,text,sizeof(text)) == CALC_OK);
    assert(calculator_engine_expand_functions("f(g(3))","x^2+1","2*x",text,sizeof(text)) == CALC_OK);
    assert(calculator_engine_eval_real(&engine,text,false,0,&value) == CALC_OK && near(value,37,1e-12));
    assert(calculator_engine_expand_functions("f(1)","f(x)","",text,sizeof(text)) != CALC_OK);
    strcpy(text, "log(8)+1");
    assert(calculator_engine_expand_functions(text, "", "", text, sizeof(text)) == CALC_OK);
    assert(strcmp(text, "log(8)+1") == 0);
    assert(calculator_engine_expand_functions(text, "", "", text + 1, sizeof(text) - 1u) == CALC_OK);
    assert(strcmp(text + 1, "log(8)+1") == 0);
    assert(calculator_engine_apply_rounding(text + 1, 0u, text, sizeof(text)) == CALC_OK);
    assert(strcmp(text, "log(8)+1") == 0);
    assert(calculator_engine_apply_rounding(text, 2u, text, 2u) == CALC_ERROR_CAPACITY);
    assert(strcmp(text, "log(8)+1") == 0);
    strcpy(text, "Rnd(1.2345)+Rnd(9.5,1)");
    assert(calculator_engine_apply_rounding(text, 2u, text, sizeof(text)) == CALC_OK);
    assert(strcmp(text, "Rnd(1.2345,2)+Rnd(9.5,1)") == 0);
}

static void test_versioned_solve_job_context(void)
{
    calculator_engine_t engine;
    union {
        double align;
        uint8_t bytes[512];
    } workspace;
    size_t context_size = calculator_engine_solve_job_size();
    size_t context_alignment = calculator_engine_solve_job_alignment();
    uint8_t state = CALC_NUMERIC_JOB_IDLE;
    uint16_t iterations = 0u;
    calc_status_t status = CALC_ERROR_ARGUMENT;
    double root = 0.0;
    double residual = 0.0;
    double stored = 0.0;
    calc_decimal_t exact_root;
    calc_decimal_t exact_residual;
    calc_decimal_t exact_initial;
    calc_decimal_t out_of_cw_range;
    calc_decimal_t saved_x;
    char decimal_roundtrip[48];

    calculator_engine_init(&engine);
    assert(context_size != 0u && context_size <= sizeof(workspace.bytes));
    assert(context_alignment != 0u &&
           ((uintptr_t)workspace.bytes % context_alignment) == 0u);
    assert(calculator_engine_solve_job_init(workspace.bytes, context_size,
        1u, &engine, "A^2+x-27", 'A', 4.0) == CALC_ERROR_ARGUMENT);
    assert(calculator_engine_solve_job_init(workspace.bytes, context_size,
        CALC_NUMERIC_JOB_ABI_VERSION + 1u, &engine, "A^2+x-27", 'A', 4.0) ==
        CALC_ERROR_ARGUMENT);
    assert(calculator_engine_solve_job_init(workspace.bytes, context_size - 1u,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "A^2+x-27", 'A', 4.0) ==
        CALC_ERROR_ARGUMENT);
    assert(calculator_engine_solve_job_init(workspace.bytes + 1u,
        sizeof(workspace.bytes) - 1u, CALC_NUMERIC_JOB_ABI_VERSION,
        &engine, "A^2+x-27", 'A', 4.0) == CALC_ERROR_ARGUMENT);

    assert(calculator_engine_set_variable(&engine, 'x', 5.0) == CALC_OK);
    assert(calculator_engine_solve_job_init(workspace.bytes, context_size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "A^2+x-27", 'A', 4.0) == CALC_OK);
    assert(calculator_engine_solve_job_result(workspace.bytes, &state,
        &iterations, &status, &root, &residual) == CALC_OK);
    assert(state == CALC_NUMERIC_JOB_RUNNING && iterations == 0u && root == 4.0 &&
           status == CALC_OK);

    assert(calculator_engine_solve_job_step(workspace.bytes, 1u, &state) == CALC_OK);
    assert(state == CALC_NUMERIC_JOB_RUNNING);
    for (unsigned step = 0u; state == CALC_NUMERIC_JOB_RUNNING && step < 100u; ++step)
        assert(calculator_engine_solve_job_step(workspace.bytes, 1u, &state) == CALC_OK);
    assert(state == CALC_NUMERIC_JOB_COMPLETE);
    assert(calculator_engine_solve_job_result(workspace.bytes, &state,
        &iterations, &status, &root, &residual) == CALC_OK);
    assert(status == CALC_OK && iterations > 0u &&
           fabs(root - sqrt(22.0)) < 1e-9 && fabs(residual) < 1e-9);
    assert(calculator_engine_get_variable(&engine, 'A', &stored) == CALC_OK &&
           fabs(stored - root) < 1e-12);
    assert(calculator_engine_get_variable(&engine, 'x', &stored) == CALC_OK &&
           stored == 5.0);

    engine.ans = 19.0;
    assert(calculator_engine_solve_job_init_cw(workspace.bytes, context_size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "A^2=9", 'A', 2.0) == CALC_OK);
    state = CALC_NUMERIC_JOB_RUNNING;
    for (unsigned step = 0u; state == CALC_NUMERIC_JOB_RUNNING && step < 16u;
         ++step)
        assert(calculator_engine_solve_job_step(workspace.bytes, 1u, &state) ==
               CALC_OK);
    assert(state == CALC_NUMERIC_JOB_COMPLETE);
    assert(calculator_engine_solve_job_result(workspace.bytes, &state,
        &iterations, &status, &root, &residual) == CALC_OK &&
        status == CALC_OK && fabs(root - 3.0) < 1e-8 &&
        fabs(residual) < 1e-9 && fabs(engine.ans - 3.0) < 1e-8);

    assert(calculator_engine_solve_job_init_cw(workspace.bytes, context_size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "y^2=16", 'y', 3.0) == CALC_OK);
    state = CALC_NUMERIC_JOB_RUNNING;
    for (unsigned step = 0u; state == CALC_NUMERIC_JOB_RUNNING && step < 16u;
         ++step)
        assert(calculator_engine_solve_job_step(workspace.bytes, 1u, &state) ==
               CALC_OK);
    assert(state == CALC_NUMERIC_JOB_COMPLETE);
    assert(calculator_engine_get_variable(&engine, 'y', &stored) == CALC_OK &&
           fabs(stored - 4.0) < 1e-8);
    assert(calculator_engine_get_variable(&engine, 'x', &stored) == CALC_OK &&
           stored == 5.0);

    assert(calculator_engine_solve_job_init_cw(workspace.bytes, context_size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "3*A-1=0", 'A', 0.2) == CALC_OK);
    assert(calculator_engine_solve_job_decimal_result(workspace.bytes,
        &exact_root, &exact_residual) == CALC_ERROR_ARGUMENT);
    state = CALC_NUMERIC_JOB_RUNNING;
    for (unsigned step = 0u; state == CALC_NUMERIC_JOB_RUNNING && step < 8u;
         ++step)
        assert(calculator_engine_solve_job_step(workspace.bytes, 1u, &state) ==
               CALC_OK);
    assert(state == CALC_NUMERIC_JOB_COMPLETE);
    assert(calculator_engine_solve_job_decimal_result(workspace.bytes,
        &exact_root, &exact_residual) == CALC_OK);
    assert(memcmp(&exact_root, &engine.decimal_variable[0],
                  sizeof(exact_root)) == 0);
    assert(exact_residual.sign != 0u && exact_residual.exponent <= -10);
    assert(engine.decimal_variable[0].sign == 1u &&
           engine.decimal_variable[0].exponent == -1);
    for (unsigned digit = 0u; digit < 15u; ++digit)
        assert(engine.decimal_variable[0].digits[digit] == 3u);
    assert(engine.decimal_ans.sign == 1u && engine.decimal_ans.exponent == -1);
    assert(memcmp(&engine.decimal_ans, &engine.decimal_variable[0],
                  sizeof(engine.decimal_ans)) == 0);

    assert(calculator_engine_eval_simple_cw_decimal(&engine,
        "0.10000000000000000000001", &exact_initial) == CALC_OK);
    assert(calculator_engine_decimal_to_roundtrip_text_v1(&exact_initial,
        decimal_roundtrip, sizeof(decimal_roundtrip)) == CALC_OK);
    {
        calc_decimal_t reparsed;
        assert(calculator_engine_eval_simple_cw_decimal(&engine,
            decimal_roundtrip, &reparsed) == CALC_OK &&
            memcmp(&reparsed, &exact_initial, sizeof(reparsed)) == 0);
    }
    memset(&out_of_cw_range, 0, sizeof(out_of_cw_range));
    out_of_cw_range.sign = 1u;
    out_of_cw_range.exponent = -100;
    out_of_cw_range.digits[0] = 1u;
    assert(calculator_engine_solve_job_init_cw_decimal_v1(workspace.bytes,
        context_size, CALC_SOLVE_DECIMAL_JOB_ABI_VERSION, &engine,
        "x-0.10000000000000000000001=0", 'x', &out_of_cw_range) ==
        CALC_ERROR_ARGUMENT);
    assert(calculator_engine_decimal_to_f64(&exact_initial, &root) == CALC_OK &&
           root == 0.1);
    assert(calculator_engine_solve_job_init_cw_decimal_v1(workspace.bytes,
        context_size, CALC_SOLVE_DECIMAL_JOB_ABI_VERSION + 1u, &engine,
        "x-0.10000000000000000000001=0", 'x', &exact_initial) ==
        CALC_ERROR_ARGUMENT);
    assert(calculator_engine_solve_job_init_cw_decimal_v1(workspace.bytes,
        context_size, CALC_SOLVE_DECIMAL_JOB_ABI_VERSION, &engine,
        "x-0.10000000000000000000001=0", 'x', &exact_initial) == CALC_OK);
    state = CALC_NUMERIC_JOB_IDLE;
    assert(calculator_engine_solve_job_step(workspace.bytes, 1u, &state) ==
           CALC_OK && state == CALC_NUMERIC_JOB_COMPLETE);
    assert(calculator_engine_solve_job_decimal_result(workspace.bytes,
        &exact_root, &exact_residual) == CALC_OK &&
        memcmp(&exact_root, &exact_initial, sizeof(exact_initial)) == 0 &&
        exact_residual.sign == 0u);

    assert(calculator_engine_eval_simple_cw_decimal(&engine, "0.2",
        &exact_initial) == CALC_OK);
    assert(calculator_engine_solve_job_init_cw_decimal_v1(workspace.bytes,
        context_size, CALC_SOLVE_DECIMAL_JOB_ABI_VERSION, &engine,
        "3*x-1=0", 'x', &exact_initial) == CALC_OK);
    state = CALC_NUMERIC_JOB_RUNNING;
    for (unsigned step = 0u; state == CALC_NUMERIC_JOB_RUNNING && step < 8u;
         ++step)
        assert(calculator_engine_solve_job_step(workspace.bytes, 1u, &state) ==
               CALC_OK);
    assert(state == CALC_NUMERIC_JOB_COMPLETE);
    assert(calculator_engine_solve_job_decimal_result(workspace.bytes,
        &exact_root, &exact_residual) == CALC_OK);
    assert(calculator_engine_decimal_to_f64(&exact_root, &root) == CALC_OK);
    assert(fabs(root - (1.0 / 3.0)) < 1e-15);
    assert(memcmp(&exact_root, &engine.decimal_extra_variable[0],
                  sizeof(exact_root)) == 0);
    assert(memcmp(&exact_root, &engine.decimal_ans, sizeof(exact_root)) == 0);
    assert(exact_residual.sign == 0u || exact_residual.exponent <= -10);

    {
        calc_decimal_t binary64_shadow;
        assert(calculator_engine_decimal_from_f64(engine.ans,
                                                   &binary64_shadow) == CALC_OK);
        assert(memcmp(&binary64_shadow, &engine.decimal_ans,
                      sizeof(binary64_shadow)) != 0);
    }
    assert(calculator_engine_set_variable(&engine, 'A', 3.0) == CALC_OK);

    engine.ans = 19.0;
    assert(calculator_engine_sync_decimal_ans(&engine, 19.0) == CALC_OK);
    assert(calculator_engine_solve_job_init_cw(workspace.bytes, context_size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "A*1E100-1=0", 'A', 1.0) ==
        CALC_OK);
    assert(calculator_engine_solve_job_step(workspace.bytes, 1u, &state) ==
           CALC_ERROR_OVERFLOW && state == CALC_NUMERIC_JOB_FAILED);
    assert(calculator_engine_solve_job_result(workspace.bytes, &state,
        &iterations, &status, &root, &residual) == CALC_OK);
    assert(status == CALC_ERROR_OVERFLOW && root == 1.0 && engine.ans == 19.0);

    engine.decimal_valid_mask &= (uint16_t)~1u;
    assert(calculator_engine_solve_job_init_cw(workspace.bytes, context_size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "Ans+x", 'x', 1.0) == CALC_OK);
    assert(calculator_engine_solve_job_step(workspace.bytes, 1u, &state) ==
           CALC_ERROR_UNSUPPORTED && state == CALC_NUMERIC_JOB_FAILED);
    assert(calculator_engine_solve_job_result(workspace.bytes, &state,
        &iterations, &status, &root, &residual) == CALC_OK &&
        status == CALC_ERROR_UNSUPPORTED && root == 1.0 && engine.ans == 19.0);
    engine.decimal_valid_mask |= 1u;

    assert(calculator_engine_solve_job_init(workspace.bytes, context_size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "A^2+1=0", 'A', 1.0) == CALC_OK);
    assert(calculator_engine_solve_job_step(workspace.bytes, 1u, &state) == CALC_OK &&
           state == CALC_NUMERIC_JOB_RUNNING);
    assert(calculator_engine_solve_job_cancel(workspace.bytes) == CALC_OK);
    assert(calculator_engine_solve_job_result(workspace.bytes, &state,
        &iterations, &status, &root, &residual) == CALC_OK);
    assert(state == CALC_NUMERIC_JOB_CANCELLED &&
           status == CALC_ERROR_CANCELLED && iterations == 1u && root == 0.0 &&
           residual == 1.0);
    assert(calculator_engine_solve_job_step(workspace.bytes, 1u, &state) ==
           CALC_ERROR_CANCELLED);

    assert(calculator_engine_solve_job_init(workspace.bytes, context_size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "A^3-1", 'A', 0.0) == CALC_OK);
    assert(calculator_engine_solve_job_step(workspace.bytes, 1u, &state) ==
           CALC_ERROR_NOT_CONVERGED);
    assert(state == CALC_NUMERIC_JOB_FAILED);
    assert(calculator_engine_solve_job_result(workspace.bytes, &state,
        &iterations, &status, &root, &residual) == CALC_OK &&
        root == 0.0 && residual == -1.0 && status == CALC_ERROR_NOT_CONVERGED);
    assert(calculator_engine_get_variable(&engine, 'A', &stored) == CALC_OK &&
           fabs(stored - 3.0) < 1e-9);
    assert(calculator_engine_get_variable(&engine, 'x', &stored) == CALC_OK &&
           fabs(stored - (1.0 / 3.0)) < 1e-15 &&
           memcmp(&engine.decimal_extra_variable[0], &exact_root,
                  sizeof(exact_root)) == 0);

    assert(calculator_engine_eval_simple_cw_decimal(&engine, "0",
        &exact_initial) == CALC_OK);
    saved_x = engine.decimal_extra_variable[0];
    assert(calculator_engine_solve_job_init_cw_decimal_v1(workspace.bytes,
        context_size, CALC_SOLVE_DECIMAL_JOB_ABI_VERSION, &engine,
        "x^3-1=0", 'x', &exact_initial) == CALC_OK);
    assert(calculator_engine_solve_job_step(workspace.bytes, 1u, &state) ==
           CALC_ERROR_NOT_CONVERGED && state == CALC_NUMERIC_JOB_FAILED);
    assert(calculator_engine_solve_job_decimal_result(workspace.bytes,
        &exact_root, &exact_residual) == CALC_ERROR_NOT_CONVERGED);
    assert(calculator_engine_solve_job_decimal_snapshot(workspace.bytes,
        &exact_root, &exact_residual) == CALC_OK && exact_root.sign == 0u &&
        exact_residual.sign == 2u && engine.ans == 19.0 &&
        memcmp(&engine.decimal_extra_variable[0], &saved_x,
               sizeof(saved_x)) == 0);
}

static void test_versioned_integrate_job_context(void)
{
    calculator_engine_t engine;
    union { double align; uint8_t bytes[4096]; } workspace;
    size_t size = calculator_engine_integrate_job_size();
    size_t alignment = calculator_engine_integrate_job_alignment();
    uint8_t state = CALC_NUMERIC_JOB_IDLE;
    uint16_t panels = 0u;
    calc_status_t status = CALC_ERROR_ARGUMENT;
    double value = 0.0;
    double synchronous = 0.0;
    calc_decimal_t exact_integral;
    calc_decimal_t malformed_endpoint = {0};
    calc_decimal_t valid_endpoint;
    calc_decimal_t cw_lower;
    calc_decimal_t cw_upper;

    calculator_engine_init(&engine);
    engine.ans = 42.0;
    assert(size > 0u && size <= sizeof(workspace.bytes));
    assert(alignment > 0u && (uintptr_t)workspace.bytes % alignment == 0u);
    assert(calculator_engine_integrate_job_init(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION + 1u, &engine, "sin(100*x)", 0.0, 1.0,
        1e-10) == CALC_ERROR_ARGUMENT);
    assert(calculator_engine_integrate_job_init(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "sqrt(x)", 0.0, 1.0,
        1e-10) == CALC_OK);
    assert(calculator_engine_integrate_job_step(workspace.bytes, 1u, &state) == CALC_OK);
    assert(state == CALC_NUMERIC_JOB_RUNNING);
    assert(calculator_engine_integrate_job_result(workspace.bytes, &state,
        &panels, &status, &value) == CALC_OK && panels == 1u);
    assert(calculator_engine_integrate_job_cancel(workspace.bytes) == CALC_OK);
    assert(calculator_engine_integrate_job_result(workspace.bytes, &state,
        &panels, &status, &value) == CALC_OK &&
        state == CALC_NUMERIC_JOB_CANCELLED && status == CALC_ERROR_CANCELLED &&
        panels == 1u);
    assert(calculator_engine_integrate_job_step(workspace.bytes, 1u, &state) ==
           CALC_ERROR_CANCELLED);
    assert(engine.ans == 42.0);

    assert(calculator_engine_integrate_job_init(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "sqrt(x)", -1.0, 1.0,
        1e-10) == CALC_OK);
    assert(calculator_engine_integrate_job_step(workspace.bytes, 1u, &state) ==
           CALC_ERROR_DOMAIN && state == CALC_NUMERIC_JOB_FAILED);
    assert(calculator_engine_integrate_job_result(workspace.bytes, &state,
        &panels, &status, &value) == CALC_OK && status == CALC_ERROR_DOMAIN &&
        engine.ans == 42.0);

    assert(calculator_engine_integrate_job_init(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "x^16", 0.0, 1.0,
        1e-10) == CALC_OK);
    for (unsigned i = 0u; state != CALC_NUMERIC_JOB_COMPLETE && i < 4096u; ++i)
        assert(calculator_engine_integrate_job_step(workspace.bytes, 1u, &state) == CALC_OK);
    assert(state == CALC_NUMERIC_JOB_COMPLETE);
    assert(calculator_engine_integrate_job_result(workspace.bytes, &state,
        &panels, &status, &value) == CALC_OK && status == CALC_OK && panels > 1u);
    assert(fabs(value - 1.0 / 17.0) < 1e-10);
    assert(calculator_engine_integrate_tolerance(&engine, "x^16", 0.0,
        1.0, 1e-10, &synchronous) == CALC_OK);
    assert(fabs(value - synchronous) < 1e-12);
    assert(fabs(engine.ans - value) < 1e-12);

    assert(calculator_engine_integrate_job_init(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "x^2", 2.0, -1.0, 1e-12) == CALC_OK);
    do {
        assert(calculator_engine_integrate_job_step(workspace.bytes, 8u, &state) == CALC_OK);
    } while (state == CALC_NUMERIC_JOB_RUNNING);
    assert(state == CALC_NUMERIC_JOB_COMPLETE);
    assert(calculator_engine_integrate_job_result(workspace.bytes, &state,
        &panels, &status, &value) == CALC_OK && fabs(value + 3.0) < 1e-12);
    assert(calculator_engine_integrate_job_init(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "x", 2.0, 2.0, 1e-10) == CALC_OK);
    assert(calculator_engine_integrate_job_step(workspace.bytes, 1u, &state) == CALC_OK &&
           state == CALC_NUMERIC_JOB_COMPLETE);
    assert(calculator_engine_integrate_job_result(workspace.bytes, &state,
        &panels, &status, &value) == CALC_OK && status == CALC_OK && value == 0.0);
    assert(fabs(engine.ans + 3.0) < 1e-12);
    assert(calculator_engine_integrate_job_init_cw(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "x", 0.0, 1.0,
        1e-12) == CALC_OK);
    do {
        assert(calculator_engine_integrate_job_step(workspace.bytes, 8u,
                                                     &state) == CALC_OK);
    } while (state == CALC_NUMERIC_JOB_RUNNING);
    assert(state == CALC_NUMERIC_JOB_COMPLETE);
    assert(calculator_engine_integrate_job_decimal_result(workspace.bytes,
        &exact_integral) == CALC_OK);
    assert(exact_integral.sign == 1u && exact_integral.exponent == -1 &&
           exact_integral.digits[0] == 5u && engine.decimal_ans.sign == 1u &&
           engine.decimal_ans.exponent == -1 && engine.decimal_ans.digits[0] == 5u);
    assert(calculator_engine_integrate_job_init_cw(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "x", 2.0, -1.0,
        1e-12) == CALC_OK);
    do {
        assert(calculator_engine_integrate_job_step(workspace.bytes, 8u,
                                                     &state) == CALC_OK);
    } while (state == CALC_NUMERIC_JOB_RUNNING);
    assert(state == CALC_NUMERIC_JOB_COMPLETE);
    assert(calculator_engine_integrate_job_decimal_result(workspace.bytes,
        &exact_integral) == CALC_OK);
    assert(exact_integral.sign == 2u && exact_integral.exponent == 0 &&
           exact_integral.digits[0] == 1u && exact_integral.digits[1] == 5u);
    assert(calculator_engine_eval_simple_cw_decimal(&engine, "0", &cw_lower) ==
           CALC_OK);
    assert(calculator_engine_eval_simple_cw_decimal(&engine, "1", &cw_upper) ==
           CALC_OK);
    assert(calculator_engine_integrate_job_init_cw_decimal(workspace.bytes,
        size, CALC_NUMERIC_JOB_ABI_VERSION, &engine, "x^16",
        &cw_lower, &cw_upper, 1e-10) == CALC_OK);
    state = CALC_NUMERIC_JOB_IDLE;
    for (unsigned i = 0u; state != CALC_NUMERIC_JOB_COMPLETE && i < 4096u; ++i)
        assert(calculator_engine_integrate_job_step(workspace.bytes, 1u,
            &state) == CALC_OK);
    assert(state == CALC_NUMERIC_JOB_COMPLETE);
    assert(calculator_engine_integrate_job_result(workspace.bytes, &state,
        &panels, &status, &value) == CALC_OK && status == CALC_OK && panels > 1u);
    assert(calculator_engine_integrate_job_decimal_result(workspace.bytes,
        &exact_integral) == CALC_OK && fabs(value - 1.0 / 17.0) < 1e-10);
    assert(calculator_engine_integrate_job_init_cw(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "x", 0.0, 1e100,
        1e-10) == CALC_ERROR_OVERFLOW);
    assert(fabs(engine.ans - 1.0 / 17.0) < 1e-12);
    malformed_endpoint.reserved = 1u;
    assert(calculator_engine_decimal_from_f64(1.0, &valid_endpoint) == CALC_OK);
    assert(calculator_engine_integrate_job_init_cw_decimal(workspace.bytes,
        size, CALC_NUMERIC_JOB_ABI_VERSION, &engine, "x",
        &malformed_endpoint, &valid_endpoint, 1e-10) == CALC_ERROR_ARGUMENT);
    assert(calculator_engine_integrate_job_init_cw(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "x+1E100", 0.0, 1.0,
        1e-10) == CALC_OK);
    assert(calculator_engine_integrate_job_step(workspace.bytes, 1u, &state) ==
           CALC_ERROR_OVERFLOW && state == CALC_NUMERIC_JOB_FAILED);
    assert(calculator_engine_integrate_job_result(workspace.bytes, &state,
        &panels, &status, &value) == CALC_OK &&
        status == CALC_ERROR_OVERFLOW &&
        fabs(engine.ans - 1.0 / 17.0) < 1e-12);

    engine.ans = 17.0;
    assert(calculator_engine_sync_decimal_ans(&engine, 17.0) == CALC_OK);
    engine.decimal_valid_mask &= (uint16_t)~1u;
    assert(calculator_engine_integrate_job_init_cw(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "Ans+x", 0.0, 1.0,
        1e-10) == CALC_OK);
    assert(calculator_engine_integrate_job_step(workspace.bytes, 1u, &state) ==
           CALC_ERROR_UNSUPPORTED && state == CALC_NUMERIC_JOB_FAILED);
    assert(calculator_engine_integrate_job_result(workspace.bytes, &state,
        &panels, &status, &value) == CALC_OK &&
        status == CALC_ERROR_UNSUPPORTED && engine.ans == 17.0);
}

static void test_decimal_integrate_job_v1(void)
{
    calculator_engine_t engine;
    union { max_align_t alignment; uint8_t bytes[8192]; } workspace;
    calc_decimal_t lower;
    calc_decimal_t upper;
    calc_decimal_t tolerance;
    calc_decimal_t result_decimal;
    size_t size = calculator_engine_integrate_job_decimal_v1_size();
    size_t alignment = calculator_engine_integrate_job_decimal_v1_alignment();
    uint8_t state = CALC_NUMERIC_JOB_IDLE;
    uint16_t panels = 0u;
    calc_status_t status = CALC_ERROR_ARGUMENT;
    double value = 0.0;

    calculator_engine_init(&engine);
    engine.ans = 42.0;
    assert(calculator_engine_eval_simple_cw_decimal(&engine, "0", &lower) ==
           CALC_OK);
    assert(calculator_engine_eval_simple_cw_decimal(&engine, "1", &upper) ==
           CALC_OK);
    assert(calculator_engine_eval_simple_cw_decimal(&engine, "1e-10",
        &tolerance) == CALC_OK);
    assert(size > 0u && size <= sizeof(workspace.bytes) && alignment > 0u &&
           (uintptr_t)workspace.bytes % alignment == 0u);
    assert(calculator_engine_integrate_job_init_cw_decimal_v1(
        workspace.bytes, size, CALC_INTEGRATE_DECIMAL_JOB_ABI_VERSION + 1u,
        &engine, "x^16", &lower, &upper, &tolerance) == CALC_ERROR_ARGUMENT);
    assert(calculator_engine_integrate_job_init_cw_decimal_v1(
        workspace.bytes, size, CALC_INTEGRATE_DECIMAL_JOB_ABI_VERSION,
        &engine, "x^16", &lower, &upper, &tolerance) == CALC_OK);
    assert(calculator_engine_integrate_job_step_cw_decimal_v1(
        workspace.bytes, 1u, &state) == CALC_OK &&
        state == CALC_NUMERIC_JOB_RUNNING);
    assert(calculator_engine_integrate_job_cancel_cw_decimal_v1(
        workspace.bytes) == CALC_OK);
    assert(calculator_engine_integrate_job_result_cw_decimal_v1(
        workspace.bytes, &state, &panels, &status, &value) == CALC_OK &&
        state == CALC_NUMERIC_JOB_CANCELLED &&
        status == CALC_ERROR_CANCELLED && panels == 1u && engine.ans == 42.0);

    assert(calculator_engine_integrate_job_init_cw_decimal_v1(
        workspace.bytes, size, CALC_INTEGRATE_DECIMAL_JOB_ABI_VERSION,
        &engine, "x^16", &lower, &upper, &tolerance) == CALC_OK);
    state = CALC_NUMERIC_JOB_IDLE;
    for (unsigned step = 0u; state != CALC_NUMERIC_JOB_COMPLETE && step < 4096u;
         ++step)
        assert(calculator_engine_integrate_job_step_cw_decimal_v1(
            workspace.bytes, 1u, &state) == CALC_OK);
    assert(state == CALC_NUMERIC_JOB_COMPLETE);
    assert(calculator_engine_integrate_job_result_cw_decimal_v1(
        workspace.bytes, &state, &panels, &status, &value) == CALC_OK &&
        status == CALC_OK && panels > 1u && fabs(value - 1.0 / 17.0) < 1e-10);
    assert(calculator_engine_integrate_job_decimal_result_cw_v1(
        workspace.bytes, &result_decimal) == CALC_OK &&
        memcmp(&engine.decimal_ans, &result_decimal, sizeof(result_decimal)) == 0);

    assert(calculator_engine_eval_simple_cw_decimal(&engine, "-1", &lower) ==
           CALC_OK);
    assert(calculator_engine_eval_simple_cw_decimal(&engine, "2", &upper) ==
           CALC_OK);
    assert(calculator_engine_eval_simple_cw_decimal(&engine, "1e-12",
        &tolerance) == CALC_OK);
    assert(calculator_engine_integrate_job_init_cw_decimal_v1(
        workspace.bytes, size, CALC_INTEGRATE_DECIMAL_JOB_ABI_VERSION,
        &engine, "x^2", &upper, &lower, &tolerance) == CALC_OK);
    do {
        assert(calculator_engine_integrate_job_step_cw_decimal_v1(
            workspace.bytes, 8u, &state) == CALC_OK);
    } while (state == CALC_NUMERIC_JOB_RUNNING);
    assert(state == CALC_NUMERIC_JOB_COMPLETE &&
           calculator_engine_integrate_job_decimal_result_cw_v1(
               workspace.bytes, &result_decimal) == CALC_OK &&
           result_decimal.sign == 2u && result_decimal.exponent == 0 &&
           result_decimal.digits[0] == 3u);

    engine.ans = 42.0;
    assert(calculator_engine_sync_decimal_ans(&engine, 42.0) == CALC_OK);
    assert(calculator_engine_eval_simple_cw_decimal(&engine, "1", &lower) ==
           CALC_OK);
    upper = lower;
    assert(calculator_engine_integrate_job_init_cw_decimal_v1(
        workspace.bytes, size, CALC_INTEGRATE_DECIMAL_JOB_ABI_VERSION,
        &engine, "x^2", &lower, &upper, &tolerance) == CALC_OK);
    assert(calculator_engine_integrate_job_step_cw_decimal_v1(
        workspace.bytes, 1u, &state) == CALC_OK &&
        state == CALC_NUMERIC_JOB_COMPLETE);
    assert(calculator_engine_integrate_job_decimal_result_cw_v1(
        workspace.bytes, &result_decimal) == CALC_OK && result_decimal.sign == 0u &&
        engine.ans == 0.0 && engine.decimal_ans.sign == 0u);

    assert(calculator_engine_eval_simple_cw_decimal(&engine, "Pol(3,4)",
        &result_decimal) == CALC_ERROR_UNSUPPORTED);
    assert(calculator_engine_eval_real_cw_detailed(&engine, "Pol(3,4)",
        false, 0.0, &value, NULL) == CALC_OK && value == 5.0);
}

static void test_versioned_derivative_job_context(void)
{
    calculator_engine_t engine;
    union { double align; uint8_t bytes[256]; } workspace;
    size_t size = calculator_engine_derivative_job_size();
    size_t alignment = calculator_engine_derivative_job_alignment();
    uint8_t state = CALC_NUMERIC_JOB_IDLE;
    uint8_t refinements = 0u;
    calc_status_t status = CALC_ERROR_ARGUMENT;
    double value = 0.0;
    double synchronous = 0.0;

    calculator_engine_init(&engine);
    engine.ans = 19.0;
    assert(size > 0u && size <= sizeof(workspace.bytes));
    assert(alignment > 0u && (uintptr_t)workspace.bytes % alignment == 0u);
    assert(calculator_engine_derivative_job_init(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "sin(x)", 0.0, 1e-22) == CALC_OK);
    assert(calculator_engine_derivative_job_step(workspace.bytes, 0u, &state) ==
           CALC_ERROR_ARGUMENT);
    assert(calculator_engine_derivative_job_step(workspace.bytes, 1u, &state) == CALC_OK &&
           state == CALC_NUMERIC_JOB_RUNNING);
    assert(calculator_engine_derivative_job_cancel(workspace.bytes) == CALC_OK);
    assert(calculator_engine_derivative_job_result(workspace.bytes, &state,
        &refinements, &status, &value) == CALC_OK &&
        state == CALC_NUMERIC_JOB_CANCELLED && status == CALC_ERROR_CANCELLED &&
        refinements == 1u && engine.ans == 19.0);
    assert(calculator_engine_derivative_job_step(workspace.bytes, 1u, &state) ==
           CALC_ERROR_CANCELLED);

    assert(calculator_engine_derivative_job_init(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "x^3", 2.0, 1e-10) == CALC_OK);
    for (unsigned i = 0u; state != CALC_NUMERIC_JOB_COMPLETE && i < 14u; ++i)
        assert(calculator_engine_derivative_job_step(workspace.bytes, 1u, &state) == CALC_OK);
    assert(state == CALC_NUMERIC_JOB_COMPLETE);
    assert(calculator_engine_derivative_job_result(workspace.bytes, &state,
        &refinements, &status, &value) == CALC_OK && status == CALC_OK && refinements >= 2u);
    assert(fabs(value - 12.0) < 1e-8);
    assert(calculator_engine_derivative_tolerance(&engine, "x^3", 2.0,
        1e-10, &synchronous) == CALC_OK);
    assert(fabs(value - synchronous) < 1e-12 && fabs(engine.ans - value) < 1e-12);

    engine.ans = 19.0;
    assert(calculator_engine_derivative_job_init(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "sqrt(x)", 0.0, 1e-10) == CALC_OK);
    assert(calculator_engine_derivative_job_step(workspace.bytes, 1u, &state) ==
           CALC_ERROR_DOMAIN && state == CALC_NUMERIC_JOB_FAILED);
    assert(calculator_engine_derivative_job_result(workspace.bytes, &state,
        &refinements, &status, &value) == CALC_OK &&
        status == CALC_ERROR_DOMAIN && engine.ans == 19.0);
    assert(calculator_engine_derivative_job_init_cw(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "x+1E100", 0.0, 1e-10) ==
        CALC_OK);
    assert(calculator_engine_derivative_job_step(workspace.bytes, 1u, &state) ==
           CALC_ERROR_OVERFLOW && state == CALC_NUMERIC_JOB_FAILED);
    assert(calculator_engine_derivative_job_result(workspace.bytes, &state,
        &refinements, &status, &value) == CALC_OK &&
        status == CALC_ERROR_OVERFLOW && engine.ans == 19.0);
    engine.decimal_valid_mask &= (uint16_t)~1u;
    assert(calculator_engine_derivative_job_init_cw(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "Ans+x", 0.0, 1e-10) ==
        CALC_OK);
    assert(calculator_engine_derivative_job_step(workspace.bytes, 1u, &state) ==
           CALC_ERROR_UNSUPPORTED && state == CALC_NUMERIC_JOB_FAILED);
    assert(calculator_engine_derivative_job_result(workspace.bytes, &state,
        &refinements, &status, &value) == CALC_OK &&
        status == CALC_ERROR_UNSUPPORTED && engine.ans == 19.0);
}

static void test_decimal_derivative_job_v1(void)
{
    calculator_engine_t engine;
    union { max_align_t alignment; uint8_t bytes[4096]; } workspace;
    calc_decimal_t x;
    calc_decimal_t tolerance;
    calc_decimal_t invalid_tolerance;
    calc_decimal_t result_decimal;
    size_t size = calculator_engine_derivative_job_decimal_v1_size();
    size_t alignment = calculator_engine_derivative_job_decimal_v1_alignment();
    uint8_t state = CALC_NUMERIC_JOB_IDLE;
    uint8_t refinements = 0u;
    calc_status_t status = CALC_ERROR_ARGUMENT;
    double value = 0.0;
    char result_text[64];

    calculator_engine_init(&engine);
    assert(calculator_engine_eval_simple_cw_decimal(&engine, "0.1", &x) ==
           CALC_OK);
    assert(calculator_engine_eval_simple_cw_decimal(&engine, "1e-16",
        &tolerance) == CALC_OK);
    assert(calculator_engine_eval_simple_cw_decimal(&engine, "-1e-16",
        &invalid_tolerance) == CALC_OK);
    assert(calculator_engine_derivative_job_init_cw_decimal_v1(
        workspace.bytes, size, CALC_DERIVATIVE_DECIMAL_JOB_ABI_VERSION,
        &engine, "x^2", &x, &invalid_tolerance) == CALC_ERROR_ARGUMENT);
    assert(calculator_engine_eval_simple_cw_decimal(&engine, "1e-23",
        &invalid_tolerance) == CALC_OK);
    assert(calculator_engine_derivative_job_init_cw_decimal_v1(
        workspace.bytes, size, CALC_DERIVATIVE_DECIMAL_JOB_ABI_VERSION,
        &engine, "x^2", &x, &invalid_tolerance) == CALC_ERROR_ARGUMENT);
    assert(size > 0u && size <= sizeof(workspace.bytes) && alignment > 0u &&
           (uintptr_t)workspace.bytes % alignment == 0u);
    assert(calculator_engine_derivative_job_init_cw_decimal_v1(
        workspace.bytes, size, CALC_DERIVATIVE_DECIMAL_JOB_ABI_VERSION + 1u,
        &engine, "x^2", &x, &tolerance) == CALC_ERROR_ARGUMENT);
    engine.ans = 19.0;
    assert(calculator_engine_derivative_job_init_cw_decimal_v1(
        workspace.bytes, size, CALC_DERIVATIVE_DECIMAL_JOB_ABI_VERSION,
        &engine, "x^2", &x, &tolerance) == CALC_OK);
    for (unsigned step = 0u; state != CALC_NUMERIC_JOB_COMPLETE && step < 14u;
         ++step) {
        assert(calculator_engine_derivative_job_step_decimal_v1(
            workspace.bytes, 1u, &state) == CALC_OK);
    }
    assert(state == CALC_NUMERIC_JOB_COMPLETE);
    assert(calculator_engine_derivative_job_result_decimal_v1(
        workspace.bytes, &state, &refinements, &status, &value) == CALC_OK &&
        state == CALC_NUMERIC_JOB_COMPLETE && status == CALC_OK &&
        refinements >= 2u && fabs(value - 0.2) < 1.0e-14);
    assert(calculator_engine_derivative_job_decimal_result_v1(
        workspace.bytes, &result_decimal) == CALC_OK);
    assert(memcmp(&engine.decimal_ans, &result_decimal,
                  sizeof(result_decimal)) == 0);
    assert(calculator_engine_format_decimal_real(&result_decimal, 0u,
        result_text, sizeof(result_text)) == CALC_OK &&
        strcmp(result_text, "0.2") == 0);

    engine.angle = CALC_ANGLE_RAD;
    assert(calculator_engine_eval_simple_cw_decimal(&engine, "0", &x) ==
           CALC_OK);
    assert(calculator_engine_eval_simple_cw_decimal(&engine, "1e-14",
        &tolerance) == CALC_OK);
    assert(calculator_engine_derivative_job_init_cw_decimal_v1(
        workspace.bytes, size, CALC_DERIVATIVE_DECIMAL_JOB_ABI_VERSION,
        &engine, "sin(x)", &x, &tolerance) == CALC_OK);
    state = CALC_NUMERIC_JOB_RUNNING;
    for (unsigned step = 0u; state == CALC_NUMERIC_JOB_RUNNING && step < 14u;
         ++step)
        assert(calculator_engine_derivative_job_step_decimal_v1(
            workspace.bytes, 1u, &state) == CALC_OK);
    assert(state == CALC_NUMERIC_JOB_COMPLETE);
    assert(calculator_engine_derivative_job_decimal_result_v1(
        workspace.bytes, &result_decimal) == CALC_OK);
    assert(calculator_engine_decimal_to_f64(&result_decimal, &value) ==
           CALC_OK && fabs(value - 1.0) < 1.0e-11);

    engine.ans = 19.0;
    assert(calculator_engine_derivative_job_init_cw_decimal_v1(
        workspace.bytes, size, CALC_DERIVATIVE_DECIMAL_JOB_ABI_VERSION,
        &engine, "x^2", &x, &tolerance) == CALC_OK);
    assert(calculator_engine_derivative_job_step_decimal_v1(
        workspace.bytes, 1u, &state) == CALC_OK &&
        state == CALC_NUMERIC_JOB_RUNNING);
    assert(calculator_engine_derivative_job_cancel_decimal_v1(
        workspace.bytes) == CALC_OK);
    assert(calculator_engine_derivative_job_result_decimal_v1(
        workspace.bytes, &state, &refinements, &status, &value) == CALC_OK &&
        state == CALC_NUMERIC_JOB_CANCELLED &&
        status == CALC_ERROR_CANCELLED && engine.ans == 19.0);
    assert(calculator_engine_derivative_job_step_decimal_v1(
        workspace.bytes, 1u, &state) == CALC_ERROR_CANCELLED);
    assert(calculator_engine_derivative_job_decimal_result_v1(
        workspace.bytes, &result_decimal) == CALC_ERROR_ARGUMENT);
}

static void test_versioned_sum_product_job_context(void)
{
    calculator_engine_t engine;
    union { double align; uint8_t bytes[4096]; } workspace;
    size_t size = calculator_engine_numeric_job_size();
    size_t alignment = calculator_engine_numeric_job_alignment();
    uint8_t state = CALC_NUMERIC_JOB_IDLE;
    uint64_t iterations = 0u;
    calc_status_t status = CALC_ERROR_ARGUMENT;
    double value = 0.0;
    double trig_sum_reference = 0.0;
    calc_decimal_t decimal_value;

    calculator_engine_init(&engine);
    engine.ans = 23.0;
    assert(size > 0u && size <= sizeof(workspace.bytes));
    assert(alignment > 0u && (uintptr_t)workspace.bytes % alignment == 0u);
    assert(calculator_engine_numeric_job_result_storage_offset() +
        CALC_NUMERIC_JOB_RESULT_NODE_CAPACITY * sizeof(calc_decimal_t) <= size);
    assert(calculator_engine_sum_product_job_init_cw(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION + 1u, &engine, "x^2", 1.0, 5.0,
        false) == CALC_ERROR_ARGUMENT);
    assert(calculator_engine_sum_product_job_init_cw(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "x^2", 1.0, 5.0,
        false) == CALC_OK);
    assert(calculator_engine_sum_product_job_step(workspace.bytes, 2u,
        &state) == CALC_OK && state == CALC_NUMERIC_JOB_RUNNING);
    assert(calculator_engine_sum_product_job_result(workspace.bytes, &state,
        &iterations, &status, &value) == CALC_OK && iterations == 2u &&
        value == 5.0 && engine.ans == 23.0);
    assert(calculator_engine_sum_product_job_cancel(workspace.bytes) == CALC_OK);
    assert(calculator_engine_sum_product_job_step(workspace.bytes, 1u,
        &state) == CALC_ERROR_CANCELLED);
    assert(calculator_engine_sum_product_job_result(workspace.bytes, &state,
        &iterations, &status, &value) == CALC_OK &&
        state == CALC_NUMERIC_JOB_CANCELLED &&
        status == CALC_ERROR_CANCELLED && iterations == 2u &&
        engine.ans == 23.0);

    assert(calculator_engine_sum_product_job_init_cw(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "x^2", 1.0, 5.0,
        false) == CALC_OK);
    do {
        assert(calculator_engine_sum_product_job_step(workspace.bytes, 2u,
            &state) == CALC_OK);
    } while (state == CALC_NUMERIC_JOB_RUNNING);
    assert(state == CALC_NUMERIC_JOB_COMPLETE);
    assert(calculator_engine_sum_product_job_result(workspace.bytes, &state,
        &iterations, &status, &value) == CALC_OK && status == CALC_OK &&
        iterations == 5u && value == 55.0 && engine.ans == 55.0);

    assert(calculator_engine_sum_product_job_init_cw(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "x", 1.0, 4.0,
        true) == CALC_OK);
    do {
        assert(calculator_engine_sum_product_job_step(workspace.bytes, 3u,
            &state) == CALC_OK);
    } while (state == CALC_NUMERIC_JOB_RUNNING);
    assert(calculator_engine_sum_product_job_result(workspace.bytes, &state,
        &iterations, &status, &value) == CALC_OK && status == CALC_OK &&
        iterations == 4u && value == 24.0 && engine.ans == 24.0);

    assert(calculator_engine_sum_product_job_init_cw(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "0.1", 1.0, 20.0,
        false) == CALC_OK);
    do {
        assert(calculator_engine_sum_product_job_step(workspace.bytes, 4u,
            &state) == CALC_OK);
    } while (state == CALC_NUMERIC_JOB_RUNNING);
    assert(calculator_engine_sum_product_job_result(workspace.bytes, &state,
        &iterations, &status, &value) == CALC_OK && status == CALC_OK &&
        iterations == 20u && value == 2.0 && engine.ans == 2.0 &&
        engine.decimal_ans.exponent == 0 && engine.decimal_ans.digits[0] == 2u);
    assert(calculator_engine_sum_product_job_decimal_result(
        workspace.bytes, &decimal_value) == CALC_OK &&
        memcmp(&decimal_value, &engine.decimal_ans, sizeof(decimal_value)) == 0);

    engine.angle = CALC_ANGLE_DEG;
    for (int degree = 30; degree <= 60; ++degree)
        trig_sum_reference += sin((double)degree * acos(-1.0) / 180.0);
    assert(calculator_engine_sum_product_job_init_cw(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "sin(x)", 30.0, 60.0,
        false) == CALC_OK);
    do {
        assert(calculator_engine_sum_product_job_step(workspace.bytes, 1u,
            &state) == CALC_OK);
    } while (state == CALC_NUMERIC_JOB_RUNNING);
    assert(calculator_engine_sum_product_job_result(workspace.bytes, &state,
        &iterations, &status, &value) == CALC_OK && status == CALC_OK &&
        iterations == 31u && fabs(value - trig_sum_reference) < 1e-13);

    /* A term without a decimal shadow must not silently use the legacy
       binary64 evaluator and then enter the decimal sum. */
    engine.ans = 23.0;
    engine.decimal_valid_mask &= (uint16_t)~1u;
    assert(calculator_engine_sum_product_job_init_cw(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "Ans+x", 1.0, 2.0,
        false) == CALC_OK);
    assert(calculator_engine_sum_product_job_step(workspace.bytes, 1u,
        &state) == CALC_ERROR_UNSUPPORTED &&
        state == CALC_NUMERIC_JOB_FAILED);
    assert(calculator_engine_sum_product_job_result(workspace.bytes, &state,
        &iterations, &status, &value) == CALC_OK &&
        status == CALC_ERROR_UNSUPPORTED && iterations == 0u &&
        engine.ans == 23.0);
    engine.decimal_valid_mask |= 1u;

    assert(calculator_engine_sum_product_job_init_cw(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "x", 1.5, 4.0,
        false) == CALC_ERROR_ARGUMENT);
    assert(calculator_engine_sum_product_job_init_cw(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "x", -1.0e10, -1.0e10,
        false) == CALC_ERROR_ARGUMENT);
    assert(calculator_engine_sum_product_job_init_cw(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "x", 0.0, 1.0e10,
        false) == CALC_ERROR_ARGUMENT);
    assert(calculator_engine_sum_product_job_init_cw(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "x", -9999999999.0,
        -9999999999.0, false) == CALC_OK);
    assert(calculator_engine_sum_product_job_step(workspace.bytes, 1u,
        &state) == CALC_OK && state == CALC_NUMERIC_JOB_COMPLETE);
    assert(calculator_engine_sum_product_job_result(workspace.bytes, &state,
        &iterations, &status, &value) == CALC_OK && iterations == 1u &&
        value == -9999999999.0 && engine.ans == -9999999999.0);

    assert(calculator_engine_sum_product_job_init_cw(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "0", 0.0, 65535.0,
        false) == CALC_OK);
    assert(calculator_engine_sum_product_job_step(workspace.bytes, UINT16_MAX,
        &state) == CALC_OK && state == CALC_NUMERIC_JOB_RUNNING);
    assert(calculator_engine_sum_product_job_result(workspace.bytes, &state,
        &iterations, &status, &value) == CALC_OK && iterations == 65535u &&
        status == CALC_OK && engine.ans == -9999999999.0);
    assert(calculator_engine_sum_product_job_step(workspace.bytes, 1u,
        &state) == CALC_OK && state == CALC_NUMERIC_JOB_COMPLETE);
    assert(calculator_engine_sum_product_job_result(workspace.bytes, &state,
        &iterations, &status, &value) == CALC_OK && iterations == 65536u &&
        value == 0.0 && engine.ans == 0.0);

    assert(calculator_engine_sum_product_job_init_cw(workspace.bytes, size,
        CALC_NUMERIC_JOB_ABI_VERSION, &engine, "0", 0.0, 9999999999.0,
        false) == CALC_OK);
    assert(calculator_engine_sum_product_job_step(workspace.bytes, 1u,
        &state) == CALC_OK && state == CALC_NUMERIC_JOB_RUNNING);
    assert(calculator_engine_sum_product_job_result(workspace.bytes, &state,
        &iterations, &status, &value) == CALC_OK && iterations == 1u &&
        value == 0.0 && engine.ans == 0.0);
    assert(calculator_engine_sum_product_job_cancel(workspace.bytes) ==
        CALC_OK);
}

static void test_cw_complex_integer_power_range_and_exact_unit_cycles(void)
{
    calculator_engine_t engine;
    calc_complex_t result;
    calc_error_info_t error;
    calculator_engine_init(&engine);
    for (unsigned mode = 0u; mode < 4u; ++mode) {
        engine.display_settings.output = (uint8_t)mode;
        assert(calculator_engine_eval_complex_cw_detailed(&engine,
            "i^9999999999", &result, &error, false) == CALC_OK);
        assert(result.real == 0.0 && result.imag == -1.0);
        assert(calculator_engine_eval_complex_cw_detailed(&engine,
            "i^-9999999999", &result, &error, false) == CALC_OK);
        assert(result.real == 0.0 && result.imag == 1.0);
        assert(calculator_engine_eval_complex_cw_detailed(&engine,
            "(1+i)^4+(1-i)^2", &result, &error, false) == CALC_OK);
        assert(result.real == -4.0 && result.imag == -2.0);
        assert(calculator_engine_eval_complex_cw_detailed(&engine,
            "i^10000000000", &result, &error, false) == CALC_ERROR_DOMAIN);
        assert(error.position == 1u && engine.complex_ans.real == -4.0 &&
               engine.complex_ans.imag == -2.0);
        assert(result.real == -4.0 && result.imag == -2.0);
        assert(calculator_engine_eval_complex_cw_detailed(&engine,
            "i^-10000000000", &result, &error, false) == CALC_ERROR_DOMAIN);
        assert(calculator_engine_eval_complex_cw_detailed(&engine,
            "(1+i)^0.5", &result, &error, false) == CALC_ERROR_DOMAIN);
        assert(calculator_engine_eval_complex_cw_detailed(&engine,
            "i^(1+i)", &result, &error, false) == CALC_ERROR_DOMAIN);
        assert(calculator_engine_eval_complex_cw_detailed(&engine,
            "(0.1i)^100", &result, &error, false) == CALC_ERROR_OVERFLOW);
        assert(calculator_engine_eval_complex_cw_detailed(&engine,
            "i^1e100", &result, &error, false) == CALC_ERROR_OVERFLOW);
        assert(calculator_engine_eval_complex_cw_detailed(&engine,
            "i^(1/0)", &result, &error, false) == CALC_ERROR_DIVIDE_BY_ZERO);
        assert(calculator_engine_eval_complex_cw_detailed(&engine,
            "(i*1e-33)^3", &result, &error, false) == CALC_OK);
        assert(result.real == 0.0 && fabs(result.imag / -1e-99 - 1.0) < 1e-12);
    }
    /* Generic extension arithmetic retains complex/noninteger exponent support. */
    assert(calculator_engine_eval_complex_detailed(&engine, "(1+i)^0.5",
        &result, &error) == CALC_OK);
}

static void test_statistics_rejects_invalid_state_and_preserves_outputs(void)
{
    calc_statistics_t statistics;
    calc_statistics_t saved;
    calc_statistics_summary_t summary;
    calc_statistics_summary_t old_summary;
    calc_regression_t regression = {37.0, 41.0, 43.0, 47.0};
    calc_regression_t old_regression = regression;
    double value = 53.0;
    double roots[2] = {59.0, 61.0};
    size_t count = 7u;
    calculator_statistics_clear(&statistics, true);
    assert(calculator_statistics_add(&statistics, 1.0, 2.0) == CALC_OK);
    saved = statistics;
    assert(calculator_statistics_set(&statistics, 0u, NAN, 2.0) == CALC_ERROR_ARGUMENT);
    assert(memcmp(&saved, &statistics, sizeof(saved)) == 0);
    statistics.count = CALC_ENGINE_STAT_CAPACITY + 1u;
    saved = statistics;
    assert(calculator_statistics_set(&statistics, CALC_ENGINE_STAT_CAPACITY,
        3.0, 4.0) == CALC_ERROR_CAPACITY);
    assert(calculator_statistics_remove(&statistics, 0u) == CALC_ERROR_CAPACITY);
    assert(memcmp(&saved, &statistics, sizeof(saved)) == 0);
    memset(&summary, 0, sizeof(summary));
    summary.n = 71u;
    summary.mean_x = 73.0;
    old_summary = summary;
    assert(calculator_statistics_summarize(&statistics, &summary) == CALC_ERROR_CAPACITY);
    assert(memcmp(&old_summary, &summary, sizeof(summary)) == 0);
    calculator_statistics_clear(&statistics, true);
    assert(calculator_statistics_add(&statistics, -1.0, 2.0) == CALC_OK);
    assert(calculator_statistics_add(&statistics, 2.0, 3.0) == CALC_OK);
    assert(calculator_statistics_regression(&statistics, CALC_REGRESSION_LOGARITHMIC,
        &regression) == CALC_ERROR_DOMAIN);
    assert(memcmp(&old_regression, &regression, sizeof(regression)) == 0);
    statistics.x[0] = NAN;
    assert(calculator_statistics_quantile(&statistics, 0.5, false, &value) == CALC_ERROR_DOMAIN);
    assert(value == 53.0);
    statistics.x[0] = 1e200;
    assert(calculator_statistics_summarize(&statistics, &summary) == CALC_ERROR_OVERFLOW);
    assert(memcmp(&old_summary, &summary, sizeof(summary)) == 0);
    statistics.frequency[0] = statistics.frequency[1] = 0u;
    assert(calculator_statistics_summarize(&statistics, &summary) == CALC_ERROR_ARGUMENT);
    assert(memcmp(&old_summary, &summary, sizeof(summary)) == 0);
    regression.a = 0.0;
    regression.b = 1e200;
    assert(calculator_statistics_predict_y(&regression, CALC_REGRESSION_LINEAR,
        1e200, &value) == CALC_ERROR_OVERFLOW && value == 53.0);
    regression.b = 0.0;
    assert(calculator_statistics_predict_x(&regression, CALC_REGRESSION_LINEAR,
        1.0, roots, &count) == CALC_ERROR_SINGULAR);
    assert(roots[0] == 59.0 && roots[1] == 61.0 && count == 7u);
    calculator_statistics_clear(&statistics, false);
    assert(calculator_statistics_add(&statistics, 1e308, 0.0) == CALC_OK);
    assert(calculator_statistics_add(&statistics, 1e308, 0.0) == CALC_OK);
    assert(calculator_statistics_quantile(&statistics, 0.5, false, &value) == CALC_OK &&
           value == 1e308);
    assert(calculator_statistics_quantile(&statistics, 0.5, false, NULL) == CALC_ERROR_ARGUMENT);
}

static void test_coordinate_conversion_keeps_variable_shadows_coherent(void)
{
    calculator_engine_t engine;
    calc_decimal_t decimal;
    calc_error_info_t error;
    double value;
    double mirror;
    calculator_engine_init(&engine);
    assert(calculator_engine_set_variable(&engine, 'X', 77.0) == CALC_OK);
    assert(calculator_engine_set_variable(&engine, 'Y', 88.0) == CALC_OK);
    assert(calculator_engine_eval_real_cw_detailed(&engine, "Pol(3,4)",
        false, 0.0, &value, &error) == CALC_OK && value == 5.0);
    assert(calculator_engine_get_variable_decimal_v1(&engine, 'X', &decimal) == CALC_OK);
    assert(calculator_engine_decimal_to_f64(&decimal, &mirror) == CALC_OK && mirror == 5.0);
    assert(calculator_engine_eval_real_cw_detailed(&engine, "X-5", false,
        0.0, &value, &error) == CALC_OK && value == 0.0);
    assert(calculator_engine_eval_real_cw_detailed(&engine, "Rec(5,0)",
        false, 0.0, &value, &error) == CALC_OK && value == 5.0);
    assert(calculator_engine_get_variable_decimal_v1(&engine, 'Y', &decimal) == CALC_OK &&
           decimal.sign == 0u);
    assert(calculator_engine_eval_real_cw_detailed(&engine, "Pol(9e99,9e99)",
        false, 0.0, &value, &error) == CALC_ERROR_OVERFLOW);
    assert(engine.extra_variable[0] == 5.0 && engine.extra_variable[1] == 0.0);
    assert(calculator_engine_get_variable_decimal_v1(&engine, 'X', &decimal) == CALC_OK);
    assert(calculator_engine_decimal_to_f64(&decimal, &mirror) == CALC_OK && mirror == 5.0);
    assert(calculator_engine_eval_real_cw_detailed(&engine, "Pol(6,8)/0",
        false, 0.0, &value, &error) == CALC_ERROR_DIVIDE_BY_ZERO);
    assert(engine.extra_variable[0] == 5.0 && engine.extra_variable[1] == 0.0);
    assert(calculator_engine_get_variable_decimal_v1(&engine, 'X', &decimal) == CALC_OK);
    assert(calculator_engine_decimal_to_f64(&decimal, &mirror) == CALC_OK && mirror == 5.0);
    {
        calc_complex_t complex_result;
        assert(calculator_engine_eval_complex_cw_detailed(&engine, "Pol(6,8)/0",
            &complex_result, &error, false) == CALC_ERROR_DIVIDE_BY_ZERO);
        assert(engine.extra_variable[0] == 5.0 && engine.extra_variable[1] == 0.0);
    }
    assert(calculator_engine_eval_real_cw_detailed(&engine, "Pol(6,8)+i",
        false, 0.0, &value, &error) == CALC_ERROR_DOMAIN);
    assert(engine.extra_variable[0] == 5.0 && engine.extra_variable[1] == 0.0);
    assert(calculator_engine_eval_real_cw_detailed(&engine, "Pol(6,8)+X",
        false, 0.0, &value, &error) == CALC_OK && value == 20.0);
    assert(engine.extra_variable[0] == 10.0);
}

static void test_engine_capability_query(void)
{
    calc_engine_capabilities_t capabilities;
    uint32_t expected_flags = CALC_CAP_COMPLEX | CALC_CAP_EXACT_FORMAT |
        CALC_CAP_DECIMAL_REAL | CALC_CAP_CUSTOM_FUNCTIONS |
        CALC_CAP_STATISTICS | CALC_CAP_SOLVE_JOB |
        CALC_CAP_INTEGRATE_JOB | CALC_CAP_DERIVATIVE_JOB | CALC_CAP_CW_RANGE |
        CALC_CAP_RESULT_NODE | CALC_CAP_SUM_PRODUCT_JOB |
        CALC_CAP_DECIMAL_VECTOR | CALC_CAP_DECIMAL_MATRIX;

    memset(&capabilities, 0xa5, sizeof(capabilities));
    assert(calculator_engine_get_capabilities(NULL, sizeof(capabilities),
        CALC_ENGINE_CAPABILITIES_ABI_VERSION) == CALC_ERROR_ARGUMENT);
    assert(calculator_engine_get_capabilities(&capabilities, sizeof(capabilities) - 1u,
        CALC_ENGINE_CAPABILITIES_ABI_VERSION) == CALC_ERROR_ARGUMENT);
    assert(calculator_engine_get_capabilities(&capabilities, sizeof(capabilities),
        CALC_ENGINE_CAPABILITIES_ABI_VERSION + 1u) == CALC_ERROR_ARGUMENT);
    assert(calculator_engine_get_capabilities(&capabilities, sizeof(capabilities),
        CALC_ENGINE_CAPABILITIES_ABI_VERSION) == CALC_OK);
    assert(capabilities.abi_version == CALC_ENGINE_CAPABILITIES_ABI_VERSION);
    assert(capabilities.feature_flags == expected_flags);
    assert(capabilities.max_expression_bytes == 191u);
    assert(capabilities.max_statistics_rows == CALC_ENGINE_STAT_CAPACITY);
    assert(capabilities.max_table_rows == CALC_ENGINE_TABLE_CAPACITY);
    assert(capabilities.max_matrix_dimension == CALC_ENGINE_MAX_MATRIX_SIZE);
    assert(capabilities.max_vector_dimension == 3u &&
           capabilities.max_polynomial_degree == 4u &&
           capabilities.numeric_job_state_count == 5u);
    assert(capabilities.reserved[0] == 0u && capabilities.reserved[1] == 0u);
    assert(strcmp(calculator_engine_status_text(CALC_ERROR_CANCELLED), "已取消") == 0);
    assert(strcmp(calculator_engine_status_text(CALC_ERROR_UNSUPPORTED),
        "不支持此运算") == 0);
}

static void test_decimal_variable_transfer_abi(void)
{
    calculator_engine_t engine;
    calc_decimal_t source;
    calc_decimal_t restored;
    calc_decimal_t invalid;
    double result;
    double variable;

    calculator_engine_init(&engine);
    assert(calculator_engine_eval_real_cw_detailed(&engine, "1/3", false,
        0.0, &result, NULL) == CALC_OK);
    source = engine.decimal_ans;
    assert(calculator_engine_set_variable_decimal_v1(&engine, 'A', &source) ==
           CALC_OK);
    assert(calculator_engine_get_variable_decimal_v1(&engine, 'A', &restored) ==
           CALC_OK);
    assert(memcmp(&source, &restored, sizeof(source)) == 0);
    assert(calculator_engine_get_variable(&engine, 'A', &variable) == CALC_OK &&
           variable == result);

    invalid = source;
    invalid.reserved = 1u;
    assert(calculator_engine_set_variable_decimal_v1(&engine, 'A', &invalid) ==
           CALC_ERROR_ARGUMENT);
    assert(calculator_engine_get_variable_decimal_v1(&engine, 'A', &restored) ==
           CALC_OK && memcmp(&source, &restored, sizeof(source)) == 0);
    assert(calculator_engine_get_variable_decimal_v1(&engine, 'Q', &restored) ==
           CALC_ERROR_ARGUMENT);
}

int main(void)
{
    test_cw_complex_integer_power_range_and_exact_unit_cycles();
    test_coordinate_conversion_keeps_variable_shadows_coherent();
    test_statistics_rejects_invalid_state_and_preserves_outputs();
    test_comp_and_complex();
    test_cw_complex_numeric_range();
    test_cw_real_numeric_range();
    test_cw_numeric_result_node();
    test_expression_stack_and_numeric_limits();
    test_cw_multiple_numeric_result_nodes();
    test_cw_solve_obeys_real_exponent_range();
    test_statistics_and_base();
    test_equations_matrix_table_vector();
    test_inequality_and_ratio();
    test_fixed_extension_format();
    test_cw_basics();
    test_persistent_storage();
    test_storage_read_batching();
    test_versioned_solve_job_context();
    test_versioned_integrate_job_context();
    test_decimal_integrate_job_v1();
    test_versioned_derivative_job_context();
    test_decimal_derivative_job_v1();
    test_versioned_sum_product_job_context();
    test_engine_capability_query();
    test_decimal_variable_transfer_abi();
    puts("D991 calculator engine tests passed");
    return 0;
}
