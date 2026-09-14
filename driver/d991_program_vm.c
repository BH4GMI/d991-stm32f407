/* !!! 仅供参考,不参与任何构建 !!!
 * 本文件的现行实现是 Rust(rust/crates/),此 C 副本仅作行为参考。
 * 契约以同名 .h 头文件为准;布局由 driver/tests/test_abi_layout.c 锁定。
 * 详见 AGENTS.md「Rust 可移植核心」。
 */
#include "d991_program_vm.h"

#include <limits.h>
#include <math.h>
#include <string.h>

static bool code_read(const d991_program_vm_t *vm, uint32_t pc, uint8_t *data,
                      size_t length)
{
    return vm != NULL && data != NULL && length <= UINT32_MAX &&
           pc <= vm->package.code_length &&
           (uint32_t)length <= vm->package.code_length - pc &&
           vm->reader.read(vm->reader.context,
                           vm->package.code_offset + pc, data, length);
}

static bool read_u8(d991_program_vm_t *vm, uint8_t *value)
{
    if (!code_read(vm, vm->pc, value, 1u)) return false;
    ++vm->pc;
    return true;
}

static bool read_u16(d991_program_vm_t *vm, uint16_t *value)
{
    uint8_t bytes[2];
    if (!code_read(vm, vm->pc, bytes, sizeof(bytes))) return false;
    vm->pc += sizeof(bytes);
    *value = (uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8u);
    return true;
}

static bool read_u32(d991_program_vm_t *vm, uint32_t *value)
{
    uint8_t bytes[4];
    if (!code_read(vm, vm->pc, bytes, sizeof(bytes))) return false;
    vm->pc += sizeof(bytes);
    *value = (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8u) |
             ((uint32_t)bytes[2] << 16u) | ((uint32_t)bytes[3] << 24u);
    return true;
}

static bool read_i32(d991_program_vm_t *vm, int32_t *value)
{
    uint32_t raw;
    if (!read_u32(vm, &raw)) return false;
    *value = (int32_t)raw;
    return true;
}

static d991_program_vm_status_t push(d991_program_vm_t *vm, int32_t value)
{
    if (vm->stack_count >= vm->stack_capacity) return D991_VM_ERROR_STACK;
    vm->stack[vm->stack_count++] = value;
    return D991_VM_OK;
}

static d991_program_vm_status_t pop(d991_program_vm_t *vm, int32_t *value)
{
    if (vm->stack_count == 0u) return D991_VM_ERROR_STACK;
    *value = vm->stack[--vm->stack_count];
    return D991_VM_OK;
}

static d991_program_vm_status_t push_f64(d991_program_vm_t *vm, double value)
{
    uint64_t bits;
    d991_program_vm_status_t status;
    memcpy(&bits, &value, sizeof(bits));
    status = push(vm, (int32_t)(uint32_t)bits);
    if (status != D991_VM_OK) return status;
    status = push(vm, (int32_t)(uint32_t)(bits >> 32u));
    if (status != D991_VM_OK) --vm->stack_count;
    return status;
}

static d991_program_vm_status_t pop_f64(d991_program_vm_t *vm, double *value)
{
    int32_t high;
    int32_t low;
    uint64_t bits;
    if (vm->stack_count < 2u) return D991_VM_ERROR_STACK;
    (void)pop(vm, &high);
    (void)pop(vm, &low);
    bits = (uint32_t)low | ((uint64_t)(uint32_t)high << 32u);
    memcpy(value, &bits, sizeof(*value));
    return D991_VM_OK;
}

static bool target_valid(const d991_program_vm_t *vm, uint32_t target)
{
    return target < vm->package.code_length;
}

static bool ram_range(const d991_program_vm_t *vm, uint32_t address,
                      uint32_t length)
{
    return address <= vm->ram_size && length <= vm->ram_size - address;
}

static uint32_t load_u32(const uint8_t *data)
{
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8u) |
           ((uint32_t)data[2] << 16u) | ((uint32_t)data[3] << 24u);
}

static void store_u32(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8u);
    data[2] = (uint8_t)(value >> 16u);
    data[3] = (uint8_t)(value >> 24u);
}

static double load_f64(const uint8_t *data)
{
    uint64_t bits = (uint64_t)load_u32(data) |
                    ((uint64_t)load_u32(data + 4u) << 32u);
    double value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static void store_f64(uint8_t *data, double value)
{
    uint64_t bits;
    memcpy(&bits, &value, sizeof(bits));
    store_u32(data, (uint32_t)bits);
    store_u32(data + 4u, (uint32_t)(bits >> 32u));
}

static d991_program_vm_status_t arithmetic(d991_program_vm_t *vm,
                                            uint8_t opcode)
{
    int32_t left;
    int32_t right;
    int64_t checked;
    if (opcode == D991_VM_OP_NEG) {
        if (pop(vm, &right) != D991_VM_OK) return D991_VM_ERROR_STACK;
        if (right == INT32_MIN) {
            vm->last_error = D991_VM_ERROR_FORMAT;
            return push(vm, INT32_MIN);
        }
        return push(vm, -right);
    }
    if (pop(vm, &right) != D991_VM_OK || pop(vm, &left) != D991_VM_OK) {
        return D991_VM_ERROR_STACK;
    }
    if ((opcode == D991_VM_OP_DIV || opcode == D991_VM_OP_MOD) && right == 0) {
        vm->last_error = D991_VM_ERROR_DIVIDE_BY_ZERO;
        return push(vm, 0);
    }
    if ((opcode == D991_VM_OP_DIV || opcode == D991_VM_OP_MOD) &&
        left == INT32_MIN && right == -1) {
        vm->last_error = D991_VM_ERROR_FORMAT;
        return push(vm, 0);
    }
    switch (opcode) {
    case D991_VM_OP_ADD:
        checked = (int64_t)left + right;
        if (checked < INT32_MIN || checked > INT32_MAX) vm->last_error = D991_VM_ERROR_FORMAT;
        return push(vm, (int32_t)((uint32_t)left + (uint32_t)right));
    case D991_VM_OP_SUB:
        checked = (int64_t)left - right;
        if (checked < INT32_MIN || checked > INT32_MAX) vm->last_error = D991_VM_ERROR_FORMAT;
        return push(vm, (int32_t)((uint32_t)left - (uint32_t)right));
    case D991_VM_OP_MUL:
        checked = (int64_t)left * right;
        if (checked < INT32_MIN || checked > INT32_MAX) vm->last_error = D991_VM_ERROR_FORMAT;
        return push(vm, (int32_t)((uint32_t)left * (uint32_t)right));
    case D991_VM_OP_DIV:
        return push(vm, left / right);
    default: return push(vm, left % right);
    }
}

static d991_program_vm_status_t checked_arithmetic(d991_program_vm_t *vm,
                                                    uint8_t opcode)
{
    int32_t left;
    int32_t right;
    int64_t result = 0;
    bool error = false;
    if (pop(vm, &right) != D991_VM_OK || pop(vm, &left) != D991_VM_OK) {
        return D991_VM_ERROR_STACK;
    }
    if (opcode == D991_VM_OP_ADD_CHECKED) result = (int64_t)left + right;
    else if (opcode == D991_VM_OP_SUB_CHECKED) result = (int64_t)left - right;
    else if (opcode == D991_VM_OP_MUL_CHECKED) result = (int64_t)left * right;
    else if (right == 0 || (left == INT32_MIN && right == -1)) error = true;
    else if (opcode == D991_VM_OP_DIV_CHECKED) result = left / right;
    else result = left % right;
    if (result < INT32_MIN || result > INT32_MAX) error = true;
    if (push(vm, error ? 0 : (int32_t)result) != D991_VM_OK) {
        return D991_VM_ERROR_STACK;
    }
    return push(vm, error ? 1 : 0);
}

static d991_program_vm_status_t integer_logic(d991_program_vm_t *vm,
                                               uint8_t opcode)
{
    int32_t left;
    int32_t right;
    if (opcode == D991_VM_OP_NOT) {
        if (pop(vm, &right) != D991_VM_OK) return D991_VM_ERROR_STACK;
        return push(vm, ~right);
    }
    if (pop(vm, &right) != D991_VM_OK || pop(vm, &left) != D991_VM_OK) {
        return D991_VM_ERROR_STACK;
    }
    switch (opcode) {
    case D991_VM_OP_EQ: return push(vm, left == right);
    case D991_VM_OP_LT: return push(vm, left < right);
    case D991_VM_OP_AND: return push(vm, left & right);
    case D991_VM_OP_OR: return push(vm, left | right);
    case D991_VM_OP_XOR: return push(vm, left ^ right);
    case D991_VM_OP_SHL: return push(vm, (int32_t)((uint32_t)left << ((uint32_t)right & 31u)));
    default: return push(vm, (int32_t)((uint32_t)left >> ((uint32_t)right & 31u)));
    }
}

static d991_program_vm_status_t floating_arithmetic(d991_program_vm_t *vm,
                                                     uint8_t opcode)
{
    double left;
    double right;
    if (opcode == D991_VM_OP_F64_NEG) {
        if (pop_f64(vm, &right) != D991_VM_OK) return D991_VM_ERROR_STACK;
        return push_f64(vm, -right);
    }
    if (pop_f64(vm, &right) != D991_VM_OK ||
        pop_f64(vm, &left) != D991_VM_OK) return D991_VM_ERROR_STACK;
    if (opcode == D991_VM_OP_F64_CMP) {
        return push(vm, isnan(left) || isnan(right) ? 2 :
                        left < right ? -1 : left > right ? 1 : 0);
    }
    if (opcode == D991_VM_OP_F64_ADD) return push_f64(vm, left + right);
    if (opcode == D991_VM_OP_F64_SUB) return push_f64(vm, left - right);
    if (opcode == D991_VM_OP_F64_MUL) return push_f64(vm, left * right);
    return push_f64(vm, left / right);
}

static d991_program_vm_status_t floating_function(d991_program_vm_t *vm,
                                                   uint8_t opcode)
{
    double left = 0.0;
    double right;
    double result;
    bool binary = opcode == D991_VM_OP_F64_ATAN2 ||
                  opcode == D991_VM_OP_F64_POW;
    if (pop_f64(vm, &right) != D991_VM_OK ||
        (binary && pop_f64(vm, &left) != D991_VM_OK)) {
        return D991_VM_ERROR_STACK;
    }
    switch (opcode) {
    case D991_VM_OP_F64_ABS: result = fabs(right); break;
    case D991_VM_OP_F64_SQRT: result = sqrt(right); break;
    case D991_VM_OP_F64_EXP: result = exp(right); break;
    case D991_VM_OP_F64_LOG: result = log(right); break;
    case D991_VM_OP_F64_SIN: result = sin(right); break;
    case D991_VM_OP_F64_COS: result = cos(right); break;
    case D991_VM_OP_F64_ATAN2: result = atan2(left, right); break;
    default: result = pow(left, right); break;
    }
    if ((!isfinite(result) && isfinite(left) && isfinite(right)) ||
        (opcode == D991_VM_OP_F64_SQRT && right < 0.0) ||
        (opcode == D991_VM_OP_F64_LOG && right <= 0.0)) {
        vm->last_error = D991_VM_ERROR_FORMAT;
    }
    return push_f64(vm, result);
}

static uint16_t permission_for_call(uint8_t call)
{
    if (call == D991_VM_SYSTEM_CALC_EVAL || call == D991_VM_SYSTEM_STRING_FORMAT ||
        call == D991_VM_SYSTEM_BIGINT_EXEC) return D991_PROGRAM_PERMISSION_CALC;
    if (call == D991_VM_SYSTEM_MATH_EXEC) return D991_PROGRAM_PERMISSION_MATH;
    if (call == D991_VM_SYSTEM_DRAW_TEXT ||
        (call >= D991_VM_SYSTEM_CANVAS_CLEAR && call <= D991_VM_SYSTEM_CANVAS_PRESENT) ||
        call == D991_VM_SYSTEM_UI_TITLE ||
        call == D991_VM_SYSTEM_DOCUMENT_VIEW ||
        call == D991_VM_SYSTEM_CANVAS_POWER ||
        call == D991_VM_SYSTEM_CANVAS_LATEX) return D991_PROGRAM_PERMISSION_DRAW;
    if (call == D991_VM_SYSTEM_READ_KEY || call == D991_VM_SYSTEM_INPUT_POLL ||
        call == D991_VM_SYSTEM_TIME_MILLIS ||
        call == D991_VM_SYSTEM_INPUT_POLL_TIMED ||
        call == D991_VM_SYSTEM_BASIC_IME) {
        return D991_PROGRAM_PERMISSION_INPUT;
    }
    if (call == D991_VM_SYSTEM_READ_RESOURCE) return D991_PROGRAM_PERMISSION_RESOURCE_READ;
    if (call == D991_VM_SYSTEM_KV_GET || call == D991_VM_SYSTEM_KV_SET) {
        return D991_PROGRAM_PERMISSION_KV;
    }
    if (call >= D991_VM_SYSTEM_GPIO_CONFIGURE && call <= D991_VM_SYSTEM_GPIO_READ) {
        return D991_PROGRAM_PERMISSION_GPIO;
    }
    if (call == D991_VM_SYSTEM_CLOCK_SET || call == D991_VM_SYSTEM_CLOCK_GET) {
        return D991_PROGRAM_PERMISSION_CLOCK;
    }
    if (call >= D991_VM_SYSTEM_UART_CONFIGURE && call <= D991_VM_SYSTEM_UART_CLOSE) {
        return D991_PROGRAM_PERMISSION_COMM;
    }
    if (call >= D991_VM_SYSTEM_SPI_CONFIGURE && call <= D991_VM_SYSTEM_SPI_CLOSE) {
        return D991_PROGRAM_PERMISSION_COMM;
    }
    if (call == D991_VM_SYSTEM_FILE_READ) return D991_PROGRAM_PERMISSION_FILES;
    if (call >= D991_VM_SYSTEM_EXTENSION_COUNT &&
        call <= D991_VM_SYSTEM_EXTENSION_OPEN) {
        return D991_PROGRAM_PERMISSION_FILES;
    }
    if (call == D991_VM_SYSTEM_INPUT_STATE) return D991_PROGRAM_PERMISSION_INPUT;
    if (call >= D991_VM_SYSTEM_MEMORY_ALLOC &&
        call <= D991_VM_SYSTEM_MEMORY_SIZE) {
        return D991_PROGRAM_PERMISSION_MEMORY;
    }
    return 0u;
}

bool d991_program_vm_bind_memory(d991_program_vm_t *vm, int32_t *stack,
                                 uint32_t stack_capacity, uint32_t *calls,
                                 uint32_t call_capacity, uint8_t *ram,
                                 uint32_t ram_size)
{
    if (vm == NULL || stack == NULL || stack_capacity == 0u || calls == NULL ||
        call_capacity == 0u || ram == NULL || ram_size == 0u) return false;
    memset(vm, 0, sizeof(*vm));
    vm->stack = stack;
    vm->stack_capacity = stack_capacity;
    vm->calls = calls;
    vm->call_capacity = call_capacity;
    vm->ram = ram;
    vm->ram_size = ram_size;
    memset(stack, 0, sizeof(*stack) * stack_capacity);
    memset(calls, 0, sizeof(*calls) * call_capacity);
    memset(ram, 0, ram_size);
    return true;
}

d991_program_vm_status_t d991_program_vm_start(
    d991_program_vm_t *vm, const d991_program_package_t *package,
    const d991_program_package_reader_t *reader, d991_program_vm_system_fn system,
    void *system_context)
{
    if (vm == NULL || package == NULL || reader == NULL || reader->read == NULL ||
        vm->stack == NULL || vm->calls == NULL || vm->ram == NULL ||
        package->stack_words > vm->stack_capacity ||
        package->call_depth > vm->call_capacity ||
        package->ram_size > vm->ram_size || package->code_length == 0u ||
        package->code_offset > reader->size ||
        package->code_length > reader->size - package->code_offset) {
        return D991_VM_ERROR_ARGUMENT;
    }
    d991_program_vm_reset(vm);
    vm->reader = *reader;
    vm->package = *package;
    vm->system = system;
    vm->system_context = system_context;
    vm->exit_handler = UINT32_MAX;
    vm->running = true;
    return D991_VM_OK;
}

void d991_program_vm_reset(d991_program_vm_t *vm)
{
    int32_t *stack;
    uint32_t *calls;
    uint8_t *ram;
    uint32_t stack_capacity;
    uint32_t call_capacity;
    uint32_t ram_size;
    if (vm == NULL) return;
    stack = vm->stack;
    calls = vm->calls;
    ram = vm->ram;
    stack_capacity = vm->stack_capacity;
    call_capacity = vm->call_capacity;
    ram_size = vm->ram_size;
    if (stack != NULL) memset(stack, 0, sizeof(*stack) * stack_capacity);
    if (calls != NULL) memset(calls, 0, sizeof(*calls) * call_capacity);
    if (ram != NULL) memset(ram, 0, ram_size);
    memset(vm, 0, sizeof(*vm));
    vm->stack = stack;
    vm->calls = calls;
    vm->ram = ram;
    vm->stack_capacity = stack_capacity;
    vm->call_capacity = call_capacity;
    vm->ram_size = ram_size;
}

static d991_program_vm_status_t run_internal(
    d991_program_vm_t *vm, uint32_t budget,
    d991_program_vm_should_stop_fn should_stop, void *stop_context,
    bool yield_on_budget)
{
    uint32_t executed = 0u;
    if (vm == NULL || !vm->running) return D991_VM_ERROR_ARGUMENT;
    if (budget == 0u) budget = D991_PROGRAM_VM_INSTRUCTION_BUDGET;
    while (executed++ < budget) {
        uint8_t opcode;
        d991_program_vm_status_t status = D991_VM_OK;
        if (should_stop != NULL && should_stop(stop_context)) {
            vm->running = false;
            return D991_VM_CANCELLED;
        }
        if (!read_u8(vm, &opcode)) { vm->running = false; return D991_VM_ERROR_FORMAT; }
        switch (opcode) {
        case D991_VM_OP_HALT: vm->running = false; return D991_VM_HALTED;
        case D991_VM_OP_EXIT_HANDLER_SET: {
            int32_t target;
            if (pop(vm, &target) != D991_VM_OK) {
                status = D991_VM_ERROR_STACK;
            } else if (target < 0 || !target_valid(vm, (uint32_t)target)) {
                status = D991_VM_ERROR_FORMAT;
            } else {
                vm->exit_handler = (uint32_t)target;
            }
            break;
        }
        case D991_VM_OP_EXIT:
            if (vm->exit_handler == UINT32_MAX) {
                vm->running = false;
                return D991_VM_HALTED;
            }
            vm->pc = vm->exit_handler;
            vm->exit_handler = UINT32_MAX;
            vm->stack_count = 0u;
            vm->call_count = 0u;
            break;
        case D991_VM_OP_YIELD: return D991_VM_YIELDED;
        case D991_VM_OP_ERROR_GET: status = push(vm, vm->last_error); break;
        case D991_VM_OP_ERROR_CLEAR: vm->last_error = 0; break;
        case D991_VM_OP_PUSH_I32: {
            int32_t value;
            if (!read_i32(vm, &value)) status = D991_VM_ERROR_FORMAT;
            else status = push(vm, value);
            break;
        }
        case D991_VM_OP_PUSH_F64: {
            uint8_t bytes[8];
            uint64_t bits;
            double value;
            if (!code_read(vm, vm->pc, bytes, sizeof(bytes))) {
                status = D991_VM_ERROR_FORMAT;
            } else {
                vm->pc += sizeof(bytes);
                bits = (uint64_t)bytes[0] | ((uint64_t)bytes[1] << 8u) |
                       ((uint64_t)bytes[2] << 16u) | ((uint64_t)bytes[3] << 24u) |
                       ((uint64_t)bytes[4] << 32u) | ((uint64_t)bytes[5] << 40u) |
                       ((uint64_t)bytes[6] << 48u) | ((uint64_t)bytes[7] << 56u);
                memcpy(&value, &bits, sizeof(value));
                status = push_f64(vm, value);
            }
            break;
        }
        case D991_VM_OP_ADD: case D991_VM_OP_SUB: case D991_VM_OP_MUL:
        case D991_VM_OP_DIV: case D991_VM_OP_MOD: case D991_VM_OP_NEG:
            status = arithmetic(vm, opcode); break;
        case D991_VM_OP_ADD_CHECKED: case D991_VM_OP_SUB_CHECKED:
        case D991_VM_OP_MUL_CHECKED: case D991_VM_OP_DIV_CHECKED:
        case D991_VM_OP_MOD_CHECKED:
            status = checked_arithmetic(vm, opcode); break;
        case D991_VM_OP_EQ: case D991_VM_OP_LT: case D991_VM_OP_AND:
        case D991_VM_OP_OR: case D991_VM_OP_XOR: case D991_VM_OP_NOT:
        case D991_VM_OP_SHL: case D991_VM_OP_SHR:
            status = integer_logic(vm, opcode); break;
        case D991_VM_OP_F64_ADD: case D991_VM_OP_F64_SUB:
        case D991_VM_OP_F64_MUL: case D991_VM_OP_F64_DIV:
        case D991_VM_OP_F64_NEG: case D991_VM_OP_F64_CMP:
            status = floating_arithmetic(vm, opcode); break;
        case D991_VM_OP_F64_ABS: case D991_VM_OP_F64_SQRT:
        case D991_VM_OP_F64_EXP: case D991_VM_OP_F64_LOG:
        case D991_VM_OP_F64_SIN: case D991_VM_OP_F64_COS:
        case D991_VM_OP_F64_ATAN2: case D991_VM_OP_F64_POW:
            status = floating_function(vm, opcode); break;
        case D991_VM_OP_I32_TO_F64: {
            int32_t value;
            status = pop(vm, &value);
            if (status == D991_VM_OK) status = push_f64(vm, (double)value);
            break;
        }
        case D991_VM_OP_F64_TO_I32: {
            double value;
            bool invalid;
            status = pop_f64(vm, &value);
            if (status != D991_VM_OK) break;
            invalid = !isfinite(value) || value < INT32_MIN || value > INT32_MAX;
            status = push(vm, invalid ? 0 : (int32_t)value);
            if (status == D991_VM_OK) status = push(vm, invalid ? 1 : 0);
            break;
        }
        case D991_VM_OP_DUP:
            status = vm->stack_count == 0u ? D991_VM_ERROR_STACK :
                     push(vm, vm->stack[vm->stack_count - 1u]); break;
        case D991_VM_OP_DROP: { int32_t value; status = pop(vm, &value); break; }
        case D991_VM_OP_SWAP:
            if (vm->stack_count < 2u) status = D991_VM_ERROR_STACK;
            else {
                int32_t value = vm->stack[vm->stack_count - 1u];
                vm->stack[vm->stack_count - 1u] =
                    vm->stack[vm->stack_count - 2u];
                vm->stack[vm->stack_count - 2u] = value;
            }
            break;
        case D991_VM_OP_OVER:
            status = vm->stack_count < 2u ? D991_VM_ERROR_STACK :
                     push(vm, vm->stack[vm->stack_count - 2u]);
            break;
        case D991_VM_OP_F64_DUP:
            if (vm->stack_count < 2u ||
                vm->stack_capacity - vm->stack_count < 2u) {
                status = D991_VM_ERROR_STACK;
            } else {
                vm->stack[vm->stack_count] = vm->stack[vm->stack_count - 2u];
                vm->stack[vm->stack_count + 1u] = vm->stack[vm->stack_count - 1u];
                vm->stack_count += 2u;
            }
            break;
        case D991_VM_OP_F64_DROP:
            if (vm->stack_count < 2u) status = D991_VM_ERROR_STACK;
            else vm->stack_count -= 2u;
            break;
        case D991_VM_OP_LOAD8: case D991_VM_OP_LOAD8_32: {
            uint32_t address = 0u;
            uint16_t short_address;
            bool read_ok;
            if (opcode == D991_VM_OP_LOAD8) {
                read_ok = read_u16(vm, &short_address);
                address = short_address;
            } else read_ok = read_u32(vm, &address);
            if (!read_ok || address >= vm->ram_size) status = D991_VM_ERROR_FORMAT;
            else status = push(vm, vm->ram[address]);
            break;
        }
        case D991_VM_OP_STORE8: case D991_VM_OP_STORE8_32: {
            uint32_t address = 0u; int32_t value;
            uint16_t short_address;
            bool read_ok;
            if (opcode == D991_VM_OP_STORE8) {
                read_ok = read_u16(vm, &short_address);
                address = short_address;
            } else read_ok = read_u32(vm, &address);
            if (!read_ok || address >= vm->ram_size) status = D991_VM_ERROR_FORMAT;
            else if (pop(vm, &value) != D991_VM_OK) status = D991_VM_ERROR_STACK;
            else vm->ram[address] = (uint8_t)value;
            break;
        }
        case D991_VM_OP_LOAD_I32: case D991_VM_OP_LOAD_F64:
        case D991_VM_OP_STORE_I32: case D991_VM_OP_STORE_F64: {
            uint32_t address;
            uint32_t length = opcode == D991_VM_OP_LOAD_F64 ||
                              opcode == D991_VM_OP_STORE_F64 ? 8u : 4u;
            if (!read_u32(vm, &address) || !ram_range(vm, address, length)) {
                status = D991_VM_ERROR_FORMAT;
            } else if (opcode == D991_VM_OP_LOAD_I32) {
                status = push(vm, (int32_t)load_u32(vm->ram + address));
            } else if (opcode == D991_VM_OP_LOAD_F64) {
                status = push_f64(vm, load_f64(vm->ram + address));
            } else if (opcode == D991_VM_OP_STORE_I32) {
                int32_t value;
                status = pop(vm, &value);
                if (status == D991_VM_OK) {
                    store_u32(vm->ram + address, (uint32_t)value);
                }
            } else {
                double value;
                status = pop_f64(vm, &value);
                if (status == D991_VM_OK) store_f64(vm->ram + address, value);
            }
            break;
        }
        case D991_VM_OP_LOAD8_INDIRECT:
        case D991_VM_OP_LOAD_I32_INDIRECT:
        case D991_VM_OP_LOAD_F64_INDIRECT: {
            int32_t raw_address;
            uint32_t length = opcode == D991_VM_OP_LOAD8_INDIRECT ? 1u :
                              opcode == D991_VM_OP_LOAD_I32_INDIRECT ? 4u : 8u;
            status = pop(vm, &raw_address);
            if (status != D991_VM_OK) break;
            if (raw_address < 0 ||
                !ram_range(vm, (uint32_t)raw_address, length)) {
                status = D991_VM_ERROR_FORMAT;
            } else if (opcode == D991_VM_OP_LOAD8_INDIRECT) {
                status = push(vm, vm->ram[(uint32_t)raw_address]);
            } else if (opcode == D991_VM_OP_LOAD_I32_INDIRECT) {
                status = push(vm, (int32_t)load_u32(
                    vm->ram + (uint32_t)raw_address));
            } else {
                status = push_f64(vm, load_f64(
                    vm->ram + (uint32_t)raw_address));
            }
            break;
        }
        case D991_VM_OP_STORE8_INDIRECT:
        case D991_VM_OP_STORE_I32_INDIRECT:
        case D991_VM_OP_STORE_F64_INDIRECT: {
            int32_t raw_address;
            int32_t integer_value = 0;
            double floating_value = 0.0;
            uint32_t length = opcode == D991_VM_OP_STORE8_INDIRECT ? 1u :
                              opcode == D991_VM_OP_STORE_I32_INDIRECT ? 4u : 8u;
            if (opcode == D991_VM_OP_STORE_F64_INDIRECT) {
                status = pop_f64(vm, &floating_value);
            } else {
                status = pop(vm, &integer_value);
            }
            if (status == D991_VM_OK) status = pop(vm, &raw_address);
            if (status != D991_VM_OK) break;
            if (raw_address < 0 ||
                !ram_range(vm, (uint32_t)raw_address, length)) {
                status = D991_VM_ERROR_FORMAT;
            } else if (opcode == D991_VM_OP_STORE8_INDIRECT) {
                vm->ram[(uint32_t)raw_address] = (uint8_t)integer_value;
            } else if (opcode == D991_VM_OP_STORE_I32_INDIRECT) {
                store_u32(vm->ram + (uint32_t)raw_address,
                          (uint32_t)integer_value);
            } else {
                store_f64(vm->ram + (uint32_t)raw_address, floating_value);
            }
            break;
        }
        case D991_VM_OP_JUMP: case D991_VM_OP_JUMP_ZERO: {
            uint16_t target; int32_t value = 1;
            if (!read_u16(vm, &target) || !target_valid(vm, target)) status = D991_VM_ERROR_FORMAT;
            else if (opcode == D991_VM_OP_JUMP_ZERO && pop(vm, &value) != D991_VM_OK) status = D991_VM_ERROR_STACK;
            else if (opcode == D991_VM_OP_JUMP || value == 0) vm->pc = target;
            break;
        }
        case D991_VM_OP_CALL: {
            uint16_t target;
            if (!read_u16(vm, &target) || !target_valid(vm, target)) status = D991_VM_ERROR_FORMAT;
            else if (vm->call_count >= vm->call_capacity) status = D991_VM_ERROR_CALL_DEPTH;
            else { vm->calls[vm->call_count++] = vm->pc; vm->pc = target; }
            break;
        }
        case D991_VM_OP_JUMP32: case D991_VM_OP_JUMP_ZERO32: {
            uint32_t target;
            int32_t value = 1;
            if (!read_u32(vm, &target) || !target_valid(vm, target)) {
                status = D991_VM_ERROR_FORMAT;
            } else if (opcode == D991_VM_OP_JUMP_ZERO32 &&
                       pop(vm, &value) != D991_VM_OK) {
                status = D991_VM_ERROR_STACK;
            } else if (opcode == D991_VM_OP_JUMP32 || value == 0) {
                vm->pc = target;
            }
            break;
        }
        case D991_VM_OP_CALL32: {
            uint32_t target;
            if (!read_u32(vm, &target) || !target_valid(vm, target)) {
                status = D991_VM_ERROR_FORMAT;
            } else if (vm->call_count >= vm->call_capacity) {
                status = D991_VM_ERROR_CALL_DEPTH;
            } else {
                vm->calls[vm->call_count++] = vm->pc;
                vm->pc = target;
            }
            break;
        }
        case D991_VM_OP_CODE_COPY: {
            int32_t code_offset;
            int32_t ram_address;
            int32_t length;
            if (pop(vm, &length) != D991_VM_OK ||
                pop(vm, &ram_address) != D991_VM_OK ||
                pop(vm, &code_offset) != D991_VM_OK) {
                status = D991_VM_ERROR_STACK;
            } else if (length < 0 ||
                       length > (int32_t)D991_PROGRAM_VM_CODE_COPY_MAX ||
                       ram_address < 0 || code_offset < 0 ||
                       !ram_range(vm, (uint32_t)ram_address,
                                  (uint32_t)length) ||
                       (uint32_t)code_offset > vm->package.code_length ||
                       (uint32_t)length > vm->package.code_length -
                                              (uint32_t)code_offset) {
                status = D991_VM_ERROR_FORMAT;
            } else if (!code_read(vm, (uint32_t)code_offset,
                                  vm->ram + (uint32_t)ram_address,
                                  (size_t)length)) {
                status = D991_VM_ERROR_IO;
            } else {
                status = push(vm, length);
            }
            break;
        }
        case D991_VM_OP_RETURN:
            if (vm->call_count == 0u) status = D991_VM_ERROR_CALL_DEPTH;
            else vm->pc = vm->calls[--vm->call_count];
            break;
        case D991_VM_OP_SYSTEM: {
            uint8_t call; uint16_t permission;
            if (!read_u8(vm, &call)) status = D991_VM_ERROR_FORMAT;
            else if ((permission = permission_for_call(call)) == 0u ||
                     (vm->package.permissions & permission) == 0u ||
                     vm->system == NULL) status = D991_VM_ERROR_PERMISSION;
            else status = vm->system(vm->system_context, vm, call);
            break;
        }
        default: status = D991_VM_ERROR_OPCODE; break;
        }
        if (status == D991_VM_YIELDED) return status;
        if (status != D991_VM_OK) { vm->running = false; return status; }
    }
    if (yield_on_budget) return D991_VM_YIELDED;
    vm->running = false;
    return D991_VM_ERROR_BUDGET;
}

d991_program_vm_status_t d991_program_vm_run(d991_program_vm_t *vm,
                                              uint32_t budget)
{
    return run_internal(vm, budget, NULL, NULL, false);
}

d991_program_vm_status_t d991_program_vm_run_controlled(
    d991_program_vm_t *vm, uint32_t budget,
    d991_program_vm_should_stop_fn should_stop, void *stop_context)
{
    return run_internal(vm, budget, should_stop, stop_context, false);
}

d991_program_vm_status_t d991_program_vm_run_slice(
    d991_program_vm_t *vm, uint32_t budget,
    d991_program_vm_should_stop_fn should_stop, void *stop_context)
{
    return run_internal(vm, budget, should_stop, stop_context, true);
}

const char *d991_program_vm_status_text(d991_program_vm_status_t status)
{
    if (status == D991_VM_CANCELLED) return "Program cancelled";
    if (status == D991_VM_YIELDED) return "Program yielded";
    static const char *const text[] = {
        "OK", "Program finished", "VM argument error", "Program read error",
        "Bytecode format error", "Unknown bytecode", "VM stack error",
        "Call depth exceeded", "Division by zero", "Permission denied",
        "Legacy instruction budget exceeded"
    };
    return (unsigned)status < sizeof(text) / sizeof(text[0]) ? text[status] :
           "Unknown VM error";
}
