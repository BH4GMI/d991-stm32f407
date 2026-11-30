# D991 STM32

D991 是一台基于 STM32F407VGTX 的图形计算器，配备 192×64 单色 LCD 和 9×6 矩阵键盘。固件使用 1 kHz SysTick 处理按键，Rust 主循环负责计算、界面与存储。计算状态写入内部 Flash 双槽日志，字体和控制工程应用随固件内置。

## 功能

- HOME 提供计算、复数、基数、矩阵、向量、统计、数表、方程与函数、不等式、比例十个应用。快捷键依次为 `1`–`9` 和 `A`。
- `ALPHA → SHIFT → =` 打开控制工程。应用提供公式速查、课件题、分步解答及阶跃响应、根轨迹、Bode 和 Nyquist 等图形。详见 [控制工程](docs/control/CONTROL_ENGINEERING.md) 和 [通用解题手册](docs/control/CONTROL_ENGINEERING_WORKED_SOLUTIONS.md)。
- `AC` 关闭浮层、清除输入或返回上一级。`SHIFT + AC` 保存状态并关机，`ON` 通过硬件复位启动。

## Windows 构建与验证

准备 CMake、Ninja、MinGW（主机测试）、Arm GNU 工具链、Python 和 Rust 1.94 或更新版本。在仓库根目录执行以下命令。

```powershell
rustup target add thumbv7em-none-eabihf
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 preflight
```

预检运行主机 CTest、Rust 单元测试和功能追踪检查，构建 F407 固件并核对 SRAM 预算与 Flash 保留区。固件产物为 `keil_project/gcc_ninja_windows/D991_F407.{elf,hex,bin}`。

连接目标板及 CMSIS-DAP 探针后，可用 `tools/d991.ps1 build-flash` 预检、烧录并复位。单独构建用 `build`，USB 探针检查用 `probe`。烧录、读屏及复位命令见 [固件构建与调试](keil_project/README.md)。

## 模拟器与文档

- [QEMU 模拟器](pc_simulator/README.md) 说明如何启动 Windows 键盘外壳、使用批量 CLI 和运行整机回归。
- [文档索引](docs/DOCUMENTATION.md) 按固件、硬件、界面和控制工程分类，并汇总验证与实机记录。
