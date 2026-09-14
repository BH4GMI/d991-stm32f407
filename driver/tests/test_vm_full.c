#include "d991_program_vm.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    const uint8_t *code;
    uint32_t size;
} reader_t;

static bool read_code(void *context, uint32_t offset, uint8_t *data,
                      size_t length)
{
    reader_t *reader = context;
    if (reader == NULL || data == NULL || offset > reader->size ||
        length > reader->size - offset) return false;
    memcpy(data, reader->code + offset, length);
    return true;
}

static void put_u32(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8u);
    data[2] = (uint8_t)(value >> 16u);
    data[3] = (uint8_t)(value >> 24u);
}

int main(void)
{
    int32_t stack[16];
    uint32_t calls[4];
    uint8_t ram[64];
    uint8_t code[12];
    reader_t source;
    d991_program_vm_t vm;
    d991_program_package_t package = {
        .program_id = 1u,
        .code_offset = 0u,
        .code_length = sizeof(code),
        .ram_size = sizeof(ram),
        .stack_words = 16u,
        .call_depth = 4u,
        .abi = D991_PROGRAM_VM_ABI
    };
    d991_program_package_reader_t reader;

    memset(code, 0, sizeof(code));
    code[0] = D991_VM_OP_PUSH_I32;
    put_u32(code + 1u, 7u);
    code[5] = D991_VM_OP_PUSH_I32;
    put_u32(code + 6u, 5u);
    code[10] = D991_VM_OP_ADD;
    code[11] = D991_VM_OP_HALT;
    source.code = code;
    source.size = sizeof(code);
    reader.context = &source;
    reader.size = sizeof(code);
    reader.read = read_code;
    assert(d991_program_vm_bind_memory(&vm, stack, 16u, calls, 4u,
                                       ram, sizeof(ram)));
    assert(d991_program_vm_start(&vm, &package, &reader, NULL, NULL) ==
           D991_VM_OK);
    assert(d991_program_vm_run(&vm, 32u) == D991_VM_HALTED);
    assert(vm.stack_count == 1u && vm.stack[0] == 12);
    puts("full vm tests passed");
    return 0;
}
