//! calculator_engine.c 的 Rust 移植。
//!
//! 分层:`types`(C ABI 镜像结构)、`cmath`(extern "C" 数学绑定)、
//! `parser`(递归下降求值)、`algebra`(求解/方程/Base-N/多项式)、
//! `linalg`(矩阵/向量/统计)、`format`(FX-991 格式化)、`api`
//! (`#[no_mangle]` C ABI 导出)。
#![cfg_attr(not(test), no_std)]

pub mod algebra;
pub mod catalog;
pub mod cw_compat;
pub mod decimal;
pub mod decimal_matrix;
pub mod matrix_expression;
pub mod matrix_bank;
pub mod api;
pub mod cmath;
pub mod format;
pub mod exact;
pub mod linalg;
pub mod parser;
pub mod types;

pub use types::*;
