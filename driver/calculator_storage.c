/* !!! 仅供参考,不参与任何构建 !!!
 * 本文件的现行实现是 Rust(rust/crates/),此 C 副本仅作行为参考。
 * 契约以同名 .h 头文件为准;布局由 driver/tests/test_abi_layout.c 锁定。
 * 详见 AGENTS.md「Rust 可移植核心」。
 */
#include "calculator_storage.h"

#include <string.h>

#define RECORD_MAGIC 0x44393931u /* D991 */
#define KV_RECORD_MAGIC 0x4b563931u /* KV91 */
#define KV_FORMAT_VERSION 1u
#define KV_RECORD_SIZE 1024u
#define KV_SLOT_SIZE (2u * KV_RECORD_SIZE)
#define KV_HEADER_SIZE 20u
#define KV_ENTRY_SIZE (1u + CALC_STORAGE_KV_VALUE_CAPACITY)
#define KV_PAYLOAD_SIZE (CALC_STORAGE_KV_KEY_COUNT * KV_ENTRY_SIZE)
#define KV_REGION_SIZE (CALC_STORAGE_KV_PROGRAM_SLOTS * KV_SLOT_SIZE)
#define KV_NAME_LENGTH_OFFSET (KV_HEADER_SIZE + KV_PAYLOAD_SIZE)
#define KV_NAME_OFFSET (KV_NAME_LENGTH_OFFSET + 1u)
#define KV_NAME_BYTES (CALC_STORAGE_KV_NAME_CAPACITY - 1u)
#define KV_NAME_CRC_OFFSET (KV_NAME_OFFSET + KV_NAME_BYTES)

#if KV_NAME_CRC_OFFSET + 4u > KV_RECORD_SIZE
#error "KV record metadata exceeds record size"
#endif

static void put_u16(uint8_t *out, uint16_t value)
{
    out[0] = (uint8_t)value;
    out[1] = (uint8_t)(value >> 8u);
}

static void put_u32(uint8_t *out, uint32_t value)
{
    out[0] = (uint8_t)value;
    out[1] = (uint8_t)(value >> 8u);
    out[2] = (uint8_t)(value >> 16u);
    out[3] = (uint8_t)(value >> 24u);
}

static uint16_t get_u16(const uint8_t *in)
{
    return (uint16_t)in[0] | ((uint16_t)in[1] << 8u);
}

static uint32_t get_u32(const uint8_t *in)
{
    return (uint32_t)in[0] | ((uint32_t)in[1] << 8u) |
           ((uint32_t)in[2] << 16u) | ((uint32_t)in[3] << 24u);
}

static uint32_t crc32(const uint8_t *data, size_t length)
{
    uint32_t crc = 0xffffffffu;
    size_t index;
    uint8_t bit;
    for (index = 0u; index < length; ++index) {
        crc ^= data[index];
        for (bit = 0u; bit < 8u; ++bit) {
            crc = (crc >> 1u) ^ (0xedb88320u & (uint32_t)-(int32_t)(crc & 1u));
        }
    }
    return ~crc;
}

static bool append_bytes(uint8_t *payload, size_t *length, const void *data, size_t count)
{
    if (*length + count > CALC_STORAGE_PAYLOAD_CAPACITY) return false;
    memcpy(payload + *length, data, count);
    *length += count;
    return true;
}

static bool append_u8(uint8_t *payload, size_t *length, uint8_t value)
{ return append_bytes(payload, length, &value, sizeof(value)); }

static bool append_u32(uint8_t *payload, size_t *length, uint32_t value)
{
    uint8_t bytes[4]; put_u32(bytes, value); return append_bytes(payload, length, bytes, sizeof(bytes));
}

static bool append_double(uint8_t *payload, size_t *length, double value)
{ return append_bytes(payload, length, &value, sizeof(value)); }

static bool append_matrix(uint8_t *payload, size_t *length, const calc_matrix_t *matrix)
{
    uint8_t row;
    uint8_t column;
    if (!append_u8(payload, length, matrix->rows) || !append_u8(payload, length, matrix->columns)) return false;
    for (row = 0u; row < CALC_ENGINE_MAX_MATRIX_SIZE; ++row) {
        for (column = 0u; column < CALC_ENGINE_MAX_MATRIX_SIZE; ++column) {
            if (!append_double(payload, length, matrix->value[row][column])) return false;
        }
    }
    return true;
}

static bool serialize_engine(const calculator_engine_t *engine, uint8_t *payload, size_t *length)
{
    uint8_t index;
    if (engine == NULL || payload == NULL || length == NULL) return false;
    *length = 0u;
    if (!append_u8(payload, length, (uint8_t)engine->angle) ||
        !append_u8(payload, length, 0u) || !append_u8(payload, length, 0u) ||
        !append_u8(payload, length, 0u) || !append_double(payload, length, engine->ans) ||
        !append_bytes(payload, length, &engine->complex_ans, sizeof(engine->complex_ans))) return false;
    for (index = 0u; index < 6u; ++index) if (!append_double(payload, length, engine->variable[index])) return false;
    if (!append_u32(payload, length, engine->random_state)) return false;
    for (index = 0u; index < CALC_ENGINE_MATRIX_SLOTS; ++index) if (!append_matrix(payload, length, &engine->matrix[index])) return false;
    if (!append_matrix(payload, length, &engine->matrix_ans)) return false;
    for (index = 0u; index < CALC_ENGINE_VECTOR_SLOTS; ++index) {
        if (!append_u8(payload, length, engine->vector[index].dimension) ||
            !append_bytes(payload, length, engine->vector[index].value,
                          sizeof(engine->vector[index].value))) return false;
    }
    if (!append_u32(payload, length, (uint32_t)engine->statistics.count) ||
        !append_u8(payload, length, engine->statistics.paired) ||
        !append_u8(payload, length, 0u) || !append_u8(payload, length, 0u) ||
        !append_u8(payload, length, 0u) ||
        !append_bytes(payload, length, engine->statistics.x, sizeof(engine->statistics.x)) ||
        !append_bytes(payload, length, engine->statistics.y, sizeof(engine->statistics.y))) return false;
    return true;
}

static bool take_bytes(const uint8_t *payload, size_t payload_length, size_t *offset,
                       void *data, size_t count)
{
    if (*offset + count > payload_length) return false;
    memcpy(data, payload + *offset, count);
    *offset += count;
    return true;
}

static bool take_u8(const uint8_t *payload, size_t length, size_t *offset, uint8_t *value)
{ return take_bytes(payload, length, offset, value, sizeof(*value)); }

static bool take_u32(const uint8_t *payload, size_t length, size_t *offset, uint32_t *value)
{
    uint8_t bytes[4];
    if (!take_bytes(payload, length, offset, bytes, sizeof(bytes))) return false;
    *value = get_u32(bytes); return true;
}

static bool take_matrix(const uint8_t *payload, size_t length, size_t *offset, calc_matrix_t *matrix)
{
    uint8_t row;
    uint8_t column;
    if (!take_u8(payload, length, offset, &matrix->rows) ||
        !take_u8(payload, length, offset, &matrix->columns) ||
        matrix->rows > CALC_ENGINE_MAX_MATRIX_SIZE || matrix->columns > CALC_ENGINE_MAX_MATRIX_SIZE) return false;
    for (row = 0u; row < CALC_ENGINE_MAX_MATRIX_SIZE; ++row) {
        for (column = 0u; column < CALC_ENGINE_MAX_MATRIX_SIZE; ++column) {
            if (!take_bytes(payload, length, offset, &matrix->value[row][column], sizeof(double))) return false;
        }
    }
    return true;
}

static bool skip_bytes(size_t length, size_t *offset, size_t count)
{
    if (*offset + count > length) return false;
    *offset += count;
    return true;
}

static bool validate_engine_payload(const uint8_t *payload, size_t length)
{
    size_t offset = 0u;
    uint8_t value;
    uint8_t index;
    uint32_t count;
    if (!take_u8(payload, length, &offset, &value) || value > CALC_ANGLE_GRA ||
        !skip_bytes(length, &offset, 3u + sizeof(double) + sizeof(calc_complex_t) +
                                      6u * sizeof(double) + sizeof(uint32_t))) return false;
    for (index = 0u; index < CALC_ENGINE_MATRIX_SLOTS + 1u; ++index) {
        uint8_t rows;
        uint8_t columns;
        if (!take_u8(payload, length, &offset, &rows) ||
            !take_u8(payload, length, &offset, &columns) ||
            rows > CALC_ENGINE_MAX_MATRIX_SIZE || columns > CALC_ENGINE_MAX_MATRIX_SIZE ||
            !skip_bytes(length, &offset,
                        CALC_ENGINE_MAX_MATRIX_SIZE * CALC_ENGINE_MAX_MATRIX_SIZE *
                        sizeof(double))) return false;
    }
    for (index = 0u; index < CALC_ENGINE_VECTOR_SLOTS; ++index) {
        if (!take_u8(payload, length, &offset, &value) || value > 3u ||
            !skip_bytes(length, &offset, 3u * sizeof(double))) return false;
    }
    if (!take_u32(payload, length, &offset, &count) || count > CALC_ENGINE_STAT_CAPACITY ||
        !skip_bytes(length, &offset, 4u +
                    2u * CALC_ENGINE_STAT_CAPACITY * sizeof(double))) return false;
    return offset == length;
}

static bool deserialize_engine(calculator_engine_t *engine, const uint8_t *payload, size_t length)
{
    size_t offset = 0u;
    uint8_t reserved;
    uint8_t index;
    uint32_t count;
    if (engine == NULL || payload == NULL || !validate_engine_payload(payload, length)) return false;
    memset(engine, 0, sizeof(*engine));
    if (!take_u8(payload, length, &offset, (uint8_t *)&engine->angle) ||
        !take_u8(payload, length, &offset, &reserved) || !take_u8(payload, length, &offset, &reserved) ||
        !take_u8(payload, length, &offset, &reserved) ||
        !take_bytes(payload, length, &offset, &engine->ans, sizeof(double)) ||
        !take_bytes(payload, length, &offset, &engine->complex_ans, sizeof(engine->complex_ans))) return false;
    for (index = 0u; index < 6u; ++index) if (!take_bytes(payload, length, &offset, &engine->variable[index], sizeof(double))) return false;
    if (!take_u32(payload, length, &offset, &engine->random_state)) return false;
    for (index = 0u; index < CALC_ENGINE_MATRIX_SLOTS; ++index) if (!take_matrix(payload, length, &offset, &engine->matrix[index])) return false;
    if (!take_matrix(payload, length, &offset, &engine->matrix_ans)) return false;
    for (index = 0u; index < CALC_ENGINE_VECTOR_SLOTS; ++index) {
        if (!take_u8(payload, length, &offset, &engine->vector[index].dimension) ||
            !take_bytes(payload, length, &offset, engine->vector[index].value,
                        sizeof(engine->vector[index].value))) return false;
    }
    if (!take_u32(payload, length, &offset, &count) || count > CALC_ENGINE_STAT_CAPACITY ||
        !take_u8(payload, length, &offset, (uint8_t *)&engine->statistics.paired) ||
        !take_u8(payload, length, &offset, &reserved) || !take_u8(payload, length, &offset, &reserved) ||
        !take_u8(payload, length, &offset, &reserved) ||
        !take_bytes(payload, length, &offset, engine->statistics.x, sizeof(engine->statistics.x)) ||
        !take_bytes(payload, length, &offset, engine->statistics.y, sizeof(engine->statistics.y))) return false;
    engine->statistics.count = count;
    return true;
}

static bool generation_newer(uint32_t left, uint32_t right)
{ return (int32_t)(left - right) > 0; }

static void *scratch_allocate(const calculator_storage_t *storage, size_t size)
{
    if (storage == NULL || storage->allocator.allocate == NULL ||
        storage->allocator.release == NULL || size == 0u) return NULL;
    return storage->allocator.allocate(storage->allocator.context, size);
}

static void scratch_release(const calculator_storage_t *storage, void *memory, size_t size)
{
    if (storage == NULL || memory == NULL || size == 0u ||
        storage->allocator.release == NULL) return;
    memset(memory, 0, size);
    storage->allocator.release(storage->allocator.context, memory, size);
}

void calculator_storage_init(calculator_storage_t *storage,
                             const calc_storage_backend_t *backend,
                             const calc_storage_allocator_t *allocator)
{
    if (storage == NULL) return;
    memset(storage, 0, sizeof(*storage));
    if (backend != NULL) storage->backend = *backend;
    if (allocator != NULL) storage->allocator = *allocator;
}

calc_storage_status_t calculator_storage_save(calculator_storage_t *storage,
                                              const calculator_engine_t *engine)
{
    uint8_t *record;
    size_t payload_length;
    uint32_t slot;
    uint32_t generation;
    calc_storage_status_t status = CALC_STORAGE_OK;
    if (storage == NULL || engine == NULL || storage->backend.read == NULL ||
        storage->backend.write == NULL || storage->backend.size < CALC_STORAGE_REQUIRED_BYTES) return CALC_STORAGE_ERROR_ARGUMENT;
    record = scratch_allocate(storage, CALC_STORAGE_SLOT_SIZE);
    if (record == NULL) return CALC_STORAGE_ERROR_MEMORY;
    memset(record, 0xff, CALC_STORAGE_SLOT_SIZE);
    if (!serialize_engine(engine, record + CALC_STORAGE_HEADER_SIZE, &payload_length)) {
        status = CALC_STORAGE_ERROR_CAPACITY;
        goto done;
    }
    generation = storage->next_generation + 1u;
    if (generation == 0u) generation = 1u;
    slot = generation & 1u;
    put_u32(record, RECORD_MAGIC);
    put_u16(record + 4u, CALC_STORAGE_FORMAT_VERSION);
    put_u16(record + 6u, (uint16_t)payload_length);
    put_u32(record + 8u, generation);
    put_u32(record + 12u, crc32(record + CALC_STORAGE_HEADER_SIZE, payload_length));
    if (!storage->backend.write(storage->backend.context, slot * CALC_STORAGE_SLOT_SIZE,
                                record, CALC_STORAGE_SLOT_SIZE)) {
        status = CALC_STORAGE_ERROR_IO;
        goto done;
    }
    storage->next_generation = generation;
done:
    scratch_release(storage, record, CALC_STORAGE_SLOT_SIZE);
    return status;
}

calc_storage_status_t calculator_storage_load(calculator_storage_t *storage,
                                              calculator_engine_t *engine)
{
    uint8_t *record;
    uint32_t selected_generation = 0u;
    bool found = false;
    uint8_t slot;
    if (storage == NULL || engine == NULL || storage->backend.read == NULL ||
        storage->backend.size < CALC_STORAGE_REQUIRED_BYTES) return CALC_STORAGE_ERROR_ARGUMENT;
    record = scratch_allocate(storage, CALC_STORAGE_SLOT_SIZE);
    if (record == NULL) return CALC_STORAGE_ERROR_MEMORY;
    for (slot = 0u; slot < 2u; ++slot) {
        uint16_t version;
        uint16_t payload_length;
        uint32_t generation;
        if (!storage->backend.read(storage->backend.context, slot * CALC_STORAGE_SLOT_SIZE,
                                   record, CALC_STORAGE_SLOT_SIZE)) continue;
        version = get_u16(record + 4u);
        payload_length = get_u16(record + 6u);
        generation = get_u32(record + 8u);
        if (get_u32(record) != RECORD_MAGIC || version != CALC_STORAGE_FORMAT_VERSION ||
            payload_length > CALC_STORAGE_PAYLOAD_CAPACITY ||
            crc32(record + CALC_STORAGE_HEADER_SIZE, payload_length) != get_u32(record + 12u) ||
            (found && !generation_newer(generation, selected_generation))) continue;
        if (!deserialize_engine(engine, record + CALC_STORAGE_HEADER_SIZE, payload_length)) continue;
        selected_generation = generation;
        found = true;
    }
    scratch_release(storage, record, CALC_STORAGE_SLOT_SIZE);
    if (!found) return CALC_STORAGE_ERROR_FORMAT;
    storage->next_generation = selected_generation;
    return CALC_STORAGE_OK;
}

calc_storage_status_t calculator_storage_inspect(const calculator_storage_t *storage,
                                                 calc_storage_info_t *info)
{
    uint32_t address;
    uint8_t chunk[64];
    bool extension_data = false;
    if (storage == NULL || info == NULL || storage->backend.read == NULL ||
        storage->backend.size < CALC_STORAGE_REQUIRED_BYTES) {
        return CALC_STORAGE_ERROR_ARGUMENT;
    }
    memset(info, 0, sizeof(*info));
    info->available = true;
    info->total_bytes = storage->backend.size;
    info->calculator_bytes = CALC_STORAGE_REQUIRED_BYTES;
    info->extension_bytes = storage->backend.size - CALC_STORAGE_REQUIRED_BYTES;
    for (address = CALC_STORAGE_EXTENSION_BASE; address < storage->backend.size;) {
        uint32_t remaining = storage->backend.size - address;
        size_t length = remaining < sizeof(chunk) ? (size_t)remaining : sizeof(chunk);
        size_t index;
        if (!storage->backend.read(storage->backend.context, address, chunk, length)) {
            return CALC_STORAGE_ERROR_IO;
        }
        for (index = 0u; index < length; ++index) {
            if (chunk[index] != 0xffu) {
                extension_data = true;
                break;
            }
        }
        if (extension_data) break;
        address += (uint32_t)length;
    }
    info->calculator_data = storage->next_generation != 0u;
    info->extension_data = extension_data;
    return CALC_STORAGE_OK;
}

calc_storage_status_t calculator_storage_erase(calculator_storage_t *storage,
                                               calc_storage_erase_scope_t scope)
{
    uint32_t start;
    uint32_t end;
    static const uint8_t erased[64] = {
        0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu,
        0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu,
        0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu,
        0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu,
        0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu,
        0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu,
        0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu,
        0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu
    };
    if (storage == NULL || storage->backend.write == NULL ||
        storage->backend.size < CALC_STORAGE_REQUIRED_BYTES ||
        scope > CALC_STORAGE_ERASE_ALL) return CALC_STORAGE_ERROR_ARGUMENT;
    start = scope == CALC_STORAGE_ERASE_EXTENSIONS ? CALC_STORAGE_EXTENSION_BASE : 0u;
    end = scope == CALC_STORAGE_ERASE_CALCULATOR ? CALC_STORAGE_EXTENSION_BASE : storage->backend.size;
    while (start < end) {
        uint32_t length = end - start < sizeof(erased) ? end - start : sizeof(erased);
        if (!storage->backend.write(storage->backend.context, start, erased, length)) {
            return CALC_STORAGE_ERROR_IO;
        }
        start += length;
    }
    if (scope != CALC_STORAGE_ERASE_EXTENSIONS) storage->next_generation = 0u;
    return CALC_STORAGE_OK;
}

static bool kv_record_format_valid(const uint8_t *record)
{
    uint8_t key;
    if (get_u32(record) != KV_RECORD_MAGIC ||
        get_u16(record + 4u) != KV_FORMAT_VERSION ||
        get_u16(record + 6u) != CALC_STORAGE_KV_KEY_COUNT ||
        crc32(record + KV_HEADER_SIZE, KV_PAYLOAD_SIZE) != get_u32(record + 16u)) {
        return false;
    }
    for (key = 0u; key < CALC_STORAGE_KV_KEY_COUNT; ++key) {
        if (record[KV_HEADER_SIZE + key * KV_ENTRY_SIZE] > CALC_STORAGE_KV_VALUE_CAPACITY) {
            return false;
        }
    }
    return true;
}

static bool kv_record_valid(const uint8_t *record, uint32_t program_id)
{
    return kv_record_format_valid(record) && get_u32(record + 8u) == program_id;
}

static size_t utf8_prefix_length(const char *text, size_t capacity)
{
    size_t length = 0u;
    if (text == NULL) return 0u;
    while (text[length] != '\0' && length < capacity) {
        uint8_t lead = (uint8_t)text[length];
        size_t codepoint = lead < 0x80u ? 1u :
                           (lead & 0xe0u) == 0xc0u ? 2u :
                           (lead & 0xf0u) == 0xe0u ? 3u :
                           (lead & 0xf8u) == 0xf0u ? 4u : 0u;
        size_t index;
        if (codepoint == 0u || length + codepoint > capacity) break;
        for (index = 1u; index < codepoint; ++index) {
            if (((uint8_t)text[length + index] & 0xc0u) != 0x80u) return length;
        }
        length += codepoint;
    }
    return length;
}

static void kv_record_set_name(uint8_t *record, const char *name)
{
    size_t length = utf8_prefix_length(name, KV_NAME_BYTES);
    record[KV_NAME_LENGTH_OFFSET] = (uint8_t)length;
    memset(record + KV_NAME_OFFSET, 0, KV_NAME_BYTES);
    if (length != 0u) memcpy(record + KV_NAME_OFFSET, name, length);
    put_u32(record + KV_NAME_CRC_OFFSET,
            crc32(record + KV_NAME_LENGTH_OFFSET, 1u + KV_NAME_BYTES));
}

static void kv_record_get_name(const uint8_t *record,
                               char name[CALC_STORAGE_KV_NAME_CAPACITY])
{
    uint8_t length = record[KV_NAME_LENGTH_OFFSET];
    name[0] = '\0';
    if (length > KV_NAME_BYTES ||
        crc32(record + KV_NAME_LENGTH_OFFSET, 1u + KV_NAME_BYTES) !=
        get_u32(record + KV_NAME_CRC_OFFSET)) return;
    memcpy(name, record + KV_NAME_OFFSET, length);
    name[length] = '\0';
}

static calc_storage_status_t kv_load(calculator_storage_t *storage, uint32_t program_id,
                                     uint8_t copies[2][KV_RECORD_SIZE],
                                     uint8_t *slot_out,
                                     uint8_t *copy_out, bool *found)
{
    int first_free = -1;
    uint8_t slot;
    if (storage == NULL || copies == NULL || slot_out == NULL || copy_out == NULL ||
        found == NULL || storage->backend.read == NULL ||
        storage->backend.size < CALC_STORAGE_EXTENSION_BASE + KV_REGION_SIZE) {
        return CALC_STORAGE_ERROR_ARGUMENT;
    }
    *found = false;
    for (slot = 0u; slot < CALC_STORAGE_KV_PROGRAM_SLOTS; ++slot) {
        uint8_t copy;
        bool valid[2];
        bool occupied = false;
        for (copy = 0u; copy < 2u; ++copy) {
            uint32_t address = CALC_STORAGE_EXTENSION_BASE + slot * KV_SLOT_SIZE +
                               copy * KV_RECORD_SIZE;
            if (!storage->backend.read(storage->backend.context, address,
                                       copies[copy], KV_RECORD_SIZE)) {
                return CALC_STORAGE_ERROR_IO;
            }
            valid[copy] = kv_record_format_valid(copies[copy]);
            if (valid[copy]) occupied = true;
        }
        if (kv_record_valid(copies[0], program_id) || kv_record_valid(copies[1], program_id)) {
            uint8_t selected;
            if (kv_record_valid(copies[0], program_id) && kv_record_valid(copies[1], program_id)) {
                selected = generation_newer(get_u32(copies[1] + 12u),
                                            get_u32(copies[0] + 12u)) ? 1u : 0u;
            } else {
                selected = kv_record_valid(copies[1], program_id) ? 1u : 0u;
            }
            *slot_out = slot;
            *copy_out = selected;
            *found = true;
            return CALC_STORAGE_OK;
        }
        if (!occupied && first_free < 0) first_free = slot;
    }
    if (first_free < 0) return CALC_STORAGE_ERROR_CAPACITY;
    memset(copies[0], 0, KV_RECORD_SIZE);
    *slot_out = (uint8_t)first_free;
    *copy_out = 0u;
    return CALC_STORAGE_OK;
}

calc_storage_status_t calculator_storage_kv_get(calculator_storage_t *storage,
                                                uint32_t program_id, uint8_t key,
                                                uint8_t *data, size_t capacity,
                                                size_t *length)
{
    uint8_t (*copies)[KV_RECORD_SIZE];
    uint8_t *record;
    uint8_t slot;
    uint8_t copy;
    bool found;
    uint8_t value_length;
    calc_storage_status_t status;
    if (program_id == 0u || data == NULL || length == NULL ||
        key >= CALC_STORAGE_KV_KEY_COUNT) {
        return CALC_STORAGE_ERROR_ARGUMENT;
    }
    copies = scratch_allocate(storage, 2u * KV_RECORD_SIZE);
    if (copies == NULL) return CALC_STORAGE_ERROR_MEMORY;
    status = kv_load(storage, program_id, copies, &slot, &copy, &found);
    (void)slot;
    if (status != CALC_STORAGE_OK) goto done;
    if (!found) {
        status = CALC_STORAGE_ERROR_NOT_FOUND;
        goto done;
    }
    record = copies[copy];
    value_length = record[KV_HEADER_SIZE + key * KV_ENTRY_SIZE];
    if (value_length == 0u) {
        status = CALC_STORAGE_ERROR_NOT_FOUND;
        goto done;
    }
    if (value_length > capacity) {
        status = CALC_STORAGE_ERROR_CAPACITY;
        goto done;
    }
    memcpy(data, record + KV_HEADER_SIZE + key * KV_ENTRY_SIZE + 1u, value_length);
    *length = value_length;
done:
    scratch_release(storage, copies, 2u * KV_RECORD_SIZE);
    return status;
}

calc_storage_status_t calculator_storage_kv_set(calculator_storage_t *storage,
                                                uint32_t program_id, uint8_t key,
                                                const uint8_t *data, size_t length)
{
    return calculator_storage_kv_set_named(storage, program_id, NULL, key, data, length);
}

calc_storage_status_t calculator_storage_kv_set_named(calculator_storage_t *storage,
                                                      uint32_t program_id,
                                                      const char *program_name,
                                                      uint8_t key,
                                                      const uint8_t *data,
                                                      size_t length)
{
    uint8_t (*copies)[KV_RECORD_SIZE];
    uint8_t *record;
    uint8_t slot;
    uint8_t selected_copy;
    uint8_t target_copy;
    bool found;
    uint32_t generation;
    uint32_t address;
    calc_storage_status_t status;
    if (program_id == 0u || (data == NULL && length != 0u) ||
        key >= CALC_STORAGE_KV_KEY_COUNT ||
        length > CALC_STORAGE_KV_VALUE_CAPACITY || storage == NULL ||
        storage->backend.write == NULL) return CALC_STORAGE_ERROR_ARGUMENT;
    copies = scratch_allocate(storage, 2u * KV_RECORD_SIZE);
    if (copies == NULL) return CALC_STORAGE_ERROR_MEMORY;
    status = kv_load(storage, program_id, copies, &slot, &selected_copy, &found);
    if (status != CALC_STORAGE_OK) goto done;
    record = copies[selected_copy];
    generation = found ? get_u32(record + 12u) + 1u : 1u;
    if (generation == 0u) generation = 1u;
    if (!found) memset(record, 0, KV_RECORD_SIZE);
    put_u32(record, KV_RECORD_MAGIC);
    put_u16(record + 4u, KV_FORMAT_VERSION);
    put_u16(record + 6u, CALC_STORAGE_KV_KEY_COUNT);
    put_u32(record + 8u, program_id);
    put_u32(record + 12u, generation);
    if (!found || (program_name != NULL && program_name[0] != '\0')) {
        kv_record_set_name(record, program_name);
    }
    record[KV_HEADER_SIZE + key * KV_ENTRY_SIZE] = (uint8_t)length;
    memset(record + KV_HEADER_SIZE + key * KV_ENTRY_SIZE + 1u, 0,
           CALC_STORAGE_KV_VALUE_CAPACITY);
    if (length != 0u) {
        memcpy(record + KV_HEADER_SIZE + key * KV_ENTRY_SIZE + 1u, data, length);
    }
    put_u32(record + 16u, crc32(record + KV_HEADER_SIZE, KV_PAYLOAD_SIZE));
    target_copy = found ? (uint8_t)(selected_copy ^ 1u) : 0u;
    address = CALC_STORAGE_EXTENSION_BASE + slot * KV_SLOT_SIZE +
              target_copy * KV_RECORD_SIZE;
    status = storage->backend.write(storage->backend.context, address,
                                    record, KV_RECORD_SIZE) ?
             CALC_STORAGE_OK : CALC_STORAGE_ERROR_IO;
done:
    scratch_release(storage, copies, 2u * KV_RECORD_SIZE);
    return status;
}

calc_storage_status_t calculator_storage_kv_list(const calculator_storage_t *storage,
                                                 calc_storage_program_info_t *programs,
                                                 size_t capacity, size_t *count)
{
    uint8_t (*copies)[KV_RECORD_SIZE];
    size_t found = 0u;
    uint8_t slot;
    calc_storage_status_t status = CALC_STORAGE_OK;
    if (storage == NULL || count == NULL || (programs == NULL && capacity != 0u) ||
        storage->backend.read == NULL ||
        storage->backend.size < CALC_STORAGE_EXTENSION_BASE + KV_REGION_SIZE) {
        return CALC_STORAGE_ERROR_ARGUMENT;
    }
    copies = scratch_allocate(storage, 2u * KV_RECORD_SIZE);
    if (copies == NULL) return CALC_STORAGE_ERROR_MEMORY;
    for (slot = 0u; slot < CALC_STORAGE_KV_PROGRAM_SLOTS; ++slot) {
        bool valid[2];
        uint8_t copy;
        uint8_t selected;
        for (copy = 0u; copy < 2u; ++copy) {
            uint32_t address = CALC_STORAGE_EXTENSION_BASE + slot * KV_SLOT_SIZE +
                               copy * KV_RECORD_SIZE;
            if (!storage->backend.read(storage->backend.context, address,
                                       copies[copy], KV_RECORD_SIZE)) {
                status = CALC_STORAGE_ERROR_IO;
                goto done;
            }
            valid[copy] = kv_record_format_valid(copies[copy]);
        }
        if (!valid[0] && !valid[1]) continue;
        selected = valid[0] && valid[1] ?
                   (generation_newer(get_u32(copies[1] + 12u),
                                     get_u32(copies[0] + 12u)) ? 1u : 0u) :
                   (valid[1] ? 1u : 0u);
        if (found < capacity) {
            uint8_t key;
            calc_storage_program_info_t *info = &programs[found];
            memset(info, 0, sizeof(*info));
            info->program_id = get_u32(copies[selected] + 8u);
            for (key = 0u; key < CALC_STORAGE_KV_KEY_COUNT; ++key) {
                uint8_t length = copies[selected][KV_HEADER_SIZE + key * KV_ENTRY_SIZE];
                if (length != 0u) {
                    ++info->key_count;
                    info->data_bytes = (uint16_t)(info->data_bytes + length);
                }
            }
            kv_record_get_name(copies[selected], info->name);
        }
        ++found;
    }
    *count = found;
    status = found > capacity ? CALC_STORAGE_ERROR_CAPACITY : CALC_STORAGE_OK;
done:
    scratch_release(storage, copies, 2u * KV_RECORD_SIZE);
    return status;
}

calc_storage_status_t calculator_storage_kv_erase_program(calculator_storage_t *storage,
                                                          uint32_t program_id)
{
    uint8_t (*copies)[KV_RECORD_SIZE];
    static const uint8_t erased[64] = {
        0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu,
        0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu,
        0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu,
        0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu,
        0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu,
        0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu,
        0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu,
        0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu
    };
    uint8_t slot;
    calc_storage_status_t status = CALC_STORAGE_ERROR_NOT_FOUND;
    if (program_id == 0u || storage == NULL || storage->backend.read == NULL ||
        storage->backend.write == NULL ||
        storage->backend.size < CALC_STORAGE_EXTENSION_BASE + KV_REGION_SIZE) {
        return CALC_STORAGE_ERROR_ARGUMENT;
    }
    copies = scratch_allocate(storage, 2u * KV_RECORD_SIZE);
    if (copies == NULL) return CALC_STORAGE_ERROR_MEMORY;
    for (slot = 0u; slot < CALC_STORAGE_KV_PROGRAM_SLOTS; ++slot) {
        uint8_t copy;
        bool matched = false;
        for (copy = 0u; copy < 2u; ++copy) {
            uint32_t address = CALC_STORAGE_EXTENSION_BASE + slot * KV_SLOT_SIZE +
                               copy * KV_RECORD_SIZE;
            if (!storage->backend.read(storage->backend.context, address,
                                       copies[copy], KV_RECORD_SIZE)) {
                status = CALC_STORAGE_ERROR_IO;
                goto done;
            }
            if (kv_record_valid(copies[copy], program_id)) matched = true;
        }
        if (matched) {
            uint32_t address = CALC_STORAGE_EXTENSION_BASE + slot * KV_SLOT_SIZE;
            uint32_t end = address + 2u * KV_RECORD_SIZE;
            status = CALC_STORAGE_OK;
            while (address < end) {
                if (!storage->backend.write(storage->backend.context, address,
                                            erased, sizeof(erased))) {
                    status = CALC_STORAGE_ERROR_IO;
                    break;
                }
                address += sizeof(erased);
            }
            goto done;
        }
    }
done:
    scratch_release(storage, copies, 2u * KV_RECORD_SIZE);
    return status;
}

const char *calculator_storage_status_text(calc_storage_status_t status)
{
    if (status == CALC_STORAGE_ERROR_MEMORY) return "RAM insufficient";
    static const char *const text[] = {"OK", "参数错误", "存储读写错误", "存储格式错误", "校验失败", "存储容量不足", "数据不存在"};
    return (unsigned)status < sizeof(text) / sizeof(text[0]) ? text[status] : "未知存储错误";
}
