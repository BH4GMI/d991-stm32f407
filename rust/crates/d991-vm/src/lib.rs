//! d991_program_{package,vm,runtime,registry}.c、d991_vm_services.c、
//! d991_memory_pool.c、d991_native_package.c 与 d991_native_runtime.c 的
//! Rust 移植。
//!
//! `types`(C ABI 镜像)、`package`(VM 包头校验)、`vm`(字节码解释器)、
//! `runtime`(执行池绑定)、`services`(MATH/STRING/BIGINT 系统调用)、
//! `registry`(扩展程序注册表)、`memory_pool`(内部池+PSRAM 两级页分配器)、
//! `native_package`(D991NAT1 native 扩展包解析/重定位)、
//! `native_runtime`(native 镜像装载与生命周期)。
#![cfg_attr(not(test), no_std)]

// c_enum! 定义在 types,#[macro_use] 使其对后续模块(memory_pool 等)可见。
#[macro_use]
pub mod types;

pub mod memory_pool;
pub mod native_package;
pub mod native_runtime;
pub mod package;
pub mod registry;
pub mod runtime;
pub mod services;
pub mod vm;

pub use types::*;
pub use memory_pool::*;

pub use d991_engine;

#[cfg(test)]
mod abi_debug_tests {
    use crate::types::*;
    use core::mem::{offset_of, size_of};

    #[test]
    fn vm_layout_and_bind() {
        println!(
            "Rust vm size={} off_stack={} off_ram={} off_pc={} pkg_size={}",
            size_of::<D991ProgramVm>(),
            offset_of!(D991ProgramVm, stack),
            offset_of!(D991ProgramVm, ram),
            offset_of!(D991ProgramVm, pc),
            size_of::<D991ProgramPackage>(),
        );
        unsafe {
            let mut vm: D991ProgramVm = core::mem::zeroed();
            let mut stack = [0i32; 64];
            let mut calls = [0u32; 16];
            let mut ram = [0u8; 2048];
            assert!(crate::vm::d991_program_vm_bind_memory(
                &mut vm,
                stack.as_mut_ptr(),
                64,
                calls.as_mut_ptr(),
                16,
                ram.as_mut_ptr(),
                2048
            ));
            assert!(!vm.stack.is_null(), "stack is null after bind");
            assert_eq!(vm.stack_capacity, 64);
        }
    }
}
