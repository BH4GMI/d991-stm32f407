//! d991_vm_services.c 直译:VM RAM 内固定偏移请求块的 MATH/STRING/BIGINT 服务。
#![allow(dead_code)]

use crate::types::*;
use d991_engine::types::*;
use d991_engine::{format as efmt, parser as eparser};

use core::ffi::c_char;
use core::ptr;

/// `d991_vm_services_t`
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct D991VmServices {
    pub engine: *mut CalculatorEngine,
}

pub const D991_VM_MATH_REQUEST_SIZE: u32 = 60;
pub const D991_VM_MATH_EVAL_REAL: u32 = 0;
pub const D991_VM_MATH_EVAL_COMPLEX: u32 = 1;
pub const D991_VM_MATH_SOLVE: u32 = 2;
pub const D991_VM_MATH_SOLVE_EQUATION: u32 = 3;
pub const D991_VM_MATH_INTEGRATE: u32 = 4;
pub const D991_VM_MATH_DERIVATIVE: u32 = 5;
pub const D991_VM_MATH_FORMAT_REAL: u32 = 6;
pub const D991_VM_MATH_FORMAT_COMPLEX: u32 = 7;

pub const D991_VM_STRING_LENGTH: u32 = 0;
pub const D991_VM_STRING_COPY: u32 = 1;
pub const D991_VM_STRING_CONCAT: u32 = 2;
pub const D991_VM_STRING_COMPARE: u32 = 3;
pub const D991_VM_STRING_FIND: u32 = 4;
pub const D991_VM_STRING_FORMAT_I32: u32 = 5;
pub const D991_VM_STRING_FORMAT_F64: u32 = 6;

pub const D991_VM_BIGINT_ADD: u32 = 0;
pub const D991_VM_BIGINT_SUBTRACT: u32 = 1;
pub const D991_VM_BIGINT_MULTIPLY: u32 = 2;
pub const D991_VM_BIGINT_DIVIDE: u32 = 3;
pub const D991_VM_BIGINT_MODULO: u32 = 4;
pub const D991_VM_BIGINT_COMPARE: u32 = 5;

unsafe fn range_valid(vm: &D991ProgramVm, address: u32, length: u32) -> bool {
    address <= vm.ram_size && length <= vm.ram_size - address
}

fn ranges_overlap(first_address: u32, first_length: u32, second_address: u32, second_length: u32) -> bool {
    first_length != 0
        && second_length != 0
        && first_address < second_address.wrapping_add(second_length)
        && second_address < first_address.wrapping_add(first_length)
}

unsafe fn get_u32(data: *const u8) -> u32 {
    *data as u32
        | ((*data.add(1) as u32) << 8)
        | ((*data.add(2) as u32) << 16)
        | ((*data.add(3) as u32) << 24)
}

unsafe fn put_f64(data: *mut u8, value: f64) {
    let bits = value.to_bits();
    for index in 0..8usize {
        *data.add(index) = (bits >> (index * 8)) as u8;
    }
}

unsafe fn get_f64(data: *const u8) -> f64 {
    let mut bits: u64 = 0;
    for index in 0..8usize {
        bits |= (*data.add(index) as u64) << (index * 8);
    }
    f64::from_bits(bits)
}

unsafe fn push(vm: &mut D991ProgramVm, value: i32) -> D991ProgramVmStatus {
    if vm.stack_count >= vm.stack_capacity {
        return D991ProgramVmStatus::ErrorStack;
    }
    *vm.stack.add(vm.stack_count as usize) = value;
    vm.stack_count += 1;
    D991ProgramVmStatus::Ok
}

/// 弹出请求块地址并验证范围。
unsafe fn pop_request(
    vm: &mut D991ProgramVm,
    size: u32,
    request: &mut *mut u8,
) -> D991ProgramVmStatus {
    if vm.stack_count == 0 {
        return D991ProgramVmStatus::ErrorStack;
    }
    vm.stack_count -= 1;
    let address = *vm.stack.add(vm.stack_count as usize);
    if address < 0 || !range_valid(vm, address as u32, size) {
        return D991ProgramVmStatus::ErrorFormat;
    }
    *request = vm.ram.add(address as u32 as usize);
    D991ProgramVmStatus::Ok
}

fn calc_result(status: CalcStatus, length: usize) -> i32 {
    if status == CalcStatus::Ok {
        length as i32
    } else {
        -(status as i32) - 1
    }
}

unsafe fn math_exec(services: *mut D991VmServices, vm: &mut D991ProgramVm) -> D991ProgramVmStatus {
    // 扩展程序的计算结果统一固定 3 位小数输出(产品约定);复数与方程
    // 多根文本仍走引擎的专用格式化。
    let mut request_memory: *mut u8 = ptr::null_mut();
    if services.is_null() || (*services).engine.is_null() {
        return D991ProgramVmStatus::ErrorArgument;
    }
    if pop_request(vm, D991_VM_MATH_REQUEST_SIZE, &mut request_memory)
        != D991ProgramVmStatus::Ok
    {
        return D991ProgramVmStatus::ErrorFormat;
    }
    let engine = (*services).engine;
    let mut request_copy = [0u8; D991_VM_MATH_REQUEST_SIZE as usize];
    ptr::copy_nonoverlapping(request_memory, request_copy.as_mut_ptr(), request_copy.len());
    let request = request_copy.as_ptr();
    let operation = get_u32(request);
    let expression_address = get_u32(request.add(4));
    let expression_length = get_u32(request.add(8));
    let output_address = get_u32(request.add(12));
    let output_capacity = get_u32(request.add(16));
    if output_capacity == 0 || !range_valid(vm, output_address, output_capacity) {
        return D991ProgramVmStatus::ErrorFormat;
    }
    let output = vm.ram.add(output_address as usize) as *mut c_char;
    *output = 0;
    let mut expression: *mut c_char = ptr::null_mut();
    let mut saved: c_char = 0;
    if operation <= D991_VM_MATH_DERIVATIVE {
        /* expression_length comes from guest RAM: reject the value whose +1
         * wraps to zero instead of validating a ~4 GiB span. */
        if expression_length == 0
            || expression_length == u32::MAX
            || !range_valid(vm, expression_address, expression_length + 1)
        {
            return D991ProgramVmStatus::ErrorFormat;
        }
        expression = vm.ram.add(expression_address as usize) as *mut c_char;
        if ranges_overlap(
            expression_address,
            expression_length + 1,
            output_address,
            output_capacity,
        ) {
            return D991ProgramVmStatus::ErrorFormat;
        }
        saved = *expression.add(expression_length as usize);
        *expression.add(expression_length as usize) = 0;
    }
    let first = get_f64(request.add(20));
    let second = get_f64(request.add(28));
    let mut status = CalcStatus::ErrorArgument;
    let mut output_length = 0usize;
    if operation == D991_VM_MATH_EVAL_REAL {
        let mut result = 0.0;
        status = eparser::eval_real(engine, expression, false, 0.0, &mut result);
        if status == CalcStatus::Ok {
            put_f64(request_memory.add(36), result);
            status = efmt::format_real_result(result, output, output_capacity as usize);
        }
    } else if operation == D991_VM_MATH_EVAL_COMPLEX {
        let mut result = CalcComplex::new(0.0, 0.0);
        status = eparser::eval_complex_detailed(engine, expression, &mut result, ptr::null_mut());
        if status == CalcStatus::Ok {
            put_f64(request_memory.add(36), result.real);
            put_f64(request_memory.add(44), result.imag);
            status = efmt::format_complex(
                result,
                CalcAngle::from_u8_unchecked(*request.add(52)),
                *request.add(53) != 0,
                output,
                output_capacity as usize,
            );
        }
    } else if operation == D991_VM_MATH_SOLVE {
        let mut result = 0.0;
        status = d991_engine::algebra::solve(engine, expression, first, &mut result);
        if status == CalcStatus::Ok {
            put_f64(request_memory.add(36), result);
            status = efmt::format_real_result(result, output, output_capacity as usize);
        }
    } else if operation == D991_VM_MATH_SOLVE_EQUATION {
        let mut solution: CalcEquationSolution = core::mem::zeroed();
        status = d991_engine::algebra::solve_equation(engine, expression, first, &mut solution);
        if status == CalcStatus::Ok {
            status = efmt::format_equation_solution(
                &solution,
                CalcAngle::from_u8_unchecked(*request.add(52)),
                output,
                output_capacity as usize,
            );
        }
    } else if operation == D991_VM_MATH_INTEGRATE {
        let mut result = 0.0;
        status = d991_engine::algebra::integrate(engine, expression, first, second, &mut result);
        if status == CalcStatus::Ok {
            put_f64(request_memory.add(36), result);
            status = efmt::format_real_result(result, output, output_capacity as usize);
        }
    } else if operation == D991_VM_MATH_DERIVATIVE {
        let mut result = 0.0;
        status = d991_engine::algebra::derivative(engine, expression, first, &mut result);
        if status == CalcStatus::Ok {
            put_f64(request_memory.add(36), result);
            status = efmt::format_real_result(result, output, output_capacity as usize);
        }
    } else if operation == D991_VM_MATH_FORMAT_REAL {
        status = efmt::format_real_result(first, output, output_capacity as usize);
    } else if operation == D991_VM_MATH_FORMAT_COMPLEX {
        let value = CalcComplex::new(first, second);
        status = efmt::format_complex(
            value,
            CalcAngle::from_u8_unchecked(*request.add(52)),
            *request.add(53) != 0,
            output,
            output_capacity as usize,
        );
    }
    if !expression.is_null() {
        *expression.add(expression_length as usize) = saved;
    }
    if status == CalcStatus::Ok {
        output_length = efmt::c_strlen(output);
    }
    push(vm, calc_result(status, output_length))
}

unsafe fn string_exec(vm: &mut D991ProgramVm) -> D991ProgramVmStatus {
    let mut request: *mut u8 = ptr::null_mut();
    if pop_request(vm, 40, &mut request) != D991ProgramVmStatus::Ok {
        return D991ProgramVmStatus::ErrorFormat;
    }
    let operation = get_u32(request);
    let a_address = get_u32(request.add(4));
    let a_length = get_u32(request.add(8));
    let b_address = get_u32(request.add(12));
    let b_length = get_u32(request.add(16));
    let output_address = get_u32(request.add(20));
    let output_capacity = get_u32(request.add(24));
    if !range_valid(vm, a_address, a_length) || !range_valid(vm, b_address, b_length) {
        return D991ProgramVmStatus::ErrorFormat;
    }
    let a = vm.ram.add(a_address as usize);
    let b = vm.ram.add(b_address as usize);
    if operation == D991_VM_STRING_LENGTH {
        return push(vm, a_length as i32);
    }
    if operation == D991_VM_STRING_COMPARE {
        let common = a_length.min(b_length);
        let mut result = compare_bytes(a, b, common as usize);
        if result == 0 {
            result = if a_length < b_length {
                -1
            } else if a_length > b_length {
                1
            } else {
                0
            };
        }
        return push(vm, if result < 0 { -1 } else if result > 0 { 1 } else { 0 });
    }
    if operation == D991_VM_STRING_FIND {
        if b_length == 0 {
            return push(vm, 0);
        }
        let mut index: u32 = 0;
        while index <= a_length && b_length <= a_length - index {
            if compare_bytes(a.add(index as usize), b, b_length as usize) == 0 {
                return push(vm, index as i32);
            }
            index += 1;
        }
        return push(vm, -1);
    }
    if output_capacity == 0 || !range_valid(vm, output_address, output_capacity) {
        return D991ProgramVmStatus::ErrorFormat;
    }
    let output = vm.ram.add(output_address as usize);
    let mut result: i32;
    if operation == D991_VM_STRING_COPY || operation == D991_VM_STRING_CONCAT {
        let length = a_length + if operation == D991_VM_STRING_CONCAT { b_length } else { 0 };
        if length + 1 > output_capacity {
            return push(vm, -1);
        }
        if ranges_overlap(output_address, length + 1, a_address, a_length)
            || (operation == D991_VM_STRING_CONCAT
                && ranges_overlap(output_address, length + 1, b_address, b_length))
        {
            return push(vm, -1);
        }
        ptr::copy(a, output, a_length as usize);
        if operation == D991_VM_STRING_CONCAT {
            ptr::copy(b, output.add(a_length as usize), b_length as usize);
        }
        *output.add(length as usize) = 0;
        return push(vm, length as i32);
    }
    if operation == D991_VM_STRING_FORMAT_I32 {
        let mut reverse = [0u8; 11];
        let signed_value = get_u32(request.add(28)) as i32;
        let mut value = if signed_value < 0 {
            (signed_value as u32).wrapping_neg()
        } else {
            signed_value as u32
        };
        let mut count = 0usize;
        let mut offset = 0usize;
        loop {
            reverse[count] = b'0' + (value % 10) as u8;
            count += 1;
            value /= 10;
            if value == 0 {
                break;
            }
        }
        if signed_value < 0 {
            if offset + 1 >= output_capacity as usize {
                return push(vm, -1);
            }
            *output.add(offset) = b'-';
            offset += 1;
        }
        if offset + count + 1 > output_capacity as usize {
            return push(vm, -1);
        }
        while count != 0 {
            count -= 1;
            *output.add(offset) = reverse[count];
            offset += 1;
        }
        *output.add(offset) = 0;
        result = offset as i32;
    } else if operation == D991_VM_STRING_FORMAT_F64
        && range_valid(vm, get_u32(request.add(28)), 8)
    {
        let address = get_u32(request.add(28));
        let value = get_f64(vm.ram.add(address as usize));
        // options==0 表示"默认格式"；按产品约定扩展程序的数值输出统一
        // 整数保持整数、非整数固定 3 位小数（与 math 服务一致）。
        // options!=0 仍按调用方显式要求的小数位输出。
        let status = if *request.add(32) == 0 {
            efmt::format_real_result(value, output as *mut c_char, output_capacity as usize)
        } else {
            efmt::format_real_fixed(
                value,
                u32::from(*request.add(32)),
                output as *mut c_char,
                output_capacity as usize,
            )
        };
        result = if status == CalcStatus::Ok {
            efmt::c_strlen(output as *const c_char) as i32
        } else {
            -1
        };
    } else {
        return D991ProgramVmStatus::ErrorFormat;
    }
    push(
        vm,
        if result >= 0 && (result as u32) < output_capacity {
            result
        } else {
            -1
        },
    )
}

unsafe fn compare_bytes(a: *const u8, b: *const u8, length: usize) -> i32 {
    for index in 0..length {
        let left = *a.add(index);
        let right = *b.add(index);
        if left != right {
            return if left < right { -1 } else { 1 };
        }
    }
    0
}

// ---------------------------------------------------------------------------
// 十进制大数(请求方提供 scratch RAM)
// ---------------------------------------------------------------------------

unsafe fn trim_digits(digits: *mut u8, length: u32) -> u32 {
    let mut first: u32 = 0;
    while first + 1 < length && *digits.add(first as usize) == 0 {
        first += 1;
    }
    if first != 0 {
        ptr::copy(
            digits.add(first as usize),
            digits,
            (length - first) as usize,
        );
    }
    length - first
}

unsafe fn parse_digits(
    text: *const u8,
    length: u32,
    digits: *mut u8,
    digit_count: &mut u32,
    negative: &mut bool,
) -> bool {
    let mut index: u32 = 0;
    *negative = false;
    if length == 0 {
        return false;
    }
    if *text == b'+' || *text == b'-' {
        *negative = *text == b'-';
        index = 1;
    }
    if index == length {
        return false;
    }
    *digit_count = 0;
    while index < length {
        let byte = *text.add(index as usize);
        if !byte.is_ascii_digit() {
            return false;
        }
        *digits.add(*digit_count as usize) = byte - b'0';
        *digit_count += 1;
        index += 1;
    }
    *digit_count = trim_digits(digits, *digit_count);
    if *digit_count == 1 && *digits == 0 {
        *negative = false;
    }
    true
}

unsafe fn compare_abs(a: *const u8, an: u32, b: *const u8, bn: u32) -> i32 {
    if an != bn {
        return if an < bn { -1 } else { 1 };
    }
    compare_bytes(a, b, an as usize)
}

unsafe fn add_abs(a: *const u8, mut an: u32, b: *const u8, mut bn: u32, out: *mut u8) -> u32 {
    let n = an.max(bn);
    let mut index = n;
    let mut carry: u8 = 0;
    *out = 0;
    while index != 0 {
        let av = if an != 0 {
            an -= 1;
            *a.add(an as usize)
        } else {
            0
        };
        let bv = if bn != 0 {
            bn -= 1;
            *b.add(bn as usize)
        } else {
            0
        };
        let sum = av.wrapping_add(bv).wrapping_add(carry);
        *out.add(index as usize) = sum % 10;
        carry = sum / 10;
        index -= 1;
    }
    *out = carry;
    if carry == 0 {
        ptr::copy(out.add(1), out, n as usize);
        return n;
    }
    n + 1
}

/// `subtract_abs_fixed`:假定 |a| >= |b|,支持 a == out 原地减法。
unsafe fn subtract_abs_fixed(a: *const u8, mut an: u32, b: *const u8, mut bn: u32, out: *mut u8) -> u32 {
    let original = an;
    let mut position = original;
    let mut borrow: i32 = 0;
    while position != 0 {
        an -= 1;
        position -= 1;
        let sub = if bn != 0 {
            bn -= 1;
            *b.add(bn as usize) as i32
        } else {
            0
        };
        let mut value = *a.add(an as usize) as i32 - borrow - sub;
        if value < 0 {
            value += 10;
            borrow = 1;
        } else {
            borrow = 0;
        }
        *out.add(position as usize) = value as u8;
    }
    trim_digits(out, original)
}

unsafe fn bigint_exec(vm: &mut D991ProgramVm) -> D991ProgramVmStatus {
    let mut request: *mut u8 = ptr::null_mut();
    if pop_request(vm, 36, &mut request) != D991ProgramVmStatus::Ok {
        return D991ProgramVmStatus::ErrorFormat;
    }
    let operation = get_u32(request);
    let la = get_u32(request.add(4));
    let ln = get_u32(request.add(8));
    let ra = get_u32(request.add(12));
    let rn = get_u32(request.add(16));
    let mut oa = get_u32(request.add(20));
    let oc = get_u32(request.add(24));
    let sa = get_u32(request.add(28));
    let sc = get_u32(request.add(32));
    if !range_valid(vm, la, ln)
        || !range_valid(vm, ra, rn)
        || !range_valid(vm, oa, oc)
        || !range_valid(vm, sa, sc)
        || oc == 0
    {
        return D991ProgramVmStatus::ErrorFormat;
    }
    if operation > D991_VM_BIGINT_COMPARE {
        return D991ProgramVmStatus::ErrorFormat;
    }
    if ranges_overlap(sa, sc, la, ln)
        || ranges_overlap(sa, sc, ra, rn)
        || ranges_overlap(sa, sc, oa, oc)
    {
        return push(vm, -1);
    }
    let needed = ln + rn + (ln + rn + 2) * 2;
    if sc < needed {
        return push(vm, -1);
    }
    let left = vm.ram.add(la as usize);
    let right = vm.ram.add(ra as usize);
    let scratch = vm.ram.add(sa as usize);
    let a = scratch;
    let b = scratch.add((ln + 1) as usize);
    let result = b.add((rn + 1) as usize);
    let mut an: u32 = 0;
    let mut bn: u32 = 0;
    let mut aneg = false;
    let mut bneg = false;
    let mut negative = false;
    let mut result_length: u32 = 0;
    if !parse_digits(left, ln, a, &mut an, &mut aneg)
        || !parse_digits(right, rn, b, &mut bn, &mut bneg)
    {
        return push(vm, -2);
    }
    let comparison = compare_abs(a, an, b, bn);
    if operation == D991_VM_BIGINT_COMPARE {
        let signed_compare = if aneg != bneg {
            if aneg { -1 } else { 1 }
        } else if aneg {
            -comparison
        } else {
            comparison
        };
        return push(vm, signed_compare);
    }
    if operation == D991_VM_BIGINT_ADD || operation == D991_VM_BIGINT_SUBTRACT {
        if operation == D991_VM_BIGINT_SUBTRACT {
            bneg = !bneg;
        }
        if aneg == bneg {
            result_length = add_abs(a, an, b, bn, result);
            negative = aneg;
        } else if comparison >= 0 {
            result_length = subtract_abs_fixed(a, an, b, bn, result);
            negative = aneg;
        } else {
            result_length = subtract_abs_fixed(b, bn, a, an, result);
            negative = bneg;
        }
    } else if operation == D991_VM_BIGINT_MULTIPLY {
        result_length = an + bn;
        ptr::write_bytes(result, 0, result_length as usize);
        let mut i = an;
        while i != 0 {
            i -= 1;
            let mut carry: u16 = 0;
            let mut j = bn;
            while j != 0 {
                j -= 1;
                let pos = (i + j + 1) as usize;
                let value = (*result.add(pos) as u16)
                    + (*a.add(i as usize) as u16) * (*b.add(j as usize) as u16)
                    + carry;
                *result.add(pos) = (value % 10) as u8;
                carry = value / 10;
            }
            *result.add(i as usize) = *result.add(i as usize) + carry as u8;
        }
        result_length = trim_digits(result, result_length);
        negative = aneg != bneg && !(result_length == 1 && *result == 0);
    } else if operation == D991_VM_BIGINT_DIVIDE || operation == D991_VM_BIGINT_MODULO {
        let remainder = result.add((an + 1) as usize);
        let mut rem_length: u32 = 1;
        let mut q_length: u32 = 0;
        if bn == 1 && *b == 0 {
            return push(vm, -3);
        }
        *remainder = 0;
        for index in 0..an {
            let mut digit: u8 = 0;
            if !(rem_length == 1 && *remainder == 0) {
                rem_length += 1;
            }
            *remainder.add((rem_length - 1) as usize) = *a.add(index as usize);
            rem_length = trim_digits(remainder, rem_length);
            while compare_abs(remainder, rem_length, b, bn) >= 0 && digit < 9 {
                rem_length = subtract_abs_fixed(remainder, rem_length, b, bn, remainder);
                digit += 1;
            }
            *result.add(q_length as usize) = digit;
            q_length += 1;
        }
        if operation == D991_VM_BIGINT_DIVIDE {
            result_length = trim_digits(result, q_length);
            negative = aneg != bneg && !(result_length == 1 && *result == 0);
        } else {
            ptr::copy(remainder, result, rem_length as usize);
            result_length = rem_length;
            negative = aneg && !(result_length == 1 && *result == 0);
        }
    } else {
        return D991ProgramVmStatus::ErrorFormat;
    }
    if result_length + if negative { 1 } else { 0 } + 1 > oc {
        return push(vm, -1);
    }
    if negative {
        *vm.ram.add(oa as usize) = b'-';
        oa += 1;
    }
    for index in 0..result_length {
        *vm.ram.add((oa + index) as usize) = b'0' + *result.add(index as usize);
    }
    *vm.ram.add((oa + result_length) as usize) = 0;
    push(vm, (result_length + if negative { 1 } else { 0 }) as i32)
}

/// `d991_vm_services_call`
#[no_mangle]
pub unsafe extern "C" fn d991_vm_services_call(
    services: *mut D991VmServices,
    vm: *mut D991ProgramVm,
    call: u8,
) -> D991ProgramVmStatus {
    if vm.is_null() || services.is_null() {
        return D991ProgramVmStatus::ErrorArgument;
    }
    let vm = &mut *vm;
    if call == D991_VM_SYSTEM_MATH_EXEC {
        return math_exec(services, vm);
    }
    if call == D991_VM_SYSTEM_STRING_FORMAT {
        return string_exec(vm);
    }
    if call == D991_VM_SYSTEM_BIGINT_EXEC {
        return bigint_exec(vm);
    }
    D991ProgramVmStatus::ErrorPermission
}
