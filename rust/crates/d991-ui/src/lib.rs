//! d991_basic_ime.c / d991_system_keys.c / d991_input_queue.c 的 Rust 移植
//! (输入/UI 域的小型纯逻辑模块,与 d991-vm 程序域无关,故独立成 crate)。
//!
//! `c_enum!` 宏与 d991-vm/src/types.rs 相同:arm-none-eabi-gcc 把枚举打包为
//! 最小宽度(repr(u8)),主机 mingw 为 int(repr(i32)),按 target_arch 选择。
#![cfg_attr(not(test), no_std)]

macro_rules! c_enum {
    ($(#[$meta:meta])* $name:ident { $($variant:ident $(= $value:expr)?),* $(,)? }) => {
        $(#[$meta])*
        #[cfg_attr(target_arch = "arm", repr(u8))]
        #[cfg_attr(not(target_arch = "arm"), repr(i32))]
        #[derive(Clone, Copy, PartialEq, Eq, Debug)]
        pub enum $name { $($variant $(= $value)?),* }
    };
}
// (宏经文本作用域对 crate 内各模块可见,无需 use 再导出。)

pub mod basic_ime;
pub mod input_queue;
pub mod keypad;
pub mod system_keys;
pub mod cell_geometry;
pub mod lcd_diff;
pub mod plot_nav;
pub mod ink_layout;
pub mod table_geometry;
pub mod power_policy;

pub use basic_ime::*;
pub use input_queue::*;
pub use keypad::*;
pub use system_keys::*;
