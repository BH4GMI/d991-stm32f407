//! d991_program_vm.c 直译:switch 分发字节码解释器。
#![allow(dead_code)]

use crate::types::*;
use core::ffi::c_char;
use core::ptr;

unsafe fn code_read(vm: &D991ProgramVm, pc: u32, data: *mut u8, length: usize) -> bool {
    let Some(read) = vm.reader.read else {
        return false;
    };
    length <= u32::MAX as usize
        && pc <= vm.package.code_length
        && (length as u64) <= (vm.package.code_length - pc) as u64
        && read(
            vm.reader.context,
            vm.package.code_offset + pc,
            data,
            length,
        )
}

unsafe fn read_u8(vm: &mut D991ProgramVm, value: &mut u8) -> bool {
    if !code_read(vm, vm.pc, value, 1) {
        return false;
    }
    vm.pc += 1;
    true
}

unsafe fn read_u16(vm: &mut D991ProgramVm, value: &mut u16) -> bool {
    let mut bytes = [0u8; 2];
    if !code_read(vm, vm.pc, bytes.as_mut_ptr(), bytes.len()) {
        return false;
    }
    vm.pc += bytes.len() as u32;
    *value = bytes[0] as u16 | ((bytes[1] as u16) << 8);
    true
}

unsafe fn read_u32(vm: &mut D991ProgramVm, value: &mut u32) -> bool {
    let mut bytes = [0u8; 4];
    if !code_read(vm, vm.pc, bytes.as_mut_ptr(), bytes.len()) {
        return false;
    }
    vm.pc += bytes.len() as u32;
    *value = bytes[0] as u32
        | ((bytes[1] as u32) << 8)
        | ((bytes[2] as u32) << 16)
        | ((bytes[3] as u32) << 24);
    true
}

unsafe fn read_i32(vm: &mut D991ProgramVm, value: &mut i32) -> bool {
    let mut raw: u32 = 0;
    if !read_u32(vm, &mut raw) {
        return false;
    }
    *value = raw as i32;
    true
}

unsafe fn push(vm: &mut D991ProgramVm, value: i32) -> D991ProgramVmStatus {
    if vm.stack_count >= vm.stack_capacity {
        return D991ProgramVmStatus::ErrorStack;
    }
    *vm.stack.add(vm.stack_count as usize) = value;
    vm.stack_count += 1;
    D991ProgramVmStatus::Ok
}

unsafe fn pop(vm: &mut D991ProgramVm, value: &mut i32) -> D991ProgramVmStatus {
    if vm.stack_count == 0 {
        return D991ProgramVmStatus::ErrorStack;
    }
    vm.stack_count -= 1;
    *value = *vm.stack.add(vm.stack_count as usize);
    D991ProgramVmStatus::Ok
}

unsafe fn push_f64(vm: &mut D991ProgramVm, value: f64) -> D991ProgramVmStatus {
    let bits = value.to_bits();
    let status = push(vm, bits as u32 as i32);
    if status != D991ProgramVmStatus::Ok {
        return status;
    }
    let status = push(vm, (bits >> 32) as u32 as i32);
    if status != D991ProgramVmStatus::Ok {
        vm.stack_count -= 1;
    }
    status
}

unsafe fn pop_f64(vm: &mut D991ProgramVm, value: &mut f64) -> D991ProgramVmStatus {
    let mut high: i32 = 0;
    let mut low: i32 = 0;
    if vm.stack_count < 2 {
        return D991ProgramVmStatus::ErrorStack;
    }
    pop(vm, &mut high);
    pop(vm, &mut low);
    let bits = (low as u32 as u64) | ((high as u32 as u64) << 32);
    *value = f64::from_bits(bits);
    D991ProgramVmStatus::Ok
}

fn target_valid(vm: &D991ProgramVm, target: u32) -> bool {
    target < vm.package.code_length
}

fn ram_range(vm: &D991ProgramVm, address: u32, length: u32) -> bool {
    address <= vm.ram_size && length <= vm.ram_size - address
}

unsafe fn load_u32(data: *const u8) -> u32 {
    *data as u32
        | ((*data.add(1) as u32) << 8)
        | ((*data.add(2) as u32) << 16)
        | ((*data.add(3) as u32) << 24)
}

unsafe fn store_u32(data: *mut u8, value: u32) {
    *data = value as u8;
    *data.add(1) = (value >> 8) as u8;
    *data.add(2) = (value >> 16) as u8;
    *data.add(3) = (value >> 24) as u8;
}

unsafe fn load_f64(data: *const u8) -> f64 {
    let bits = load_u32(data) as u64 | ((load_u32(data.add(4)) as u64) << 32);
    f64::from_bits(bits)
}

unsafe fn store_f64(data: *mut u8, value: f64) {
    let bits = value.to_bits();
    store_u32(data, bits as u32);
    store_u32(data.add(4), (bits >> 32) as u32);
}

unsafe fn arithmetic(vm: &mut D991ProgramVm, opcode: u8) -> D991ProgramVmStatus {
    let mut left: i32 = 0;
    let mut right: i32 = 0;
    if opcode == D991_VM_OP_NEG {
        if pop(vm, &mut right) != D991ProgramVmStatus::Ok {
            return D991ProgramVmStatus::ErrorStack;
        }
        if right == i32::MIN {
            vm.last_error = D991ProgramVmStatus::ErrorFormat as i32;
            return push(vm, i32::MIN);
        }
        return push(vm, -right);
    }
    if pop(vm, &mut right) != D991ProgramVmStatus::Ok
        || pop(vm, &mut left) != D991ProgramVmStatus::Ok
    {
        return D991ProgramVmStatus::ErrorStack;
    }
    if (opcode == D991_VM_OP_DIV || opcode == D991_VM_OP_MOD) && right == 0 {
        vm.last_error = D991ProgramVmStatus::ErrorDivideByZero as i32;
        return push(vm, 0);
    }
    if (opcode == D991_VM_OP_DIV || opcode == D991_VM_OP_MOD)
        && left == i32::MIN
        && right == -1
    {
        vm.last_error = D991ProgramVmStatus::ErrorFormat as i32;
        return push(vm, 0);
    }
    match opcode {
        D991_VM_OP_ADD => {
            let checked = left as i64 + right as i64;
            if checked < i32::MIN as i64 || checked > i32::MAX as i64 {
                vm.last_error = D991ProgramVmStatus::ErrorFormat as i32;
            }
            push(vm, (left as u32).wrapping_add(right as u32) as i32)
        }
        D991_VM_OP_SUB => {
            let checked = left as i64 - right as i64;
            if checked < i32::MIN as i64 || checked > i32::MAX as i64 {
                vm.last_error = D991ProgramVmStatus::ErrorFormat as i32;
            }
            push(vm, (left as u32).wrapping_sub(right as u32) as i32)
        }
        D991_VM_OP_MUL => {
            let checked = left as i64 * right as i64;
            if checked < i32::MIN as i64 || checked > i32::MAX as i64 {
                vm.last_error = D991ProgramVmStatus::ErrorFormat as i32;
            }
            push(vm, (left as u32).wrapping_mul(right as u32) as i32)
        }
        D991_VM_OP_DIV => push(vm, left / right),
        _ => push(vm, left % right),
    }
}

unsafe fn checked_arithmetic(vm: &mut D991ProgramVm, opcode: u8) -> D991ProgramVmStatus {
    let mut left: i32 = 0;
    let mut right: i32 = 0;
    let mut result: i64 = 0;
    let mut error = false;
    if pop(vm, &mut right) != D991ProgramVmStatus::Ok
        || pop(vm, &mut left) != D991ProgramVmStatus::Ok
    {
        return D991ProgramVmStatus::ErrorStack;
    }
    if opcode == D991_VM_OP_ADD_CHECKED {
        result = left as i64 + right as i64;
    } else if opcode == D991_VM_OP_SUB_CHECKED {
        result = left as i64 - right as i64;
    } else if opcode == D991_VM_OP_MUL_CHECKED {
        result = left as i64 * right as i64;
    } else if right == 0 || (left == i32::MIN && right == -1) {
        error = true;
    } else if opcode == D991_VM_OP_DIV_CHECKED {
        result = left as i64 / right as i64;
    } else {
        result = left as i64 % right as i64;
    }
    if result < i32::MIN as i64 || result > i32::MAX as i64 {
        error = true;
    }
    if push(vm, if error { 0 } else { result as i32 }) != D991ProgramVmStatus::Ok {
        return D991ProgramVmStatus::ErrorStack;
    }
    push(vm, if error { 1 } else { 0 })
}

unsafe fn integer_logic(vm: &mut D991ProgramVm, opcode: u8) -> D991ProgramVmStatus {
    let mut left: i32 = 0;
    let mut right: i32 = 0;
    if opcode == D991_VM_OP_NOT {
        if pop(vm, &mut right) != D991ProgramVmStatus::Ok {
            return D991ProgramVmStatus::ErrorStack;
        }
        return push(vm, !right);
    }
    if pop(vm, &mut right) != D991ProgramVmStatus::Ok
        || pop(vm, &mut left) != D991ProgramVmStatus::Ok
    {
        return D991ProgramVmStatus::ErrorStack;
    }
    match opcode {
        D991_VM_OP_EQ => push(vm, (left == right) as i32),
        D991_VM_OP_LT => push(vm, (left < right) as i32),
        D991_VM_OP_AND => push(vm, left & right),
        D991_VM_OP_OR => push(vm, left | right),
        D991_VM_OP_XOR => push(vm, left ^ right),
        D991_VM_OP_SHL => push(vm, ((left as u32) << ((right as u32) & 31)) as i32),
        _ => push(vm, ((left as u32) >> ((right as u32) & 31)) as i32),
    }
}

unsafe fn floating_arithmetic(vm: &mut D991ProgramVm, opcode: u8) -> D991ProgramVmStatus {
    let mut left = 0.0f64;
    let mut right = 0.0f64;
    if opcode == D991_VM_OP_F64_NEG {
        if pop_f64(vm, &mut right) != D991ProgramVmStatus::Ok {
            return D991ProgramVmStatus::ErrorStack;
        }
        return push_f64(vm, -right);
    }
    if pop_f64(vm, &mut right) != D991ProgramVmStatus::Ok
        || pop_f64(vm, &mut left) != D991ProgramVmStatus::Ok
    {
        return D991ProgramVmStatus::ErrorStack;
    }
    if opcode == D991_VM_OP_F64_CMP {
        return push(
            vm,
            if left.is_nan() || right.is_nan() {
                2
            } else if left < right {
                -1
            } else if left > right {
                1
            } else {
                0
            },
        );
    }
    if opcode == D991_VM_OP_F64_ADD {
        return push_f64(vm, left + right);
    }
    if opcode == D991_VM_OP_F64_SUB {
        return push_f64(vm, left - right);
    }
    if opcode == D991_VM_OP_F64_MUL {
        return push_f64(vm, left * right);
    }
    push_f64(vm, left / right)
}

unsafe fn floating_function(vm: &mut D991ProgramVm, opcode: u8) -> D991ProgramVmStatus {
    use d991_engine::cmath::{
        c_atan2, c_cos, c_exp, c_fabs, c_log, c_pow, c_sin, c_sqrt,
    };
    let mut left = 0.0f64;
    let mut right = 0.0f64;
    let binary = opcode == D991_VM_OP_F64_ATAN2 || opcode == D991_VM_OP_F64_POW;
    if pop_f64(vm, &mut right) != D991ProgramVmStatus::Ok
        || (binary && pop_f64(vm, &mut left) != D991ProgramVmStatus::Ok)
    {
        return D991ProgramVmStatus::ErrorStack;
    }
    let result = match opcode {
        D991_VM_OP_F64_ABS => c_fabs(right),
        D991_VM_OP_F64_SQRT => c_sqrt(right),
        D991_VM_OP_F64_EXP => c_exp(right),
        D991_VM_OP_F64_LOG => c_log(right),
        D991_VM_OP_F64_SIN => c_sin(right),
        D991_VM_OP_F64_COS => c_cos(right),
        D991_VM_OP_F64_ATAN2 => c_atan2(left, right),
        _ => c_pow(left, right),
    };
    if (!result.is_finite() && left.is_finite() && right.is_finite())
        || (opcode == D991_VM_OP_F64_SQRT && right < 0.0)
        || (opcode == D991_VM_OP_F64_LOG && right <= 0.0)
    {
        vm.last_error = D991ProgramVmStatus::ErrorFormat as i32;
    }
    push_f64(vm, result)
}

/// `permission_for_call`:静态 call→权限位映射。
fn permission_for_call(call: u8) -> u16 {
    if call == D991_VM_SYSTEM_CALC_EVAL
        || call == D991_VM_SYSTEM_STRING_FORMAT
        || call == D991_VM_SYSTEM_BIGINT_EXEC
    {
        return D991_PROGRAM_PERMISSION_CALC;
    }
    if call == D991_VM_SYSTEM_MATH_EXEC {
        return D991_PROGRAM_PERMISSION_MATH;
    }
    if call == D991_VM_SYSTEM_DRAW_TEXT
        || (D991_VM_SYSTEM_CANVAS_CLEAR..=D991_VM_SYSTEM_CANVAS_PRESENT).contains(&call)
        || call == D991_VM_SYSTEM_UI_TITLE
        || call == D991_VM_SYSTEM_DOCUMENT_VIEW
        || call == D991_VM_SYSTEM_CANVAS_POWER
        || call == D991_VM_SYSTEM_CANVAS_LATEX
    {
        return D991_PROGRAM_PERMISSION_DRAW;
    }
    if call == D991_VM_SYSTEM_READ_KEY
        || call == D991_VM_SYSTEM_INPUT_POLL
        || call == D991_VM_SYSTEM_TIME_MILLIS
        || call == D991_VM_SYSTEM_INPUT_POLL_TIMED
        || call == D991_VM_SYSTEM_BASIC_IME
    {
        return D991_PROGRAM_PERMISSION_INPUT;
    }
    if call == D991_VM_SYSTEM_READ_RESOURCE {
        return D991_PROGRAM_PERMISSION_RESOURCE_READ;
    }
    if call == D991_VM_SYSTEM_KV_GET || call == D991_VM_SYSTEM_KV_SET {
        return D991_PROGRAM_PERMISSION_KV;
    }
    if (D991_VM_SYSTEM_GPIO_CONFIGURE..=D991_VM_SYSTEM_GPIO_READ).contains(&call) {
        return D991_PROGRAM_PERMISSION_GPIO;
    }
    if call == D991_VM_SYSTEM_CLOCK_SET || call == D991_VM_SYSTEM_CLOCK_GET {
        return D991_PROGRAM_PERMISSION_CLOCK;
    }
    if (D991_VM_SYSTEM_UART_CONFIGURE..=D991_VM_SYSTEM_UART_CLOSE).contains(&call) {
        return D991_PROGRAM_PERMISSION_COMM;
    }
    if (D991_VM_SYSTEM_SPI_CONFIGURE..=D991_VM_SYSTEM_SPI_CLOSE).contains(&call) {
        return D991_PROGRAM_PERMISSION_COMM;
    }
    if call == D991_VM_SYSTEM_FILE_READ {
        return D991_PROGRAM_PERMISSION_FILES;
    }
    if (D991_VM_SYSTEM_EXTENSION_COUNT..=D991_VM_SYSTEM_EXTENSION_OPEN).contains(&call) {
        return D991_PROGRAM_PERMISSION_FILES;
    }
    if call == D991_VM_SYSTEM_INPUT_STATE {
        return D991_PROGRAM_PERMISSION_INPUT;
    }
    if (D991_VM_SYSTEM_MEMORY_ALLOC..=D991_VM_SYSTEM_MEMORY_SIZE).contains(&call) {
        return D991_PROGRAM_PERMISSION_MEMORY;
    }
    0
}

/// `d991_program_vm_bind_memory`
#[no_mangle]
pub unsafe extern "C" fn d991_program_vm_bind_memory(
    vm: *mut D991ProgramVm,
    stack: *mut i32,
    stack_capacity: u32,
    calls: *mut u32,
    call_capacity: u32,
    ram: *mut u8,
    ram_size: u32,
) -> bool {
    if vm.is_null()
        || stack.is_null()
        || stack_capacity == 0
        || calls.is_null()
        || call_capacity == 0
        || ram.is_null()
        || ram_size == 0
    {
        return false;
    }
    ptr::write_bytes(vm as *mut u8, 0, core::mem::size_of::<D991ProgramVm>());
    let vm = &mut *vm;
    vm.stack = stack;
    vm.stack_capacity = stack_capacity;
    vm.calls = calls;
    vm.call_capacity = call_capacity;
    vm.ram = ram;
    vm.ram_size = ram_size;
    // write_bytes 的 count 以 size_of::<T>() 为单位,这里无需再乘元素大小。
    ptr::write_bytes(stack, 0, stack_capacity as usize);
    ptr::write_bytes(calls, 0, call_capacity as usize);
    ptr::write_bytes(ram, 0, ram_size as usize);
    true
}

/// `d991_program_vm_start`
#[no_mangle]
pub unsafe extern "C" fn d991_program_vm_start(
    vm: *mut D991ProgramVm,
    package: *const D991ProgramPackage,
    reader: *const D991ProgramPackageReader,
    system: D991ProgramVmSystemFn,
    system_context: *mut core::ffi::c_void,
) -> D991ProgramVmStatus {
    if vm.is_null() || package.is_null() || reader.is_null() {
        return D991ProgramVmStatus::ErrorArgument;
    }
    let package_ref = &*package;
    let reader_ref = &*reader;
    let vm = &mut *vm;
    if reader_ref.read.is_none()
        || vm.stack.is_null()
        || vm.calls.is_null()
        || vm.ram.is_null()
        || package_ref.stack_words as u32 > vm.stack_capacity
        || package_ref.call_depth as u32 > vm.call_capacity
        || package_ref.ram_size > vm.ram_size
        || package_ref.code_length == 0
        || package_ref.code_offset > reader_ref.size
        || package_ref.code_length > reader_ref.size - package_ref.code_offset
    {
        return D991ProgramVmStatus::ErrorArgument;
    }
    reset(vm as *mut D991ProgramVm);
    vm.reader = *reader_ref;
    vm.package = *package_ref;
    vm.system = system;
    vm.system_context = system_context;
    vm.exit_handler = u32::MAX;
    vm.running = true;
    D991ProgramVmStatus::Ok
}

/// `d991_program_vm_reset`(runtime.rs 复用)
pub(crate) unsafe fn reset(vm: *mut D991ProgramVm) {
    if vm.is_null() {
        return;
    }
    let vm_ref = &mut *vm;
    let stack = vm_ref.stack;
    let calls = vm_ref.calls;
    let ram = vm_ref.ram;
    let stack_capacity = vm_ref.stack_capacity;
    let call_capacity = vm_ref.call_capacity;
    let ram_size = vm_ref.ram_size;
    if !stack.is_null() {
        ptr::write_bytes(stack, 0, stack_capacity as usize);
    }
    if !calls.is_null() {
        ptr::write_bytes(calls, 0, call_capacity as usize);
    }
    if !ram.is_null() {
        ptr::write_bytes(ram, 0, ram_size as usize);
    }
    ptr::write_bytes(vm as *mut u8, 0, core::mem::size_of::<D991ProgramVm>());
    let vm_ref = &mut *vm;
    vm_ref.stack = stack;
    vm_ref.calls = calls;
    vm_ref.ram = ram;
    vm_ref.stack_capacity = stack_capacity;
    vm_ref.call_capacity = call_capacity;
    vm_ref.ram_size = ram_size;
}

/// `d991_program_vm_reset` 的 C ABI 导出。
#[no_mangle]
pub unsafe extern "C" fn d991_program_vm_reset(vm: *mut D991ProgramVm) {
    reset(vm)
}

unsafe fn run_internal(
    vm: *mut D991ProgramVm,
    mut budget: u32,
    should_stop: D991ProgramVmShouldStopFn,
    stop_context: *mut core::ffi::c_void,
    yield_on_budget: bool,
) -> D991ProgramVmStatus {
    let mut executed: u32 = 0;
    if vm.is_null() || !(*vm).running {
        return D991ProgramVmStatus::ErrorArgument;
    }
    if budget == 0 {
        budget = D991_PROGRAM_VM_INSTRUCTION_BUDGET;
    }
    let vm = &mut *vm;
    while {
        executed += 1;
        executed <= budget
    } {
        let mut opcode: u8 = 0;
        let mut status = D991ProgramVmStatus::Ok;
        if let Some(should_stop) = should_stop {
            if should_stop(stop_context) {
                vm.running = false;
                return D991ProgramVmStatus::Cancelled;
            }
        }
        if !read_u8(vm, &mut opcode) {
            vm.running = false;
            return D991ProgramVmStatus::ErrorFormat;
        }
        match opcode {
            D991_VM_OP_HALT => {
                vm.running = false;
                return D991ProgramVmStatus::Halted;
            }
            D991_VM_OP_EXIT_HANDLER_SET => {
                let mut target: i32 = 0;
                if pop(vm, &mut target) != D991ProgramVmStatus::Ok {
                    status = D991ProgramVmStatus::ErrorStack;
                } else if target < 0 || !target_valid(vm, target as u32) {
                    status = D991ProgramVmStatus::ErrorFormat;
                } else {
                    vm.exit_handler = target as u32;
                }
            }
            D991_VM_OP_EXIT => {
                if vm.exit_handler == u32::MAX {
                    vm.running = false;
                    return D991ProgramVmStatus::Halted;
                }
                vm.pc = vm.exit_handler;
                vm.exit_handler = u32::MAX;
                vm.stack_count = 0;
                vm.call_count = 0;
            }
            D991_VM_OP_YIELD => return D991ProgramVmStatus::Yielded,
            D991_VM_OP_ERROR_GET => status = push(vm, vm.last_error),
            D991_VM_OP_ERROR_CLEAR => vm.last_error = 0,
            D991_VM_OP_PUSH_I32 => {
                let mut value: i32 = 0;
                if !read_i32(vm, &mut value) {
                    status = D991ProgramVmStatus::ErrorFormat;
                } else {
                    status = push(vm, value);
                }
            }
            D991_VM_OP_PUSH_F64 => {
                let mut bytes = [0u8; 8];
                if !code_read(vm, vm.pc, bytes.as_mut_ptr(), bytes.len()) {
                    status = D991ProgramVmStatus::ErrorFormat;
                } else {
                    vm.pc += bytes.len() as u32;
                    let mut bits: u64 = 0;
                    for (index, &byte) in bytes.iter().enumerate() {
                        bits |= (byte as u64) << (8 * index);
                    }
                    status = push_f64(vm, f64::from_bits(bits));
                }
            }
            D991_VM_OP_ADD | D991_VM_OP_SUB | D991_VM_OP_MUL | D991_VM_OP_DIV
            | D991_VM_OP_MOD | D991_VM_OP_NEG => {
                status = arithmetic(vm, opcode);
            }
            D991_VM_OP_ADD_CHECKED | D991_VM_OP_SUB_CHECKED | D991_VM_OP_MUL_CHECKED
            | D991_VM_OP_DIV_CHECKED | D991_VM_OP_MOD_CHECKED => {
                status = checked_arithmetic(vm, opcode);
            }
            D991_VM_OP_EQ | D991_VM_OP_LT | D991_VM_OP_AND | D991_VM_OP_OR
            | D991_VM_OP_XOR | D991_VM_OP_NOT | D991_VM_OP_SHL | D991_VM_OP_SHR => {
                status = integer_logic(vm, opcode);
            }
            D991_VM_OP_F64_ADD | D991_VM_OP_F64_SUB | D991_VM_OP_F64_MUL
            | D991_VM_OP_F64_DIV | D991_VM_OP_F64_NEG | D991_VM_OP_F64_CMP => {
                status = floating_arithmetic(vm, opcode);
            }
            D991_VM_OP_F64_ABS | D991_VM_OP_F64_SQRT | D991_VM_OP_F64_EXP
            | D991_VM_OP_F64_LOG | D991_VM_OP_F64_SIN | D991_VM_OP_F64_COS
            | D991_VM_OP_F64_ATAN2 | D991_VM_OP_F64_POW => {
                status = floating_function(vm, opcode);
            }
            D991_VM_OP_I32_TO_F64 => {
                let mut value: i32 = 0;
                status = pop(vm, &mut value);
                if status == D991ProgramVmStatus::Ok {
                    status = push_f64(vm, value as f64);
                }
            }
            D991_VM_OP_F64_TO_I32 => {
                let mut value = 0.0f64;
                status = pop_f64(vm, &mut value);
                if status == D991ProgramVmStatus::Ok {
                    let invalid =
                        !value.is_finite() || value < i32::MIN as f64 || value > i32::MAX as f64;
                    status = push(vm, if invalid { 0 } else { value as i32 });
                    if status == D991ProgramVmStatus::Ok {
                        status = push(vm, if invalid { 1 } else { 0 });
                    }
                }
            }
            D991_VM_OP_DUP => {
                status = if vm.stack_count == 0 {
                    D991ProgramVmStatus::ErrorStack
                } else {
                    push(vm, *vm.stack.add(vm.stack_count as usize - 1))
                };
            }
            D991_VM_OP_DROP => {
                let mut value: i32 = 0;
                status = pop(vm, &mut value);
            }
            D991_VM_OP_SWAP => {
                if vm.stack_count < 2 {
                    status = D991ProgramVmStatus::ErrorStack;
                } else {
                    let index = vm.stack_count as usize;
                    let value = *vm.stack.add(index - 1);
                    *vm.stack.add(index - 1) = *vm.stack.add(index - 2);
                    *vm.stack.add(index - 2) = value;
                }
            }
            D991_VM_OP_OVER => {
                status = if vm.stack_count < 2 {
                    D991ProgramVmStatus::ErrorStack
                } else {
                    push(vm, *vm.stack.add(vm.stack_count as usize - 2))
                };
            }
            D991_VM_OP_F64_DUP => {
                if vm.stack_count < 2 || vm.stack_capacity - vm.stack_count < 2 {
                    status = D991ProgramVmStatus::ErrorStack;
                } else {
                    let index = vm.stack_count as usize;
                    *vm.stack.add(index) = *vm.stack.add(index - 2);
                    *vm.stack.add(index + 1) = *vm.stack.add(index - 1);
                    vm.stack_count += 2;
                }
            }
            D991_VM_OP_F64_DROP => {
                if vm.stack_count < 2 {
                    status = D991ProgramVmStatus::ErrorStack;
                } else {
                    vm.stack_count -= 2;
                }
            }
            D991_VM_OP_LOAD8 | D991_VM_OP_LOAD8_32 => {
                let mut address: u32 = 0;
                let mut short_address: u16 = 0;
                let read_ok = if opcode == D991_VM_OP_LOAD8 {
                    let ok = read_u16(vm, &mut short_address);
                    address = short_address as u32;
                    ok
                } else {
                    read_u32(vm, &mut address)
                };
                if !read_ok || address >= vm.ram_size {
                    status = D991ProgramVmStatus::ErrorFormat;
                } else {
                    status = push(vm, *vm.ram.add(address as usize) as i32);
                }
            }
            D991_VM_OP_STORE8 | D991_VM_OP_STORE8_32 => {
                let mut address: u32 = 0;
                let mut value: i32 = 0;
                let mut short_address: u16 = 0;
                let read_ok = if opcode == D991_VM_OP_STORE8 {
                    let ok = read_u16(vm, &mut short_address);
                    address = short_address as u32;
                    ok
                } else {
                    read_u32(vm, &mut address)
                };
                if !read_ok || address >= vm.ram_size {
                    status = D991ProgramVmStatus::ErrorFormat;
                } else if pop(vm, &mut value) != D991ProgramVmStatus::Ok {
                    status = D991ProgramVmStatus::ErrorStack;
                } else {
                    *vm.ram.add(address as usize) = value as u8;
                }
            }
            D991_VM_OP_LOAD_I32 | D991_VM_OP_LOAD_F64 | D991_VM_OP_STORE_I32
            | D991_VM_OP_STORE_F64 => {
                let mut address: u32 = 0;
                let length = if opcode == D991_VM_OP_LOAD_F64 || opcode == D991_VM_OP_STORE_F64 {
                    8
                } else {
                    4
                };
                if !read_u32(vm, &mut address) || !ram_range(vm, address, length) {
                    status = D991ProgramVmStatus::ErrorFormat;
                } else if opcode == D991_VM_OP_LOAD_I32 {
                    status = push(vm, load_u32(vm.ram.add(address as usize)) as i32);
                } else if opcode == D991_VM_OP_LOAD_F64 {
                    status = push_f64(vm, load_f64(vm.ram.add(address as usize)));
                } else if opcode == D991_VM_OP_STORE_I32 {
                    let mut value: i32 = 0;
                    status = pop(vm, &mut value);
                    if status == D991ProgramVmStatus::Ok {
                        store_u32(vm.ram.add(address as usize), value as u32);
                    }
                } else {
                    let mut value = 0.0f64;
                    status = pop_f64(vm, &mut value);
                    if status == D991ProgramVmStatus::Ok {
                        store_f64(vm.ram.add(address as usize), value);
                    }
                }
            }
            D991_VM_OP_LOAD8_INDIRECT | D991_VM_OP_LOAD_I32_INDIRECT
            | D991_VM_OP_LOAD_F64_INDIRECT => {
                let mut raw_address: i32 = 0;
                let length = match opcode {
                    D991_VM_OP_LOAD8_INDIRECT => 1,
                    D991_VM_OP_LOAD_I32_INDIRECT => 4,
                    _ => 8,
                };
                status = pop(vm, &mut raw_address);
                if status != D991ProgramVmStatus::Ok {
                    // C: break 出 switch,外层统一处理
                } else if raw_address < 0 || !ram_range(vm, raw_address as u32, length) {
                    status = D991ProgramVmStatus::ErrorFormat;
                } else if opcode == D991_VM_OP_LOAD8_INDIRECT {
                    status = push(vm, *vm.ram.add(raw_address as usize) as i32);
                } else if opcode == D991_VM_OP_LOAD_I32_INDIRECT {
                    status = push(vm, load_u32(vm.ram.add(raw_address as usize)) as i32);
                } else {
                    status = push_f64(vm, load_f64(vm.ram.add(raw_address as usize)));
                }
            }
            D991_VM_OP_STORE8_INDIRECT | D991_VM_OP_STORE_I32_INDIRECT
            | D991_VM_OP_STORE_F64_INDIRECT => {
                let mut raw_address: i32 = 0;
                let mut integer_value: i32 = 0;
                let mut floating_value = 0.0f64;
                let length = match opcode {
                    D991_VM_OP_STORE8_INDIRECT => 1,
                    D991_VM_OP_STORE_I32_INDIRECT => 4,
                    _ => 8,
                };
                if opcode == D991_VM_OP_STORE_F64_INDIRECT {
                    status = pop_f64(vm, &mut floating_value);
                } else {
                    status = pop(vm, &mut integer_value);
                }
                if status == D991ProgramVmStatus::Ok {
                    status = pop(vm, &mut raw_address);
                }
                if status != D991ProgramVmStatus::Ok {
                    // C: break 出 switch
                } else if raw_address < 0 || !ram_range(vm, raw_address as u32, length) {
                    status = D991ProgramVmStatus::ErrorFormat;
                } else if opcode == D991_VM_OP_STORE8_INDIRECT {
                    *vm.ram.add(raw_address as usize) = integer_value as u8;
                } else if opcode == D991_VM_OP_STORE_I32_INDIRECT {
                    store_u32(vm.ram.add(raw_address as usize), integer_value as u32);
                } else {
                    store_f64(vm.ram.add(raw_address as usize), floating_value);
                }
            }
            D991_VM_OP_JUMP | D991_VM_OP_JUMP_ZERO => {
                let mut target: u16 = 0;
                let mut value: i32 = 1;
                if !read_u16(vm, &mut target) || !target_valid(vm, target as u32) {
                    status = D991ProgramVmStatus::ErrorFormat;
                } else if opcode == D991_VM_OP_JUMP_ZERO
                    && pop(vm, &mut value) != D991ProgramVmStatus::Ok
                {
                    status = D991ProgramVmStatus::ErrorStack;
                } else if opcode == D991_VM_OP_JUMP || value == 0 {
                    vm.pc = target as u32;
                }
            }
            D991_VM_OP_CALL => {
                let mut target: u16 = 0;
                if !read_u16(vm, &mut target) || !target_valid(vm, target as u32) {
                    status = D991ProgramVmStatus::ErrorFormat;
                } else if vm.call_count >= vm.call_capacity {
                    status = D991ProgramVmStatus::ErrorCallDepth;
                } else {
                    *vm.calls.add(vm.call_count as usize) = vm.pc;
                    vm.call_count += 1;
                    vm.pc = target as u32;
                }
            }
            D991_VM_OP_JUMP32 | D991_VM_OP_JUMP_ZERO32 => {
                let mut target: u32 = 0;
                let mut value: i32 = 1;
                if !read_u32(vm, &mut target) || !target_valid(vm, target) {
                    status = D991ProgramVmStatus::ErrorFormat;
                } else if opcode == D991_VM_OP_JUMP_ZERO32
                    && pop(vm, &mut value) != D991ProgramVmStatus::Ok
                {
                    status = D991ProgramVmStatus::ErrorStack;
                } else if opcode == D991_VM_OP_JUMP32 || value == 0 {
                    vm.pc = target;
                }
            }
            D991_VM_OP_CALL32 => {
                let mut target: u32 = 0;
                if !read_u32(vm, &mut target) || !target_valid(vm, target) {
                    status = D991ProgramVmStatus::ErrorFormat;
                } else if vm.call_count >= vm.call_capacity {
                    status = D991ProgramVmStatus::ErrorCallDepth;
                } else {
                    *vm.calls.add(vm.call_count as usize) = vm.pc;
                    vm.call_count += 1;
                    vm.pc = target;
                }
            }
            D991_VM_OP_CODE_COPY => {
                let mut code_offset: i32 = 0;
                let mut ram_address: i32 = 0;
                let mut length: i32 = 0;
                if pop(vm, &mut length) != D991ProgramVmStatus::Ok
                    || pop(vm, &mut ram_address) != D991ProgramVmStatus::Ok
                    || pop(vm, &mut code_offset) != D991ProgramVmStatus::Ok
                {
                    status = D991ProgramVmStatus::ErrorStack;
                } else if length < 0
                    || length > D991_PROGRAM_VM_CODE_COPY_MAX
                    || ram_address < 0
                    || code_offset < 0
                    || !ram_range(vm, ram_address as u32, length as u32)
                    || code_offset as u32 > vm.package.code_length
                    || (length as u32) > vm.package.code_length - code_offset as u32
                {
                    status = D991ProgramVmStatus::ErrorFormat;
                } else if !code_read(
                    vm,
                    code_offset as u32,
                    vm.ram.add(ram_address as usize),
                    length as usize,
                ) {
                    status = D991ProgramVmStatus::ErrorIo;
                } else {
                    status = push(vm, length);
                }
            }
            D991_VM_OP_RETURN => {
                if vm.call_count == 0 {
                    status = D991ProgramVmStatus::ErrorCallDepth;
                } else {
                    vm.call_count -= 1;
                    vm.pc = *vm.calls.add(vm.call_count as usize);
                }
            }
            D991_VM_OP_SYSTEM => {
                let mut call: u8 = 0;
                if !read_u8(vm, &mut call) {
                    status = D991ProgramVmStatus::ErrorFormat;
                } else {
                    let permission = permission_for_call(call);
                    if permission == 0
                        || (vm.package.permissions & permission) == 0
                        || vm.system.is_none()
                    {
                        status = D991ProgramVmStatus::ErrorPermission;
                    } else if let Some(system) = vm.system {
                        status = system(vm.system_context, vm as *mut D991ProgramVm, call);
                    }
                }
            }
            _ => status = D991ProgramVmStatus::ErrorOpcode,
        }
        if status == D991ProgramVmStatus::Yielded {
            return status;
        }
        if status != D991ProgramVmStatus::Ok {
            vm.running = false;
            return status;
        }
    }
    if yield_on_budget {
        return D991ProgramVmStatus::Yielded;
    }
    vm.running = false;
    D991ProgramVmStatus::ErrorBudget
}

/// C `break` 语义在该处的等价物:继续外层指令循环处理错误。
/// `d991_program_vm_run`
#[no_mangle]
pub unsafe extern "C" fn d991_program_vm_run(
    vm: *mut D991ProgramVm,
    budget: u32,
) -> D991ProgramVmStatus {
    run_internal(vm, budget, None, core::ptr::null_mut(), false)
}

/// `d991_program_vm_run_controlled`
#[no_mangle]
pub unsafe extern "C" fn d991_program_vm_run_controlled(
    vm: *mut D991ProgramVm,
    budget: u32,
    should_stop: D991ProgramVmShouldStopFn,
    stop_context: *mut core::ffi::c_void,
) -> D991ProgramVmStatus {
    run_internal(vm, budget, should_stop, stop_context, false)
}

/// `d991_program_vm_run_slice`
#[no_mangle]
pub unsafe extern "C" fn d991_program_vm_run_slice(
    vm: *mut D991ProgramVm,
    budget: u32,
    should_stop: D991ProgramVmShouldStopFn,
    stop_context: *mut core::ffi::c_void,
) -> D991ProgramVmStatus {
    run_internal(vm, budget, should_stop, stop_context, true)
}

/// `d991_program_vm_status_text`
#[no_mangle]
pub extern "C" fn d991_program_vm_status_text(status: D991ProgramVmStatus) -> *const c_char {
    if status == D991ProgramVmStatus::Cancelled {
        return b"Program cancelled\0".as_ptr() as *const c_char;
    }
    if status == D991ProgramVmStatus::Yielded {
        return b"Program yielded\0".as_ptr() as *const c_char;
    }
    const TEXT: [&[u8]; 11] = [
        b"OK\0",
        b"Program finished\0",
        b"VM argument error\0",
        b"Program read error\0",
        b"Bytecode format error\0",
        b"Unknown bytecode\0",
        b"VM stack error\0",
        b"Call depth exceeded\0",
        b"Division by zero\0",
        b"Permission denied\0",
        b"Legacy instruction budget exceeded\0",
    ];
    let index = status as u32 as usize;
    if index < TEXT.len() {
        TEXT[index].as_ptr() as *const c_char
    } else {
        b"Unknown VM error\0".as_ptr() as *const c_char
    }
}
