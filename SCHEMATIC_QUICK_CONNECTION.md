# D991 原理图简易连接手册

本文件只用于快速绘制原理图。网络名保持一致，不要把 `BAT_1S`、`3V3_D` 和 `LCD_LV` 混用。

## 1. 电源总图

```text
3.7 V / 200 mAh 受保护锂电池
        |
      J_BAT
        |
反接保护 + 可恢复保险丝
        |
      BAT_1S
        |
    AP2112K-3.3
        |
      3V3_D ---------------- STM32、TF、GT21L16S2W、74AXP A侧
        |
    TLV70015
        |
      LCD_LV = 1.5 V ------- LCD VDD、74AXP B侧
```

### 1.1 电池接口

| 连接 | 网络 |
|---|---|
| J_BAT-1 | 电池正极，经反接和过流保护后为 `BAT_1S` |
| J_BAT-2 | GND |

- 使用自带过充、过放、过流和短路保护的单节锂电池。
- 最简单的输入保护：J_BAT-1 -> `F1` 可恢复保险丝 -> `D1 SS14` 正向串联 -> `BAT_1S`。D1 阳极朝电池，阴极朝 BAT_1S；F1 建议保持电流 0.5 A、动作电流约 1 A，并确认不超过电芯允许放电电流。
- `BAT_1S` 对 GND：连接器旁放 `47 uF + 100 nF`。
- 本版没有板载充电；充电前拔下 J_BAT，使用单节锂电专用充电器。

### 1.2 AP2112K-3.3，3.3 V LDO

| AP2112K 引脚 | 连接 |
|---:|---|
| 1 VIN | `BAT_1S`，旁放 `10 uF + 100 nF` 到 GND |
| 2 GND | GND |
| 3 EN | `BAT_1S`，保持使能 |
| 4 NC | 悬空 |
| 5 VOUT | `3V3_D`，旁放 `10 uF` 到 GND |

- AP2112K 不需要电感、反馈电阻或开关电源外围。
- TF 卡座旁另放 `22~47 uF`，卡座 VDD 旁仍放 `100 nF + 10 uF`。
- AP2112K 只能降压。当前正式板没有电池 ADC 或 `BAT_SENSE` 分压，低压保存/关机不由 F407 固件实现；不能把 `BAT_1S=3.0 V` 仍能输出 3.3 V 作为设计假设。

### 1.3 TLV70015DDCR，LCD 1.5 V

| TLV70015DDCR 引脚 | 连接 |
|---|---|
| 1 IN | `3V3_D`，对 GND 放 `1 uF` |
| 2 GND | GND |
| 3 EN | `3V3_D` |
| 4 NC | 悬空 |
| 5 OUT | `LCD_LV`，对 GND 放 `1 uF + 100 nF` |

`LCD_LV` 固定为 1.5 V，禁止接 1.8 V 或 3.3 V。

## 2. STM32F407VGT6 最小系统

| MCU 引脚组 | 连接 |
|---|---|
| 所有 VDD | `3V3_D`；每个引脚旁放 `100 nF` |
| VDDA | `3V3_D` 经磁珠或 10 Ohm；VDDA 对 VSSA 放 `1 uF + 100 nF` |
| 所有 VSS、VSSA | GND |
| VCAP1、VCAP2 | 各自只接一颗 `2.2 uF` 到 GND |
| MCU 的 VBAT | 经 0 Ohm 接 `3V3_D`，不要接整机 `BAT_1S` |
| BOOT0 | `100 kOhm` 下拉 GND，预留到 3V3_D 的测试焊盘 |
| NRST | `10 kOhm` 上拉 3V3_D，`100 nF` 到 GND |
| HSE/晶振 | 不安装，固件使用 HSI |
| 电池检测 | 本版无 `BAT_SENSE` 分压；PA0 不接电池 ADC |

ON 键独立连接：

```text
NRST ---- 常开 ON 按键 ---- GND
```

原键盘位置 `R0C5` 就是 ON 键，不接矩阵 R0/C5。

## 3. LCD 电平转换

使用两颗 `74AXP8T245PWJ`，TSSOP24。

两颗器件公共电源连接：

| 引脚 | 连接 |
|---:|---|
| 1 VCC(A) | `3V3_D`，旁放 `100 nF` |
| 11、12、13 GND | 全部接 GND |
| 23、24 VCC(B) | 全部接 `LCD_LV`，旁放 `100 nF` |
| 22 /OE | 低有效，控制脚侧用 `10 kOhm` 上拉到 3V3_D |

### 3.1 U_LCD_DATA，D0-D7

| 74AXP A侧 | STM32 | 74AXP B侧 | LCD |
|---|---|---|---|
| A1 pin 3 | PD0 | B1 pin 21 | D0 / FPC24 |
| A2 pin 4 | PD1 | B2 pin 20 | D1 / FPC23 |
| A3 pin 5 | PD2 | B3 pin 19 | D2 / FPC22 |
| A4 pin 6 | PD3 | B4 pin 18 | D3 / FPC21 |
| A5 pin 7 | PD4 | B5 pin 17 | D4 / FPC20 |
| A6 pin 8 | PD5 | B6 pin 16 | D5 / FPC19 |
| A7 pin 9 | PD6 | B7 pin 15 | D6 / FPC18 |
| A8 pin 10 | PD7 | B8 pin 14 | D7 / FPC17 |

```text
DIR pin 2  <- PE5，并用 10 kOhm 上拉到 3V3_D
/OE pin 22 <- PE6，并用 10 kOhm 上拉到 3V3_D
```

### 3.2 U_LCD_CTL，控制线

| 74AXP A侧 | STM32 | 74AXP B侧 | LCD |
|---|---|---|---|
| A1 pin 3 | PE0 | B1 pin 21 | CS / FPC29 |
| A2 pin 4 | PE1 | B2 pin 20 | RD / FPC25 |
| A3 pin 5 | PE2 | B3 pin 19 | WR / FPC26 |
| A4 pin 6 | PE3 | B4 pin 18 | RS / FPC27 |
| A5 pin 7 | PE4 | B5 pin 17 | RESET / FPC28 |

```text
DIR pin 2  -- 10 kOhm -- 3V3_D，固定 A -> B
/OE pin 22 <- PE7，并用 10 kOhm 上拉到 3V3_D
A6/A7/A8   -> GND
B6/B7/B8   -> 悬空
```

LCD 侧 `CS/RD/WR/RS/RESET` 各用 `10 kOhm` 上拉到 `LCD_LV`。

## 4. LCD FPC30

| FPC | 连接 |
|---:|---|
| 1、30 | NC |
| 2 V0 | `100 nF` 到 GND |
| 3 C1P、4 C1N | 两脚之间接 `100 nF` |
| 5 V1 | `100 nF` 到 GND |
| 6 C2P、7 C2N | 两脚之间接 `100 nF` |
| 8 V2 | `100 nF` 到 GND |
| 9 C3P、10 C3N | 两脚之间接 `100 nF` |
| 11 V3 | `100 nF` 到 GND |
| 12 C4P、13 C4N | 两脚之间接 `100 nF` |
| 14 V4 | `100 nF` 到 GND |
| 15 VDD | `LCD_LV=1.5 V`，旁放 `1 uF + 100 nF` |
| 16 VSS | GND |
| 17-24 | D7、D6、D5、D4、D3、D2、D1、D0 |
| 25-29 | RD、WR、RS、RESET、CS |

C1P-C4P 的四颗飞跨电容不能接地。V0-V4 的五颗电容才接地。九颗电容均用 `100 nF X7R、耐压至少 16 V`。

## 5. 键盘接口

J_KEY 使用 15 针连接器：

| J_KEY | STM32 | J_KEY | STM32 |
|---:|---|---:|---|
| 1 R0 | PB0 | 9 R8 | PB10 |
| 2 R1 | PB1 | 10 C0 | PC0 |
| 3 R2 | PB2 | 11 C1 | PC1 |
| 4 R3 | PB5 | 12 C2 | PC2 |
| 5 R4 | PB6 | 13 C3 | PC3 |
| 6 R5 | PB7 | 14 C4 | PC4 |
| 7 R6 | PB8 | 15 C5 | PC5 |
| 8 R7 | PB9 | - | - |

- C0-C5 由 F407 配置为内部上拉输入（`GPIO_PULLUP`），不要求外部上拉；仓库现有资料没有记录板上是否另装外部上拉电阻。
- R0-R8 不加外部上拉，软件配置为开漏扫描。
- R0C5 不连接，独立 ON 键直接连接 NRST 和 GND。

## 6. TF-backed 用户存储（本版无外置 EEPROM）

本版不安装 AT24C256C，PA8/PC9 保持高阻。用户状态使用 TF 卡上的
`0:/Data/STORAGE.BIN`；卡、文件或写入失败时自动回退 RAM。需要 AT24C256C 的接线时，
请将其作为独立硬件变体，不得与当前正式 F407 目标混装。

## 7. microSD，SPI2（无插卡检测）

| microSD | 连接 |
|---|---|
| 1 DAT2 | NC |
| 2 DAT3/CS | PB12，经 22-47 Ohm；`47 kOhm` 上拉 3V3_D |
| 3 CMD/MOSI | PB15，经 22-47 Ohm |
| 4 VDD | `3V3_D`，卡座旁放 `10 uF + 100 nF` |
| 5 CLK | PB13，经 22-47 Ohm |
| 6 VSS | GND |
| 7 DAT0/MISO | PB14；`47 kOhm` 上拉 3V3_D |
| 8 DAT1 | NC |
| CD 检测 | 无；当前卡座没有机械检测触点，PB11 不连接 |
| 金属外壳 | GND |

卡座信号侧增加低电容 ESD 保护。SPI2 的时钟来自 APB1（PCLK1 上限 42 MHz）：初始化阶段使用
`SPI_BAUDRATEPRESCALER_256`，初始化完成后切换到 `SPI_BAUDRATEPRESCALER_16`，100 MHz 空闲档下约为
98 kHz / 1.56 MHz，160 MHz 计算档下约为 156 kHz / 2.5 MHz。单扇区 `CMD17` 失败会释放 CS 并最多
重试三次，用于覆盖跨簇读取时的瞬态 SPI 错误。

## 8. GT21L16S2W 字库，SPI3

| GT21L16S2W | 连接 |
|---:|---|
| 1 CS# | `FONT_CS_N` -> PA7；47 kOhm 上拉 3V3_D；串 22 Ohm |
| 2 SO | `FONT_MISO` -> PC11/SPI3_MISO；串 22 Ohm |
| 3 NC | 悬空 |
| 4 GND | GND |
| 5 SI | `FONT_MOSI` -> PC12/SPI3_MOSI；串 22 Ohm |
| 6 SCLK | `FONT_SCK` -> PC10/SPI3_SCK；串 22 Ohm |
| 7 HOLD# | 2 kOhm 上拉 3V3_D，不接 MCU |
| 8 VDD | 3V3_D；引脚旁 100 nF + 1 uF 到 GND |

使用 SOP8-A 封装。SPI3 与 TF 的 SPI2 完全独立；字库详细布局和上板检查见
[`GT21L16S2W_HARDWARE_CONNECTION.md`](GT21L16S2W_HARDWARE_CONNECTION.md)。

## 9. GC433-TC038 专用预留，可不装

| 网络 | STM32 | GC433-TC038 |
|---|---|---|
| `RADIO_EN` | PA3 | 负载开关 EN，不接模块引脚 |
| `RADIO_CE` | PA4 | pin 6 CE |
| `RADIO_MRST_N` | PA5 | pin 1 MRST |
| `RADIO_IO` | PA6 | pin 7 I/O |
| `RADIO_UART_TX` | PC6 / USART6_TX | pin 4 RX |
| `RADIO_UART_RX` | PC7 / USART6_RX | pin 5 TX |
| `RADIO_3V3` | 受控 3.3 V | pin 2 VCC |
| GND | GND | pin 3、pin 9 GND |
| NC | - | pin 8 ANT；使用模块自带 IPEX 座 |

模块通过受控负载开关取得 `RADIO_3V3`。未安装无线模块时模块、IPEX 天线和相关电源器件可 DNP；
`RADIO_EN` 必须有 100 kOhm 下拉。只画 GC433-TC038 九脚封装，不画 CC1101 排针、`J_RADIO_EXP`、
其他通用扩展接口。PA7 已固定为 `FONT_CS_N`，不得再接无线网络。

## 10. SWD 接口

| J_SWD | 连接 |
|---:|---|
| 1 | `3V3_D` / VTref |
| 2 | PA13 / SWDIO |
| 3 | GND |
| 4 | PA14 / SWCLK |
| 5 | GND |
| 6 | NRST |

## 11. 绘图完成后检查

1. `BAT_1S` 只能进入 AP2112K-3.3，不能直接接 MCU 或 LCD。
2. MCU 全部工作电源为 `3V3_D`。
3. LCD VDD、LCD 侧上拉和两颗 74AXP 的 VCC(B) 全部为 `LCD_LV=1.5 V`。
4. 74AXP 的 VCC(B) 两个引脚、GND 三个引脚必须全部连接。
5. LCD 四颗 P/N 飞跨电容不接地，V0-V4 五颗电容接地。
6. VCAP1、VCAP2 各自只接 2.2 uF，不接其他网络。
7. ON 键只接 NRST/GND，不接键盘矩阵。
8. 所有 IC 电源脚旁都有 100 nF 去耦。
9. GT21L16S2W 使用 SOP8-A；pin 3 NC、pin 7 经 2 kOhm 上拉、pin 8 旁有 100 nF + 1 uF。
10. `FONT_CS_N` 只接 PA7，`FONT_SCK/MISO/MOSI` 只接 PC10/PC11/PC12，不与 TF SPI2 短接。
