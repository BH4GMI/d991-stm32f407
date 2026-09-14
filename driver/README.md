# D991 可移植 C 驱动

`driver` 包含可被 PC 模拟器与 STM32F407 共用的 C11 模块，不依赖特定 MCU SDK。

菜单图标规范：菜单 `1` 至 `A` 使用 `assets/ui/menu/` 中的手绘单色位图并放入
`48 x 23` 槽位。未选中与选中状态只对完整源BMP执行逐像素取反，不区分、
裁剪、预填或补画边框。
扩展菜单 `B/C` 及后续项目使用固定 `24 x 17` LCD 点阵表，基准点为单元格左上角加
`(10, 2)`；扩展程序从下一个可用序号开始。菜单序号统一
使用大写十六进制，包括单元格右下编号和下方当前项目编号。
内置菜单固定为 `1` 计算、`2` 复数、`3` 基数、`4` 矩阵、`5` 向量、`6` 统计、
`7` 表格、`8` 方程/函数、`9` 不等式、`A` 比例；扩展程序从 `B` 开始。菜单左右键
按连续项目移动，第二行首项 `5` 按左键会切换到 `4`。
请勿改用系统字体绘制，否则会造成 PC 与实机的笔画、字号和反色结果不一致。
资源由 `tools/import_menu_bitmaps.ps1` 生成到
`driver/calculator_menu_bitmaps_generated.h`。

| 模块 | 作用 |
|---|---|
| `d991_lcd.*` | 192 x 64 8080 LCD、1536 字节帧缓冲、像素、图标与刷新 |
| `d991_lcd_stm32f407_hal.*` | F407 GPIO/LCD 收发器 HAL 适配 |
| `d991_keypad.*` | 9 x 6 低有效矩阵扫描、按下 3 次/释放 30 次扫描确认消抖和鬼键抑制 |
| `d991_keypad_stm32f407_hal.*` | F407 键盘 GPIO 适配 |
| `d991_sd_spi.*` | SPI 模式 TF 初始化、单扇区 CMD17 三次重试和 FAT 访问基础 |
| `calculator_ui.*` | 键位映射和 UI 状态 |
| `calculator_controller.*` | UI 到计算内核的业务连接 |
| `calculator_engine.*` | 无动态内存的计算、方程、矩阵、统计、向量等 API；由 Rust 实现（`rust/crates/d991-engine`），`calculator_engine.h` 是 ABI 契约 |
| `calculator_storage.*` | 计算状态双槽及程序 KV；由调用方提供 scratch allocator，EEPROM 操作按需申请并清零释放；由 Rust 实现（`rust/crates/d991-storage`），C 头文件是 ABI 契约 |
| `calculator_storage_24cxx.*` | AT24C256C 页写封装 |
| `d991_program_package.*` | `D991PRG1` 程序包校验：CRC、ABI、权限、边界和 UTF-8 名称；由 Rust 实现（`rust/crates/d991-vm`） |
| `d991_program_registry.*` | 最多 8 个 TF 程序的去重和稳定排序；由 Rust 实现（`rust/crates/d991-vm`） |
| `d991_program_vm.*` | ABI 1 整数/浮点栈虚拟机：栈、调用深度和私有 RAM 按包头声明（默认 64 字、16 层、2 KiB），由调用方按时间片驱动执行；由 Rust 实现（`rust/crates/d991-vm`） |
| `d991_program_runtime.*` | 扩展代码和 VM 状态的按需申请、边界读取、退出清零与释放生命周期；由 Rust 实现（`rust/crates/d991-vm`） |
| `d991_vm_services.*` | VM 的 MATH/STRING/BIGINT 系统调用；由 Rust 实现（`rust/crates/d991-vm`） |
| `calculator_ui_font.*` | 内置/外置字库的 Unicode 点阵接口 |
| `gt21l16s2w.*` | GT21L16S2W 只读 SPI 命令、探测和睡眠/唤醒 |
| `gt21l16s2w_font.*` | GT21L16S2W 12 x 12 UI provider 与内置字体回退 |
| `calculator_ui_render.*` | UI 和自然公式布局树渲染 |

上表由 Rust 实现的模块，其 C 头文件是两侧唯一的 ABI 契约；主机测试
`driver/tests/test_abi_layout.c` 会比对结构体布局。

## LCD 总线适配

调用者提供 `d991_lcd_bus_t` 回调：数据读写、数据方向、CS/RD/WR/RS/RESET、毫秒延迟
和短总线延迟。创建、初始化与刷新顺序如下：

```c
d991_lcd_t lcd;
d991_lcd_bus_t bus;

d991_lcd_stm32f407_make_bus(&bus, &hardware);
if (d991_lcd_create(&lcd, &bus) != D991_LCD_OK ||
    d991_lcd_init(&lcd) != D991_LCD_OK) {
    Error_Handler();
}
d991_lcd_clear_buffer(&lcd, false);
d991_lcd_set_graphics_pixel(&lcd, 10, 10, true);
(void)d991_lcd_refresh(&lcd, D991_LCD_REFRESH_COMPATIBLE);
```

`D991_LCD_REFRESH_COMPATIBLE` 每写一字节重新设置页/列地址，适用于尚未确认地址自增
可靠性的屏；`D991_LCD_REFRESH_CONTINUOUS` 依赖屏的地址自增行为。电源和电平转换要求见
[`../LCD_PERIPHERAL_CIRCUIT.md`](../LCD_PERIPHERAL_CIRCUIT.md)。

STM32F407 适配器使用 DWT 周期计数器提供约 300 ns 的总线阶段延时（按
IST3020 的 300 ns 最小 8080 周期设定）。每个字节仍依次执行数据建立、WR 低电平和
WR 释放三个阶段；若更换屏幕或电平转换器，应先用示波器确认 WR 脉宽和数据建立/保持
时间，再调整 `d991_lcd_stm32f407_hal.c` 中的延时常数。

主固件使用 `d991_lcd_refresh_changed()`：首次调用仍发送整屏，之后将当前 framebuffer
与上次已发送内容比较，只刷新变化页/列的包围区域。UI 每次方向键移动仍会重新生成内存中的
完整 framebuffer，但不会自动向 LCD 发送整屏；扩展程序显式 `CANVAS_PRESENT` 仍可要求完整
刷新。任何直接调用 `d991_lcd_refresh()` 的路径都会同步差异缓存基准。

正式 F407 固件还会用 DWT `CYCCNT` 统计刷新耗时。通过 `tools/d991.ps1 screen` 输出的
`diagnostic.txt` 可读取 `d991_debug_lcd_refresh_*_us`、
`d991_debug_lcd_full_*_us` 和 `d991_debug_lcd_partial_count`；`*_cycles` 是未换算的
CPU 周期。计时只读，不改变 LCD 刷新行为。要测实际 `WR` 电平脉宽和脉冲数量，仍需在
PE2 接逻辑分析仪或示波器。

SWD 屏幕读取会临时 halt CPU，读取完成后直接 reset/run；TF 上传的每个传输块仍需
短暂 resume 让固件执行 FatFs，全部写入结束后再 reset/run。SWD 按键注入必须先 resume
让队列事件被处理，不能立刻复位，否则注入事件可能被丢弃。

## 测试

布局专用 PC LCD 模拟器由当前文本引擎直接生成 192x64 帧缓冲，不连接 MCU 或 QEMU：

```powershell
cmake --build driver/tests/build_windows --target layout_validation_preview --parallel
driver/tests/build_windows/layout_validation_preview.exe tmp/layout_validation.bmp
```

输出图像包含纯 ASCII、中文混排、`5/3/8`、中文标点、`-9` 和 `x`，用于在烧录前
检查字格、基线和字距。

```powershell
cmake --build driver/tests/build_windows --parallel
ctest --test-dir driver/tests/build_windows --output-on-failure
```

测试覆盖 LCD 帧缓冲与刷新、UI 输入/高级应用、自然布局、计算内核、持久化双槽回退、程序名/KV 枚举与单程序擦除、TF 程序包校验、SD SPI 读重试、GT21L16S2W SPI 命令和字体回退，以及
VM、IME、文档视图、LaTeX、内存池和扩展服务。详细功能状态见 [`../CALCULATOR_ENGINE.md`](../CALCULATOR_ENGINE.md)，
程序 ABI 见 [`../D991_PROGRAM_VM.md`](../D991_PROGRAM_VM.md)。

## 文字基线与方向键长按

文本坐标的 `y` 是行的左下角基线。10/12 像素字格保留两行下降区，混排 Latin
数字和普通字母按实际墨迹的最后一行落到共同基线；中文 `，。：；` 等标点也按最后
一行下对齐。`-`、`+`、`=`、`×` 等中线符号保持视觉中线，普通汉字按墨迹包围盒居中，
“一”等内置特殊字形保留其自身单元格位置。以上都只调整字形放置坐标，不改 TF 或内置
字库位图。中文标点的实际墨迹会在内存中裁剪到紧凑字格，通常使用 7 像素 `advance`，
以减少 `，。；` 与相邻字符之间的空白；这不会改变 TF/内置字库文件。逻辑行高和汉字
字距不变，公式光标使用同一套紧凑 `advance` 测量。
空格仍按完整字宽推进。

方向键（上、下、左、右）按下后先立即执行一次；保持约 `800 ms` 后开始重复，重复间隔
从 `180 ms` 逐步缩短到 `45 ms` 的上限。松开按键立即清除重复状态。重复事件沿用普通
矩阵事件回调，因此内置设置/光标操作和扩展程序输入队列都使用同一套按键语义。
