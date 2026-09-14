/* !!! 仅供参考,不参与任何构建 !!!
 * 本文件的现行实现是 Rust(rust/crates/),此 C 副本仅作行为参考。
 * 契约以同名 .h 头文件为准;布局由 driver/tests/test_abi_layout.c 锁定。
 * 详见 AGENTS.md「Rust 可移植核心」。
 */
#include "d991_vm_services.h"

#include <math.h>
#include <string.h>

static bool range_valid(const d991_program_vm_t *vm, uint32_t address,
                        uint32_t length)
{
    return vm != NULL && address <= vm->ram_size &&
           length <= vm->ram_size - address;
}

static bool ranges_overlap(uint32_t first_address, uint32_t first_length,
                           uint32_t second_address, uint32_t second_length)
{
    return first_length != 0u && second_length != 0u &&
           first_address < second_address + second_length &&
           second_address < first_address + first_length;
}

static uint32_t get_u32(const uint8_t *data)
{
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8u) |
           ((uint32_t)data[2] << 16u) | ((uint32_t)data[3] << 24u);
}

static void put_f64(uint8_t *data, double value)
{
    uint64_t bits;
    uint8_t index;
    memcpy(&bits, &value, sizeof(bits));
    for (index = 0u; index < 8u; ++index) data[index] = (uint8_t)(bits >> (index * 8u));
}

static double get_f64(const uint8_t *data)
{
    uint64_t bits = 0u;
    uint8_t index;
    double value;
    for (index = 0u; index < 8u; ++index) bits |= (uint64_t)data[index] << (index * 8u);
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static d991_program_vm_status_t push(d991_program_vm_t *vm, int32_t value)
{
    if (vm->stack_count >= vm->stack_capacity) return D991_VM_ERROR_STACK;
    vm->stack[vm->stack_count++] = value;
    return D991_VM_OK;
}

static d991_program_vm_status_t pop_request(d991_program_vm_t *vm,
                                            uint32_t size,
                                            uint8_t **request)
{
    int32_t address;
    if (vm->stack_count == 0u) return D991_VM_ERROR_STACK;
    address = vm->stack[--vm->stack_count];
    if (address < 0 || !range_valid(vm, (uint32_t)address, size)) {
        return D991_VM_ERROR_FORMAT;
    }
    *request = vm->ram + (uint32_t)address;
    return D991_VM_OK;
}

static int32_t calc_result(calc_status_t status, size_t length)
{
    return status == CALC_OK ? (int32_t)length : -(int32_t)status - 1;
}

static d991_program_vm_status_t math_exec(d991_vm_services_t *services,
                                           d991_program_vm_t *vm)
{
    uint8_t *request;
    uint8_t *request_memory;
    uint8_t request_copy[D991_VM_MATH_REQUEST_SIZE];
    uint32_t operation;
    uint32_t expression_address;
    uint32_t expression_length;
    uint32_t output_address;
    uint32_t output_capacity;
    char *expression = NULL;
    char *output;
    char saved = '\0';
    calc_status_t status = CALC_ERROR_ARGUMENT;
    size_t output_length = 0u;
    double first;
    double second;
    if (services == NULL || services->engine == NULL) return D991_VM_ERROR_ARGUMENT;
    if (pop_request(vm, D991_VM_MATH_REQUEST_SIZE, &request_memory) != D991_VM_OK) {
        return D991_VM_ERROR_FORMAT;
    }
    memcpy(request_copy, request_memory, sizeof(request_copy));
    request = request_copy;
    operation = get_u32(request);
    expression_address = get_u32(request + 4u);
    expression_length = get_u32(request + 8u);
    output_address = get_u32(request + 12u);
    output_capacity = get_u32(request + 16u);
    if (output_capacity == 0u || !range_valid(vm, output_address, output_capacity)) {
        return D991_VM_ERROR_FORMAT;
    }
    output = (char *)vm->ram + output_address;
    output[0] = '\0';
    if (operation <= D991_VM_MATH_DERIVATIVE) {
        if (expression_length == 0u ||
            !range_valid(vm, expression_address, expression_length + 1u)) {
            return D991_VM_ERROR_FORMAT;
        }
        expression = (char *)vm->ram + expression_address;
        if (ranges_overlap(expression_address, expression_length + 1u,
                           output_address, output_capacity)) {
            return D991_VM_ERROR_FORMAT;
        }
        saved = expression[expression_length];
        expression[expression_length] = '\0';
    }
    first = get_f64(request + 20u);
    second = get_f64(request + 28u);
    if (operation == D991_VM_MATH_EVAL_REAL) {
        double result;
        status = calculator_engine_eval_real(services->engine, expression,
                                             false, 0.0, &result);
        if (status == CALC_OK) {
            put_f64(request_memory + 36u, result);
            status = calculator_engine_format_real(result, output, output_capacity);
        }
    } else if (operation == D991_VM_MATH_EVAL_COMPLEX) {
        calc_complex_t result;
        status = calculator_engine_eval_complex(services->engine, expression, &result);
        if (status == CALC_OK) {
            put_f64(request_memory + 36u, result.real);
            put_f64(request_memory + 44u, result.imag);
            status = calculator_engine_format_complex(result,
                (calc_angle_t)(request[52u] % 3u), request[53u] != 0u,
                output, output_capacity);
        }
    } else if (operation == D991_VM_MATH_SOLVE) {
        double result;
        status = calculator_engine_solve(services->engine, expression, first, &result);
        if (status == CALC_OK) {
            put_f64(request_memory + 36u, result);
            status = calculator_engine_format_real(result, output, output_capacity);
        }
    } else if (operation == D991_VM_MATH_SOLVE_EQUATION) {
        calc_equation_solution_t solution;
        status = calculator_engine_solve_equation(services->engine, expression,
                                                   first, &solution);
        if (status == CALC_OK) {
            status = calculator_engine_format_equation_solution(
                &solution, (calc_angle_t)(request[52u] % 3u), output,
                output_capacity);
        }
    } else if (operation == D991_VM_MATH_INTEGRATE) {
        double result;
        status = calculator_engine_integrate(services->engine, expression,
                                             first, second, &result);
        if (status == CALC_OK) {
            put_f64(request_memory + 36u, result);
            status = calculator_engine_format_real(result, output, output_capacity);
        }
    } else if (operation == D991_VM_MATH_DERIVATIVE) {
        double result;
        status = calculator_engine_derivative(services->engine, expression,
                                              first, &result);
        if (status == CALC_OK) {
            put_f64(request_memory + 36u, result);
            status = calculator_engine_format_real(result, output, output_capacity);
        }
    } else if (operation == D991_VM_MATH_FORMAT_REAL) {
        status = calculator_engine_format_real(first, output, output_capacity);
    } else if (operation == D991_VM_MATH_FORMAT_COMPLEX) {
        calc_complex_t value = {first, second};
        status = calculator_engine_format_complex(
            value, (calc_angle_t)(request[52u] % 3u), request[53u] != 0u,
            output, output_capacity);
    }
    if (expression != NULL) expression[expression_length] = saved;
    if (status == CALC_OK) output_length = strlen(output);
    return push(vm, calc_result(status, output_length));
}

static d991_program_vm_status_t string_exec(d991_program_vm_t *vm)
{
    uint8_t *request;
    uint32_t operation;
    uint32_t a_address;
    uint32_t a_length;
    uint32_t b_address;
    uint32_t b_length;
    uint32_t output_address;
    uint32_t output_capacity;
    uint8_t *a;
    uint8_t *b;
    uint8_t *output;
    uint32_t length;
    int result;
    if (pop_request(vm, 40u, &request) != D991_VM_OK) return D991_VM_ERROR_FORMAT;
    operation = get_u32(request);
    a_address = get_u32(request + 4u); a_length = get_u32(request + 8u);
    b_address = get_u32(request + 12u); b_length = get_u32(request + 16u);
    output_address = get_u32(request + 20u); output_capacity = get_u32(request + 24u);
    if (!range_valid(vm, a_address, a_length) ||
        !range_valid(vm, b_address, b_length)) return D991_VM_ERROR_FORMAT;
    a = vm->ram + a_address; b = vm->ram + b_address;
    if (operation == D991_VM_STRING_LENGTH) return push(vm, (int32_t)a_length);
    if (operation == D991_VM_STRING_COMPARE) {
        uint32_t common = a_length < b_length ? a_length : b_length;
        result = memcmp(a, b, common);
        if (result == 0) result = a_length < b_length ? -1 : a_length > b_length ? 1 : 0;
        return push(vm, result < 0 ? -1 : result > 0 ? 1 : 0);
    }
    if (operation == D991_VM_STRING_FIND) {
        uint32_t index;
        if (b_length == 0u) return push(vm, 0);
        for (index = 0u; index <= a_length && b_length <= a_length - index; ++index) {
            if (memcmp(a + index, b, b_length) == 0) return push(vm, (int32_t)index);
        }
        return push(vm, -1);
    }
    if (output_capacity == 0u || !range_valid(vm, output_address, output_capacity)) {
        return D991_VM_ERROR_FORMAT;
    }
    output = vm->ram + output_address;
    if (operation == D991_VM_STRING_COPY || operation == D991_VM_STRING_CONCAT) {
        length = a_length + (operation == D991_VM_STRING_CONCAT ? b_length : 0u);
        if (length + 1u > output_capacity) return push(vm, -1);
        if (ranges_overlap(output_address, length + 1u, a_address, a_length) ||
            (operation == D991_VM_STRING_CONCAT &&
             ranges_overlap(output_address, length + 1u, b_address, b_length))) {
            return push(vm, -1);
        }
        memmove(output, a, a_length);
        if (operation == D991_VM_STRING_CONCAT) memmove(output + a_length, b, b_length);
        output[length] = '\0';
        return push(vm, (int32_t)length);
    }
    if (operation == D991_VM_STRING_FORMAT_I32) {
        char reverse[11];
        int32_t signed_value = (int32_t)get_u32(request + 28u);
        uint32_t value = signed_value < 0 ? 0u - (uint32_t)signed_value :
                                           (uint32_t)signed_value;
        uint32_t count = 0u;
        uint32_t offset = 0u;
        do { reverse[count++] = (char)('0' + value % 10u); value /= 10u; }
        while (value != 0u);
        if (signed_value < 0) {
            if (offset + 1u >= output_capacity) return push(vm, -1);
            output[offset++] = '-';
        }
        if (offset + count + 1u > output_capacity) return push(vm, -1);
        while (count != 0u) output[offset++] = (uint8_t)reverse[--count];
        output[offset] = '\0';
        result = (int)offset;
    } else if (operation == D991_VM_STRING_FORMAT_F64 &&
               range_valid(vm, get_u32(request + 28u), 8u)) {
        calc_status_t status;
        if (request[32u] == 0u) {
            status = calculator_engine_format_real(
                get_f64(vm->ram + get_u32(request + 28u)),
                (char *)output, output_capacity);
        } else {
            status = calculator_engine_format_real_fixed(
                get_f64(vm->ram + get_u32(request + 28u)),
                request[32u], (char *)output, output_capacity);
        }
        result = status == CALC_OK ? (int)strlen((char *)output) : -1;
    } else return D991_VM_ERROR_FORMAT;
    return push(vm, result >= 0 && (uint32_t)result < output_capacity ? result : -1);
}

/* Decimal arbitrary-precision operations use caller-provided scratch RAM. */
static uint32_t trim_digits(uint8_t *digits, uint32_t length)
{
    uint32_t first = 0u;
    while (first + 1u < length && digits[first] == 0u) ++first;
    if (first != 0u) memmove(digits, digits + first, length - first);
    return length - first;
}

static bool parse_digits(const uint8_t *text, uint32_t length, uint8_t *digits,
                         uint32_t *digit_count, bool *negative)
{
    uint32_t index = 0u;
    *negative = false;
    if (length == 0u) return false;
    if (text[0] == '+' || text[0] == '-') {
        *negative = text[0] == '-';
        index = 1u;
    }
    if (index == length) return false;
    *digit_count = 0u;
    while (index < length) {
        if (text[index] < '0' || text[index] > '9') return false;
        digits[(*digit_count)++] = (uint8_t)(text[index++] - '0');
    }
    *digit_count = trim_digits(digits, *digit_count);
    if (*digit_count == 1u && digits[0] == 0u) *negative = false;
    return true;
}

static int compare_abs(const uint8_t *a, uint32_t an, const uint8_t *b, uint32_t bn)
{
    int compared;
    if (an != bn) return an < bn ? -1 : 1;
    compared = memcmp(a, b, an);
    return compared < 0 ? -1 : compared > 0 ? 1 : 0;
}

static uint32_t add_abs(const uint8_t *a, uint32_t an, const uint8_t *b,
                        uint32_t bn, uint8_t *out)
{
    uint32_t n = an > bn ? an : bn;
    uint32_t index = n;
    uint8_t carry = 0u;
    out[0] = 0u;
    while (index != 0u) {
        uint8_t av = an != 0u ? a[--an] : 0u;
        uint8_t bv = bn != 0u ? b[--bn] : 0u;
        uint8_t sum = (uint8_t)(av + bv + carry);
        out[index--] = (uint8_t)(sum % 10u);
        carry = (uint8_t)(sum / 10u);
    }
    out[0] = carry;
    if (carry == 0u) { memmove(out, out + 1u, n); return n; }
    return n + 1u;
}

static uint32_t subtract_abs_fixed(const uint8_t *a, uint32_t an,
                                   const uint8_t *b, uint32_t bn, uint8_t *out)
{
    uint32_t original = an;
    uint32_t position = original;
    int borrow = 0;
    while (position != 0u) {
        int value = a[--an] - borrow - (bn != 0u ? b[--bn] : 0u);
        if (value < 0) { value += 10; borrow = 1; } else borrow = 0;
        out[--position] = (uint8_t)value;
    }
    return trim_digits(out, original);
}

static d991_program_vm_status_t bigint_exec(d991_program_vm_t *vm)
{
    uint8_t *request;
    uint32_t operation, la, ln, ra, rn, oa, oc, sa, sc;
    uint8_t *left; uint8_t *right; uint8_t *scratch; uint8_t *a; uint8_t *b; uint8_t *result;
    uint32_t an, bn, result_length = 0u, needed;
    bool aneg, bneg, negative = false;
    int comparison;
    if (pop_request(vm, 36u, &request) != D991_VM_OK) return D991_VM_ERROR_FORMAT;
    operation = get_u32(request); la = get_u32(request + 4u); ln = get_u32(request + 8u);
    ra = get_u32(request + 12u); rn = get_u32(request + 16u);
    oa = get_u32(request + 20u); oc = get_u32(request + 24u);
    sa = get_u32(request + 28u); sc = get_u32(request + 32u);
    if (!range_valid(vm, la, ln) || !range_valid(vm, ra, rn) ||
        !range_valid(vm, oa, oc) || !range_valid(vm, sa, sc) || oc == 0u) {
        return D991_VM_ERROR_FORMAT;
    }
    if (operation > D991_VM_BIGINT_COMPARE) return D991_VM_ERROR_FORMAT;
    if (ranges_overlap(sa, sc, la, ln) || ranges_overlap(sa, sc, ra, rn) ||
        ranges_overlap(sa, sc, oa, oc)) return push(vm, -1);
    needed = ln + rn + (ln + rn + 2u) * 2u;
    if (sc < needed) return push(vm, -1);
    left = vm->ram + la; right = vm->ram + ra; scratch = vm->ram + sa;
    a = scratch; b = a + ln + 1u; result = b + rn + 1u;
    if (!parse_digits(left, ln, a, &an, &aneg) ||
        !parse_digits(right, rn, b, &bn, &bneg)) return push(vm, -2);
    comparison = compare_abs(a, an, b, bn);
    if (operation == D991_VM_BIGINT_COMPARE) {
        int signed_compare = aneg != bneg ? (aneg ? -1 : 1) : (aneg ? -comparison : comparison);
        return push(vm, signed_compare);
    }
    if (operation == D991_VM_BIGINT_ADD || operation == D991_VM_BIGINT_SUBTRACT) {
        if (operation == D991_VM_BIGINT_SUBTRACT) bneg = !bneg;
        if (aneg == bneg) {
            result_length = add_abs(a, an, b, bn, result);
            negative = aneg;
        } else if (comparison >= 0) {
            result_length = subtract_abs_fixed(a, an, b, bn, result);
            negative = aneg;
        } else {
            result_length = subtract_abs_fixed(b, bn, a, an, result);
            negative = bneg;
        }
    } else if (operation == D991_VM_BIGINT_MULTIPLY) {
        uint32_t i, j;
        result_length = an + bn;
        memset(result, 0, result_length);
        for (i = an; i-- != 0u;) {
            uint16_t carry = 0u;
            for (j = bn; j-- != 0u;) {
                uint32_t pos = i + j + 1u;
                uint16_t value = (uint16_t)(result[pos] + a[i] * b[j] + carry);
                result[pos] = (uint8_t)(value % 10u);
                carry = (uint16_t)(value / 10u);
            }
            result[i] = (uint8_t)(result[i] + carry);
        }
        result_length = trim_digits(result, result_length);
        negative = aneg != bneg && !(result_length == 1u && result[0] == 0u);
    } else if (operation == D991_VM_BIGINT_DIVIDE ||
               operation == D991_VM_BIGINT_MODULO) {
        uint8_t *remainder = result + an + 1u;
        uint32_t rem_length = 1u, q_length = 0u, index;
        if (bn == 1u && b[0] == 0u) return push(vm, -3);
        remainder[0] = 0u;
        for (index = 0u; index < an; ++index) {
            uint8_t digit = 0u;
            if (!(rem_length == 1u && remainder[0] == 0u)) ++rem_length;
            remainder[rem_length - 1u] = a[index];
            rem_length = trim_digits(remainder, rem_length);
            while (compare_abs(remainder, rem_length, b, bn) >= 0 && digit < 9u) {
                rem_length = subtract_abs_fixed(remainder, rem_length, b, bn, remainder);
                ++digit;
            }
            result[q_length++] = digit;
        }
        if (operation == D991_VM_BIGINT_DIVIDE) {
            result_length = trim_digits(result, q_length);
            negative = aneg != bneg && !(result_length == 1u && result[0] == 0u);
        } else {
            memmove(result, remainder, rem_length);
            result_length = rem_length;
            negative = aneg && !(result_length == 1u && result[0] == 0u);
        }
    } else return D991_VM_ERROR_FORMAT;
    if (result_length + (negative ? 1u : 0u) + 1u > oc) return push(vm, -1);
    if (negative) vm->ram[oa++] = '-';
    for (needed = 0u; needed < result_length; ++needed) vm->ram[oa + needed] = (uint8_t)('0' + result[needed]);
    vm->ram[oa + result_length] = '\0';
    return push(vm, (int32_t)(result_length + (negative ? 1u : 0u)));
}

d991_program_vm_status_t d991_vm_services_call(
    d991_vm_services_t *services, d991_program_vm_t *vm, uint8_t call)
{
    if (call == D991_VM_SYSTEM_MATH_EXEC) return math_exec(services, vm);
    if (call == D991_VM_SYSTEM_STRING_FORMAT) return string_exec(vm);
    if (call == D991_VM_SYSTEM_BIGINT_EXEC) return bigint_exec(vm);
    return D991_VM_ERROR_PERMISSION;
}
