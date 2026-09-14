#include "d991_program_runtime.h"

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef union {
    max_align_t alignment;
    uint8_t bytes[4096];
} test_memory_t;

typedef struct {
    test_memory_t memory;
    bool allocated;
    bool released_zeroed;
    size_t requested;
} test_allocator_t;

static void *test_allocate(void *context, size_t size)
{
    test_allocator_t *allocator = context;
    if (allocator->allocated || size > sizeof(allocator->memory.bytes)) {
        return NULL;
    }
    allocator->allocated = true;
    allocator->requested = size;
    memset(allocator->memory.bytes, 0xa5, size);
    return allocator->memory.bytes;
}

static void test_release(void *context, void *memory, size_t size)
{
    test_allocator_t *allocator = context;
    size_t index;
    allocator->released_zeroed = memory == allocator->memory.bytes &&
                                 size == allocator->requested;
    for (index = 0u; allocator->released_zeroed && index < size; ++index) {
        if (allocator->memory.bytes[index] != 0u) {
            allocator->released_zeroed = false;
        }
    }
    allocator->allocated = false;
}

int main(void)
{
    test_allocator_t allocator = {0};
    const d991_runtime_allocator_t interface = {
        .context = &allocator,
        .allocate = test_allocate,
        .release = test_release
    };
    d991_program_runtime_t runtime;
    uint8_t readback[3];

    assert(d991_program_runtime_create(&runtime, &interface));
    assert(!d991_program_runtime_active(&runtime));
    assert(d991_program_runtime_acquire(&runtime, 128u));
    assert(d991_program_runtime_active(&runtime));
    assert(runtime.code_length == 128u && runtime.vm != NULL && runtime.code != NULL);
    runtime.code[4] = 0x12u;
    runtime.code[5] = 0x34u;
    runtime.code[6] = 0x56u;
    assert(d991_program_runtime_read(&runtime, 4u, readback, sizeof(readback)));
    assert(readback[0] == 0x12u && readback[1] == 0x34u && readback[2] == 0x56u);
    assert(!d991_program_runtime_read(&runtime, 127u, readback, sizeof(readback)));
    assert(!d991_program_runtime_acquire(&runtime, 64u));

    runtime.vm->ram[0] = 0xffu;
    d991_program_runtime_release(&runtime);
    assert(!d991_program_runtime_active(&runtime));
    assert(runtime.vm == NULL && runtime.code == NULL && runtime.code_length == 0u);
    assert(allocator.released_zeroed && !allocator.allocated);
    d991_program_runtime_release(&runtime);

    puts("D991 program runtime tests passed");
    return 0;
}
