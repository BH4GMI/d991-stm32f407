#include "d991_memory_pool.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    uint8_t memory[512];
    uint8_t input[32];
    uint8_t output[32];
    d991_memory_pool_t pool;
    d991_memory_handle_t handle;
    d991_memory_stats_t stats;
    d991_memory_owner_stats_t owner_stats;
    size_t index;

    memset(input, 0x5au, sizeof(input));
    memset(output, 0, sizeof(output));
    assert(d991_memory_pool_init(&pool, memory, sizeof(memory), NULL));
    assert(d991_memory_alloc_owned(&pool, sizeof(input), D991_MEMORY_ZERO,
        D991_MEMORY_OWNER_NUMERIC_JOB, &handle) == D991_MEMORY_OK);
    assert(pool.objects[(handle & 0xffu) - 1u].owner ==
           D991_MEMORY_OWNER_NUMERIC_JOB);
    assert(d991_memory_read(&pool, handle, 0u, output, sizeof(output)) ==
           D991_MEMORY_OK);
    for (index = 0u; index < sizeof(output); ++index) {
        assert(output[index] == 0u);
    }
    assert(d991_memory_write(&pool, handle, 0u, input, sizeof(input)) ==
           D991_MEMORY_OK);
    memset(output, 0, sizeof(output));
    assert(d991_memory_read(&pool, handle, 0u, output, sizeof(output)) ==
           D991_MEMORY_OK);
    assert(memcmp(input, output, sizeof(input)) == 0);
    assert(d991_memory_read(&pool, handle, sizeof(input), output, 1u) ==
           D991_MEMORY_ERROR_BOUNDS);
    assert(d991_memory_pool_stats(&pool, &stats));
    assert(stats.internal_bytes_used == D991_MEMORY_INTERNAL_PAGE_SIZE &&
           stats.internal_high_water == D991_MEMORY_INTERNAL_PAGE_SIZE);
    assert(d991_memory_pool_owner_stats(&pool, D991_MEMORY_OWNER_NUMERIC_JOB,
        &owner_stats));
    assert(owner_stats.owner == D991_MEMORY_OWNER_NUMERIC_JOB &&
           owner_stats.internal_bytes_used == D991_MEMORY_INTERNAL_PAGE_SIZE &&
           owner_stats.external_bytes_used == 0u &&
           owner_stats.allocation_count == 1u);
    assert(d991_memory_pool_owner_stats(&pool, D991_MEMORY_OWNER_STORAGE,
        &owner_stats));
    assert(owner_stats.internal_bytes_used == 0u &&
           owner_stats.allocation_count == 0u);
    assert(!d991_memory_pool_owner_stats(&pool, D991_MEMORY_OWNER_COUNT,
        &owner_stats));
    assert(d991_memory_alloc_owned(&pool, sizeof(input), D991_MEMORY_ZERO,
        D991_MEMORY_OWNER_COUNT, &handle) == D991_MEMORY_ERROR_ARGUMENT);
    assert(d991_memory_free(&pool, handle) == D991_MEMORY_OK);
    assert(d991_memory_free(&pool, handle) == D991_MEMORY_ERROR_HANDLE);
    assert(d991_memory_pool_owner_stats(&pool, D991_MEMORY_OWNER_NUMERIC_JOB,
        &owner_stats) && owner_stats.allocation_count == 0u &&
        owner_stats.internal_bytes_used == 0u);
    assert(d991_memory_pool_stats(&pool, &stats) &&
           stats.internal_bytes_used == 0u &&
           stats.internal_high_water == D991_MEMORY_INTERNAL_PAGE_SIZE);
    assert(d991_memory_read(&pool, handle, 0u, output, 1u) ==
           D991_MEMORY_ERROR_HANDLE);
    puts("memory pool tests passed");
    return 0;
}
