#ifndef CALCULATOR_STORAGE_H
#define CALCULATOR_STORAGE_H

#include "calculator_engine.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Two records are used so an interrupted EEPROM write leaves one valid copy. */
#define CALC_STORAGE_PAYLOAD_CAPACITY 6400u
#define CALC_STORAGE_HEADER_SIZE       16u
#define CALC_STORAGE_SLOT_SIZE         (CALC_STORAGE_HEADER_SIZE + CALC_STORAGE_PAYLOAD_CAPACITY)
#define CALC_STORAGE_REQUIRED_BYTES    (2u * CALC_STORAGE_SLOT_SIZE)
#define CALC_STORAGE_FORMAT_VERSION    1u
#define CALC_STORAGE_EXTENSION_BASE    CALC_STORAGE_REQUIRED_BYTES
#define CALC_STORAGE_KV_PROGRAM_SLOTS  8u
#define CALC_STORAGE_KV_KEY_COUNT      15u
#define CALC_STORAGE_KV_VALUE_CAPACITY 64u
#define CALC_STORAGE_KV_NAME_CAPACITY  25u
/* KV operations use two 1 KiB journal copies at a time. */
#define CALC_STORAGE_KV_SCRATCH_SIZE    (2u * 1024u)

typedef struct {
    uint32_t program_id;
    uint16_t data_bytes;
    uint8_t key_count;
    char name[CALC_STORAGE_KV_NAME_CAPACITY];
} calc_storage_program_info_t;

typedef enum {
    CALC_STORAGE_ERASE_CALCULATOR = 0,
    CALC_STORAGE_ERASE_EXTENSIONS,
    CALC_STORAGE_ERASE_ALL
} calc_storage_erase_scope_t;

typedef struct {
    bool available;
    bool calculator_data;
    bool extension_data;
    uint32_t total_bytes;
    uint32_t calculator_bytes;
    uint32_t extension_bytes;
} calc_storage_info_t;

typedef enum {
    CALC_STORAGE_OK = 0,
    CALC_STORAGE_ERROR_ARGUMENT,
    CALC_STORAGE_ERROR_IO,
    CALC_STORAGE_ERROR_FORMAT,
    CALC_STORAGE_ERROR_CRC,
    CALC_STORAGE_ERROR_CAPACITY,
    CALC_STORAGE_ERROR_NOT_FOUND,
    CALC_STORAGE_ERROR_MEMORY
} calc_storage_status_t;

typedef bool (*calc_storage_read_fn)(void *context, uint32_t address,
                                     uint8_t *data, size_t length);
typedef bool (*calc_storage_write_fn)(void *context, uint32_t address,
                                      const uint8_t *data, size_t length);
typedef void *(*calc_storage_allocate_fn)(void *context, size_t size);
typedef void (*calc_storage_release_fn)(void *context, void *memory, size_t size);

typedef struct {
    void *context;
    uint32_t size;
    calc_storage_read_fn read;
    calc_storage_write_fn write;
} calc_storage_backend_t;

typedef struct {
    void *context;
    calc_storage_allocate_fn allocate;
    calc_storage_release_fn release;
} calc_storage_allocator_t;

typedef struct {
    calc_storage_backend_t backend;
    calc_storage_allocator_t allocator;
    uint32_t next_generation;
} calculator_storage_t;

void calculator_storage_init(calculator_storage_t *storage,
                             const calc_storage_backend_t *backend,
                             const calc_storage_allocator_t *allocator);
calc_storage_status_t calculator_storage_save(calculator_storage_t *storage,
                                              const calculator_engine_t *engine);
calc_storage_status_t calculator_storage_load(calculator_storage_t *storage,
                                              calculator_engine_t *engine);
calc_storage_status_t calculator_storage_inspect(const calculator_storage_t *storage,
                                                 calc_storage_info_t *info);
calc_storage_status_t calculator_storage_erase(calculator_storage_t *storage,
                                               calc_storage_erase_scope_t scope);
calc_storage_status_t calculator_storage_kv_get(calculator_storage_t *storage,
                                                uint32_t program_id, uint8_t key,
                                                uint8_t *data, size_t capacity,
                                                size_t *length);
calc_storage_status_t calculator_storage_kv_set(calculator_storage_t *storage,
                                                uint32_t program_id, uint8_t key,
                                                const uint8_t *data, size_t length);
calc_storage_status_t calculator_storage_kv_set_named(calculator_storage_t *storage,
                                                      uint32_t program_id,
                                                      const char *program_name,
                                                      uint8_t key,
                                                      const uint8_t *data,
                                                      size_t length);
calc_storage_status_t calculator_storage_kv_list(const calculator_storage_t *storage,
                                                 calc_storage_program_info_t *programs,
                                                 size_t capacity, size_t *count);
calc_storage_status_t calculator_storage_kv_erase_program(calculator_storage_t *storage,
                                                          uint32_t program_id);
const char *calculator_storage_status_text(calc_storage_status_t status);

#ifdef __cplusplus
}
#endif

#endif
