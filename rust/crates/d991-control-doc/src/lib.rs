//! 控制工程解答编排：无堆文档槽位与数学推导，数值运算复用 d991-control。
//! 与数值内核分 crate，使文案单独按体积优化，不改变算法优化设置。
#![no_std]

pub use d991_control::{analysis, cmath, core, margin, mason, root_locus, routh,
    state_space, steady, time_domain, types};

pub mod doc_sink;
pub mod doc_routh;
pub mod doc_routh_array;
pub mod doc_time;
pub mod doc_steady;
pub mod doc_root;
pub mod doc_margin;
pub mod doc_mason;
pub mod doc_state;
pub mod doc_course;
pub mod course_guide;
pub mod quick_reference;
pub mod course_figures;
pub mod course_frequency_doc;
pub use d991_control::course;

#[cfg(test)]
mod doc_tests;
