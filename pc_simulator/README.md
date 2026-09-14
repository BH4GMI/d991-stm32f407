# D991 PC QEMU 模拟器（旧版实验场）

> **重要：本目录当前落后于 STM32F407 正式固件，不能作为烧录前门禁，也不能证明实机行为正确。**
> 它使用独立的 `qemu_firmware.c` 启动器和替代外设后端，只复用部分计算器/VM 共享模块。
> 当前没有同步 F407 的 `main.c`、STM32 HAL、真实 TF SPI/分区挂载、`d991_keypad` 扫描与
> 800 ms 方向键长按路径、SWD 桥和最新扩展加载流程。字体基线、LCD 时序、输入响应和
> `CONTROL.BIN` 读取问题必须通过主机 CTest、当前 F407 固件构建和 DAPLink 实机诊断验证。

本目录仍可用于隔离的 ARM ABI、VM 内存池、FreeRTOS 调度和协议回放实验。所有 QEMU 场景结果
都必须标注为 **legacy QEMU-only**，不能直接外推到 F407 板端。

## 当前 LCD 布局验证

为了验证正式 F407 使用的文本布局，不再依赖本目录的旧 QEMU 固件。工作区提供一个纯 PC
帧缓冲模拟屏，直接编译当前 `driver` 文本引擎，生成 192x64 放大 BMP，覆盖纯 ASCII、中文
混排、数字 `5/3/8`、中文标点、`-9` 和乘号：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 layout-preview -Open
```

输出默认位于 `tmp/layout_validation.bmp`。该命令不连接 DAPLink、不读取或写入 MCU，适合每次
调整布局后先检查像素结果。

## 仿真边界

使用 xPack QEMU Arm `9.2.4-1` 的 `olimex-stm32-h405` machine：Cortex-M4F、168 MHz、1 MiB Flash、
128 KiB SRAM。它采用 STM32F405 SoC，与 STM32F407VET6 的内核、NVIC、SysTick、地址空间和主要 USART
兼容，可运行同一套 Cortex-M4F/FreeRTOS/业务 C 代码。F405/F407 在这里可视为内核级兼容，不能视为
完整板级等价。

QEMU 9.2.4 没有完整实现 GPIO、I2C、SDIO、PWR、DMA 和实际 D991 LCD。仿真固件使用以下平台后端：

| 实物 | QEMU 后端 |
|---|---|
| LCD 8080 | 内存 framebuffer，通过 USART1 输出 |
| 9 x 6 碳膜键盘 | 主机发送 `KEY row column` |
| 只读 TF | 受限 semihosting 只读打开 `tf_card` 清单中的 BIN |
| 可选 AT24C256C | 严格 32768 字节的 `tf_card/at24c256.bin` |
| ON/NRST | `NVIC_SystemReset()`，重新检查 TF 和 EEPROM |

QEMU 可发现算法、ARM ABI、未对齐访问、异常、FreeRTOS 调度、任务栈、共享池、扩展生命周期和大多数
固件状态机问题；LCD 电平、GPIO 扫描波形、SPI/I2C 时序和 Standby 唤醒仍必须上实机验证。

## 构建运行

```powershell
pc_simulator/qemu/install_qemu.ps1
pc_simulator/qemu/build_pc.ps1
pc_simulator/build/d991_pc_simulator.exe
```

`install_qemu.ps1` 固定下载 xPack `9.2.4-1` 并校验 SHA-256
`f029d6549fabe5b0ddce07921832bb97a20f56d54b63c8f4d3d5e82c3c8eae33`。GUI 启动时自动选择空闲的
TCP 串口和 QMP 端口、生成 TF 清单、启动 QEMU，并在退出时终止自己的 QEMU Job Object。

无 GUI 自动场景：

```powershell
pc_simulator/qemu/run_scenario.ps1 smoke.d991
pc_simulator/qemu/run_scenario.ps1 memory_profile.d991
pc_simulator/qemu/run_scenario.ps1 memory_resilience.d991 -FullTrace
$env:D991_QEMU_EEPROM = 'temp'
pc_simulator/qemu/run_scenario.ps1 eeprom_profile.d991
Remove-Item Env:D991_QEMU_EEPROM
```

场景支持 `KEY`、`WAIT_EXPR`、`WAIT_RESULT`、`COMMAND`、`SLEEP`、`RESET`、`EXPECT_CONNECTED`、
`EXPECT_POOL_LE`、`WAIT_POOL_EQ`、`EXPECT_POOL_PEAK_GE`、`EXPECT_POOL_LARGEST_GE`、
`EXPECT_POOL_FAILURES_EQ` 和 `EXPECT_STACK_GE`，失败返回非零退出码。场景默认启用 QEMU `-icount`
确定性执行。`D991_QEMU_EEPROM=temp` 创建临时 32 KiB EEPROM 镜像并在 QEMU 完全退出后删除；已有正式
镜像只有显式使用 `temp` 时才会被当作测试文件清理。

## 日志和控制

每次运行在可执行文件同级 `logs` 生成：

| 文件 | 内容 |
|---|---|
| `qemu_protocol.log` | 带主机毫秒时间戳的全部 UART RX/TX；首行包含 PID、串口、QMP 和 ELF 路径 |
| `qemu_frames.log` | 完整十六进制 framebuffer；协议日志仅保留帧长度和 CRC32 摘要，便于阅读 |
| `qemu_guest.log` | QEMU `guest_errors`；`-FullTrace` 时增加异常、IRQ 和 CPU reset |
| `qemu_process.log` | QEMU 进程 stdout/stderr 与启动错误 |

ARM 到主机的主要记录为 `READY`、`FRAME`、`STATE`、`UI`、`STACK`、`MEM`、`LOG`、`ACK` 和
`ERROR`。`FRAME` 固定为 3072 个十六进制字符；`UI` 中表达式和结果使用 UTF-8 字节十六进制编码。
主机命令均为 `D991|1|CMD|...`。

`MEM` 格式为 `used|peak|capacity|allocations|eeprom|largest_free|free_fragments|failures`；前三个旧字段保持
兼容。`MEMTEST|MAX_VM` 由 `VmTask` 实际申请并释放 32 KiB 代码上限对应的完整运行块，
`EXTENSION|index` 用于自动场景启动真实扩展。两者只存在于 QEMU 测试协议，不进入 F407 用户菜单。

可注入 `FAULT|OOM`、`FAULT|EEPROM_OFF`、`FAULT|ASSERT` 和 `FAULT|USAGE`。HardFault、MemManage、
BusFault 与 UsageFault 会记录堆栈寄存器、CFSR、HFSR、MMFAR 和 BFAR。`ASSERT`/`USAGE` 是终止场景，
应单独运行并由超时器回收 QEMU。

协议日志可转换为可重放场景：

```powershell
pc_simulator/qemu/record_to_scenario.ps1 `
  -ProtocolLog pc_simulator/build/logs/qemu_protocol.log `
  -OutputScenario pc_simulator/qemu/scenarios/replay.d991
pc_simulator/qemu/run_scenario.ps1 replay.d991
```

QMP 端口写在协议日志首行，可用标准 QMP 客户端暂停、继续、复位、查询和退出。GDB 模式：

```powershell
pc_simulator/qemu/run_qemu.ps1 -Gdb -GdbPort 3333
arm-none-eabi-gdb pc_simulator/qemu/build/D991_QEMU.elf
```

在 GDB 中执行 `target extended-remote localhost:3333` 后可检查任务、反汇编和异常现场。

## TF、EEPROM 和内存

`tf_card/D991/PROGRAMS/*.BIN` 在每次 MCU 复位时生成只读清单并扫描一次。扩展未进入时不分配 VM 或代码
缓存；进入时从 40 KiB 共享池按实际代码长度申请，结束、切换、异常、复位和关机均清零释放。程序注册表
仅在发现有效扩展时保留。EEPROM 不存在时 scratch 分配次数为零；存在时保存/加载和 KV 临时记录按需
申请并立即释放。6416 B 完整保存等待 VM 运行块释放，2048 B KV scratch 可与最大扩展并存。

QEMU 侧测得的运行数值：有效扩展注册表常驻后空闲
`MEM=2656|2720|40960|2|0|38304|1|0`；运行普通扩展后峰值 5472 B，最大 32 KiB VM
内存测试峰值 38208 B，均恢复到 2656 B；EEPROM 启动/保存峰值 9088 B。UI 任务为
2048 words，以覆盖公式/LaTeX 渲染路径；压力场景最低空闲栈为 Control 76、UI 1829、VM 68、
Storage 156 words。QEMU 与 F407 的 Storage 栈保持 192 words，仍超过场景要求的 128 words。
