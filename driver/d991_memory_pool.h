#ifndef D991_MEMORY_POOL_H
#define D991_MEMORY_POOL_H

#include "d991_psram.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define D991_MEMORY_INTERNAL_PAGE_SIZE 256u
/* Matches the 32 KiB internal pool used by the STM32 build
 * (32 KiB / 256 B = 128 pages). Bump together with D991_INTERNAL_POOL_SIZE. */
#define D991_MEMORY_MAX_INTERNAL_PAGES 128u
#define D991_MEMORY_MAX_EXTERNAL_PAGES 8192u
#define D991_MEMORY_MAX_OBJECTS 96u /* 96 x 16B 对象表;实测并发对象 <10,
                                      * 让出 384B 给并发防护的新增状态 */
#define D991_MEMORY_HANDLE_INVALID 0u
#define D991_MEMORY_TRANSFER_MAX 256u

#define D991_MEMORY_OWNER_UNSPECIFIED       0u
#define D991_MEMORY_OWNER_NUMERIC_JOB       1u
#define D991_MEMORY_OWNER_STORAGE           2u
#define D991_MEMORY_OWNER_EXTENSION_RUNTIME 3u
#define D991_MEMORY_OWNER_EXTENSION_VIEW    4u
#define D991_MEMORY_OWNER_PROGRAM_API       5u
#define D991_MEMORY_OWNER_COUNT             6u

enum {
    D991_MEMORY_BACKABLE = 0x01u,
    D991_MEMORY_ZERO = 0x02u
};

typedef uint32_t d991_memory_handle_t;

typedef enum {
    D991_MEMORY_OK = 0,
    D991_MEMORY_ERROR_ARGUMENT,
    D991_MEMORY_ERROR_NO_INTERNAL_MEMORY,
    D991_MEMORY_ERROR_NO_BACKING_MEMORY,
    D991_MEMORY_ERROR_HANDLE,
    D991_MEMORY_ERROR_BOUNDS,
    D991_MEMORY_ERROR_IO
} d991_memory_status_t;

typedef struct {
    uint32_t size;
    uint32_t generation;
    uint16_t page_count;
    uint16_t first_page;
    uint8_t flags;
    bool used;
    bool external;
    uint8_t owner;
} d991_memory_object_t;

/* 可选的池锁:固件里 Legacy/Native/Storage 三个任务都会调用
 * alloc/free,注入一对进入/退出回调即可串行化;主机测试留空即为无锁。 */
typedef void (*d991_memory_lock_fn)(void *context);

typedef struct {
    uint8_t *internal_memory;
    uint16_t internal_page_count;
    uint8_t internal_used[D991_MEMORY_MAX_INTERNAL_PAGES / 8u];
    uint8_t external_used[D991_MEMORY_MAX_EXTERNAL_PAGES / 8u];
    uint8_t external_initialized[D991_MEMORY_MAX_EXTERNAL_PAGES / 8u];
    d991_memory_object_t objects[D991_MEMORY_MAX_OBJECTS];
    d991_psram_t *psram;
    uint32_t internal_bytes_used;
    uint32_t external_bytes_used;
    uint32_t internal_high_water;
    uint32_t external_high_water;
    uint32_t generation_seed;
    d991_memory_lock_fn lock_enter;
    d991_memory_lock_fn lock_exit;
    void *lock_context;
} d991_memory_pool_t;

typedef struct {
    uint32_t internal_bytes_used;
    uint32_t external_bytes_used;
    uint32_t internal_high_water;
    uint32_t external_high_water;
} d991_memory_stats_t;

typedef struct {
    uint8_t owner;
    uint8_t reserved[3];
    uint32_t internal_bytes_used;
    uint32_t external_bytes_used;
    uint16_t allocation_count;
    uint16_t reserved_count;
} d991_memory_owner_stats_t;

bool d991_memory_pool_init(d991_memory_pool_t *pool, uint8_t *internal_memory,
                           size_t internal_size, d991_psram_t *psram);
d991_memory_status_t d991_memory_alloc(d991_memory_pool_t *pool, size_t size,
                                       uint32_t flags,
                                       d991_memory_handle_t *handle);
d991_memory_status_t d991_memory_alloc_owned(d991_memory_pool_t *pool,
    size_t size, uint32_t flags, uint8_t owner, d991_memory_handle_t *handle);
d991_memory_status_t d991_memory_free(d991_memory_pool_t *pool,
                                      d991_memory_handle_t handle);
d991_memory_status_t d991_memory_read(d991_memory_pool_t *pool,
                                      d991_memory_handle_t handle,
                                      size_t offset, void *data, size_t length);
d991_memory_status_t d991_memory_write(d991_memory_pool_t *pool,
                                       d991_memory_handle_t handle,
                                       size_t offset, const void *data,
                                       size_t length);
d991_memory_status_t d991_memory_size(const d991_memory_pool_t *pool,
                                      d991_memory_handle_t handle,
                                      size_t *size);
void *d991_memory_internal_pointer(d991_memory_pool_t *pool,
                                   d991_memory_handle_t handle);
bool d991_memory_pool_stats(const d991_memory_pool_t *pool,
                            d991_memory_stats_t *stats);
/* Like aggregate stats, caller must synchronize with concurrent alloc/free. */
bool d991_memory_pool_owner_stats(const d991_memory_pool_t *pool,
                                  uint8_t owner,
                                  d991_memory_owner_stats_t *stats);
void d991_memory_pool_reset(d991_memory_pool_t *pool);
void d991_memory_pool_set_lock(d991_memory_pool_t *pool,
                               d991_memory_lock_fn lock_enter,
                               d991_memory_lock_fn lock_exit,
                               void *lock_context);

#endif
