# D991 STM32F407 固件

正式目标为 `D991_F407`，使用 GNU Arm、CMake 和 Ninja 构建，并链接 Rust 的 `libd991_ffi.a`。`keil_project/` 是固件源码的现有路径。正式固件和三个 LCD 诊断目标均通过下述 GNU Arm 流程构建。在仓库根目录执行以下命令。

```powershell
rustup target add thumbv7em-none-eabihf
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 build
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 preflight
```

ELF、HEX、BIN 和链接映射位于 `keil_project/gcc_ninja_windows/`。向量表位于扇区 0，状态日志占用扇区 1/2（`0x08004000–0x0800BFFF`），固件代码自扇区 3 开始。烧录使用预检校验过的 ELF。

## 探针与读屏

| 命令参数 | 用途 |
| --- | --- |
| `probe` | 检查 CMSIS-DAP USB 应答 |
| `build-flash` | 预检、烧录并验证复位 |
| `flash` | 烧录已有 ELF 并验证复位 |
| `watch-flash` | 预检后监听探针，每次连接触发一次烧录 |
| `reset` | 复位并继续运行 |
| `screen -Open` | 读取 LCD 帧和诊断状态并打开 BMP |
| `live-screen -Scale 4` | 在 PC 上实时显示目标板帧缓冲 |

在仓库根目录用 `powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1` 加上表中参数执行。硬件操作需要 CMSIS-DAP 和 pyOCD。多探针用 `-Uid` 选择。读取需要与板上镜像匹配的 ELF，读屏结束优先恢复内核运行并保留当前页面。实机记录见 [维护交接](../docs/DOCUMENTATION.md#验证与实机记录)。

## 板级接口与 LCD 测试

| 接口 | 引脚 |
| --- | --- |
| LCD 数据 | PD0–PD7 |
| LCD 控制（CS、RD、WR、RS、RESET） | PE0–PE4 |
| LCD 数据方向、数据使能、控制使能 | PE5–PE7 |
| 键盘行 | PB0、PB1、PB2、PB5–PB10 |
| 键盘列 | PC0–PC5，启用内部上拉 |

LCD 使用 1.5 V 电源域，数据线和控制线需经过电平转换。板级细节见 [硬件手册](../docs/hardware/D991_HARDWARE_MANUAL.md) 和 [LCD 电路](../docs/hardware/LCD_PERIPHERAL_CIRCUIT.md)。

```powershell
$toolchain = (Resolve-Path keil_project/arm-none-eabi-toolchain.cmake).Path
cmake -S keil_project -B keil_project/gcc_lcd_test -G Ninja `
  "-DCMAKE_TOOLCHAIN_FILE=$toolchain" "-DCMAKE_BUILD_TYPE=Release"
cmake --build keil_project/gcc_lcd_test --target D991_LCD_TEST D991_LCD_IO_TOGGLE D991_CONTRAST_TEST --parallel
```

三个测试镜像分别用于屏幕图样、接口翻转和对比度检查。测试镜像使用独立链接配置。完整计算器使用 `D991_F407` 及其状态保留区检查。

## 历史资料

旧版 Keil uVision 工程、工程选项、分散加载文件和配套脚本已移入[本地归档](../docs/DOCUMENTATION.md#本地归档)。旧版 FreeRTOS、TF、EEPROM 和外置程序包的调试记录见 [烧录记录](PROGRAM_RECORD.md)。
