# D991 STM32F407 工程

工程目标为 `STM32F407VGT6`，使用 Cortex-M4F、1 MiB Flash、128 KiB SRAM 和 64 KiB CCM。
系统启动在 `HAL_Init()` 后立即切到计算档 160 MHz，以缩短 TF 扫描和 UI 初始化时间；空闲档
与计算档保存在 `0:/Data/FREQ.CFG`，读不到该文件时空闲档为 100 MHz、计算档为 160 MHz。
设置页支持 16 MHz HSI 直跑以及 48--168 MHz PLL，APB 分频按 F407 上限自动选择，保证
PCLK1 ≤ 42 MHz；扩展 VM 请求 GD32 的 240 MHz profile 时使用 160 MHz。本板在 168 MHz
下不稳定、会偶发 HardFault，需要 VDD ≥ 2.7 V。
`D991_F407.uvprojx` 可用 Keil MDK/Arm Compiler 6 打开；同目录 CMake 配置可用 GNU
Arm 工具链生成 `.elf`、`.hex` 与 `.bin`。

## 固定 MCU 引脚

| 外设 | STM32F407 引脚 | 说明 |
|---|---|---|
| LCD 8080 数据 | PD0-PD7 | 分别对应 LCD D0-D7，经低压电平转换 |
| LCD 控制 | PE0/PE1/PE2/PE3/PE4 | CS/RD/WR/RS/RESET，经低压电平转换 |
| LCD 收发器 | PE5/PE6/PE7 | 数据 DIR/OE 与控制线 OE；均经过双电源转换器 |
| 键盘行 R0-R8 | PB0、PB1、PB2、PB5-PB10 | 开漏低有效扫描 |
| 键盘列 C0-C5 | PC0-PC5 | 输入；配置为内部上拉 |
| EEPROM（不装） | I2C3: PA8/PC9 | 硬件预留但固件不用；用户数据存 TF 卡 `Data/STORAGE.BIN` |
| TF 卡 | SPI2: PB12-PB15 | CS/SCK/MISO/MOSI；FatFs 可读写；扫描 `0:/Program`、`0:/D991/PROGRAMS` 和根目录 `.BIN` |
| GT21L16S2W 字库 | PA7、SPI3: PC10-PC12 | 硬件预留；固件不初始化 SPI3，字体走内置中文 + TF VWF |
| GC433-TC038 专用预留 | PA4/PA5/PA6、USART6: PC6/PC7 | CE/MRST/I/O/UART；VCC 直接接 3V3，固件不初始化 |
| PA0/PA3/PB11 | 未连接对应功能 | 无电池 ADC、无线电源使能或 TF 卡检测 |

键盘占用 PB6/PB7，因此不要将默认 I2C1 的 PB6/PB7 连接给 EEPROM。
完整键位坐标见 [`../KEYPAD_LAYOUT.md`](../KEYPAD_LAYOUT.md)。

## 电源与外围

- 整机电池网络为 `VBAT`，经 `AP2112K-3.3` 产生 `3V3`；AP2112 EN 直接接 `VBAT`。
- 原理图没有电池分压或 PA0 ADC 连接，固件不显示电池电压、不按电池电压自动关机。ON 键只拉低
  `NRST`，软件关机通过关闭可控外设状态并让 F407 进入 Standby 完成。
- LCD 是固定 1.5 V 低压域，3.3 V 下已观察到异常。LCD 的 `D0-D7` 与全部控制线都必须经过
  低压电平转换，不得直接接 F407 3.3 V GPIO。
- 板上没有 EEPROM；其 I2C3 引脚 PA8/PC9 保持高阻。用户数据存 TF 卡
  `Data/STORAGE.BIN`，由 FatFs 读写，无需 I2C。
- TF 卡使用 3.3 V 电源，100 nF、1 uF 和 22 uF 去耦，SCK/MOSI/CS 串联 22 Ohm，MISO/CS
  使用 47 kOhm 上拉；FatFs 以可写模式挂载（`_FS_READONLY=0`）。
- SPI2 的时钟来自 APB1；APB1 分频按系统时钟自动选择（≤42 MHz 用 `DIV1`、≤84 MHz 用
  `DIV2`，否则 `DIV4`），因此 PCLK1 在 100 MHz 档为 25 MHz、160 MHz 档为 40 MHz。
  卡初始化阶段使用 `SPI_BAUDRATEPRESCALER_256`（约 98 kHz / 156 kHz），初始化完成后使用
  `SPI_BAUDRATEPRESCALER_16`（约 1.56 MHz / 2.5 MHz）。`DIV8` 在长视频流中会出现“读到
  有效响应但数据字节损坏”，因此运行时优先保证跨簇读取稳定性：连续扇区读取优先使用 CMD18，
  并以 CMD12 结束传输；卡不兼容或校验失败时回退到单扇区 CMD17。两条路径均最多尝试 3 次，
  每次失败先释放 CS 再重发。批量 SPI 传输按 64 字节分块，减少 HAL 调用开销，不改变 SPI
  分频和电气速率。系统时钟切换时会先抬高 TF 片选并按当前分频重初始化 SPI2。
- TF 卡为多分区布局时，固件解析 MBR/EBR/GPT 并优先挂载第 10 个 FAT32 分区（0 基索引 9，
  `fatfs_diskio.c` 中的 `D991_TF_PARTITION_INDEX`）；启动时验证两份 FAT 镜像，第一份损坏
  时读取有效的第二份。其余 Linux 分区被忽略。
- GT21L16S2W 的 SPI3/PA7 硬件仍保留，但 F407 GNU 固件不初始化它；中文显示使用
  内置 12×12 子集，完整字形可从 `0:/D991/FONTS/VonwaonBitmap12.vwf`、
  `0:/Program/Fonts/VonwaonBitmap12.vwf` 或 `0:/D991/VonwaonBitmap12.vwf` 按需加载。
  主界面、菜单和设置页始终使用内置字库作为确定性回退，不会因 TF 卡字库读取失败而变成
  空白；扩展程序文本仍可使用 TF 字库。纯 ASCII 文本使用 10 像素紧凑字库，同一文本串含
  汉字时切换到 12 像素 Latin 字库，所有字形按各自字格的固定基线绘制，不改动字库位图。
  扩展程序读取 TF VWF 字库时使用 3 条独立的 512 字节 LRU 扇区缓存，避免二分查找为每个
  28 字节字形记录单独发起一次 TF 小读操作；跨扇区记录由缓存拼接。字库文件和扩展代码流启用
  FatFs fast-seek（有界 CLMT），高度碎片化文件自动回退标准寻址。缓存只存在于运行时 RAM，
  不改变 VWF 文件格式、字形内容或扩展 ABI。
- GC433 VCC 直接接 3V3，没有负载开关或 PA3 使能。模块默认不装，PA4/PA5/PA6/PC6/PC7 保持
  复位高阻，固件不初始化相关 GPIO 和 USART6。
- LCD 电荷泵电容和低压电平转换电路见
  [`../LCD_PERIPHERAL_CIRCUIT.md`](../LCD_PERIPHERAL_CIRCUIT.md)。

## 固件运行逻辑

启动顺序为板级时钟、LCD、键盘、UI 和计算控制器；这几项完成后立即显示计算页面并接受输入。
TF 挂载/扩展扫描、PSRAM 自检、TF 存储恢复、字库打开和保存频率读取在主循环中分阶段静默执行。
固件默认启用 FreeRTOS 任务化路径；显式配置 `-DD991_ENABLE_RTOS=OFF` 可关闭调度器切换，
该模式仅用于故障隔离和兼容性对比。

- 用户状态复用 TF 卡：`Data/STORAGE.BIN` 作为 32 KiB 线性 EEPROM 镜像。存储恢复只在用户尚未
  开始编辑且表达式为空时执行；按键后后台阶段让出处理权，避免覆盖用户输入。若文件或 `Data/`
  目录缺失，首次保存只在写路径创建它们；无卡时回退为 RAM 状态，计算不阻塞。
- TF 卡通过 SPI2 和 FatFs 以读写模式挂载。扩展扫描按 `0:/Program`、`0:/D991/PROGRAMS`、`0:/`
  顺序只读列举 `.bin`，不会创建目录或修改 FAT；扫描被拆为后台阶段，不阻塞首屏输入；`Data/`
  由计算器按需写入存储内容。卡座没有 CD，固件只在启动或 ON 硬复位后挂载扫描一次，运行期间
  不轮询和热插拔。
- 扩展程序 KV 按 `program_id` 隔离，程序名与 KV 同槽保存。
- UI 光标每 500 ms 切换可见状态，仅刷新 LCD 帧缓冲，不会重置整个 UI。
- 计算页的空表达式状态保留为空以便首次按键正常输入；渲染时只显示位于首字符槽的光标，
  不伪造 `0` 内容。RTOS 输入任务直接在状态互斥锁内处理消抖后的矩阵事件，避免事件队列竞态。
- `SHIFT + AC` 冻结矩阵输入并完成 TF-backed 用户状态的同步保存，随后使 IST3020 进入 sleep、
  F407 进入 Standby；待机时全部矩阵按键都被忽略。ON 为独立常开按键，直接连接 `NRST` 与 GND，
  触发 MCU 硬复位，不产生 `05` 矩阵事件；复位后按正常启动流程重新探测 TF。
- `SHIFT + MENU -> 存储管理` 打开用户状态管理页。选择“程序数据 管理”可列出持久化存储中的
  程序名称和数据大小，名称不可用时显示 `program_id`；列表不依赖 TF 当前是否插入。按 `=` 两次
  只擦除所选程序的名称和全部 KV，“扩展数据 清除”擦除全部程序槽，“全部数据 清除”同时重置
  计算状态。
- 计算控制器已接入真实表达式、复数、BASE-N 和方程运算。各模式算法与 UI 完成度见
  [`../CALCULATOR_ENGINE.md`](../CALCULATOR_ENGINE.md)。

## 构建

正式固件 `D991_F407` 的可移植核心（计算引擎、存储、扩展程序 VM）由
`../rust` 工作区的 Rust 静态库 `libd991_ffi.a` 提供：CMake 会自动定位
cargo（`%USERPROFILE%\.cargo\bin`）并构建 `thumbv7em-none-eabihf` 目标，
因此完整构建除 Arm GNU 工具链外还需要 rustup/cargo（1.94+）与该 target
（`rustup target add thumbv7em-none-eabihf`）。Keil MDK 工程按 `driver/` 下的 C 源组织，
不链接 Rust 核心；GNU/CMake 构建使用 Rust 静态库。

### 最小硬件 LCD 测试固件

`D991_LCD_TEST` 专用于只安装必要阻容、STM32F407VGT6、电源、LCD 及其电平转换/电荷泵器件的
首板验证。它不初始化键盘、EEPROM、TF 卡、字库芯片或 FreeRTOS，不会访问未安装外围。测试
固件使用与正式固件完全相同的 PD0-PD7、PE0-PE7 引脚和 LCD 初始化序列。

该测试固件固定使用 84 MHz（HSI→PLL，`PLLN=168`、`FLASH_LATENCY_2`）：168 MHz
（`PLLN=336`、`FLASH_LATENCY_5`）会在切时钟时 HardFault，通常意味着板子供电低于
168 MHz 所需的 2.7 V 门槛。

```powershell
cmake -S keil_project -B keil_project/gcc_lcd_test -G Ninja `
  -DCMAKE_TOOLCHAIN_FILE=keil_project/arm-none-eabi-toolchain.cmake `
  -DCMAKE_BUILD_TYPE=Release
cmake --build keil_project/gcc_lcd_test --target D991_LCD_TEST --parallel
```

Keil 下用独立工程 `D991_LCD_TEST\D991_LCD_TEST.uvprojx` 构建测试固件，不要打开完整工程
`D991_F407.uvprojx`。确认
`Options for Target -> Debug` 和 `Utilities` 都选择 `CMSIS-DAP Debugger`，接口设为 `SWD`，
初始时钟建议 `100 kHz`。先执行 `Build Target`，确认输出为 `Objects_LCD_TEST\D991_LCD_TEST.axf`，
再点击 `LOAD` 下载。
该 Target 只包含 LCD 测试入口、LCD 驱动、必要 HAL/CMSIS 和启动文件；不要在该 Target 下加入完整
计算器的 `main.c` 或 FreeRTOS 文件。若 Keil 报 `Invalid Flash algorithm`，在 Pack Installer
安装 `Keil.STM32F4xx_DFP` 后重启 Keil，并在 `Options for Target -> Utilities -> Settings ->
Flash Download` 中确认 `STM32F4xx 1024kB Flash` 算法。

烧录文件为 `keil_project/gcc_lcd_test/D991_LCD_TEST.hex` 或 `D991_LCD_TEST.bin`；BIN 基地址为
`0x08000000`。上电后每幅保持 1.5 秒并无限循环：控制器强制全显、RAM 全白、RAM 全黑、8 x 8 棋盘格、
数据位条纹、边框/中心线/对角线及顶部全部图标。完整循环约 9 秒。

判读方法：

1. 强制全显也无画面：先检查 LCD 1.5 V、电荷泵电容、RESET、CS 和控制电平转换。
2. 强制全显正常，但其余图样异常：重点检查 WR、RS、PD0-PD7 数据通路和 PE5/PE6 方向/使能。
3. 棋盘格或数据位条纹稳定缺线：按重复缺陷定位某一数据位、列线或行驱动。
4. 边框、中心线或对角线缺失/偏移：检查 192 x 64 RAM 映射、FPC 焊接和屏幕方向。
5. 顶部图标应只出现在专用图标行；图标与图形区串扰时检查 LCD 偏压、电荷泵和公共极驱动。

测试时 LCD 必须使用设计规定的 1.5 V 低压域，所有 MCU-LCD 信号必须经过双电源电平转换。不得将
LCD 数据或控制脚直接接 3.3 V。首次上电使用限流电源，先确认 3.3 V、1.5 V 和地之间无短路，再烧录。

### 屏幕接口 IO 翻转测试固件

`D991_LCD_IO_TOGGLE` 用于确认 MCU 的屏幕信号是否到达 LCD FPC 接口。它每 3 秒反转一次屏幕
数据/控制 IO（PD0-PD7 与 PE0-PE4），并保持电平转换/收发器处于使能状态：

- PE5（数据 DIR）= 高，MCU → LCD 写方向
- PE6（数据 OE）= 低，数据收发器使能（低有效）
- PE7（控制 OE）= 低，控制电平转换使能（低有效）

用示波器或逻辑分析仪在 LCD FPC 端测量，D0-D7、CS、RD、WR、RS、RESET 应出现 3 秒周期的方波；
PE5/PE6/PE7 保持固定电平。该固件不初始化 LCD 控制器，只做引脚电平翻转，时钟配置同
`D991_LCD_TEST` 的 84 MHz。

```powershell
cmake --build keil_project/gcc_lcd_test --target D991_LCD_IO_TOGGLE --parallel
```

烧录文件为 `keil_project/gcc_lcd_test/D991_LCD_IO_TOGGLE.hex` 或 `D991_LCD_IO_TOGGLE.bin`；
BIN 基地址为 `0x08000000`。Keil 用户直接打开 `keil_project\D991_LCD_IO_TOGGLE.uvprojx`，
构建目标与烧录设置同 `D991_LCD_TEST`。

### 完整固件

Keil（`<Keil>` 为 Keil 安装目录）：

```powershell
<Keil>\UV4\UV4.exe -b D991_F407.uvprojx -j0 -o build.log
```

GNU Arm：

```powershell
cmake -S keil_project -B keil_project/gcc_ninja -G Ninja `
  -DCMAKE_TOOLCHAIN_FILE=keil_project/arm-none-eabi-toolchain.cmake `
  -DCMAKE_BUILD_TYPE=Release
cmake --build keil_project/gcc_ninja --parallel
```

GNU 输出位于 `gcc_ninja/D991_F407.elf`、`.hex`、`.bin`；Windows 工作区使用
`keil_project/gcc_ninja_windows/D991_F407.elf`。Arm Compiler 免费版存在 32 KiB 代码限制，
可能无法链接完整镜像；GNU Arm 构建不受此限制。

CCM 与主 SRAM 都已接近占满：原生扩展执行池、视频解码缓冲和全部任务栈放在 `.ccm_noinit`。
任务栈容量为 Input 256、Display 1024、Storage 256、Native 1024、Legacy 2048 个
`StackType_t` 字，另有 256 字空闲任务栈；Legacy 栈必须为求值/格式化深链保留余量。增大任一
任务栈必须等量缩减其他栈，并对照 `rtos.*_stack_free` 高水位核对。栈溢出时优先查看
`d991_debug_stack_overflow(_task)`。

### OpenOCD 烧录（CMSIS-DAP）

用 `keil_project/openocd_d991.cfg`（SWD 固定 100 kHz、HID 后端）。烧完必须用
`reset run` 显式运行，**不要用 `program` 自带的 `reset` 选项**——它停在复位点，
OpenOCD 退出后 CPU 仍被暂停，表现为屏幕有画面（LCD 显存保留）但按键无响应：

```text
openocd -f keil_project/openocd_d991.cfg -c \
  "init; reset halt; program keil_project/gcc_lcd_test/D991_CONTRAST_TEST.elf verify; reset run; shutdown"
```

### pyOCD / DAPLink 10 MHz

完整固件使用 `stm32f407vgtx` 目标和 10 MHz SWD 烧录。省略 `-u` 时 pyOCD 自动选择唯一
已连接的探针；连接多个探针时用 `-Uid <PROBE_UID>` 指定：

```powershell
python -m pyocd load -u <PROBE_UID> -t stm32f407vgtx -f 10m -M halt `
  --erase sector keil_project/gcc_ninja_windows/D991_F407.elf
python -m pyocd commander -u <PROBE_UID> -t stm32f407vgtx -f 10m -M attach `
  -c "reset halt" -c go -c exit
```

### Windows 快捷命令

常用的测试、构建、烧录、复位和实机画面读取封装在 `tools/d991.ps1`，默认 10 MHz SWD，工作
目录为仓库根：

```powershell
# 查看路径和固件状态（只读）
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 status

# 构建并运行全部主机回归测试（不接触 MCU）
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 test

# 主机测试 + 当前 F407 构建，作为烧录前门禁
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 preflight

# 构建完整固件（不烧录）
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 build

# 先完成 preflight，再 10 MHz 烧录并 reset/go 运行
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 build-flash

# 只复位并继续运行，不烧录
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 reset

# 读取当前屏幕、诊断寄存器和扩展运行状态；加 -Open 自动打开 BMP
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 screen -Open

# 明确触发一次 TF FAT32 分区格式化（破坏性操作）
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 format-tf
```

`flash` 只烧录已经存在的 `D991_F407.elf`，`dump` 只读取并在完成后自动恢复运行。
`format-tf` 是单独的破坏性入口；它通过 SWD 请求固件调用 FatFs `f_mkfs()`，仅重建
STM32 磁盘层选中的 FAT32 分区，然后创建 `D991/PROGRAMS`、`D991/FONTS` 和 `Data`。脚本不会
在启动时自动格式化。连接多个探针时用 `-Uid <PROBE_UID>` 指定，`-OutputDirectory` 可用于
指定截图和诊断文件目录。

`pc_simulator`/QEMU 固件没有同步 F407 正式固件的 `main.c`、STM32 HAL、TF SPI、真实键盘
扫描和扩展路径，因此不作为当前版本的烧录前验证；字体和实际 LCD/TF/按键电气行为必须通过
DAPLink 实机确认。QEMU 只有在同步到同一固件入口和驱动集合后，才能恢复为前置门禁。

烧录后等待启动扫描，再以 `-M attach` 连接并 halt，可读取 ELF 中的 `program_loader`、
`d991_debug_fat_first_valid`、`d991_debug_fat_second_valid` 和 `fat_mirror_fallback` 符号。

正式 `CONTROL.BIN` 申请 48 KiB VM RAM、256 字操作数栈和 64 层调用栈；F407 固件的 CCM 已为
此预留完整 48 KiB，覆盖控制扩展最高使用地址。64 KiB 仅适用于主机 SDK 配置，不是本板交付
参数。正式菜单只注册 `CONTROL.BIN` 以及可选的 `VIDEO.BIN`；`INPUTMON.BIN`、`LONGPRESS.BIN`
等辅助包会被校验但不会出现在菜单。设置列表中的“视频播放器”确认后直接启动首个有效视频包。
播放时：方向键分别后退/加速/减速/前进，`=` 键暂停/继续，菜单键或 AC 退出；速度为
`0.5x`/`1x`/`2x`，输出帧率上限 60 FPS。速度提示位于右上角，seek 时显示底部进度条和时间，
提示约 2.5 秒自动消失；提示叠加在当前帧上，不清空窗口外画面。seek 和解码由播放任务执行，
按键回调只提交请求，避免 TF 读取造成输入阻塞。视频包资源读取期间复用已打开的 FatFs 文件
句柄，避免每帧反复打开/关闭 TF 文件。

`tools/convert_video_resource.py` 输出的帧是 192x63、1 bit、逐行打包的资源，固件播放时会
转换为 LCD 的 page-major 帧缓冲。若源视频带有固定的左右黑边，应在输入像素坐标中裁掉后
再缩放：

```powershell
python tools/convert_video_resource.py `
  input.mp4 `
  tmp/video_resource_full_xcrop.bin `
  --ffmpeg ffmpeg.exe `
  --crop-x 240 --crop-width 1440
python tools/build_video_bin.py `
  tmp/video_resource_full_xcrop.bin tmp/VIDEO.BIN
```

`--crop-x` 和 `--crop-width` 的单位是源视频像素；不指定时保留完整源宽度。生成新的
`VIDEO.BIN` 后，必须通过 Windows 或 SWD 数据桥替换 TF 卡上的
`0:/D991/PROGRAMS/VIDEO.BIN`，固件 Flash 本身不包含视频资源。

视频资源生成器位于 `tools/video_generator.py`，独立程序为
`dist/D991VideoGenerator.exe`。双击可使用 GUI；命令行示例：

```powershell
dist/D991VideoGenerator.exe input.mp4 tmp/VIDEO.BIN --ffmpeg ffmpeg.exe `
  --mode fill --start 3.0 --end 18.0 --fps 30 --threshold 128
```

`--mode fill` 保持比例并裁切到 192x63，`fit` 保持比例留白，`stretch` 直接拉伸；
`--stretch-x/--stretch-y` 可在裁切前做轻微水平/垂直拉伸（建议 0.95 到 1.05），
用于缩小必要裁切范围而不明显改变观感。`--start/--end` 提供简单剪辑，图片输入同样适用
（单帧图片会按 FFmpeg 默认时长生成）。双击 `D991VideoGenerator.exe`（不带参数）会直接打开 GUI。
`--resource-only` 可只输出 `D991VID1` 资源，随后再用 `build_video_bin.py` 打包。

### SWD 实机画面与错误诊断

可用 `tools/dump_d991_swd.py` 在不改动运行状态的情况下读取实机快照。脚本使用 ELF 符号定位
CCM 中的 `ui` 和 `lcd.framebuffer`，以 10 MHz halt 读取，输出 `framebuffer.bin`、可直接查看的
`framebuffer.bmp` 和 `diagnostic.txt`，随后自动 `resume`。必须使用与已烧录 BIN 完全相同的 ELF：

```powershell
python tools/dump_d991_swd.py `
  --elf keil_project/gcc_ninja_windows/D991_F407.elf `
  --out tmp/swd_dump
```

`diagnostic.txt` 包含当前屏幕枚举、应用/菜单索引、表达式/结果/错误文本、光标、频率、对比度（默认 `0x25`，与独立 LCD 测试固件一致）、
framebuffer 亮点数，以及 TF 挂载、程序接受/拒绝、FatFs/SPI 读错误和 FAT 镜像回退状态。若 BMP
已经乱码，说明错误发生在 UI 或 framebuffer 生成阶段；若 BMP 正常而实机仍错误，则应继续检查
LCD 8080 数据位、RS/WR、方向/OE 和低压电平转换。读取命令只在 halt 窗口访问内存，完成后会恢复 CPU。

扩展运行调度每次最多执行 512 条 VM 指令后返回主循环，再进行一次键盘扫描；CONTROL 在输入循环
显式让出 VM，扩展态主循环不固定等待 1 ms。扩展 VM 使用默认的 30 MHz 档
（`D991_EXTENSION_CLOCK_30_MHZ`），性能来自调度和主循环优化，而不是依赖提高系统频率。扩展
不会因时间片结束而退出，只有 `MENU` 或复位/关机组合会结束或重启它。

Native 扩展由独立 FreeRTOS 任务执行。装载器会把 ABI 入口偏移规范化为
Cortex-M Thumb 函数指针；因此 SDK map 中入口可以写偶数字节偏移，也可以保留
Thumb 位。每次 Native step/render 都有 50 ms 上限，超时、入口校验失败或回调
异常会释放代码流、内存和任务状态，并返回计算器界面，不会把主输入/显示任务
永久锁住。Native 扩展共享矩阵按键事件；`MENU` 组合请求取消，取消完成后会
清空 LCD 并恢复光标。未实现的可选 API（资源、输入轮询、LaTeX）在 STM32
适配器中返回安全的失败/空状态，而不会调用空函数指针。

诊断文件还会记录 `core.*`、`fault.*`、`spi2.*` 以及 `state.*`/`vm.*`。其中 `fault.cfsr` 和
`fault.hfsr` 非零表示 Cortex-M 异常；`state.extension_active=1` 且 `vm.running=1` 表示扩展
仍在正常等待输入或执行，不能据此判定死机。STM32 的 SD SPI 传输超时后会自动释放片选、复位
并重新初始化 SPI2，避免 FatFs 在关闭代码流时卡在 BSY 等待。

诊断还包含 `d991_debug_keypad_read_count`、`d991_debug_keypad_last_row`、
`d991_debug_keypad_last_columns` 和 `d991_debug_keypad_last_idr`。在 CONTROL 页面按键后，
若扫描次数持续增加但 `d991_debug_extension_key_events` 不增加，应检查去抖或矩阵有效键位；
若 `last_columns`/`last_idr` 始终为全高，则 MCU 没有在列线上看到按键，应检查键盘排线、行列
映射和 `PC0-PC5` 电气连接；若事件计数增加而界面不变，再检查 CONTROL 的输入轮询状态。

### SD 卡全量字库

将 `assets/fonts/vonwaon/VonwaonBitmap12.vwf` 复制到 TF 卡的
`D991/FONTS/VonwaonBitmap12.vwf`。文件为完整 VWF1 字库。固件启动时优先读取该
路径；找不到或单个字形未命中时回退到内置字库，不会阻塞主循环。

### SWD 写入 TF 卡

若卡无法挂载，先完成主机测试、构建并烧录，再执行一次格式化：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 format-tf
```

该命令只格式化已经由 `fatfs_diskio.c` 选中的 FAT32 分区，不写保护 MBR 中的其他分区。
格式化完成后会自动重新挂载并创建 `D991`、`D991/PROGRAMS`、`D991/FONTS`、`Data`，随后才能使用
下面的 SWD 分块上传命令。格式化会删除所选分区中的全部文件。

正式固件包含 SWD 数据桥。上传前先按 `SHIFT+9` 复位，等待启动完成且不要打开扩展；桥接操作
期间扩展必须处于未运行状态。格式化命令若发现普通程序加载器已挂载，会先关闭其 FatFs
对象再格式化；扩展运行时则拒绝。Windows 命令如下，SWD 固定 10 MHz，每次传输 512 字节：

```powershell
python tools/swd_tf_upload.py assets/fonts/vonwaon/VonwaonBitmap12.vwf `
  0:/D991/FONTS/VonwaonBitmap12.vwf
```

目标目录必须已经存在；FatFs 错误码会由工具直接报告。桥接通过 ELF 中的
`d991_swd_bridge` 符号定位 SRAM 控制块，不会写入 MCU Flash，也不会覆盖正在运行的扩展。
每个块固定 512 字节。大文件上传中断后，按最后一个确认成功的 512 字节边界续传，
例如：

```powershell
python tools/swd_tf_upload.py tmp/VIDEO.BIN `
  0:/D991/PROGRAMS/VIDEO.BIN `
  --offset 2797568 --timeout 30
```

`--offset 0` 才会重新创建并截断目标文件；非零偏移使用现有文件并从该位置写入。

随附厂家库由 MindCraft 生成，ELF 属性为 Cortex-M0/base PCS，但公开接口仅包含整数和指针，
不传递浮点或宽字符。许可证情况见
[`../docs/THIRD_PARTY_NOTICES.md`](../docs/THIRD_PARTY_NOTICES.md)。

## 烧录前检查

1. 先断开 LCD，确认 3.3 V 存储器和键盘引脚没有短路。
2. 仅以限流可调电源给 LCD 低压域供电，从 1.5 V 起步。
3. 逻辑分析确认 LCD 的 WR/RD 及数据方向，再启用连续刷新模式。
4. 确认 TF 卡座没有 PB11/CD 连接，分别验证无卡启动和带卡启动；运行中插卡后必须 ON 复位才识别。板上不安装 EEPROM，PA8/PC9 保持高阻。
5. SWD 使用当前原理图顺序：1=3V3_D/VTref、2=PA13/SWDIO、3=GND、4=PA14/SWCLK、5=GND、6=NRST。
6. GT21L16S2W 若作为硬件变体安装，核对 PA7/PC10-PC12 不得与 TF SPI2 短接；正式固件不初始化该总线。
7. 在菜单中检查内置中文和 TF VWF 未命中字形的回退；确认 TF SPI 失败不会阻塞 UI。
