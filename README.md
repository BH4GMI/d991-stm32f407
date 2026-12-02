# D991 STM32 图形科学计算器

D991 STM32 是一台基于得力 D991 改造的图形科学计算器。它复用得力 D991 的外壳、屏幕和键盘，搭配自制的 STM32F407VGTX 主板。固件参考 Casio fx-991CN CW 的公式输入、菜单和计算流程，自行实现科学计算，并加入控制工程分步解题和绘图。

本文用 **D991 STM32** 指本项目，用 **fx-991 原机** 指 Casio 成品。功能对照以 **fx-991CN CW 第一代**为准。fx-991 系列的其他代际和地区型号可能有不同的应用配置。 [Casio 官方应用清单](https://support.casio.com/global/cn/calc/manual/fx-991CNCW_999CNCW_cn/calculator_apps_and_menus/calculator_apps.html)

## 与 fx-991 原机的区别

| 方面 | fx-991CN CW 原机 | D991 STM32 |
| --- | --- | --- |
| 硬件与固件 | Casio 的成品计算器及其原厂固件 | 自制 F407 主板与本仓库固件。LCD 显存为 192×64，其中一行用于状态图标，键盘为 9×6 矩阵 |
| 日常计算 | 通过 ClassWiz HOME 选择科学计算应用 | 实现同类十个应用，菜单排序、快捷键和页面交互以本项目为准 |
| 控制工程 | 官方应用清单以科学计算、统计和代数工具为主 | 内置独立的控制工程应用，可读分步解答，也可直接查看阶跃响应、Bode 和 Nyquist 图 |
| 开发与验证 | 规格与操作以原机说明书为准 | 计算和排版核心以 Rust 实现，支持 CTest、QEMU 按键回归、LCD 帧导出和 SWD 调试 |

借鉴的重点是自然公式输入和应用操作。数值边界、舍入、显示和按键流程的对齐程度按条目记录，完整的原机兼容性仍未验证。 [CW 功能对照与验收状态](docs/ui/FX991CW_FUNCTIONS.md) · [主板硬件](docs/hardware/D991_HARDWARE_MANUAL.md)

## 主板预览

下图来自 2026-08-16 的 D991 PCB 制板数据。U3 是必装的 1.5 V LCD 稳压器。板载 U4 提供 3.3 V，使用外部 3.3 V 电源时可省略。型号、封装和装配要求见器件表。 [Gerber 与钻孔文件](docs/hardware/pcb-2026-08-16/README.md) · [器件表](docs/hardware/pcb-2026-08-16/COMPONENTS.md)

| 正面 · 按键裸露焊盘 | 背面 · 元件位置 |
| --- | --- |
| ![D991 PCB 正面](docs/hardware/pcb-2026-08-16/pcb-top.png) | ![D991 PCB 背面及位号](docs/hardware/pcb-2026-08-16/pcb-bottom.png) |

## 模拟器画面

| HOME 应用菜单 | 复杂公式渲染 |
| --- | --- |
| ![D991 HOME 应用菜单](docs/images/d991-home.png) | ![复合分式的分子含根式与幂，分母含嵌套分式，精确结果为 56/5](docs/images/d991-calculation.png) |

| 控制工程首页 | Q10 Bode 幅值图 |
| --- | --- |
| ![D991 控制工程首页](docs/images/d991-control-menu.png) | ![Q10 幅值图，纵轴为 dB，横轴为 rad/s](docs/images/d991-control-bode.png) |

图片由 Windows 模拟器运行 QEMU 固件并绘制 LCD 状态图标。逐键操作见[完整使用手册](docs/USER_GUIDE.md)，频响示例见[从题目到图形](docs/USER_GUIDE.md#从题目到图形)。

## 实际使用

- **科学计算** — HOME 中的 `1`–`9` 和 `A` 依次进入计算、复数、基数、矩阵、向量、统计、函数数表、方程与函数、不等式、比例。
- **控制工程** — 按 `ALPHA → SHIFT → =` 打开。可查拉氏变换与二阶指标，计算稳态误差、用劳斯判据求稳定范围，或从传递函数绘制频响。解答展示模型、公式、参数代入和结论。 [课程覆盖](docs/control/CONTROL_ENGINEERING.md) · [解题手册](docs/control/CONTROL_ENGINEERING_WORKED_SOLUTIONS.md)
- **桌面体验** — Windows QEMU 模拟器运行同一套固件主循环，支持键盘操作、批量按键和像素帧导出。 [下载固件与 Windows 模拟器](https://github.com/BH4GMI/d991-stm32f407/releases/latest) · [模拟器用法](pc_simulator/README.md)

## 构建与验证

Windows 下需要 CMake、Ninja、MinGW、Arm GNU 工具链、Python 和 Rust 1.94 或更新版本。在仓库根目录执行以下命令。

```powershell
rustup target add thumbv7em-none-eabihf
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 preflight
```

预检运行主机和 Rust 回归，构建 F407 固件并检查 SRAM 预算与 Flash 保留区。产物位于 `keil_project/gcc_ninja_windows/`，包括 `D991_F407.elf`、`.hex` 和 `.bin`。连接 CMSIS-DAP 探针后，可用同一脚本的 `build-flash` 命令执行预检、烧录和复位。 [固件构建与调试](keil_project/README.md)

[文档索引](docs/DOCUMENTATION.md) 汇总主板接线、固件架构、界面、验收及实机记录。项目代码采用 [MIT 许可证](LICENSE)，随附组件适用各自的许可。 [第三方说明](docs/THIRD_PARTY_NOTICES.md)
