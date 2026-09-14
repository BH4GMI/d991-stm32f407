/* !!! 仅供参考,不参与任何构建 !!!
 * 本文件的现行实现是 Rust(rust/crates/),此 C 副本仅作行为参考。
 * 契约以同名 .h 头文件为准;布局由 driver/tests/test_abi_layout.c 锁定。
 * 详见 AGENTS.md「Rust 可移植核心」。
 */
#include "d991_program_runtime.h"

#include <stdalign.h>
#include <string.h>

static size_t aligned_vm_size(void)
{
    const size_t alignment = alignof(max_align_t);
    return (sizeof(d991_program_vm_t) + alignment - 1u) & ~(alignment - 1u);
}

static size_t align_size(size_t value)
{
    const size_t alignment = alignof(max_align_t);
    if (value > SIZE_MAX - (alignment - 1u)) return 0u;
    return (value + alignment - 1u) & ~(alignment - 1u);
}

size_t d991_program_runtime_required_size(uint32_t code_length)
{
    return d991_program_runtime_required_size_config(
        code_length, D991_PROGRAM_DEFAULT_RAM_SIZE,
        D991_PROGRAM_DEFAULT_STACK_WORDS, D991_PROGRAM_DEFAULT_CALL_DEPTH);
}

size_t d991_program_runtime_required_size_config(uint32_t code_length,
                                                 uint32_t ram_size,
                                                 uint32_t stack_words,
                                                 uint32_t call_depth)
{
    size_t required = aligned_vm_size();
    size_t parts[4] = {
        align_size((size_t)stack_words * sizeof(int32_t)),
        align_size((size_t)call_depth * sizeof(uint32_t)),
        align_size(ram_size), align_size(code_length)
    };
    size_t index;
    if (code_length == 0u || ram_size == 0u || stack_words == 0u ||
        call_depth == 0u) return 0u;
    for (index = 0u; index < 4u; ++index) {
        if (parts[index] == 0u) return 0u;
        if (parts[index] > SIZE_MAX - required) return 0u;
        required += parts[index];
    }
    return required;
}

size_t d991_program_runtime_required_streamed_size_config(
    uint32_t ram_size, uint32_t stack_words, uint32_t call_depth)
{
    size_t required = aligned_vm_size();
    size_t parts[3] = {
        align_size((size_t)stack_words * sizeof(int32_t)),
        align_size((size_t)call_depth * sizeof(uint32_t)), align_size(ram_size)
    };
    size_t index;
    if (ram_size == 0u || stack_words == 0u || call_depth == 0u) return 0u;
    for (index = 0u; index < 3u; ++index) {
        if (parts[index] == 0u) return 0u;
        if (parts[index] > SIZE_MAX - required) return 0u;
        required += parts[index];
    }
    return required;
}

bool d991_program_runtime_create(d991_program_runtime_t *runtime,
                                 const d991_runtime_allocator_t *allocator)
{
    if (runtime == NULL || allocator == NULL || allocator->allocate == NULL ||
        allocator->release == NULL) {
        return false;
    }
    memset(runtime, 0, sizeof(*runtime));
    runtime->allocator = *allocator;
    return true;
}

bool d991_program_runtime_acquire(d991_program_runtime_t *runtime,
                                  uint32_t code_length)
{
    return d991_program_runtime_acquire_config(
        runtime, code_length, D991_PROGRAM_DEFAULT_RAM_SIZE,
        D991_PROGRAM_DEFAULT_STACK_WORDS, D991_PROGRAM_DEFAULT_CALL_DEPTH);
}

bool d991_program_runtime_acquire_config(d991_program_runtime_t *runtime,
                                         uint32_t code_length,
                                         uint32_t ram_size,
                                         uint32_t stack_words,
                                         uint32_t call_depth)
{
    size_t required;
    size_t offset;
    void *allocation;
    if (runtime == NULL || code_length == 0u || runtime->allocation != NULL) {
        return false;
    }
    required = d991_program_runtime_required_size_config(
        code_length, ram_size, stack_words, call_depth);
    if (required == 0u) {
        return false;
    }
    allocation = runtime->allocator.allocate(runtime->allocator.context, required);
    if (allocation == NULL) {
        return false;
    }
    memset(allocation, 0, required);
    runtime->allocation = allocation;
    runtime->allocation_size = required;
    runtime->vm = allocation;
    offset = aligned_vm_size();
    runtime->vm->stack = (int32_t *)((uint8_t *)allocation + offset);
    runtime->vm->stack_capacity = stack_words;
    offset += align_size((size_t)stack_words * sizeof(int32_t));
    runtime->vm->calls = (uint32_t *)((uint8_t *)allocation + offset);
    runtime->vm->call_capacity = call_depth;
    offset += align_size((size_t)call_depth * sizeof(uint32_t));
    runtime->vm->ram = (uint8_t *)allocation + offset;
    runtime->vm->ram_size = ram_size;
    offset += align_size(ram_size);
    runtime->code = (uint8_t *)allocation + offset;
    runtime->code_length = code_length;
    return true;
}

bool d991_program_runtime_acquire_streamed_config(
    d991_program_runtime_t *runtime, uint32_t code_length, uint32_t ram_size,
    uint32_t stack_words, uint32_t call_depth)
{
    size_t required;
    size_t offset;
    void *allocation;
    if (runtime == NULL || code_length == 0u || runtime->allocation != NULL) {
        return false;
    }
    required = d991_program_runtime_required_streamed_size_config(
        ram_size, stack_words, call_depth);
    if (required == 0u) return false;
    allocation = runtime->allocator.allocate(runtime->allocator.context, required);
    if (allocation == NULL) return false;
    memset(allocation, 0, required);
    runtime->allocation = allocation;
    runtime->allocation_size = required;
    runtime->vm = allocation;
    offset = aligned_vm_size();
    runtime->vm->stack = (int32_t *)((uint8_t *)allocation + offset);
    runtime->vm->stack_capacity = stack_words;
    offset += align_size((size_t)stack_words * sizeof(int32_t));
    runtime->vm->calls = (uint32_t *)((uint8_t *)allocation + offset);
    runtime->vm->call_capacity = call_depth;
    offset += align_size((size_t)call_depth * sizeof(uint32_t));
    runtime->vm->ram = (uint8_t *)allocation + offset;
    runtime->vm->ram_size = ram_size;
    runtime->code = NULL;
    runtime->code_length = code_length;
    return true;
}

bool d991_program_runtime_bind_streamed_config(
    d991_program_runtime_t *runtime, d991_program_vm_t *vm,
    int32_t *stack, uint32_t stack_capacity, uint32_t *calls,
    uint32_t call_capacity, uint8_t *ram, uint32_t ram_capacity,
    uint32_t code_length, uint32_t ram_size, uint32_t stack_words,
    uint32_t call_depth)
{
    if (runtime == NULL || vm == NULL || stack == NULL || calls == NULL ||
        ram == NULL || code_length == 0u || runtime->allocation != NULL ||
        ram_size == 0u || ram_size > ram_capacity ||
        stack_words == 0u || stack_words > stack_capacity ||
        call_depth == 0u || call_depth > call_capacity) {
        return false;
    }
    memset(vm, 0, sizeof(*vm));
    memset(stack, 0, (size_t)stack_words * sizeof(*stack));
    memset(calls, 0, (size_t)call_depth * sizeof(*calls));
    memset(ram, 0, ram_size);
    runtime->allocation = vm;
    runtime->allocation_size = 0u;
    runtime->vm = vm;
    runtime->vm->stack = stack;
    runtime->vm->stack_capacity = stack_words;
    runtime->vm->calls = calls;
    runtime->vm->call_capacity = call_depth;
    runtime->vm->ram = ram;
    runtime->vm->ram_size = ram_size;
    runtime->code = NULL;
    runtime->code_length = code_length;
    runtime->static_binding = true;
    runtime->static_ram = ram;
    runtime->static_ram_size = ram_size;
    return true;
}

void d991_program_runtime_release(d991_program_runtime_t *runtime)
{
    void *allocation;
    size_t allocation_size;
    if (runtime == NULL || runtime->allocation == NULL) {
        return;
    }
    if (runtime->static_binding) {
        if (runtime->vm != NULL) d991_program_vm_reset(runtime->vm);
        if (runtime->static_ram != NULL) {
            memset(runtime->static_ram, 0, runtime->static_ram_size);
        }
        runtime->allocation = NULL;
        runtime->allocation_size = 0u;
        runtime->vm = NULL;
        runtime->code = NULL;
        runtime->code_length = 0u;
        runtime->static_binding = false;
        runtime->static_ram = NULL;
        runtime->static_ram_size = 0u;
        return;
    }
    allocation = runtime->allocation;
    allocation_size = runtime->allocation_size;
    if (runtime->vm != NULL) {
        d991_program_vm_reset(runtime->vm);
    }
    memset(allocation, 0, allocation_size);
    runtime->allocation = NULL;
    runtime->allocation_size = 0u;
    runtime->vm = NULL;
    runtime->code = NULL;
    runtime->code_length = 0u;
    runtime->allocator.release(runtime->allocator.context, allocation,
                               allocation_size);
}

bool d991_program_runtime_read(void *context, uint32_t offset,
                               uint8_t *data, size_t length)
{
    const d991_program_runtime_t *runtime = context;
    if (runtime == NULL || runtime->allocation == NULL || runtime->code == NULL || data == NULL ||
        offset > runtime->code_length || length > runtime->code_length - offset) {
        return false;
    }
    memcpy(data, runtime->code + offset, length);
    return true;
}

bool d991_program_runtime_active(const d991_program_runtime_t *runtime)
{
    return runtime != NULL && runtime->allocation != NULL;
}
