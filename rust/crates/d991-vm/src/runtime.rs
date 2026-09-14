//! d991_program_runtime.c 直译:VM 执行池的尺寸计算与静态/流式绑定。
#![allow(dead_code)]

use crate::types::*;
use core::ffi::c_void;
use core::ptr;

/// C `alignof(max_align_t)`:ARM32 为 8(double 对齐),x86_64 为 16(long double)。
#[cfg(target_arch = "arm")]
const MAX_ALIGN: usize = 8;
#[cfg(not(target_arch = "arm"))]
const MAX_ALIGN: usize = 16;

const fn aligned_vm_size() -> usize {
    (core::mem::size_of::<D991ProgramVm>() + MAX_ALIGN - 1) & !(MAX_ALIGN - 1)
}

const fn align_size(value: usize) -> usize {
    // 与 C 一致:溢出时返回 0(调用方视为失败)。
    if value > usize::MAX - (MAX_ALIGN - 1) {
        return 0;
    }
    (value + MAX_ALIGN - 1) & !(MAX_ALIGN - 1)
}

/// `d991_program_runtime_required_size`
#[no_mangle]
pub extern "C" fn d991_program_runtime_required_size(code_length: u32) -> usize {
    d991_program_runtime_required_size_config(
        code_length,
        D991_PROGRAM_DEFAULT_RAM_SIZE,
        D991_PROGRAM_DEFAULT_STACK_WORDS as u32,
        D991_PROGRAM_DEFAULT_CALL_DEPTH as u32,
    )
}

/// `d991_program_runtime_required_size_config`
#[no_mangle]
pub extern "C" fn d991_program_runtime_required_size_config(
    code_length: u32,
    ram_size: u32,
    stack_words: u32,
    call_depth: u32,
) -> usize {
    let mut required = aligned_vm_size();
    let parts = [
        align_size(stack_words as usize * core::mem::size_of::<i32>()),
        align_size(call_depth as usize * core::mem::size_of::<u32>()),
        align_size(ram_size as usize),
        align_size(code_length as usize),
    ];
    if code_length == 0 || ram_size == 0 || stack_words == 0 || call_depth == 0 {
        return 0;
    }
    for part in parts {
        if part == 0 {
            return 0;
        }
        if part > usize::MAX - required {
            return 0;
        }
        required += part;
    }
    required
}

/// `d991_program_runtime_required_streamed_size_config`
#[no_mangle]
pub extern "C" fn d991_program_runtime_required_streamed_size_config(
    ram_size: u32,
    stack_words: u32,
    call_depth: u32,
) -> usize {
    let mut required = aligned_vm_size();
    let parts = [
        align_size(stack_words as usize * core::mem::size_of::<i32>()),
        align_size(call_depth as usize * core::mem::size_of::<u32>()),
        align_size(ram_size as usize),
    ];
    if ram_size == 0 || stack_words == 0 || call_depth == 0 {
        return 0;
    }
    for part in parts {
        if part == 0 {
            return 0;
        }
        if part > usize::MAX - required {
            return 0;
        }
        required += part;
    }
    required
}

/// `d991_program_runtime_create`
#[no_mangle]
pub unsafe extern "C" fn d991_program_runtime_create(
    runtime: *mut D991ProgramRuntime,
    allocator: *const D991RuntimeAllocator,
) -> bool {
    if runtime.is_null() || allocator.is_null() {
        return false;
    }
    let allocator = &*allocator;
    if allocator.allocate.is_none() || allocator.release.is_none() {
        return false;
    }
    ptr::write_bytes(runtime as *mut u8, 0, core::mem::size_of::<D991ProgramRuntime>());
    (*runtime).allocator = *allocator;
    true
}

/// `d991_program_runtime_acquire`
#[no_mangle]
pub unsafe extern "C" fn d991_program_runtime_acquire(
    runtime: *mut D991ProgramRuntime,
    code_length: u32,
) -> bool {
    d991_program_runtime_acquire_config(
        runtime,
        code_length,
        D991_PROGRAM_DEFAULT_RAM_SIZE,
        D991_PROGRAM_DEFAULT_STACK_WORDS as u32,
        D991_PROGRAM_DEFAULT_CALL_DEPTH as u32,
    )
}

/// `d991_program_runtime_acquire_config`
#[no_mangle]
pub unsafe extern "C" fn d991_program_runtime_acquire_config(
    runtime: *mut D991ProgramRuntime,
    code_length: u32,
    ram_size: u32,
    stack_words: u32,
    call_depth: u32,
) -> bool {
    if runtime.is_null() || code_length == 0 || !(*runtime).allocation.is_null() {
        return false;
    }
    let required = d991_program_runtime_required_size_config(
        code_length,
        ram_size,
        stack_words,
        call_depth,
    );
    if required == 0 {
        return false;
    }
    let runtime = &mut *runtime;
    let Some(allocate) = runtime.allocator.allocate else {
        return false;
    };
    let allocation = allocate(runtime.allocator.context, required);
    if allocation.is_null() {
        return false;
    }
    ptr::write_bytes(allocation as *mut u8, 0, required);
    runtime.allocation = allocation;
    runtime.allocation_size = required;
    runtime.vm = allocation as *mut D991ProgramVm;
    let mut offset = aligned_vm_size();
    let base = allocation as *mut u8;
    (*runtime.vm).stack = base.add(offset) as *mut i32;
    (*runtime.vm).stack_capacity = stack_words;
    offset += align_size(stack_words as usize * core::mem::size_of::<i32>());
    (*runtime.vm).calls = base.add(offset) as *mut u32;
    (*runtime.vm).call_capacity = call_depth;
    offset += align_size(call_depth as usize * core::mem::size_of::<u32>());
    (*runtime.vm).ram = base.add(offset);
    (*runtime.vm).ram_size = ram_size;
    offset += align_size(ram_size as usize);
    runtime.code = base.add(offset);
    runtime.code_length = code_length;
    true
}

/// `d991_program_runtime_acquire_streamed_config`
#[no_mangle]
pub unsafe extern "C" fn d991_program_runtime_acquire_streamed_config(
    runtime: *mut D991ProgramRuntime,
    code_length: u32,
    ram_size: u32,
    stack_words: u32,
    call_depth: u32,
) -> bool {
    if runtime.is_null() || code_length == 0 || !(*runtime).allocation.is_null() {
        return false;
    }
    let required =
        d991_program_runtime_required_streamed_size_config(ram_size, stack_words, call_depth);
    if required == 0 {
        return false;
    }
    let runtime = &mut *runtime;
    let Some(allocate) = runtime.allocator.allocate else {
        return false;
    };
    let allocation = allocate(runtime.allocator.context, required);
    if allocation.is_null() {
        return false;
    }
    ptr::write_bytes(allocation as *mut u8, 0, required);
    runtime.allocation = allocation;
    runtime.allocation_size = required;
    runtime.vm = allocation as *mut D991ProgramVm;
    let mut offset = aligned_vm_size();
    let base = allocation as *mut u8;
    (*runtime.vm).stack = base.add(offset) as *mut i32;
    (*runtime.vm).stack_capacity = stack_words;
    offset += align_size(stack_words as usize * core::mem::size_of::<i32>());
    (*runtime.vm).calls = base.add(offset) as *mut u32;
    (*runtime.vm).call_capacity = call_depth;
    offset += align_size(call_depth as usize * core::mem::size_of::<u32>());
    (*runtime.vm).ram = base.add(offset);
    (*runtime.vm).ram_size = ram_size;
    runtime.code = ptr::null_mut();
    runtime.code_length = code_length;
    true
}

/// `d991_program_runtime_bind_streamed_config`
#[no_mangle]
pub unsafe extern "C" fn d991_program_runtime_bind_streamed_config(
    runtime: *mut D991ProgramRuntime,
    vm: *mut D991ProgramVm,
    stack: *mut i32,
    stack_capacity: u32,
    calls: *mut u32,
    call_capacity: u32,
    ram: *mut u8,
    ram_capacity: u32,
    code_length: u32,
    ram_size: u32,
    stack_words: u32,
    call_depth: u32,
) -> bool {
    if runtime.is_null()
        || vm.is_null()
        || stack.is_null()
        || calls.is_null()
        || ram.is_null()
        || code_length == 0
        || !(*runtime).allocation.is_null()
        || ram_size == 0
        || ram_size > ram_capacity
        || stack_words == 0
        || stack_words > stack_capacity
        || call_depth == 0
        || call_depth > call_capacity
    {
        return false;
    }
    ptr::write_bytes(vm as *mut u8, 0, core::mem::size_of::<D991ProgramVm>());
    ptr::write_bytes(stack as *mut u8, 0, stack_words as usize * core::mem::size_of::<i32>());
    ptr::write_bytes(calls as *mut u8, 0, call_depth as usize * core::mem::size_of::<u32>());
    ptr::write_bytes(ram, 0, ram_size as usize);
    let runtime = &mut *runtime;
    runtime.allocation = vm as *mut c_void;
    runtime.allocation_size = 0;
    runtime.vm = vm;
    (*vm).stack = stack;
    (*vm).stack_capacity = stack_words;
    (*vm).calls = calls;
    (*vm).call_capacity = call_depth;
    (*vm).ram = ram;
    (*vm).ram_size = ram_size;
    runtime.code = ptr::null_mut();
    runtime.code_length = code_length;
    runtime.static_binding = true;
    runtime.static_ram = ram;
    runtime.static_ram_size = ram_size;
    true
}

/// `d991_program_runtime_release`
#[no_mangle]
pub unsafe extern "C" fn d991_program_runtime_release(runtime: *mut D991ProgramRuntime) {
    if runtime.is_null() || (*runtime).allocation.is_null() {
        return;
    }
    let runtime = &mut *runtime;
    if runtime.static_binding {
        if !runtime.vm.is_null() {
            crate::vm::reset(runtime.vm);
        }
        if !runtime.static_ram.is_null() {
            ptr::write_bytes(runtime.static_ram, 0, runtime.static_ram_size as usize);
        }
    } else {
        let allocation = runtime.allocation;
        let allocation_size = runtime.allocation_size;
        if !runtime.vm.is_null() {
            crate::vm::reset(runtime.vm);
        }
        ptr::write_bytes(allocation as *mut u8, 0, allocation_size);
        if let Some(release) = runtime.allocator.release {
            release(runtime.allocator.context, allocation, allocation_size);
        }
    }
    runtime.allocation = ptr::null_mut();
    runtime.allocation_size = 0;
    runtime.vm = ptr::null_mut();
    runtime.code = ptr::null_mut();
    runtime.code_length = 0;
    runtime.static_binding = false;
    runtime.static_ram = ptr::null_mut();
    runtime.static_ram_size = 0;
}

/// `d991_program_runtime_read`(也作为包读取回调传入)
#[no_mangle]
pub unsafe extern "C" fn d991_program_runtime_read(
    context: *mut c_void,
    offset: u32,
    data: *mut u8,
    length: usize,
) -> bool {
    let runtime = context as *const D991ProgramRuntime;
    if runtime.is_null()
        || (*runtime).allocation.is_null()
        || (*runtime).code.is_null()
        || data.is_null()
        || offset > (*runtime).code_length
        || length > ((*runtime).code_length - offset) as usize
    {
        return false;
    }
    ptr::copy_nonoverlapping((*runtime).code.add(offset as usize), data, length);
    true
}

/// `d991_program_runtime_active`
#[no_mangle]
pub unsafe extern "C" fn d991_program_runtime_active(runtime: *const D991ProgramRuntime) -> bool {
    !runtime.is_null() && !(*runtime).allocation.is_null()
}
