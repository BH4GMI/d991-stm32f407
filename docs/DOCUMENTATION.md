# D991 文档索引

[项目首页](../README.md)提供构建命令和使用入口，[完整使用手册](USER_GUIDE.md)涵盖实机与模拟器按键、十个 HOME 应用、控制工程绘图和数据管理。

| 主题 | 文档 |
| --- | --- |
| 固件 | [求值引擎](firmware/CALCULATOR_ENGINE.md)、[状态存储](firmware/CALCULATOR_STORAGE.md)、[内存预算](firmware/D991_MEMORY_BUDGET.md)、[频率与休眠](firmware/DYNAMIC_FREQUENCY.md) |
| 硬件 | [主板与接线](hardware/D991_HARDWARE_MANUAL.md)、[矩阵键盘](hardware/KEYPAD_LAYOUT.md)、[LCD 驱动](hardware/SCREEN_D991_LCD.md)、[IST3020 手册](hardware/IST3020_MANUAL_NOTES.md)、[LCD 电路](hardware/LCD_PERIPHERAL_CIRCUIT.md)、[字库芯片](hardware/GT21L16S2W_HARDWARE_CONNECTION.md) |
| 界面 | [状态与交互](ui/UI_IMPLEMENTATION.md)、[文字、公式与绘图](ui/UI_RENDERING.md)、[CW 功能清单](ui/FX991CW_FUNCTIONS.md)、[页面映射](ui/FX991CW_PAGE_REGISTRY.md) |
| 控制工程 | [覆盖范围与维护](control/CONTROL_ENGINEERING.md)、[解题手册](control/CONTROL_ENGINEERING_WORKED_SOLUTIONS.md)、[课件题目](control/CONTROL_ENGINEERING_PPT_QUESTIONS.md)、[Rust 迁移与性能](control/CONTROL_ENGINEERING_RUST_PLAN.md) |
| 构建与调试 | [F407 固件](../keil_project/README.md)、[QEMU 模拟器](../pc_simulator/README.md)、[驱动和布局测试](../driver/README.md)、[Rust 工作区](../rust/README.md)、[第三方来源](VENDOR_SOURCES.md) |

## 验证与实机记录

### 2026-11-30 固件收尾验证

- 主机 CTest 25/25 通过，Rust 工作区测试与 CW 功能追踪检查通过。
- STM32F407 固件构建通过，ELF 和 HEX 的保留区核验通过。预留 16,096 B 主栈后，主 SRAM 余 44,848 B，CCM 余 24,576 B。
- Windows QEMU 模拟器构建通过，核心、CLI、跑分和时序共 4/4 项回归通过。本轮未烧录目标板。

### 2026-11-19 实机记录

- 下述已烧录版本的完整预检通过，主机 CTest 24/24、Rust workspace、F407 构建及 Flash 布局检查均通过。链接检查保留 16,096 B 主栈，主 SRAM 余 44,872 B，CCM 余 24,576 B。
- 2026-11-19 使用 CMSIS-DAP `PROBE_UID` 以 10 MHz SWD 完成编程，写入 919,552 B。自动复位未完成，随后使用 `tools/d991.ps1 reset -Uid PROBE_UID -SwdClock 4m` 确认复位并恢复运行。实机菜单交互、显示效果及电池电流未做本轮验收。

## 本地归档

历史规划、审查记录、旧版移交手册和 PCB 复审 ZIP 位于同级目录 `D991_STM_archive/docs/`。旧版工具、预览图、报告与备份位于 `D991_STM_archive/`，具体路径见归档内的 `MOVED_FILES.txt`。历史文档中的 `tmp/`、`reports/` 和 `ui_previews/` 路径以归档为准。

## 启动顺序

复位后初始化板级时钟及 LCD 总线，建立 UI、控制器和 ROM 应用注册表。随后从内部 Flash
恢复状态与对比度，按恢复的对比度初始化面板并提交首帧。首帧之后初始化键盘与输入环，
再进入 Rust `d991_sched_run()`。主循环随后推进 PSRAM（可选）、原生画布接口及静置时钟的初始化。

`ALPHA → SHIFT → =` 直接打开 ROM 控制工程。设置根页为「1 计算设置 / 2 系统设置 / 3 复位」，
设备工具位于系统设置末项。

<details>
<summary>2026-11-16 启动计时记录</summary>

2026-11-16：取消启动阶段的250 ms输入空闲门槛，连续按键也不会不断推迟存储和
原生接口初始化。同时按 IST3020 数据手册缩短 LCD 复位等待：硬复位低脉宽与内部复位
各1 ms，两组初始化命令之间的升压稳定等待为20 ms；并在 `2E`（升压器+调压器）之后
补 `2F`（V1-V4 电压跟随器），否则 V1-V4 无缓冲、对比度会缓慢爬升。LCD 命令、清屏和
总线时序不变。`d991_debug_boot_first_frame_ms`、`d991_debug_boot_ready_ms`
分别记录首次渲染返回、启动阶段全部完成时的HAL毫秒计数（从本次复位开始）。
本轮通过完整preflight后已烧录，SYSRESETREQ复位实测：首帧60 ms、全部就绪72 ms
（上一版142/154 ms）；启动阶段为DONE（6），无HardFault或主栈溢出。读回后已恢复运行。
20 ms 升压等待与 `2F` 的实体屏对比度效果仍需冷启动验收。

</details>

## 调度与诊断

- **SysTick 1 kHz**：`HAL_IncTick()` 后调用 Rust `d991_sched_tick()`，只做键盘矩阵扫描
  与方向键连发，事件写入无锁输入环。
- **主循环**：`d991_sched_run()` 按 `Display 2 ms / Storage 10 ms / Native 5 ms` 跑对应
  步骤，Legacy 每轮都跑；空闲时 `stm32_board_idle()`（WFI）。主循环每轮刷新
  `d991_sched_diagnostics_snapshot` 里的 tick/loop 标量，因此 SWD 诊断能反映真实进度
  （栈水位仍只在 `d991_sched_get_diagnostics()` 时扫描）。
- 单上下文下唯一的真实临界区是 `d991_keypad_repeat_update` 与原生应用读取
  `keypad.stable_columns`，用 `d991_sched_enter/exit_critical()` 保护。

## 实机诊断

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 screen
python tools/inject_d991_key.py 7 0 --uid <探针>    # 注入一个按键按下
python tools/inject_d991_key.py 7 0 --release --uid <探针>
```

`d991_debug_matrix_*` 是物理扫描产生的事件；`d991_debug_keypad_read_*` 是扫描轮询计数；
`ui.*` 字段来自 `tools/dump_d991_swd.py` 的 `UI_OFF` 偏移表（按当前 `calculator_ui.h`
用 `tmp/ui_offsets_probe.c` + `arm-none-eabi-gcc -fshort-enums` 重新生成，改结构体后必须
同步）。实机面板不支持按页连续写入，正式固件继续使用兼容刷新模式。

第三方 CMSIS、STM32 HAL、GT21L16S2W 与字体项目目录内的原始 README、许可证、数据手册
保持上游原文，不作为本项目设计手册修改。
