//! 共享 C 枚举镜像宏。
//!
//! 历史上这个模块是 `d991_program_package.h` / `d991_program_vm.h` /
//! `d991_program_runtime.h` 的 `#[repr(C)]` 镜像;TF 扩展程序层删除后
//! (2026-11,固件不再有 TF 卡与扩展程序包),只剩枚举宽度规则需要共享:
//! ARM 固件打包为 1 字节枚举,主机构建为 4 字节,与 C 侧 `-fshort-enums`
//! 保持一致。

/// 定义与 C 枚举宽度一致的 Rust 枚举。
///
/// * `target_arch = "arm"`: `repr(u8)`(`arm-none-eabi-gcc -fshort-enums`)。
/// * 其他宿主: `repr(i32)`(mingw / MSVC 默认枚举宽度)。
macro_rules! c_enum {
    ($(#[$meta:meta])* $name:ident { $($variant:ident $(= $value:expr)?),* $(,)? }) => {
        $(#[$meta])*
        #[cfg_attr(target_arch = "arm", repr(u8))]
        #[cfg_attr(not(target_arch = "arm"), repr(i32))]
        #[derive(Clone, Copy, PartialEq, Eq, Debug)]
        pub enum $name { $($variant $(= $value)?),* }
    };
}