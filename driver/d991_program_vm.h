#ifndef D991_PROGRAM_VM_H
#define D991_PROGRAM_VM_H

#include "d991_program_package.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define D991_PROGRAM_VM_STACK_CAPACITY D991_PROGRAM_DEFAULT_STACK_WORDS
#define D991_PROGRAM_VM_CALL_DEPTH D991_PROGRAM_DEFAULT_CALL_DEPTH
#define D991_PROGRAM_VM_RAM_SIZE D991_PROGRAM_DEFAULT_RAM_SIZE
#define D991_PROGRAM_VM_INSTRUCTION_BUDGET 20000u
#define D991_PROGRAM_VM_CODE_COPY_MAX 256u
#define D991_VM_UART_TRANSFER_MAX 256u

typedef enum {
    D991_VM_OK = 0,
    D991_VM_HALTED,
    D991_VM_ERROR_ARGUMENT,
    D991_VM_ERROR_IO,
    D991_VM_ERROR_FORMAT,
    D991_VM_ERROR_OPCODE,
    D991_VM_ERROR_STACK,
    D991_VM_ERROR_CALL_DEPTH,
    D991_VM_ERROR_DIVIDE_BY_ZERO,
    D991_VM_ERROR_PERMISSION,
    D991_VM_ERROR_BUDGET,
    D991_VM_CANCELLED,
    D991_VM_YIELDED
} d991_program_vm_status_t;

/* ABI 1 instructions. All immediates are little-endian. F64 values occupy
 * two stack words, low 32 bits first and high 32 bits second. */
typedef enum {
    D991_VM_OP_HALT = 0x00,
    D991_VM_OP_PUSH_I32 = 0x01,
    D991_VM_OP_ADD = 0x02,
    D991_VM_OP_SUB = 0x03,
    D991_VM_OP_MUL = 0x04,
    D991_VM_OP_DIV = 0x05,
    D991_VM_OP_MOD = 0x06,
    D991_VM_OP_NEG = 0x07,
    D991_VM_OP_DUP = 0x08,
    D991_VM_OP_DROP = 0x09,
    D991_VM_OP_LOAD8 = 0x0a,
    D991_VM_OP_STORE8 = 0x0b,
    D991_VM_OP_JUMP = 0x10,
    D991_VM_OP_JUMP_ZERO = 0x11,
    D991_VM_OP_CALL = 0x12,
    D991_VM_OP_RETURN = 0x13,
    D991_VM_OP_SYSTEM = 0x20,
    D991_VM_OP_LOAD8_32 = 0x21,
    D991_VM_OP_STORE8_32 = 0x22,
    D991_VM_OP_EQ = 0x23,
    D991_VM_OP_LT = 0x24,
    D991_VM_OP_AND = 0x25,
    D991_VM_OP_OR = 0x26,
    D991_VM_OP_XOR = 0x27,
    D991_VM_OP_NOT = 0x28,
    D991_VM_OP_SHL = 0x29,
    D991_VM_OP_SHR = 0x2a,
    D991_VM_OP_ADD_CHECKED = 0x2b,
    D991_VM_OP_SUB_CHECKED = 0x2c,
    D991_VM_OP_MUL_CHECKED = 0x2d,
    D991_VM_OP_DIV_CHECKED = 0x2e,
    D991_VM_OP_MOD_CHECKED = 0x2f,
    D991_VM_OP_PUSH_F64 = 0x30,
    D991_VM_OP_F64_ADD = 0x31,
    D991_VM_OP_F64_SUB = 0x32,
    D991_VM_OP_F64_MUL = 0x33,
    D991_VM_OP_F64_DIV = 0x34,
    D991_VM_OP_F64_NEG = 0x35,
    D991_VM_OP_F64_CMP = 0x36,
    D991_VM_OP_I32_TO_F64 = 0x37,
    D991_VM_OP_F64_TO_I32 = 0x38,
    D991_VM_OP_YIELD = 0x39,
    D991_VM_OP_ERROR_GET = 0x3a,
    D991_VM_OP_ERROR_CLEAR = 0x3b,
    D991_VM_OP_SWAP = 0x3c,
    D991_VM_OP_OVER = 0x3d,
    D991_VM_OP_F64_DUP = 0x3e,
    D991_VM_OP_F64_DROP = 0x3f,
    D991_VM_OP_LOAD_I32 = 0x40,
    D991_VM_OP_STORE_I32 = 0x41,
    D991_VM_OP_LOAD_F64 = 0x42,
    D991_VM_OP_STORE_F64 = 0x43,
    D991_VM_OP_LOAD8_INDIRECT = 0x44,
    D991_VM_OP_STORE8_INDIRECT = 0x45,
    D991_VM_OP_LOAD_I32_INDIRECT = 0x46,
    D991_VM_OP_STORE_I32_INDIRECT = 0x47,
    D991_VM_OP_LOAD_F64_INDIRECT = 0x48,
    D991_VM_OP_STORE_F64_INDIRECT = 0x49,
    D991_VM_OP_JUMP32 = 0x4a,
    D991_VM_OP_JUMP_ZERO32 = 0x4b,
    D991_VM_OP_CALL32 = 0x4c,
    D991_VM_OP_F64_ABS = 0x4d,
    D991_VM_OP_F64_SQRT = 0x4e,
    D991_VM_OP_F64_EXP = 0x4f,
    D991_VM_OP_F64_LOG = 0x50,
    D991_VM_OP_F64_SIN = 0x51,
    D991_VM_OP_F64_COS = 0x52,
    D991_VM_OP_F64_ATAN2 = 0x53,
    D991_VM_OP_F64_POW = 0x54,
    D991_VM_OP_CODE_COPY = 0x55,
    D991_VM_OP_EXIT_HANDLER_SET = 0x56,
    D991_VM_OP_EXIT = 0x57
} d991_program_vm_opcode_t;

typedef enum {
    D991_VM_SYSTEM_CALC_EVAL = 0,
    D991_VM_SYSTEM_DRAW_TEXT = 1,
    D991_VM_SYSTEM_READ_KEY = 2,
    D991_VM_SYSTEM_READ_RESOURCE = 3,
    D991_VM_SYSTEM_KV_GET = 4,
    D991_VM_SYSTEM_KV_SET = 5,
    D991_VM_SYSTEM_GPIO_CONFIGURE = 6,
    D991_VM_SYSTEM_GPIO_WRITE = 7,
    D991_VM_SYSTEM_GPIO_READ = 8,
    D991_VM_SYSTEM_CLOCK_SET = 9,
    D991_VM_SYSTEM_CLOCK_GET = 10,
    D991_VM_SYSTEM_MATH_EXEC = 11,
    D991_VM_SYSTEM_STRING_FORMAT = 12,
    D991_VM_SYSTEM_BIGINT_EXEC = 13,
    D991_VM_SYSTEM_CANVAS_CLEAR = 14,
    D991_VM_SYSTEM_CANVAS_PIXEL = 15,
    D991_VM_SYSTEM_CANVAS_LINE = 16,
    D991_VM_SYSTEM_CANVAS_RECT = 17,
    D991_VM_SYSTEM_CANVAS_TEXT = 18,
    D991_VM_SYSTEM_CANVAS_BLIT = 19,
    D991_VM_SYSTEM_CANVAS_PRESENT = 20,
    D991_VM_SYSTEM_INPUT_POLL = 21,
    D991_VM_SYSTEM_UI_TITLE = 22,
    D991_VM_SYSTEM_UART_CONFIGURE = 23,
    D991_VM_SYSTEM_UART_WRITE = 24,
    D991_VM_SYSTEM_UART_READ = 25,
    D991_VM_SYSTEM_UART_CLOSE = 26,
    D991_VM_SYSTEM_FILE_READ = 27,
    D991_VM_SYSTEM_INPUT_STATE = 28,
    D991_VM_SYSTEM_TIME_MILLIS = 29,
    D991_VM_SYSTEM_INPUT_POLL_TIMED = 30,
    D991_VM_SYSTEM_MEMORY_ALLOC = 31,
    D991_VM_SYSTEM_MEMORY_FREE = 32,
    D991_VM_SYSTEM_MEMORY_READ = 33,
    D991_VM_SYSTEM_MEMORY_WRITE = 34,
    D991_VM_SYSTEM_MEMORY_SIZE = 35,
    D991_VM_SYSTEM_SPI_CONFIGURE = 36,
    D991_VM_SYSTEM_SPI_TRANSFER = 37,
    D991_VM_SYSTEM_SPI_CLOSE = 38,
    D991_VM_SYSTEM_EXTENSION_COUNT = 39,
    D991_VM_SYSTEM_EXTENSION_INFO = 40,
    D991_VM_SYSTEM_EXTENSION_OPEN = 41,
    D991_VM_SYSTEM_BASIC_IME = 42,
    D991_VM_SYSTEM_DOCUMENT_VIEW = 43,
    D991_VM_SYSTEM_CANVAS_POWER = 44,
    D991_VM_SYSTEM_CANVAS_LATEX = 45
} d991_program_vm_system_call_t;

enum {
    D991_VM_DOCUMENT_BEGIN_MEASURE = 0,
    D991_VM_DOCUMENT_BEGIN_BLOCK = 1,
    D991_VM_DOCUMENT_END_BLOCK = 2,
    D991_VM_DOCUMENT_FINISH_MEASURE = 3,
    D991_VM_DOCUMENT_BEGIN_RENDER = 4,
    D991_VM_DOCUMENT_FINISH_RENDER = 5,
    D991_VM_DOCUMENT_NAVIGATE = 6
};

enum {
    D991_VM_DOCUMENT_DIRECTION_UP = 0,
    D991_VM_DOCUMENT_DIRECTION_DOWN = 1,
    D991_VM_DOCUMENT_DIRECTION_LEFT = 2,
    D991_VM_DOCUMENT_DIRECTION_RIGHT = 3
};

#define D991_VM_DOCUMENT_REQUEST_SIZE             44u
#define D991_VM_DOCUMENT_OPERATION_OFFSET          0u
#define D991_VM_DOCUMENT_BLOCK_ID_OFFSET           4u
#define D991_VM_DOCUMENT_BLOCK_FLAGS_OFFSET        8u
#define D991_VM_DOCUMENT_DIRECTION_OFFSET         12u
#define D991_VM_DOCUMENT_CONTENT_HEIGHT_OFFSET    16u
#define D991_VM_DOCUMENT_MAXIMUM_SCROLL_Y_OFFSET  20u
#define D991_VM_DOCUMENT_SCROLL_Y_OFFSET          24u
#define D991_VM_DOCUMENT_ACTIVE_BLOCK_OFFSET      28u
#define D991_VM_DOCUMENT_MAXIMUM_SCROLL_X_OFFSET  32u
#define D991_VM_DOCUMENT_SCROLL_X_OFFSET          36u
#define D991_VM_DOCUMENT_STATUS_FLAGS_OFFSET      40u

enum {
    D991_VM_CANVAS_TEXT_OPAQUE = 0x01,
    D991_VM_CANVAS_TEXT_FONT_MIXED = 0x02,
    D991_VM_CANVAS_TEXT_FONT_COMPACT_ASCII = 0x04,
    D991_VM_CANVAS_TEXT_FLAGS_MASK = 0x07
};

struct d991_program_vm;
typedef d991_program_vm_status_t (*d991_program_vm_system_fn)(
    void *context, struct d991_program_vm *vm, uint8_t call);

typedef bool (*d991_program_vm_should_stop_fn)(void *context);

typedef struct d991_program_vm {
    d991_program_package_reader_t reader;
    d991_program_package_t package;
    d991_program_vm_system_fn system;
    void *system_context;
    int32_t *stack;
    uint32_t *calls;
    uint8_t *ram;
    uint32_t stack_capacity;
    uint32_t call_capacity;
    uint32_t ram_size;
    uint32_t pc;
    uint32_t exit_handler;
    int32_t last_error;
    uint32_t stack_count;
    uint32_t call_count;
    bool running;
} d991_program_vm_t;

/* Clears all execution state, including the operand/call stacks and VM RAM. */
void d991_program_vm_reset(d991_program_vm_t *vm);
bool d991_program_vm_bind_memory(d991_program_vm_t *vm, int32_t *stack,
                                 uint32_t stack_capacity, uint32_t *calls,
                                 uint32_t call_capacity, uint8_t *ram,
                                 uint32_t ram_size);

d991_program_vm_status_t d991_program_vm_start(
    d991_program_vm_t *vm, const d991_program_package_t *package,
    const d991_program_package_reader_t *reader, d991_program_vm_system_fn system,
    void *system_context);
d991_program_vm_status_t d991_program_vm_run(d991_program_vm_t *vm, uint32_t budget);
d991_program_vm_status_t d991_program_vm_run_controlled(
    d991_program_vm_t *vm, uint32_t budget,
    d991_program_vm_should_stop_fn should_stop, void *stop_context);
d991_program_vm_status_t d991_program_vm_run_slice(
    d991_program_vm_t *vm, uint32_t budget,
    d991_program_vm_should_stop_fn should_stop, void *stop_context);
const char *d991_program_vm_status_text(d991_program_vm_status_t status);

#ifdef __cplusplus
}
#endif

#endif
