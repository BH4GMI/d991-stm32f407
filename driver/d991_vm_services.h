#ifndef D991_VM_SERVICES_H
#define D991_VM_SERVICES_H

#include "calculator_engine.h"
#include "d991_program_vm.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    D991_VM_MATH_EVAL_REAL = 0,
    D991_VM_MATH_EVAL_COMPLEX,
    D991_VM_MATH_SOLVE,
    D991_VM_MATH_SOLVE_EQUATION,
    D991_VM_MATH_INTEGRATE,
    D991_VM_MATH_DERIVATIVE,
    D991_VM_MATH_FORMAT_REAL,
    D991_VM_MATH_FORMAT_COMPLEX
} d991_vm_math_operation_t;

typedef enum {
    D991_VM_STRING_LENGTH = 0,
    D991_VM_STRING_COPY,
    D991_VM_STRING_CONCAT,
    D991_VM_STRING_COMPARE,
    D991_VM_STRING_FIND,
    D991_VM_STRING_FORMAT_I32,
    D991_VM_STRING_FORMAT_F64
} d991_vm_string_operation_t;

typedef enum {
    D991_VM_BIGINT_ADD = 0,
    D991_VM_BIGINT_SUBTRACT,
    D991_VM_BIGINT_MULTIPLY,
    D991_VM_BIGINT_DIVIDE,
    D991_VM_BIGINT_MODULO,
    D991_VM_BIGINT_COMPARE
} d991_vm_bigint_operation_t;

typedef struct {
    calculator_engine_t *engine;
} d991_vm_services_t;

/* Little-endian request layouts stored in VM RAM. */
#define D991_VM_MATH_REQUEST_SIZE             60u
#define D991_VM_MATH_OPERATION_OFFSET          0u
#define D991_VM_MATH_EXPRESSION_ADDRESS        4u
#define D991_VM_MATH_EXPRESSION_LENGTH         8u
#define D991_VM_MATH_OUTPUT_ADDRESS            12u
#define D991_VM_MATH_OUTPUT_CAPACITY           16u
#define D991_VM_MATH_ARGUMENT0_F64             20u
#define D991_VM_MATH_ARGUMENT1_F64             28u
#define D991_VM_MATH_RESULT0_F64               36u
#define D991_VM_MATH_RESULT1_F64               44u
#define D991_VM_MATH_ANGLE                     52u
#define D991_VM_MATH_FLAGS                     53u

#define D991_VM_STRING_REQUEST_SIZE            40u
#define D991_VM_STRING_OPERATION_OFFSET         0u
#define D991_VM_STRING_A_ADDRESS                4u
#define D991_VM_STRING_A_LENGTH                 8u
#define D991_VM_STRING_B_ADDRESS               12u
#define D991_VM_STRING_B_LENGTH                16u
#define D991_VM_STRING_OUTPUT_ADDRESS          20u
#define D991_VM_STRING_OUTPUT_CAPACITY         24u
#define D991_VM_STRING_VALUE                   28u
#define D991_VM_STRING_OPTIONS                 32u
#define D991_VM_BIGINT_REQUEST_SIZE            36u
#define D991_VM_BIGINT_OPERATION_OFFSET         0u
#define D991_VM_BIGINT_LEFT_ADDRESS             4u
#define D991_VM_BIGINT_LEFT_LENGTH              8u
#define D991_VM_BIGINT_RIGHT_ADDRESS           12u
#define D991_VM_BIGINT_RIGHT_LENGTH            16u
#define D991_VM_BIGINT_OUTPUT_ADDRESS          20u
#define D991_VM_BIGINT_OUTPUT_CAPACITY         24u
#define D991_VM_BIGINT_SCRATCH_ADDRESS         28u
#define D991_VM_BIGINT_SCRATCH_CAPACITY        32u

d991_program_vm_status_t d991_vm_services_call(
    d991_vm_services_t *services, d991_program_vm_t *vm, uint8_t call);

#ifdef __cplusplus
}
#endif

#endif
