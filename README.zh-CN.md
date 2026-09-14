[English](README.md) | **中文**

# D991

D991 是一台自制图形计算器的固件，硬件基于 STM32F407VGTX。它通过 8080 并行总线驱动
192x64 单色 LCD，读取 9x6 矩阵键盘，把状态与用户程序存放在 FAT32 microSD 卡上，并在
一个小型字节码虚拟机中运行扩展程序。计算引擎覆盖科学计算器的十个内置应用，另附带
doom-nano 移植作为内置游戏。

D991 是独立实现，不是任何计算器厂商或开源固件项目的分支，也不隶属它们。第三方组件
均为原样复用，见[第三方组件](#第三方组件)。

## 硬件

| 项目 | 规格 |
|---|---|
| MCU | STM32F407VGT6，Cortex-M4F，1 MiB Flash，128 KiB SRAM，64 KiB CCM |
| 显示 | 192x64 单色 LCD，兼容 IST3020 控制器，8080 并行总线 |
| 键盘 | 9x6 矩阵，列线使用内部上拉输入 |
| 存储 | microSD，走 SPI2，FAT32 |
| 已布线未装配 | GT21L16S2W 字库芯片、GC433-TC038 无线模块 |
| 调试器 | 任意 CMSIS-DAP（SWD）；只接一个时工具会自动选择 |

系统时钟默认 100 MHz，可在 48 MHz 至 168 MHz 之间配置。本板在 168 MHz 下不稳定、会
偶发取指故障，因此默认 100 MHz，已验证的最高档位是 160 MHz。

## 功能

- 十个内置应用：计算、复数、基数、矩阵、向量、统计、表格、方程/函数、不等式、比例。
- ClassWiz 风格公式编辑器：分数、幂、根号、积分模板，光标随结构层级自适应，支持就地编辑。
- 从 microSD 卡加载扩展程序，运行在受控字节码虚拟机中，内存、指令数与系统调用均有上限。
- 可从 `VID0` 程序包播放视频，由固件原生按 1-bit RLE 解码帧。
- 内置 DOOM（doom-nano 移植），差分刷新，最高 60 FPS。
- 中文由内置 12x12 子集渲染，可选用卡上字库。

## 仓库结构

```
driver/         可移植 C 核心（引擎、存储、虚拟机、界面）、板级 HAL 适配与主机测试
keil_project/   固件构建（GCC + Ninja）、引脚表、CubeF4 头文件与 HAL 源
rust/           可移植核心的 Rust 实现，导出为 C ABI 静态库
tools/          构建、烧录、诊断、字体与视频工具
third_party/    上游依赖，原样保留
datasheets/     板级设计所用的器件数据手册
assets/         固件使用的字体与图标资源
docs/           产品文档与图片
pc_simulator/   落后的 QEMU 参考工程，限制见下文
```

## 构建

依赖：

- 固件需要 `arm-none-eabi-gcc`，以及 CMake 3.20 或更高版本和 Ninja。
- 可移植核心需要 Rust 1.94 或更高版本，并安装 `thumbv7em-none-eabihf` target。
- 主机测试需要一个 C 工具链（GCC 或 MSVC）。

可移植核心由 Rust 编译为 `libd991_ffi.a`，同时链入固件与主机测试。CMake 会自动调用
`cargo`，无需手工执行 Rust 步骤。`driver/` 下的 C 头文件是两侧唯一的 ABI 契约。

```powershell
# 构建并运行主机回归，不接触硬件
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 test

# 主机测试 + 当前固件构建，烧录前的门禁
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 preflight

# 只构建固件
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 build
```

## 烧录与调试

```powershell
# 完整预检后烧录，并复位进入新镜像
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 build-flash

# 通过 SWD 读取帧缓冲与诊断信息；加 -Open 自动显示图像
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 screen -Open

# 只复位并继续运行，不改动 Flash
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 reset
```

`flash` 只写入应用镜像，从不触碰 bootloader。连接多个调试器时用 `-Uid <PROBE_UID>`
指定；只接一个时工具会自动选择。

## microSD 卡目录

```
/D991/FONTS/      可选的矢量字库文件（*.vwf）
/D991/PROGRAMS/   扩展程序包（*.BIN）
/Program/Fonts/   旧版字库路径，仍兼容读取
/Data/            保存的计算器状态
```

卡为 FAT32 格式。开机时按住 `SHIFT` 才会扫描卡上的扩展程序；普通开机只显示内置菜单。

## 按键

- 菜单 `1`-`9`、`A` 选择内置应用；扩展程序从 `B` 开始。
- 方向键按住 800 ms 后开始重复，先 180 ms 一次，随后加速到 45 ms。
- `SHIFT` 后按菜单键进入设置；开机按住 `SHIFT` 启用 microSD 扫描。
- 视频播放：方向键分别后退、加速、减速；`=` 暂停；菜单键或 `AC` 退出。
- DOOM：`4`/`6` 转向，`8` 前进，`5` 后退，`=` 开火，菜单键退出。

## 文档

- [docs/PROJECT_STRUCTURE.md](docs/PROJECT_STRUCTURE.md) —— 仓库各部分职责
- [D991_HARDWARE_MANUAL.md](D991_HARDWARE_MANUAL.md) —— 主板级硬件参考
- [SCHEMATIC_QUICK_CONNECTION.md](SCHEMATIC_QUICK_CONNECTION.md) —— 连接与网络名参考
- [D991_PROGRAM_VM.md](D991_PROGRAM_VM.md) —— 扩展包格式与虚拟机
- [TF_PROGRAM_ARCHITECTURE.md](TF_PROGRAM_ARCHITECTURE.md) —— 卡目录与程序加载
- [CALCULATOR_ENGINE.md](CALCULATOR_ENGINE.md) —— 计算引擎
- [CALCULATOR_STORAGE.md](CALCULATOR_STORAGE.md) —— 持久化状态与存储格式
- [UI_IMPLEMENTATION.md](UI_IMPLEMENTATION.md) —— 界面结构与布局规则
- [KEYPAD_LAYOUT.md](KEYPAD_LAYOUT.md) —— 键盘矩阵坐标与符号
- [DYNAMIC_FREQUENCY.md](DYNAMIC_FREQUENCY.md) —— 时钟配置
- [DOOM_NANO.md](DOOM_NANO.md) —— 内置游戏

## 限制

- 本板在 168 MHz 下不稳定并会偶发故障；已验证的最高时钟是 160 MHz，默认 100 MHz。
  在 168 MHz 运行要求 `VDD >= 2.7 V`。
- GT21L16S2W 字库芯片与 GC433-TC038 无线模块已在板上布线，但固件不初始化它们。
- `pc_simulator/` 是落后的 QEMU 参考工程，未同步 STM32F407 正式固件。它不作为验证
  目标，也不能证明实机行为。
- STM32CubeF4 的源码分散在 `keil_project/Drivers`（CMSIS 头、启动文件与 HAL 头）与
  `keil_project/_cube_f4`（实际参与编译的 HAL 驱动源），FatFs 位于
  `third_party/stm32cube_f4`。该布局是历史遗留。
- CCM 与主 SRAM 已接近占满。增大某个任务的栈必须等量缩减其他栈。

## 第三方组件

| 组件 | 许可证 | 位置 |
|---|---|---|
| FreeRTOS-Kernel | MIT | `third_party/FreeRTOS-Kernel` |
| STM32CubeF4（CMSIS、HAL） | BSD-3-Clause | `keil_project/Drivers`、`keil_project/_cube_f4` |
| FatFs | BSD 风格（ChaN） | `third_party/stm32cube_f4` |
| doom-nano | MIT 风格 | `driver/doom_nano` |
| 字体（Zpix、Fusion Pixel 12px、VonwaonBitmap-12px、Cubic 11） | OFL / MIT | `third_party/fonts` |
| GT21L16S2W 供应商库 | 见该组件 README | `third_party/genitop` |

各组件旁均保留其许可文本。详见
[docs/THIRD_PARTY_NOTICES.md](docs/THIRD_PARTY_NOTICES.md)。

## 参与贡献

见 [CONTRIBUTING.md](CONTRIBUTING.md)。

## 许可证

MIT，见 [LICENSE](LICENSE)。
