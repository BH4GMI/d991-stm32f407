# 程序记录（调试与修正）

本页为早期时钟与 HardFault 调查。2026-11-19 的编程与复位结果见 [维护交接](../docs/DOCUMENTATION.md#验证与实机记录)。

对象：D991 屏幕测试固件与完整固件的时钟配置
调试器：Keil CMSIS-DAP_CZ（VID:PID `c251:f001`），SWD，OpenOCD 0.11 + gdb-multiarch
工具链：`arm-none-eabi-gcc 10.3-2021.07`（Ubuntu 22.04 软件源，apt 使用清华镜像）

## 现象

首板上电烧录后，固件进入 `HardFault_Handler`；`D991_LCD_TEST` 与 IO 翻转测试固件
表现一致，排除测试程序本身的问题。

## 定位过程

1. 用 GDB 硬件断点逐段跟踪：
   - `main` ✅
   - `HAL_RCC_OscConfig` ✅（PLL 能锁定）
   - `HAL_RCC_ClockConfig` ❌ 之后 CPU 跳到 `0x08030100` / `0x08000fe4` / `0x080015a0`
     等非法地址，未返回 `main`，随后进入 HardFault。
2. 异常寄存器：
   - `CFSR = 0x00010000`（UNDEFINSTR，未定义指令）
   - `HFSR = 0x40000000`（FORCED）
   即切到 PLL 后 flash 取指拿到错误数据。
3. 配置本身正确：
   - `FLASH_ACR = 0x00000705`（LATENCY=5、预取/缓存已开）
   - `RCC_CR = 0x03005c83`（PLLON=1、PLLRDY=1）
   - `RCC_CFGR` 的 SW/SWS/HPRE/PPRE 与代码一致。
4. 交叉验证：烧录 Windows 预构建的 `D991_LCD_TEST.elf`，同样在
   `HAL_RCC_ClockConfig` 后 HardFault → 排除 Linux 工具链差异。
5. 时钟档位验证：

| 时钟配置 | 结果 |
|---|---|
| HSI 16 MHz 直跑 | ✅ 正常 |
| HSI→PLL 84 MHz（`PLLN=168`、`FLASH_LATENCY_2`） | ✅ 正常 |
| HSI→PLL 168 MHz（`PLLN=336`、`FLASH_LATENCY_5`） | ❌ HardFault |

## 结论

本板 MCU 无法稳定运行在 168 MHz，切时钟瞬间 flash 取指错误并 HardFault；
16 MHz 直跑与 84 MHz PLL 均正常。按 STM32F407 数据手册，168 MHz 需要
`VDD ≥ 2.7 V`，因此最可能是板子供电低于 2.7 V 门槛（或供电偏弱/去耦不足）。

小固件（IO 翻转、`D991_LCD_TEST`）在 84 MHz 下稳定，但**完整固件 `D991_F407`
在 84 MHz 下仍会偶发 HardFault**：GDB 跟踪发现故障点不固定，分别出现在
`HAL_SPI_TransmitReceive`、`HAL_IncTick`、`send_command` 等不同函数，且都是
对合法 Thumb 指令报 `UNDEFINSTR/NOCP`、PC 随机跳动，属于 flash 取指被破坏的
典型表现。因此本板供电对完整固件的 84 MHz 仍不足。

**最终采用 HSI 16 MHz 直跑（不切 PLL）作为完整固件主频。**
16 MHz 下完整固件可稳定跑完 `main → vTaskStartScheduler → UiTask → d991_lcd_refresh`
全流程，15 秒自由运行无 HardFault。外设时钟随 AHB 同步降到 16 MHz，SPI/I2C/TIM
按各自分频器工作，功能不受影响（速率降低）。

## 已验证

- IO 翻转测试固件（84 MHz）：
  `GPIOD_ODR` 每 3 秒在 `0x00 ↔ 0xFF`、`GPIOE_ODR` 在 `0x20 ↔ 0x3F` 翻转，
  PE5=1 / PE6=0 / PE7=0 保持使能。
- `D991_LCD_TEST`（84 MHz）：`main → d991_lcd_init → d991_lcd_refresh` 持续循环，
  无 HardFault；上电后「控制器全显」图样在实物屏上显示正常（用户确认）。
- 完整固件 `D991_F407`（16 MHz）：`main → vTaskStartScheduler → UiTask → d991_lcd_refresh`
  持续循环，15 秒自由运行无 HardFault。

## 修改清单

- `keil_project/Core/Src/main_lcd_test.c`：SystemClock_Config 由 168 MHz 改为 84 MHz。
- `keil_project/Core/Src/main_lcd_io_toggle_test.c`：SystemClock_Config 采用 84 MHz。
- `keil_project/Core/Src/main.c`（完整固件）：SystemClock_Config 最终采用 HSI 16 MHz 直跑。
- `keil_project/README.md`：更新系统主频说明与测试固件时钟说明。
- `FIRMWARE_HARDWARE_PLAN.md`：更新 MCU 主频与启动流程时钟说明。
- 新增本记录 `keil_project/PROGRAM_RECORD.md`。

## 烧录后按键不响应的原因（已定位）

`openocd ... program <file> verify reset exit` 里的 `reset` 选项实际执行的是
**复位并停在复位点（halt）**，OpenOCD 退出后 CPU 仍处于暂停状态：
- 屏幕仍有显示是因为 LCD 的显存是静态的，保留着最后一次写入的画面；
- CPU 没跑按键扫描，所以按键无响应；
- 手动按 ON（NRST）做硬件复位才把 CPU 释放运行。

正确做法：program 之后用 `reset run` 显式运行，而不是用 `program` 自带的 `reset`：

```text
openocd -f openocd_d991.cfg -c \
  "init; reset halt; program <file>.elf verify; reset run; shutdown"
```

## GD32_991 → STM32_991 静态移植（进行中）

- 将 `GD32_991/driver` 的可移植驱动整体合并到 `D991_STM/driver`，保留 STM32 专用
  LCD/键盘 HAL 适配器；新增公式/LaTeX/文档视图/文本引擎/IME/扩展服务/VM/内存池/
  PSRAM(驱动) 等 GD32 全部功能模块。
- `Core/Src/main.c` 采用 GD32 版裸机超级循环（无 FreeRTOS），所有 `gd32_board_*`
  调用改为 `stm32_board_*`。
- 新增 `Core/Src/stm32_board.c/.h`：实现与 GD32 相同的板级契约，引脚以 STM32 现行
  硬件为准（LCD PD0-PD7/PE0-PE7、键盘 PB/PC、EEPROM I2C3、TF SPI2、扩展 GC433
  PA4-PA6/PC6-PC7/USART6）。
- 弃用 GT21L16S2W 字库芯片与 FreeRTOS；字体跟随 GD32（内置中文 + TF VWF 回退）。
- PSRAM 本板未安装：`stm32_board_psram_bus()` 返回空总线，内存池仅用内部 SRAM；
  内部池从 576 KiB 缩小为 32 KiB，48 KiB 运行池 + 8 KiB 代码缓存放入 CCM（64 KiB）。
- 链接脚本新增 `CCM` 区域与 `.ccm_noinit` 段，主栈扩大到 16 KiB。
- HAL 启用 UART 模块（USART6），`stm32f4xx_hal_conf.h` 增补 `stm32f4xx_hal_uart.h`。
- 构建验证：`D991_F407` 链接通过，text≈136 KiB，SRAM 占用约 102 KiB，CCM 占用 56 KiB；
  `D991_LCD_TEST`、`D991_LCD_IO_TOGGLE`、`D991_CONTRAST_TEST` 仍可构建。
- TF 卡复用为 EEPROM：新增 `calculator_storage_tf.c/h`，把 `0:/Data/STORAGE.BIN`
  当作 32 KiB 线性 EEPROM（缺文件读为全 0，首次写自动创建）。`stm32_board_eeprom()`
  改用它，不再初始化 I2C3/AT24C256。
- SD 驱动加入写扇区（CMD24）与 `d991_sd_spi_write`；`fatfs_diskio.c` 的 `disk_write`
  改为真实写入；`ffconf.h` 打开 `_FS_READONLY=0`、`_FS_MINIMIZE=0`。
- TF 卡目录改为 Windows 可管理布局：根目录 `Program/`（放入 `.bin` 即扩展程序）与
  `Data/`（计算器自动生成的存储内容）；挂载时自动 `f_mkdir` 创建两个目录。
  程序资源路径改为 `0:/Program/RESOURCES/`，可选 VWF 字库改为 `0:/Program/Fonts/`。
- TF 卡分区适配：`fatfs_diskio.c` 现在会解析 MBR + EBR 链，按 Windows 分区编号
  找到第 10 个分区（0 基索引 9，`D991_TF_PARTITION_INDEX=9`），把该分区当作独立磁盘
  交给 FatFs；其余 Linux 分区忽略。分区 9 必须是 FAT32/exFAT——FatFs 不支持 ext4。
- 内存优化：`storage_scratch` 改为从内存池动态申请（省 6.4 KiB SRAM）；公式节点容量
  384→192（省约 5.3 KiB）；内存池内部页表按 32 KiB 池缩小（省 272 B）；`lcd` 与 `ui`
  移入 CCM（省约 6 KiB SRAM）。优化后 bss 161304→149256，SRAM 空闲约 44 KiB，
  CCM 使用约 62/64 KiB。
- 流畅性开关：`stm32_board.c` 新增 `D991_SYSCLK_MHZ`（16/48/84，默认 16）；
  `main.c` 新增 `D991_LCD_REFRESH_MODE`（默认 COMPATIBLE，可切 CONTIGUOUS）。
  硬件恢复后可先验证 48 MHz 与 CONTIGUOUS，二者叠加预计把整屏刷新从约 15-20 ms
  降到 2-3 ms。
- 待办：Keil `.uvprojx` 源列表同步、整机烧录回归（当前 MCU 已断开）、按需调整内部池大小。

## 遗留

- 完整固件在 16 MHz 下已跑通启动流程，但整机功能（键盘、EEPROM、TF、字库、计算/UI 交互）
  尚未在实物上完整回归。
- 若后续要提速，先量 VDD：≥2.7 V 才能安全跑 84 MHz，≥2.7 V 且去耦良好才考虑 168 MHz；
  恢复 168 MHz：`PLLN=336`、`FLASH_LATENCY_5`、`APB1=/4`、`APB2=/2`。
