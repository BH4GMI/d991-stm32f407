#ifndef D991_FLASH_STORAGE_H
#define D991_FLASH_STORAGE_H

#include "calculator_storage.h"

#ifdef __cplusplus
extern "C" {
#endif

#define D991_FLASH_STORAGE_SECTOR_SIZE  (16u * 1024u)
#define D991_FLASH_STORAGE_SECTOR_COUNT 2u
#define D991_FLASH_STORAGE_SNAPSHOT_SIZE 8192u
#define D991_FLASH_STORAGE_SNAPSHOTS_PER_SECTOR 2u
#define D991_FLASH_STORAGE_SLOT0_BASE    0x08004000u
#define D991_FLASH_STORAGE_SLOT1_BASE    0x08008000u
#define D991_FLASH_STORAGE_END           0x0800c000u
#define D991_FLASH_STORAGE_MAIN_OFFSET  1024u

typedef bool (*d991_flash_storage_read_fn)(void *context, uint32_t address,
                                           uint8_t *data, size_t length);
typedef bool (*d991_flash_storage_erase_fn)(void *context, uint8_t slot);
typedef bool (*d991_flash_storage_program_fn)(void *context, uint32_t address,
                                              const uint8_t *data,
                                              size_t length);

typedef struct {
    void *context;
    d991_flash_storage_read_fn read;
    d991_flash_storage_erase_fn erase_slot;
    d991_flash_storage_program_fn program;
} d991_flash_storage_ops_t;

typedef struct {
    d991_flash_storage_ops_t flash;
    calc_storage_backend_t extension_backend;
    bool extension_available;
    int8_t pending_sector;
    int8_t pending_snapshot;
    uint32_t pending_generation;
} d991_flash_storage_t;

bool d991_flash_storage_init(d991_flash_storage_t *storage,
                             const d991_flash_storage_ops_t *flash,
                             const calc_storage_backend_t *extensions,
                             calc_storage_backend_t *backend);

#ifdef __cplusplus
}
#endif

#endif
