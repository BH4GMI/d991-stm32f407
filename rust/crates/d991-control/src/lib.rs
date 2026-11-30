//! d991-control:控制工程算法库(control_lib)的可移植 Rust 实现。
//!
//! 行为基线是 `driver/control_native/include/control_lib.h`(C 头文件是唯一
//! ABI 契约)与 152 例独立基线套件(`driver/tests/control_baselines.h`,
//! 1e-6 相对容差)。全部数值语义从 C 实现逐行直译,浮点函数经 `extern "C"`
//! 调用与 C 相同的平台 libc/libm(主机 mingw / 固件 newlib),保证逐位一致。
//!
//! 分层:`types`(C ABI 镜像结构 + 容量常量)、`cmath`(extern "C" 数学绑定)、
//! `core`(复数/多项式/二分/秩 + %.6g 格式化)、`routh`/`time_domain`/`steady`/
//! `root_locus`/`margin`/`mason`/`state_space`(六大题型的算法实现)。
//!
//! Mason 枚举容量在 `embedded-trim` feature 下裁剪,与固件构建对
//! control_native*.c 传入的 CLIB_MAX_* 宏一致;主机测试使用默认容量。
#![no_std]

pub mod cmath;
pub mod analysis;
pub mod core;
pub mod course;
pub mod margin;
pub mod mason;
pub mod root_locus;
pub mod routh;
pub mod state_space;
pub mod steady;
pub mod time_domain;
pub mod types;

pub use types::*;

#[cfg(test)]
mod performance_tests;

#[cfg(test)]
mod optimization_tests;
