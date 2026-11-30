//! d991 内存池与 native 扩展运行时。
//!
//! 本 crate 原先也是 `d991_program_{package,vm,runtime,registry}.c` 与
//! `d991_vm_services.c` 的 Rust 移植(扩展程序字节码 VM)。2026-11 固件
//! 删除 TF 卡后不再有扩展程序包来源,VM 层连同其 C 头文件一起删除;
//! 保留的部分是固件真正链接的:
//!
//! * `memory_pool`(内部 SRAM + PSRAM 两级页分配器),
//! * `native_package`(D991NAT1 native 扩展包解析/重定位),
//! * `native_runtime`(native 镜像装载与生命周期),
//! * `types`(与 C 枚举宽度一致的 `c_enum!` 宏)。
#![cfg_attr(not(test), no_std)]

// c_enum! 定义在 types,#[macro_use] 使其对后续模块可见。
#[macro_use]
pub mod types;

pub mod memory_pool;
pub mod native_package;
pub mod native_runtime;

pub use memory_pool::*;

pub use d991_engine;