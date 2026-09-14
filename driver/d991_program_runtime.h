#ifndef D991_PROGRAM_RUNTIME_H
#define D991_PROGRAM_RUNTIME_H

#include "d991_program_vm.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void *(*d991_runtime_allocate_fn)(void *context, size_t size);
typedef void (*d991_runtime_release_fn)(void *context, void *memory, size_t size);

typedef struct {
    void *context;
    d991_runtime_allocate_fn allocate;
    d991_runtime_release_fn release;
} d991_runtime_allocator_t;

typedef struct {
    d991_runtime_allocator_t allocator;
    void *allocation;
    size_t allocation_size;
    d991_program_vm_t *vm;
    uint8_t *code;
    uint32_t code_length;
    bool static_binding;
    uint8_t *static_ram;
    uint32_t static_ram_size;
} d991_program_runtime_t;

bool d991_program_runtime_create(d991_program_runtime_t *runtime,
                                 const d991_runtime_allocator_t *allocator);
bool d991_program_runtime_acquire(d991_program_runtime_t *runtime,
                                  uint32_t code_length);
bool d991_program_runtime_acquire_config(d991_program_runtime_t *runtime,
                                         uint32_t code_length,
                                         uint32_t ram_size,
                                         uint32_t stack_words,
                                         uint32_t call_depth);
bool d991_program_runtime_acquire_streamed_config(
    d991_program_runtime_t *runtime, uint32_t code_length, uint32_t ram_size,
    uint32_t stack_words, uint32_t call_depth);
bool d991_program_runtime_bind_streamed_config(
    d991_program_runtime_t *runtime, d991_program_vm_t *vm,
    int32_t *stack, uint32_t stack_capacity, uint32_t *calls,
    uint32_t call_capacity, uint8_t *ram, uint32_t ram_capacity,
    uint32_t code_length, uint32_t ram_size, uint32_t stack_words,
    uint32_t call_depth);
void d991_program_runtime_release(d991_program_runtime_t *runtime);
bool d991_program_runtime_read(void *context, uint32_t offset,
                               uint8_t *data, size_t length);
bool d991_program_runtime_active(const d991_program_runtime_t *runtime);
size_t d991_program_runtime_required_size(uint32_t code_length);
size_t d991_program_runtime_required_size_config(uint32_t code_length,
                                                 uint32_t ram_size,
                                                 uint32_t stack_words,
                                                 uint32_t call_depth);
size_t d991_program_runtime_required_streamed_size_config(
    uint32_t ram_size, uint32_t stack_words, uint32_t call_depth);

#ifdef __cplusplus
}
#endif

#endif
