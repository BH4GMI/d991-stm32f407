//! D991 memory pool and ROM application runtime.
#![cfg_attr(not(test), no_std)]

// c_enum! 定义在 types,#[macro_use] 使其对后续模块可见。
#[macro_use]
pub mod types;

pub mod memory_pool;
pub mod native_runtime;

pub use memory_pool::*;

pub use d991_engine;