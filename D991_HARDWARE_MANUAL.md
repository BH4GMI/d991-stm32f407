# D991 主板硬件手册

## 1. 用途与设计边界

本文是 D991 的主板级硬件连接手册，覆盖 STM32F407VGT6、原装 D991 LCD、碳膜键盘、TF 卡、SWD 调试以及预留的 GT21L16S2W 字库和 433 MHz 无线模块。当前正式 F407 板不安装外置 AT24C256C，TF 卡座也没有 CD 机械触点；文中标为“硬件变体”的段落不属于当前固件目标。原理图、PCB 和上板测试均以本文的网络名和引脚分配为准。

| 项目 | 当前结论 | 处理要求 |
|---|---|---|
| MCU | STM32F407VGT6，3.3 V 数字域 | 固定 |
| LCD | FXD1926304 / D991CN-1，192 x 63，有 192 x 64 显存 | 固定接口，控制器按 IST3020 兼容处理 |
| LCD 供电 | `LCD_LV=1.5 V` | 使用独立 1.5 V LDO，禁止接 1.8 V 或 3.3 V |
| 键盘 | 9 x 6 碳膜矩阵 49 键，另有 1 个独立 ON 硬复位键 | 固定 |
| EEPROM | 本版不安装（I2C3 仅保留硬件变体） | 用户状态使用 TF `0:/Data/STORAGE.BIN`，卡或文件不可用时回退 RAM |
| TF | microSD，SPI 模式 | 固定 |
| 字库 | GT21L16S2W，SOP8-A，SPI3（硬件预留） | 当前 GNU F407 固件不初始化 SPI3，中文使用内置字库和 TF VWF |
| 433 MHz | GC433-TC038 专用硬件预留 | 默认断电，不安装模块，不启用驱动 |
| 输入电源/电池 | 单节 3.7 V、200 mAh 锂电池 | 受保护电池经 `AP2112K-3.3` 产生 3.3 V |

## 2. 电源树与地策略

```text
单节 3.7 V / 200 mAh 受保护锂电池
        |
        +-- 反接保护、过流保护 --> BAT_1S --> AP2112K-3.3 --> 3V3_D ------------+
                                                           |       |           |
                                                         F407   microSD/GT21L16S2W/受控 433
                                                           |
                                                           +-- TLV70015 --> LCD_LV=1.5 V
                                                                                |
                                                                  LCD VDD、LCD 电平转换 B 侧

所有地：单一连续 GND 平面；LCD、TF 与射频的高频回流各自就近闭合。
```

### 2.1 3.3 V 数字电源

- `3V3_D` 是 F407、TF、GT21L16S2W、SWD、433 MHz 负载开关输入和 LCD 转换器高压侧的唯一逻辑电源。
- `AP2112K-3.3` 从 `BAT_1S` 产生固定 3.3 V。VIN 接 `BAT_1S`，VOUT 接 `3V3_D`，EN 接 `BAT_1S` 保持常开；不需要电感、反馈电阻或 PS/SYNC 连接。VIN 旁放 `10 uF + 100 nF`，VOUT 旁放 `10 uF`，均使用低 ESR 陶瓷电容。
- AP2112K 是 LDO，不具备升压能力。电池电压必须高于 3.3 V 加上负载压差；当前正式板没有电池 ADC，低压保存/关机策略不由 F407 固件实现，不能把软件阈值当作硬件保护。
- ON 键只连接 MCU `NRST`。AP2112K EN 常开，因此不能依赖关闭稳压器实现关机；软件关机通过关闭外设、LCD 和 TF 后让 F407 进入 Standby 完成。
- TF 卡座旁额外放 `22~47 uF` 储能电容，433 MHz 模块的 `RADIO_3V3` 仍需单独受控。AP2112K 最大输出能力和热耗散必须按实测整机峰值确认，禁止把 3.3 V 负载扩展到超出其封装散热能力。
- 每个 IC 电源脚附近放置 100 nF X7R；每个功能区放置 1 uF；3V3_D 入口放置至少 10 uF。去耦电容电源引脚至 GND 的回路必须短于电源主干。
- LCD 的低压电源不得由 3V3_D 直接连接。`TLV70015` 固定产生 1.5 V，并只连接 LCD VDD 和相应电平转换器低压侧。

### 2.2 锂电池供电与保护

- 电池为单节锂离子/锂聚合物电芯，标称 3.7 V、容量 200 mAh、充满电压 4.2 V。必须使用自带过充、过放、过流和短路保护的电池包，不能只依赖软件保护。
- 电池通过防反插两针连接器 `J_BAT` 接入。正极先经过低压降反接保护和按电芯允许放电电流选型的可恢复保险丝，再形成 `BAT_1S`；负极直接接 GND。连接器丝印必须明确正负极。
- `BAT_1S` 的电气范围为 3.0 V 至 4.2 V，但 AP2112K 稳压工作范围按 `3.45~4.2 V` 设计。AP2112K 输入附近放 `10 uF + 100 nF`，3V3_D 输出附近放 `10 uF`，连接器附近再放 `47 uF` 低 ESR 储能电容，以承受 TF 插入和读取瞬态负载。
- 当前正式板没有 `BAT_SENSE` 分压或 PA0 ADC 连接；固件不显示电池电压，也不按电池电压自动关机。
- 若电池需要充电，必须从 `J_BAT` 断开并使用与该电芯匹配的单节锂电专用充电器；禁止将未经管理的 5 V 电源直接接到电池或 `BAT_1S`。
- 200 mAh 电池只适合短时 TF 访问和间歇无线收发。固件关机前必须卸载 TF、关闭无线负载并进入 STM32 Standby；未插 TF 卡且未安装无线模块时，整机待机电流以低于 100 uA 为验收目标，插卡状态必须另外实测。

### 2.3 接地与布局原则

- 使用完整 GND 平面，避免在 F407、LCD FPC、TF 卡座和无线模块下切割地平面。
- LCD 电荷泵电容回流仅在 FPC 附近闭合，不让其穿过 F407、TF 或无线天线区域。
- TF 卡座、外接无线接口和 SWD 接口的地脚必须紧邻信号脚，并预留接地测试点。
- 无线天线净空、匹配网络和地过孔围栏按 [`RADIO_433_HARDWARE_CONNECTION.md`](RADIO_433_HARDWARE_CONNECTION.md) 执行。

## 3. STM32F407VGT6 最小系统

### 3.1 供电、复位与启动

| 网络/引脚 | 推荐连接 | 必装元件与规则 |
|---|---|---|
| 所有 `VDD` | `3V3_D` | 每个 VDD 各 100 nF；MCU 周边另放 4.7 uF |
| `VDDA` | 从 `3V3_D` 经磁珠或 10 Ohm 引入 | VDDA 处 100 nF + 1 uF 到 `VSSA`；VSSA 就近接 GND 平面 |
| `VCAP_1`、`VCAP_2` | 各自仅接 2.2 uF 低 ESR 电容至 GND | 不得接 3.3 V、不得给外部负载供电 |
| `VBAT` | 经 0 Ohm 接 `3V3_D` | 这是 STM32 的 RTC/备份域供电，不是整机锂电池网络；整机电池网络统一命名为 `BAT_1S` |
| `NRST` | 10 kOhm 上拉 `3V3_D`，ON 按钮 `SW_ON` 直接接 GND | 100 nF 到 GND；SWD 接口同时引出 NRST；SW_ON 不接键盘矩阵 |
| `BOOT0` | 100 kOhm 下拉 GND | 预留跳帽或测试焊盘到 3V3_D，正常运行保持低 |
| HSE | 当前固件使用 HSI + PLL | HSE 及晶振不装；若以后改用外部晶振，按 F407 数据手册补齐器件 |

### 3.2 SWD 下载与调试接口

使用 1 x 6、2.54 mm `J_SWD`，丝印标明 1 脚：

| J_SWD 针脚 | 网络 | F407 引脚 |
|---:|---|---|
| 1 | `3V3_D` / VTref | - |
| 2 | `SWDIO` | PA13 |
| 3 | GND | - |
| 4 | `SWCLK` | PA14 |
| 5 | GND | - |
| 6 | `NRST` | NRST |

SWDIO/SWCLK 走线短、远离 LCD 8080 数据线和无线天线；不为这两个引脚分配其他外设。烧录时调试器仅使用目标板 `3V3_D` 作为电平参考，是否由调试器供电必须由跳帽明确选择，禁止两个电源硬并联。

## 4. 固定 MCU 引脚表

| 功能 | F407 引脚 | 网络/方向与范围 |
|---|---|---|
| LCD D0-D7 | PD0-PD7 | 经双电源电平转换器至 LCD D0-D7 |
| LCD CS/RD/WR/RS/RESET | PE0/PE1/PE2/PE3/PE4 | 经低压电平转换器至 LCD |
| LCD 数据方向/OE | PE5/PE6 | 控制 LCD 数据收发器 DIR、低有效 OE |
| LCD 控制 OE | PE7 | 控制 LCD 控制线转换器低有效 OE |
| 键盘 R0-R8 | PB0/PB1/PB2/PB5-PB10 | 开漏行扫描输出；R0C5 不连接 |
| 键盘 C0-C5 | PC0-PC5 | F407 内部上拉输入 |
| EEPROM SCL/SDA | PA8/PC9，I2C3 | 本版保持高阻，仅硬件变体使用 |
| TF CD | 无 | 卡座没有机械检测触点，固件只依赖挂载结果 |
| TF CS/SCK/MISO/MOSI | PB12/PB13/PB14/PB15，SPI2 | 3.3 V SPI |
| 字库 CS/SCK/MISO/MOSI | PA7/PC10/PC11/PC12，SPI3 | 3.3 V SPI，独立于 TF；硬件预留，固件不使用 |
| GC433 电源使能 | PA3 | `RADIO_EN`，控制 `RADIO_3V3` 负载开关，默认低电平关闭 |
| GC433 CE/MRST/I/O | PA4/PA5/PA6 | 模块 pin 6/pin 1/pin 7；仅硬件预留 |
| GC433 UART | PC6/PC7，USART6 | TX 接模块 RX，RX 接模块 TX；仅硬件预留 |
| 电池电压检测 | PA0 / ADC1_IN0 | 不连接；本板无 `BAT_SENSE` 分压 |
| SWDIO/SWCLK | PA13/PA14 | 调试接口 |

`PB6/PB7` 已属于键盘矩阵，禁止把默认 I2C1 改接到这两个引脚。`PC0-PC5` 已属于键盘列，禁止与 TF CD 或其他输入复用。`PA7` 固定为字库 `FONT_CS_N`，不属于 GC433 预留。

### 4.1 电池电压检测

当前正式板不安装 `BAT_SENSE` 分压，PA0 保持未连接；不得把 `BAT_1S` 直接接入 F407 ADC。若制作带电池监测的硬件变体，必须另行加入分压、校准和低压策略，不能据此修改当前固件基线。

## 5. LCD 屏幕与外围电路

### 5.1 已确认规格和绝对限制

- LCD 型号标识：`FXD1926304`，模块/COG 标识 `FXDM80427GGFN, D991CN-1`。
- 有效显示 192 x 63；显存结构 192 x 64；接口为 8 位 Intel 8080 并口。
- 原机测得 LCD `VDD/VIO` 约 1.5 V；项目固定使用 1.5 V，3.3 V 已观察到显示异常。因此 F407 的任何 GPIO 不能直接接 LCD 数据/控制线。
- 首次点亮使用可调限流电源验证 1.5 V 工作电流；正式供电仅允许使用 `TLV70015` 产生的 1.5 V。

### 5.2 FPC 30 针连接

| FPC | 信号 | 硬件连接 |
|---:|---|---|
| 1 | NC | 不连接 |
| 2 | V0 | C5 100 nF 至 VSS |
| 3 | C1P | C1 100 nF 至 FPC 4 |
| 4 | C1N | C1 100 nF 至 FPC 3 |
| 5 | V1 | C6 100 nF 至 VSS |
| 6 | C2P | C2 100 nF 至 FPC 7 |
| 7 | C2N | C2 100 nF 至 FPC 6 |
| 8 | V2 | C7 100 nF 至 VSS |
| 9 | C3P | C3 100 nF 至 FPC 10 |
| 10 | C3N | C3 100 nF 至 FPC 9 |
| 11 | V3 | C8 100 nF 至 VSS |
| 12 | C4P | C4 100 nF 至 FPC 13 |
| 13 | C4N | C4 100 nF 至 FPC 12 |
| 14 | V4 | C9 100 nF 至 VSS |
| 15 | VDD | `LCD_LV`，首次 1.5 V 限流 |
| 16 | VSS | GND |
| 17-24 | D7-D0 | 分别接 F407 PD7-PD0 经 U_LCD_DATA 后的低压侧 |
| 25 | RD | PE1 经 U_LCD_CTL 低压侧 |
| 26 | WR | PE2 经 U_LCD_CTL 低压侧 |
| 27 | RS | PE3 经 U_LCD_CTL 低压侧 |
| 28 | RESET | PE4 经 U_LCD_CTL 低压侧 |
| 29 | CS | PE0 经 U_LCD_CTL 低压侧 |
| 30 | NC | 不连接 |

`C1-C9` 全部使用 100 nF X7R，额定电压至少 16 V，紧贴 FPC 放置。C1-C4 是跨接电容，只连接相应 P/N 对，不能接地；C5-C9 从 V0-V4 接至 VSS。FPC 15/16 附近额外放 100 nF 和 1 uF 的 `LCD_LV` 去耦位。

### 5.3 低压电平转换器

```text
F407 3V3_D                                      LCD_LV（固定 1.5 V）
PD0-PD7 --- U_LCD_DATA A[0:7] <-------------> B[0:7] --- FPC D0-D7
PE5 -------- U_LCD_DATA DIR
PE6 -------- U_LCD_DATA /OE

PE0-PE4 --- U_LCD_CTL A[0:4] ----------------> B[0:4] --- FPC CS/RD/WR/RS/RESET
3V3_D --10k-- U_LCD_CTL DIR（固定 A->B）
PE7 -------- U_LCD_CTL /OE（低有效，10k 上拉 3V3_D）
```

- `U_LCD_DATA` 使用 `74AXP8T245PWJ`：VCCA=`3V3_D`，VCCB=`LCD_LV`，A1-A8 接 PD0-PD7，B1-B8 接 FPC D0-D7。PE5 高电平为 A->B 写方向、低电平为 B->A 读方向；PE6 接低有效 `/OE`，并用 10 kOhm 上拉到 `3V3_D`，确保复位时关闭输出。
- `U_LCD_CTL` 使用第二颗 `74AXP8T245PWJ`：VCCA=`3V3_D`，VCCB=`LCD_LV`，A1-A5 接 PE0-PE4，B1-B5 接 CS/RD/WR/RS/RESET；DIR 用 10 kOhm 上拉到 `3V3_D` 固定 A->B，PE7 接低有效 `/OE` 并用 10 kOhm 上拉到 `3V3_D`。未使用的 A6-A8 接 GND，B6-B8 悬空。
- 两颗转换器的 VCCA、VCCB 各放一颗 100 nF 去耦，分别回到 GND；不能把 VCCB 接 3.3 V。
- LCD 侧 CS、RD、WR、RESET 各预留 10 kOhm 上拉到 `LCD_LV`，保证 F407 复位/收发器关闭时总线空闲。RS 依驱动默认状态可预留同类上拉位。
- 只写方案可不装数据总线双向功能；软件与硬件接口保留读取能力，因此保持双向收发器和 RD。
- 不使用依靠弱上拉的 MOSFET/I2C 电平转换板驱动 8080 并口。

### 5.4 LCD_LV 降压电源

使用 `TLV70015` 固定 1.5 V LDO：IN 接 `3V3_D`，OUT 为 `LCD_LV`，GND 接公共地，EN 接 `3V3_D`；IN 和 OUT 各放 1 uF，OUT 再放 100 nF。不得改装 `TLV70018` 或把 `LCD_LV` 短接到 3.3 V。首次上板仍应断开 LDO 输出跳线，使用限流实验电源在 1.5 V 验证工作电流后再闭合跳线。

`LCD_LV` 同时连接 FPC 15、两颗 74AXP 转换器的 VCCB 和 LCD 侧控制线上拉。F407、转换器和 LCD 必须共地。不得用串联电阻、电阻分压、稳压二极管、TXS/TXB 自动方向转换器或常见 MOSFET I2C 转换板替代上述电路。

### 5.5 LCD 上板顺序

1. 断开 F407 与 LCD 的电平转换器输出，确认 FPC 1-16 电容连接正确。
2. 仅给 `LCD_LV` 供电，从 1.5 V 开始限流，确认无异常电流，再测 V0-V4。
3. 连接电平转换器，确认 LCD 侧 D0-D7、CS、RD、WR、RS、RESET 电平均不超过 `LCD_LV`。
4. 再运行现有初始化序列和全屏清零，抓取 WR、CS、RS 和数据总线波形。
5. 若显示异常，先回到 1.5 V、逐项验证电荷泵电容和数据位序；不得直接提高到 3.3 V 试错。

详细屏幕资料见 [`SCREEN_D991_LCD.md`](SCREEN_D991_LCD.md) 和 [`LCD_PERIPHERAL_CIRCUIT.md`](LCD_PERIPHERAL_CIRCUIT.md)。

## 6. 碳膜键盘

### 6.1 接口与网络

键盘采用 9 x 6 坐标框架，其中 `R0C5` 已剥离为独立 ON 硬复位键，不进入 `J_KEY` 行列网络；下半区每行第 5 列为空，`55/65/75/85` 也必须在软件中屏蔽。因此矩阵有 49 个有效按键。使用 `J_KEY` 1 x 15 连接器或等效 FPC，按下表顺序排列，禁止交叉：

| J_KEY 针脚 | 网络 | F407 引脚 | J_KEY 针脚 | 网络 | F407 引脚 |
|---:|---|---|---:|---|---|
| 1 | R0 | PB0 | 9 | R8 | PB10 |
| 2 | R1 | PB1 | 10 | C0 | PC0 |
| 3 | R2 | PB2 | 11 | C1 | PC1 |
| 4 | R3 | PB5 | 12 | C2 | PC2 |
| 5 | R4 | PB6 | 13 | C3 | PC3 |
| 6 | R5 | PB7 | 14 | C4 | PC4 |
| 7 | R6 | PB8 | 15 | C5 | PC5 |
| 8 | R7 | PB9 | - | - | - |

列线 C0-C5 由 F407 配置为内部上拉输入（`GPIO_PULLUP`），不需要外部上拉电阻；行线由 F407 配置为开漏输出，未选行释放为高阻，选中行拉低。无需在矩阵中增加隔离二极管，软件不接受新的同时多键输入，以避免无二极管矩阵的鬼键。

`SW_ON` 是常开按键，两个端子直接连接 `NRST` 与 GND；按下时产生 MCU 硬复位。它不经过 R0、C5 或扫描器。硬复位后固件重新启动并重新挂载 TF；TF 上的 `Data/STORAGE.BIN` 可恢复持久状态，没有卡时继续使用 RAM。

### 6.3 关机与重新启动时序

`SHIFT + AC` 不是切断主电源，而是受控低功耗关机：`Legacy` 任务先拒绝新的矩阵事件并停止刷新 LCD 显示；存储层对已挂载 TF 同步写入 `Data/STORAGE.BIN`，卡、文件或写入失败时降级为 RAM 工作且不阻止关机。保存完成后，LCD 依次接收 `0xAE`（Display OFF）和 IST3020 `0xA9`（Power Save, sleep），随后保持总线静默至少 100 ms；F407 释放键盘行线并关闭 SysTick，进入 Standby。

Standby 后矩阵的 R0-R8/C0-C5 没有唤醒职责，任意矩阵按键均不可重新开机。唯一的用户唤醒源是 `SW_ON` 把 `NRST` 拉低，它导致完整 MCU 复位，因此不会从停机点继续执行：时钟、LCD、TF 挂载和程序扫描全部按冷启动顺序重新建立。此过程不清除 TF 上已有的用户状态，也不等同于恢复出厂设置。

### 6.2 碳膜按键 PCB 规则

- 按键为碳膜导电粒连接喷锡焊盘。当前板可用于功能验证，但长期可靠性优先选用沉金或专用碳浆触点，不建议打磨喷锡焊盘。
- 按键焊盘保持清洁、无助焊剂和手汗残留；触点区不铺阻焊文字、不打过孔、不放测试点。
- 行列走线避免长距离并行，必要时以地线隔开；连接器附近可预留 0-100 Ohm 串联电阻位用于 ESD/波形调试，但默认直连。
- 软件按 1 ms 扫描，消抖以连续确认扫描次数计（按下 3 次、释放 30 次）；硬件无需增加大电容去抖，避免造成列线拖尾和误判。

完整的按键坐标、主/SHIFT/ALPHA 功能见 [`KEYPAD_LAYOUT.md`](KEYPAD_LAYOUT.md)。

## 7. AT24C256C 硬件变体（非本版）

> 本节只保留独立硬件变体的接线参考。当前正式 F407 板不安装 AT24C256C，固件使用 TF-backed
> `0:/Data/STORAGE.BIN`，TF 的程序扫描只读而用户状态文件按需读写。

AT24C256C 使用 3.3 V 供电；在该硬件变体中，它保存计算状态、按 `program_id` 隔离的扩展程序 KV 和程序名。

| AT24C256C 引脚 | 连接 |
|---|---|
| VCC | `3V3_D`，紧邻 100 nF 至 GND |
| GND | GND |
| SCL | PA8 / I2C3_SCL，4.7 kOhm 上拉 `3V3_D` |
| SDA | PC9 / I2C3_SDA，4.7 kOhm 上拉 `3V3_D` |
| A0、A1、A2 | 全部接 GND |
| WP | 接 GND，允许写入；若需要物理只读，改接 `3V3_D` 并同步调整软件策略 |

器件 7 位 I2C 地址为 `0x50`；HAL 使用左移后的 8 位地址 `0xA0`。EEPROM 放在 F407 附近，I2C 总线不跨越 LCD 电荷泵或无线天线区。该探测和持久化路径只适用于本节硬件变体，当前正式目标不启用 I2C3。

固件将 `0x0000-0x321F` 用于计算状态、`0x3220-0x721F` 用于 8 个程序双副本槽，余下区域保留。
在 `SHIFT + MENU -> 存储管理 -> 程序数据 管理` 中可按程序名和 ID 删除一个槽；即使 TF 已拔出，
EEPROM 中的名称和 KV 仍可被列出并一起清除。详细记录格式见 [`CALCULATOR_STORAGE.md`](CALCULATOR_STORAGE.md)。

## 8. TF 卡（microSD，SPI 模式）

### 8.1 卡座连接

| microSD 信号 | 网络 | F407 引脚 | 器件/规则 |
|---|---|---|
| DAT3 | `TF_CS_N` | PB12 | 22-47 Ohm 串联；47 kOhm 上拉 `3V3_D` |
| CLK | `TF_SCK` | PB13 / SPI2_SCK | 22-47 Ohm 串联 |
| DAT0 | `TF_MISO` | PB14 / SPI2_MISO | 47 kOhm 上拉 `3V3_D` |
| CMD | `TF_MOSI` | PB15 / SPI2_MOSI | 22-47 Ohm 串联 |
| VDD | `3V3_D` | - | 卡座旁 100 nF + 10 uF |
| VSS | GND | - | 卡座地、外壳和 GND 平面可靠相连 |
| DAT1、DAT2 | NC | - | SPI 模式下不连接 |
| CD 机械触点 | 无 | - | 当前卡座没有 CD 连接，固件不读取 PB11 |

TF 信号和 VDD 在卡座侧预留低电容 ESD 保护。SPI2 的时钟来自 APB1（PCLK1 上限 42 MHz），初始化阶段使用 `SPI_BAUDRATEPRESCALER_256`，初始化完成后切换到 `SPI_BAUDRATEPRESCALER_16`：100 MHz 空闲档下两档约为 98 kHz 和 1.56 MHz，160 MHz 计算档下约为 156 kHz 和 2.5 MHz。单扇区 `CMD17` 失败时释放 CS 并最多重发三次，三次均失败才报告 I/O 错误。卡座没有 CD 触点，软件只用挂载结果判定 TF 是否可用。

### 8.2 布局与验收

- 卡座靠近 PCB 边缘；ESD 器件紧靠卡座，串联电阻靠近 F407 驱动端。
- `TF_SCK` 最短，避免与 LCD WR、无线天线馈线和 LCD 电荷泵平行走线。
- 卡座金属壳直接接 GND；不要把 TF 供电接 LCD_LV。
- 首次验证顺序：空卡座 3.3 V、`SPI_BAUDRATEPRESCALER_256` 初始化、FAT 挂载、`SPI_BAUDRATEPRESCALER_16` 连续读取，并确认跨簇读取 `CONTROL.BIN` 无 I/O 错误。
- 扩展程序扫描和包读取始终只读；用户状态 `Data/STORAGE.BIN`、频率配置等文件按需写入，示波器验收应区分这两类访问。

TF 文件系统与程序包规则见 [`TF_PROGRAM_ARCHITECTURE.md`](TF_PROGRAM_ARCHITECTURE.md)。

## 9. GC433-TC038 无线硬件预留

主板只预留 GC433-TC038 九脚模块封装及其专用网络：`PA3=RADIO_EN`、`PA4=RADIO_CE`、`PA5=RADIO_MRST_N`、`PA6=RADIO_IO`、`PC6/PC7=USART6_TX/RX`。模块经受控 `RADIO_3V3` 供电，未安装或未启用时 `RADIO_EN` 保持低电平，其余模块信号保持高阻，避免反向供电。

模块使用自带 IPEX 座，pin 8 `ANT` 保持 NC。主板不放旧 CC1101 2 x 5 接口、`J_RADIO_EXP` 或其他通用扩展接口；PA7 已用于字库片选。负载开关、阻容、IPEX 天线净空和未来上电时序见 [`RADIO_433_HARDWARE_CONNECTION.md`](RADIO_433_HARDWARE_CONNECTION.md)。当前固件只将电源使能保持关闭，不初始化 USART6，不创建无线任务，也不显示无线菜单。

## 10. GT21L16S2W 字库芯片

GT21L16S2W 使用独立 SPI3：PA7=`FONT_CS_N`、PC10=`FONT_SCK`、PC11=`FONT_MISO`、
PC12=`FONT_MOSI`。芯片直接由 `3V3_D` 供电，pin 7 `HOLD#` 经 2 kOhm 上拉，pin 8 旁放
100 nF + 1 uF，pin 3 明确 NC。该设计不占用 TF 的 SPI2，也不改变 GC433 的 PA4-PA6/PC6-PC7。

芯片点阵为 W 横置横排，支持 12 x 12、16 x 16 GB2312、ASCII 与 Unicode 转码表；芯片另有
32 KiB 用户可擦写区，固件按只读资源使用，不把它当作设置、程序数据或 EEPROM 的替代存储。
字库芯片在硬件上预留：正式固件不初始化 SPI3，也不访问该芯片，中文 UI 使用内置 12 x 12
子集，扩展程序文本可选 TF VWF 字库。详细逐引脚、电气、布局和验证要求见
[`GT21L16S2W_HARDWARE_CONNECTION.md`](GT21L16S2W_HARDWARE_CONNECTION.md)。

## 11. PCB 分区、必装件与测试点

### 11.1 分区

| 区域 | 放置要求 |
|---|---|
| F407/电源 | 主板中央，去耦环绕 MCU，远离 FPC 电荷泵和天线 |
| LCD FPC/电荷泵 | 靠显示屏，C1-C9 贴近 FPC，低压线短且独立 |
| 键盘 | 接触区仅有行列网络，远离开关电源电感和射频天线 |
| TF | 靠板边，ESD 靠卡座，SPI 回流连续 |
| EEPROM | 本版不安装；硬件变体才靠 F407，远离卡座和无线天线 |
| 字库 | 靠 PC10-PC12，SPI3 线短，远离 LCD WR 和无线天线 |
| 无线 | 靠板边、与 LCD FPC 相反侧，天线按专用净空规则处理 |

### 11.2 必装件摘要

| 类别 | 必装内容 |
|---|---|
| 电源 | 3.7 V/200 mAh 受保护锂电池、J_BAT、防反接、过流保护、AP2112K-3.3 及输入输出去耦电容 |
| F407 | VDD 去耦、VDDA 滤波、两颗 VCAP 2.2 uF、NRST、BOOT0、SWD |
| LCD | FPC、C1-C9 各 100 nF、`TLV70015` 固定 1.5 V、匹配低压电平转换器 |
| 键盘 | J_KEY（列线使用 F407 内部上拉） |
| TF | 卡座、100 nF + 10 uF、SPI 串联电阻、CS/MISO 上拉、ESD |
| EEPROM | 本版不安装；硬件变体才需要 AT24C256、100 nF、两颗 4.7 kOhm I2C 上拉 |
| 字库 | GT21L16S2W SOP8-A、100 nF + 1 uF、HOLD# 2 kOhm、CS 47 kOhm、四颗 22 Ohm 串阻 |
| 无线 | 仅预留 GC433-TC038 九脚焊盘、受控电源和专用阻容；模块与 IPEX 天线默认不装 |

推荐测试点：`BAT_1S`、`3V3_D`、GND、`LCD_LV`、LCD V0-V4、NRST、SWDIO、SWCLK、TF_CS/SCK/MISO/MOSI、FONT_CS/SCK/MISO/MOSI、键盘任一行/列，以及 GC433 的 `RADIO_3V3`、UART、CE、MRST 和 I/O。

## 12. 整机上板检查顺序

1. 不接 F407、LCD、TF 和无线模块，使用限流电源代替电池从 3.45 V 扫描至 4.2 V，确认 `BAT_1S` 无反接、AP2112K 始终稳定输出 3.3 V 且无异常温升；当前固件不实现电池 ADC 关机。
2. 接入 F407，验证 VDD/VDDA/VCAP、NRST、BOOT0 和 SWD；确认可烧录并运行，并分别测量运行与 Standby 电流。
3. 接键盘，验证所有 9 x 6 坐标、空位屏蔽及单键去抖；检查按键触点无短路。
4. 仅给 LCD 低压域限流供电，在 1.5 V 确认电荷泵外围无误；随后接入电平转换器与 LCD 控制时序。
5. 安装 TF，依次验证 `SPI_BAUDRATEPRESCALER_256` 初始化、FAT 挂载、`SPI_BAUDRATEPRESCALER_16` 读操作和跨簇 `CONTROL.BIN` 加载，并捕获连续读取时的 `BAT_1S`/`3V3_D` 最低电压。
6. 若使用 EEPROM 硬件变体，再单独确认 I2C 地址 `0x50` 应答、掉电恢复和移除 EEPROM 后的 RAM 降级工作。
7. 若安装 GT21L16S2W 字库芯片，再验证 SPI3、ASCII `A` 校验字模、中文点阵方向以及 `0xB9/0xAB` 深度睡眠和唤醒。
8. 不安装 GC433 模块时，确认 `RADIO_EN` 默认低、`RADIO_3V3=0 V`，UART/CE/MRST/I/O 无活动且没有通用扩展接口。
9. 后续确需启用 GC433 时，再安装模块和 IPEX 天线，并按无线手册单独完成限流、UART、收发、法规和抗干扰测试。

## 13. 禁止事项

- 禁止给 LCD VDD/VIO 或任何 LCD 数字线直接施加 3.3 V。
- 禁止把未经保护的锂电芯直接接入主板，或把 5 V 电源直接接到 `BAT_1S`。
- 禁止省略 F407 `VCAP_1/VCAP_2` 电容，或将 VCAP 作为电源输出。
- 禁止把 PA8/PC9 的 I2C 上拉接到 LCD_LV。
- 禁止把 TF 或无线模块接到 5 V。
- 禁止复用 PB6/PB7、PC0-PC5、PB11-PB15、字库专用的 PA7/PC10-PC12，以及 GC433 专用的 PA3-PA6、PC6-PC7。
- 禁止在 GC433 断电时驱动 UART、CE、MRST 或 I/O，或把这些输入上拉到常供 `3V3_D`。
- 禁止将普通 TVS 直接放在 433 MHz 天线馈线上。
- 禁止增加 `J_RADIO_EXP`、旧 CC1101 排针、PA7 无线备用焊盘或其他通用扩展接口。
- 禁止把 GT21L16S2W 接到 `LCD_LV`、`BAT_1S` 或 5 V，也禁止把 SOP8-A 误画成 SOP8-B。

## 14. 关联文档

- [`SCHEMATIC_QUICK_CONNECTION.md`](SCHEMATIC_QUICK_CONNECTION.md)：用于直接绘制原理图的简化连接表
- [`SCREEN_D991_LCD.md`](SCREEN_D991_LCD.md)：LCD 显存、初始化和控制器资料
- [`LCD_PERIPHERAL_CIRCUIT.md`](LCD_PERIPHERAL_CIRCUIT.md)：LCD 外围电路证据与未确认项
- [`KEYPAD_LAYOUT.md`](KEYPAD_LAYOUT.md)：9 x 6 坐标和键值定义
- [`CALCULATOR_STORAGE.md`](CALCULATOR_STORAGE.md)：AT24C256 与 TF 的数据职责
- [`RADIO_433_HARDWARE_CONNECTION.md`](RADIO_433_HARDWARE_CONNECTION.md)：无线原理图和天线细则
- [`GT21L16S2W_HARDWARE_CONNECTION.md`](GT21L16S2W_HARDWARE_CONNECTION.md)：字库芯片逐引脚、布局和验证要求
- [`keil_project/README.md`](keil_project/README.md)：固件固定引脚与构建信息
