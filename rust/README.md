# D991 Rust 可移植核心

本目录是 D991 固件可移植层的 Rust 实现，产出单一 C ABI 静态库
`libd991_ffi.a`，同时供两条构建链接：

- **固件**：`keil_project/CMakeLists.txt` 调 `cargo build --target
  thumbv7em-none-eabihf --release`，链入 `D991_F407.elf`。
- **主机测试**：`driver/tests/CMakeLists.txt` 调 `cargo build --release`
  （默认 x86_64-pc-windows-gnu），链入各 CTest 可执行文件。

不需要手工进入本目录构建——`tools/d991.ps1` 的 `test`/`build`/`preflight`
都会经 CMake 自动触发 cargo。

## Crate 结构

| Crate | 替换的 C 文件 | 内容 |
|---|---|---|
| `d991-engine` | `driver/calculator_engine.c` | 递归下降求值、复数/矩阵/向量/统计、方程求解/积分/导数、Durand–Kerner 求根、回归、Base-N、FX-991 格式化 |
| `d991-storage` | `driver/calculator_storage.c` | 双槽 CRC 计算器数据区 + KV 日志区（backend/allocator 经 C 函数指针注入） |
| `d991-vm` | `driver/d991_program_{package,vm,runtime}.c`、`d991_vm_services.c`、`d991_program_registry.c`、`d991_memory_pool.c`、`d991_native_package.c`、`d991_native_runtime.c` | 包头校验、字节码解释器、执行池绑定、MATH/STRING/BIGINT 系统调用、扩展程序注册表、内部池+PSRAM 两级页分配器（PSRAM 本体仍为 C 实现，经 `extern "C"` 链接）、native 扩展包（D991NAT1）头部/重定位解析与镜像生命周期 |
| `d991-ui` | `driver/d991_basic_ime.c`、`d991_system_keys.c`、`d991_input_queue.c` | 多击字母输入法状态机、系统键过滤器（SHIFT 锁存/吞键）、SPSC 无锁输入环形队列 |
| `d991-ffi` | —（聚合） | 打包上面三者为一个静态库；提供 panic 处理器与 ABI 布局探针 |

## 约定

- **C 头文件是唯一 ABI 契约**：Rust 侧 `#[repr(C)]` 结构与 `#[no_mangle]`
  函数逐字段/逐符号对应 `driver/*.h`，C 调用方零改动。
  `driver/tests/test_abi_layout.c` 用 C 侧 `sizeof/offsetof` 比对
  `d991_ffi_abi_probe()` 导出的常量，布局漂移会在主机测试即失败。
- **枚举宽度按平台匹配**：arm-none-eabi-gcc 把枚举打包为最小类型（1 字节），
  主机 mingw 为 int（4 字节）；`c_enum!` 宏按 `target_arch` 选择
  `repr(u8)/repr(i32)`。
- **浮点逐位一致**：libm 函数与 `snprintf("%.*f"/"%.*e")` 一律 `extern "C"`
  调用同平台 libc（固件 newlib-nano + `-u _printf_float`，主机 mingw），
  与被替换的 C 实现同源。
- **整数按 C 环绕语义**：release profile `overflow-checks = false`，显式
  环绕处用 `wrapping_*`。
- **no_std + panic=abort**：主机静态库在 unwind 平台无法脱离 std 链接，
  release 统一 `panic = "abort"`；固件端 panic 处理器不占 RAM（主 SRAM 与
  CCM 均满），停机表现为屏幕冻结，SWD halt 后 PC 可按 ELF 定位。
- **原 C 文件保留为参考实现**，不参与构建；改行为请改 Rust 并保持与
  C 测试（driver/tests）的黄金对拍绿色。

## 维护命令

```powershell
# 只跑 Rust 单测(不常用;主门禁仍是 d991.ps1 test/preflight)
set PATH=%USERPROFILE%\.cargo\bin;%PATH%
cargo test
```
