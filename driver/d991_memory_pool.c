#include "d991_memory_pool.h"

#include <limits.h>
#include <string.h>

static void pool_lock(const d991_memory_pool_t *pool)
{
    if (pool != NULL && pool->lock_enter != NULL) {
        pool->lock_enter(pool->lock_context);
    }
}

static void pool_unlock(const d991_memory_pool_t *pool)
{
    if (pool != NULL && pool->lock_exit != NULL) {
        pool->lock_exit(pool->lock_context);
    }
}

static bool page_used(const uint8_t *bitmap, uint16_t page)
{
    return (bitmap[page / 8u] & (uint8_t)(1u << (page % 8u))) != 0u;
}

static void set_page(uint8_t *bitmap, uint16_t page, bool used)
{
    uint8_t mask = (uint8_t)(1u << (page % 8u));
    if (used) bitmap[page / 8u] |= mask;
    else bitmap[page / 8u] &= (uint8_t)~mask;
}

static bool find_pages(const uint8_t *bitmap, uint16_t capacity,
                       uint16_t count, uint16_t *first)
{
    uint16_t start;
    uint16_t run = 0u;
    if (count == 0u || count > capacity || first == NULL) return false;
    for (start = 0u; start < capacity; ++start) {
        if (!page_used(bitmap, start)) {
            ++run;
            if (run == count) {
                *first = (uint16_t)(start + 1u - count);
                return true;
            }
        } else {
            run = 0u;
        }
    }
    return false;
}

static void mark_pages(uint8_t *bitmap, uint16_t first, uint16_t count,
                       bool used)
{
    uint16_t page;
    for (page = 0u; page < count; ++page) set_page(bitmap, first + page, used);
}

#define D991_MEMORY_GENERATION_MAX 0x7fffffu

static d991_memory_handle_t make_handle(uint16_t index, uint32_t generation)
{
    return (generation << 8u) | (uint32_t)(index + 1u);
}

static d991_memory_object_t *object_for(d991_memory_pool_t *pool,
                                        d991_memory_handle_t handle)
{
    uint16_t raw_index = (uint16_t)(handle & 0xffu);
    uint32_t generation = handle >> 8u;
    d991_memory_object_t *object;
    if (pool == NULL || raw_index == 0u || raw_index > D991_MEMORY_MAX_OBJECTS) {
        return NULL;
    }
    object = &pool->objects[raw_index - 1u];
    if (!object->used || object->generation != generation) return NULL;
    return object;
}

static const d991_memory_object_t *const_object_for(
    const d991_memory_pool_t *pool, d991_memory_handle_t handle)
{
    return object_for((d991_memory_pool_t *)pool, handle);
}

bool d991_memory_pool_init(d991_memory_pool_t *pool, uint8_t *internal_memory,
                           size_t internal_size, d991_psram_t *psram)
{
    if (pool == NULL || internal_memory == NULL ||
        internal_size < D991_MEMORY_INTERNAL_PAGE_SIZE) return false;
    internal_size -= internal_size % D991_MEMORY_INTERNAL_PAGE_SIZE;
    if (internal_size / D991_MEMORY_INTERNAL_PAGE_SIZE >
        D991_MEMORY_MAX_INTERNAL_PAGES) return false;
    memset(pool, 0, sizeof(*pool));
    pool->internal_memory = internal_memory;
    pool->internal_page_count =
        (uint16_t)(internal_size / D991_MEMORY_INTERNAL_PAGE_SIZE);
    pool->psram = psram;
    return true;
}

static d991_memory_status_t zero_external(d991_memory_pool_t *pool,
                                          uint32_t address, size_t length)
{
    static const uint8_t zeros[64] = {0};
    while (length != 0u) {
        size_t chunk = length < sizeof(zeros) ? length : sizeof(zeros);
        if (!d991_psram_write(pool->psram, address, zeros, chunk)) {
            return D991_MEMORY_ERROR_IO;
        }
        address += (uint32_t)chunk;
        length -= chunk;
    }
    return D991_MEMORY_OK;
}

static d991_memory_status_t d991_memory_alloc_unlocked(
    d991_memory_pool_t *pool, size_t size, uint32_t flags,
    d991_memory_handle_t *handle)
{
    uint16_t object_index;
    uint16_t first_page;
    uint16_t pages;
    bool external = false;
    d991_memory_object_t *object;
    if (pool == NULL || handle == NULL || size == 0u || size > UINT32_MAX) {
        return D991_MEMORY_ERROR_ARGUMENT;
    }
    if ((flags & ~(D991_MEMORY_BACKABLE | D991_MEMORY_ZERO)) != 0u) {
        return D991_MEMORY_ERROR_ARGUMENT;
    }
    *handle = D991_MEMORY_HANDLE_INVALID;
    for (object_index = 0u; object_index < D991_MEMORY_MAX_OBJECTS;
         ++object_index) {
        if (!pool->objects[object_index].used) break;
    }
    if (object_index == D991_MEMORY_MAX_OBJECTS) {
        return D991_MEMORY_ERROR_NO_INTERNAL_MEMORY;
    }
    {
        size_t internal_pages = size / D991_MEMORY_INTERNAL_PAGE_SIZE +
            (size % D991_MEMORY_INTERNAL_PAGE_SIZE != 0u ? 1u : 0u);
        pages = internal_pages <= UINT16_MAX ? (uint16_t)internal_pages : 0u;
    }
    if (pages == 0u ||
        !find_pages(pool->internal_used, pool->internal_page_count, pages,
                    &first_page)) {
        uint32_t external_pages = (uint32_t)(size / D991_PSRAM_PAGE_SIZE +
            (size % D991_PSRAM_PAGE_SIZE != 0u ? 1u : 0u));
        if ((flags & D991_MEMORY_BACKABLE) == 0u) {
            return D991_MEMORY_ERROR_NO_INTERNAL_MEMORY;
        }
        if (!d991_psram_ready(pool->psram) ||
            external_pages > UINT16_MAX ||
            !find_pages(pool->external_used, D991_MEMORY_MAX_EXTERNAL_PAGES,
                        (uint16_t)external_pages, &first_page)) {
            return D991_MEMORY_ERROR_NO_BACKING_MEMORY;
        }
        pages = (uint16_t)external_pages;
        external = true;
    }
    object = &pool->objects[object_index];
    if (pool->generation_seed >= D991_MEMORY_GENERATION_MAX) {
        pool->generation_seed = 0u;
    }
    ++pool->generation_seed;
    object->generation = pool->generation_seed;
    object->size = (uint32_t)size;
    object->page_count = pages;
    object->first_page = first_page;
    object->flags = (uint8_t)flags;
    object->external = external;
    object->used = true;
    if (external) {
        mark_pages(pool->external_used, first_page, pages, true);
        mark_pages(pool->external_initialized, first_page, pages, false);
        pool->external_bytes_used += (uint32_t)pages * D991_PSRAM_PAGE_SIZE;
        if (pool->external_bytes_used > pool->external_high_water) {
            pool->external_high_water = pool->external_bytes_used;
        }
    } else {
        uint32_t bytes = (uint32_t)pages * D991_MEMORY_INTERNAL_PAGE_SIZE;
        mark_pages(pool->internal_used, first_page, pages, true);
        pool->internal_bytes_used += bytes;
        if ((flags & D991_MEMORY_ZERO) != 0u) {
            memset(pool->internal_memory +
                       (uint32_t)first_page * D991_MEMORY_INTERNAL_PAGE_SIZE,
                   0, size);
        }
        if (pool->internal_bytes_used > pool->internal_high_water) {
            pool->internal_high_water = pool->internal_bytes_used;
        }
    }
    *handle = make_handle(object_index, object->generation);
    return D991_MEMORY_OK;
}

d991_memory_status_t d991_memory_alloc(d991_memory_pool_t *pool, size_t size,
                                       uint32_t flags,
                                       d991_memory_handle_t *handle)
{
    d991_memory_status_t status;
    if (pool == NULL) return D991_MEMORY_ERROR_ARGUMENT;
    pool_lock(pool);
    status = d991_memory_alloc_unlocked(pool, size, flags, handle);
    pool_unlock(pool);
    return status;
}

static d991_memory_status_t d991_memory_free_unlocked(
    d991_memory_pool_t *pool, d991_memory_handle_t handle)
{
    d991_memory_object_t *object = object_for(pool, handle);
    if (object == NULL) return D991_MEMORY_ERROR_HANDLE;
    if (object->external) {
        mark_pages(pool->external_initialized, object->first_page,
                   object->page_count, false);
        mark_pages(pool->external_used, object->first_page,
                   object->page_count, false);
        pool->external_bytes_used -=
            (uint32_t)object->page_count * D991_PSRAM_PAGE_SIZE;
    } else {
        memset(pool->internal_memory +
                   (uint32_t)object->first_page * D991_MEMORY_INTERNAL_PAGE_SIZE,
               0, object->size);
        mark_pages(pool->internal_used, object->first_page,
                   object->page_count, false);
        pool->internal_bytes_used -=
            (uint32_t)object->page_count * D991_MEMORY_INTERNAL_PAGE_SIZE;
    }
    object->used = false;
    object->size = 0u;
    object->page_count = 0u;
    object->first_page = 0u;
    return D991_MEMORY_OK;
}

d991_memory_status_t d991_memory_free(d991_memory_pool_t *pool,
                                      d991_memory_handle_t handle)
{
    d991_memory_status_t status;
    if (pool == NULL) return D991_MEMORY_ERROR_HANDLE;
    pool_lock(pool);
    status = d991_memory_free_unlocked(pool, handle);
    pool_unlock(pool);
    return status;
}

static d991_memory_status_t check_access(d991_memory_pool_t *pool,
                                         d991_memory_handle_t handle,
                                         size_t offset, size_t length,
                                         d991_memory_object_t **object)
{
    *object = object_for(pool, handle);
    if (*object == NULL) return D991_MEMORY_ERROR_HANDLE;
    if (offset > (*object)->size || length > (*object)->size - offset) {
        return D991_MEMORY_ERROR_BOUNDS;
    }
    return D991_MEMORY_OK;
}

d991_memory_status_t d991_memory_read(d991_memory_pool_t *pool,
                                      d991_memory_handle_t handle,
                                      size_t offset, void *data, size_t length)
{
    d991_memory_object_t *object;
    d991_memory_status_t status;
    if (data == NULL && length != 0u) return D991_MEMORY_ERROR_ARGUMENT;
    status = check_access(pool, handle, offset, length, &object);
    if (status != D991_MEMORY_OK || length == 0u) return status;
    if (object->external) {
        uint8_t *output = data;
        while (length != 0u) {
            uint32_t object_offset = (uint32_t)offset;
            uint16_t page = (uint16_t)(object->first_page +
                object_offset / D991_PSRAM_PAGE_SIZE);
            uint32_t page_offset = object_offset % D991_PSRAM_PAGE_SIZE;
            size_t chunk = D991_PSRAM_PAGE_SIZE - page_offset;
            if (chunk > length) chunk = length;
            if (!page_used(pool->external_initialized, page)) {
                memset(output, 0, chunk);
            } else if (!d991_psram_read(
                           pool->psram,
                           (uint32_t)page * D991_PSRAM_PAGE_SIZE + page_offset,
                           output, chunk)) {
                return D991_MEMORY_ERROR_IO;
            }
            output += chunk;
            offset += chunk;
            length -= chunk;
        }
        return D991_MEMORY_OK;
    }
    memcpy(data, pool->internal_memory +
                     (uint32_t)object->first_page *
                         D991_MEMORY_INTERNAL_PAGE_SIZE + offset,
           length);
    return D991_MEMORY_OK;
}

d991_memory_status_t d991_memory_write(d991_memory_pool_t *pool,
                                       d991_memory_handle_t handle,
                                       size_t offset, const void *data,
                                       size_t length)
{
    d991_memory_object_t *object;
    d991_memory_status_t status;
    if (data == NULL && length != 0u) return D991_MEMORY_ERROR_ARGUMENT;
    status = check_access(pool, handle, offset, length, &object);
    if (status != D991_MEMORY_OK || length == 0u) return status;
    if (object->external) {
        const uint8_t *input = data;
        while (length != 0u) {
            uint32_t object_offset = (uint32_t)offset;
            uint16_t page = (uint16_t)(object->first_page +
                object_offset / D991_PSRAM_PAGE_SIZE);
            uint32_t page_offset = object_offset % D991_PSRAM_PAGE_SIZE;
            uint32_t address = (uint32_t)page * D991_PSRAM_PAGE_SIZE;
            size_t chunk = D991_PSRAM_PAGE_SIZE - page_offset;
            if (chunk > length) chunk = length;
            if (!page_used(pool->external_initialized, page) &&
                (page_offset != 0u || chunk != D991_PSRAM_PAGE_SIZE) &&
                zero_external(pool, address, D991_PSRAM_PAGE_SIZE) !=
                    D991_MEMORY_OK) {
                return D991_MEMORY_ERROR_IO;
            }
            if (!d991_psram_write(pool->psram, address + page_offset,
                                  input, chunk)) {
                return D991_MEMORY_ERROR_IO;
            }
            set_page(pool->external_initialized, page, true);
            input += chunk;
            offset += chunk;
            length -= chunk;
        }
        return D991_MEMORY_OK;
    }
    memcpy(pool->internal_memory +
               (uint32_t)object->first_page * D991_MEMORY_INTERNAL_PAGE_SIZE +
               offset,
           data, length);
    return D991_MEMORY_OK;
}

d991_memory_status_t d991_memory_size(const d991_memory_pool_t *pool,
                                      d991_memory_handle_t handle,
                                      size_t *size)
{
    const d991_memory_object_t *object;
    if (size == NULL) return D991_MEMORY_ERROR_ARGUMENT;
    object = const_object_for(pool, handle);
    if (object == NULL) return D991_MEMORY_ERROR_HANDLE;
    *size = object->size;
    return D991_MEMORY_OK;
}

void *d991_memory_internal_pointer(d991_memory_pool_t *pool,
                                   d991_memory_handle_t handle)
{
    d991_memory_object_t *object = object_for(pool, handle);
    if (object == NULL || object->external) return NULL;
    return pool->internal_memory +
           (uint32_t)object->first_page * D991_MEMORY_INTERNAL_PAGE_SIZE;
}

bool d991_memory_pool_stats(const d991_memory_pool_t *pool,
                            d991_memory_stats_t *stats)
{
    if (pool == NULL || stats == NULL) return false;
    stats->internal_bytes_used = pool->internal_bytes_used;
    stats->external_bytes_used = pool->external_bytes_used;
    stats->internal_high_water = pool->internal_high_water;
    stats->external_high_water = pool->external_high_water;
    return true;
}

void d991_memory_pool_set_lock(d991_memory_pool_t *pool,
                               d991_memory_lock_fn lock_enter,
                               d991_memory_lock_fn lock_exit,
                               void *lock_context)
{
    if (pool == NULL) return;
    pool->lock_enter = lock_enter;
    pool->lock_exit = lock_exit;
    pool->lock_context = lock_context;
}

static void d991_memory_pool_reset_unlocked(d991_memory_pool_t *pool)
{
    uint16_t object_index;
    uint8_t *memory;
    uint16_t page_count;
    d991_psram_t *psram;
    uint32_t generation_seed;
    uint32_t internal_high_water;
    uint32_t external_high_water;
    if (pool == NULL) return;
    for (object_index = 0u; object_index < D991_MEMORY_MAX_OBJECTS;
         ++object_index) {
        const d991_memory_object_t *object = &pool->objects[object_index];
        if (object->used && !object->external) {
            memset(pool->internal_memory +
                       (uint32_t)object->first_page *
                           D991_MEMORY_INTERNAL_PAGE_SIZE,
                   0, object->size);
        }
    }
    memory = pool->internal_memory;
    page_count = pool->internal_page_count;
    psram = pool->psram;
    generation_seed = pool->generation_seed;
    internal_high_water = pool->internal_high_water;
    external_high_water = pool->external_high_water;
    {
        /* 注入的锁指针必须穿越整池清零,否则 unlock 变成空操作。 */
        d991_memory_lock_fn lock_enter = pool->lock_enter;
        d991_memory_lock_fn lock_exit = pool->lock_exit;
        void *lock_context = pool->lock_context;
        memset(pool, 0, sizeof(*pool));
        pool->lock_enter = lock_enter;
        pool->lock_exit = lock_exit;
        pool->lock_context = lock_context;
    }
    pool->internal_memory = memory;
    pool->internal_page_count = page_count;
    pool->psram = psram;
    pool->generation_seed = generation_seed;
    pool->internal_high_water = internal_high_water;
    pool->external_high_water = external_high_water;
}

void d991_memory_pool_reset(d991_memory_pool_t *pool)
{
    if (pool == NULL) return;
    pool_lock(pool);
    d991_memory_pool_reset_unlocked(pool);
    pool_unlock(pool);
}
