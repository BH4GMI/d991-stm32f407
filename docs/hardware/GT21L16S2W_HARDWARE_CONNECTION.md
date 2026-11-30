# GT21L16S2W 字库芯片连接手册

## 1. 选型结论

D991 新增 `GT21L16S2W`，封装采用 `SOP8-A`（本体约 4.90 mm x 3.90 mm，1.27 mm 引脚间距）。
芯片工作电压为 2.7-3.6 V，直接使用 `3V3_D`，不经过 LCD 的 1.5 V 电源或电平转换器。

本型号提供 12 x 12、16 x 16 GB2312 汉字、ASCII 字符和 Unicode/GB2312 转换表，点阵排列为
`W`（横置横排）。芯片还有 `0x78000-0x7FFFF` 的 32 KiB 可擦写区，但 D991 固件将整颗字库芯片
按只读资源使用，不把该区域作为设置、程序数据或 EEPROM 的替代存储。

## 2. MCU 接口

字库使用独立 `SPI3`，不与只在复位时扫描的 TF 卡 `SPI2` 共用总线。这样无需在 TF 和字库之间
切换 SPI 模式，也不会让 UI 字形读取与 `SdTask` 发生总线竞争。

| GT21L16S2W | 网络 | STM32F407VGT6 | 连接要求 |
|---:|---|---|---|
| 1 `CS#` | `FONT_CS_N` | PA7 | 47 kOhm 上拉到 `3V3_D`；可串 22 Ohm，串阻靠 MCU |
| 2 `SO` | `FONT_MISO` | PC11 / SPI3_MISO | 可串 22 Ohm，串阻靠字库芯片 |
| 3 `NC` | - | - | 明确 NC，不接地、不接电源 |
| 4 `GND` | GND | - | 接连续地平面 |
| 5 `SI` | `FONT_MOSI` | PC12 / SPI3_MOSI | 串 22 Ohm，串阻靠 MCU |
| 6 `SCLK` | `FONT_SCK` | PC10 / SPI3_SCK | 串 22 Ohm，串阻靠 MCU |
| 7 `HOLD#` | `FONT_HOLD_N` | - | 按规格书用 2 kOhm 上拉到 `3V3_D`，不接 MCU |
| 8 `VDD` | `3V3_D` | - | 引脚旁放 100 nF + 1 uF 到 GND |

`PA7` 只作为字库片选，不再是无线备用引脚。GC433 仍只使用 PA4、PA5、PA6、PC6 和 PC7，
两个子系统没有引脚冲突。

## 3. 电气与时序

- SPI 使用 MSB first。芯片在 SCLK 上升沿采样 `SI`，下降沿更新 `SO`；按厂家 STM32F4
  参考驱动配置为 SPI Mode 0（CPOL=0、CPHA=0）。
- SPI3 初始设置为 10.5 MHz，低于规格书的 45 MHz 上限。完成板级波形验证前不提高频率。
- 上电后至少等待 300 us 才允许拉低 `FONT_CS_N`。
- 普通读取发送 `0x03 + 24 位地址`；快速读取发送 `0x0B + 24 位地址 + 1 字节 dummy`。
- 软件关机前发送 `0xB9` 进入深度睡眠并等待至少 25 us；冷启动或恢复访问前发送 `0xAB`，
  保持 CS 高电平并等待至少 25 us。
- 规格书给出的最大工作电流为 30 mA，深度睡眠电流最大 8 uA。电源预算和 Standby 验收需计入该负载。

## 4. PCB 布局

- U_FONT 靠近 F407 的 PC10-PC12 一侧，100 nF 去耦距离 VDD/GND 引脚尽量短；1 uF 紧邻放置。
- `FONT_SCK` 走线最短，不与 LCD `WR`、TF `SCK` 或无线天线馈线长距离平行。
- 四根 SPI 信号保持连续参考地，不跨地分割；该板内接口不需要 ESD 器件。
- 预留 `FONT_CS_N`、`FONT_SCK`、`FONT_MISO`、`FONT_MOSI` 和 GND 测试点。
- SOP8-A 与 SOP8-B 外形不同，封装必须按采购料号 `GT21L16S2W` 的 SOP8-A 尺寸核对，不能混用宽体焊盘。

## 5. 原理图新增器件

| 建议位号 | 数值/型号 | 封装 | 数量 |
|---|---|---|---:|
| U8 | GT21L16S2W | SOP8-A / SOIC-8 3.9 mm | 1 |
| C34 | 100 nF, X7R | 0603 | 1 |
| C35 | 1 uF, X5R/X7R | 0603 | 1 |
| R19 | 2 kOhm | 0603 | 1 |
| R20 | 47 kOhm | 0603 | 1 |
| R21-R24 | 22 Ohm | 0603 | 4 |

若实际原理图已有相同位号，按当前最高位号顺延，网络名和连接关系保持不变。

## 6. 上板验证

1. 不装 U8 时确认 `FONT_CS_N` 为高，SPI3 不影响 LCD、键盘、TF、EEPROM 或 GC433 预留网络。
2. 装 U8 后确认 VDD 为 3.3 V、去耦回路无异常温升，CS 在上电 300 us 内保持高电平。
3. 以低速读取规格书给出的 ASCII `A` 8 x 16 校验数据：
   `00 10 28 28 28 44 44 7C 82 82 82 82 00 00 00 00`。
4. 启动 UI，验证厂家 `UnicodeToGB2312()` 与 `gt_12_GetData()` 能正确显示菜单中的 12 x 12
   中文；确认 W 横置横排无需转置即可送入逐行 MSB-first 渲染器。
5. 断开 MISO 或移除 U8，确认探测/读取失败会回退到固件内置中文，不死机、不阻塞 UI。
6. 测量正常读取、CS 高电平待机和 `0xB9` 深度睡眠电流，并验证软件关机后 SPI3 无活动。

厂家 API 文件位于 `third_party/genitop/GT21L16S2W`。最终硬件与工具链冻结后，用 MindCraft
导入 `keil_project/D991_F407.uvprojx`，选择 ARM、GT21L16S2W 并重新生成 `.h/.lib`；不得使用
GT21L16S2Y 或其他型号库替代。

规格依据：[`datasheets/GT21L16S2W.pdf`](../../datasheets/GT21L16S2W.pdf)。
