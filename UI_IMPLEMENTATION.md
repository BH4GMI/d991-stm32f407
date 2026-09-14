# D991 ClassWiz 风格 UI

## 分层和状态

UI 由纯 C 模块构成：`calculator_ui.c` 接收 `9 x 6` 键盘事件并维护编辑状态；
`calculator_controller.c` 是唯一的业务层，调用计算内核；
`calculator_ui_render.c` 只将状态渲染到 192 x 64 帧缓冲。PC 虚拟键盘和 STM32
矩阵键盘均不包含计算规则。

## 菜单图标点阵

菜单图标使用 `calculator_ui_render.c` 中的静态 LCD 点阵表绘制，不使用
PC 字体或线段拼接。菜单 `1` 至 `A` 使用手绘的单色位图，按左上角放入固定
`48 x 23` 单元格，不拉伸、不居中。未选中状态完整读取BMP并反向映射，选中
状态只对同一张完整BMP逐像素取反。图标、编号和BMP中已有的所有像素使用
同一规则，不区分内容区或边界，也不预填、裁剪或补画边框。菜单 `B/C`
（不等式/比例）使用内置 `24 x 17` 图标和无边框反色底色。

菜单编号统一使用大写十六进制：`1` 至 `9` 后依次为 `A` 至 `F`，继续扩展时
使用 `10`、`11` 等。单元格右下编号和菜单下方的当前项目编号共用该格式。

源文件保存在 `assets/ui/menu/`，导入脚本为
`tools/import_menu_bitmaps.ps1`，生成资源头文件
`driver/calculator_menu_bitmaps_generated.h`。`10_equation_alternate_reference.bmp`
是 A 项的备用参考图，不参与运行时反色。
内置图标顺序固定为：COMP、CMPLX、BASE-N、MATRIX、VECTOR、STATISTICS、
DISTRIBUTION、SPREADSHEET、TABLE、EQUATION、INEQUALITY、RATIO。内置图标的点阵行保持
24 列、17 行和现有基线，PC 预览与 STM32F407 LCD 输出逐点一致。

| 文件 | 责任 |
|---|---|
| `calculator_ui.h/.c` | 输入编辑、SHIFT/ALPHA、MENU、SETUP 与应用状态 |
| `calculator_controller.h/.c` | 求值、复数、BASE-N、方程和错误映射 |
| `calculator_ui_render.h/.c` | LCD 页面与自然公式布局树渲染 |
| `calculator_ui_font.h/.c` | 内置/外置字体的 Unicode 字形提供器接口 |
| `calculator_ui_zh_font.h/.c` | 固件内置的 12 x 12 中文字形子集 |

## 交互能力

- SHIFT 与 ALPHA 互斥锁存，状态图标同步更新。
- 数字、运算符、括号、科学函数、SHIFT 功能与 ALPHA 字符输入。
- 左右移动光标、整体函数令牌删除、`AC` 清空；主循环每 500 ms 仅切换光标可见状态并刷新
  LCD 帧缓冲，不重置窗口或整个 UI。
- MENU 的 12 个中文应用、SETUP 的角度/输出/数值/分数/对比度设置，以及 `SHIFT + AC` 熄屏。
  SETUP 共 11 项，最后一项 `视频` 只在 TF 扫描注册到视频包后出现；普通开机保持 10 项。
- COMP、CMPLX、BASE-N、直接输入等式和 `SHIFT + CALC` SOLVE 已通过控制器连接计算
  内核。BASE-N 菜单含逻辑运算，整数值可在四种进制之间立即转换。
- 错误、空表达式、输入溢出和暂不可用操作均显示反馈。

`SHIFT + AC` 使 UI 进入待机并熄灭 LCD；此时所有矩阵按键都不会改变状态。实体 ON 键不属于矩阵，直接拉低
F407 `NRST` 并触发硬复位；PC 模拟器以独立硬复位事件模拟该行为。硬复位重新执行启动流程，不是 UI 软件动作，也不等同于恢复出厂设置。

## 高级应用页面

矩阵使用独立的目标、尺寸、逐格编辑和只读查看页面。向量、统计、电子表格、函数表、
不等式和比例使用统一的固定容量 Advanced 页面：方向键选择字段，数字/运算键编辑字段，
选项字段用左右键切换，`=` 调用 `calculator_controller` 中对应的计算内核。页面对输入
数量、维数、回归点数、步长、除数和多项式次数做边界检查，错误保留在当前页面；结果区
显示向量、统计/回归摘要、前四行数表、区间解或比例未知数。

TF 卡程序扫描器会校验 `D991PRG1` 的包头、CRC、ABI、权限、范围和 UTF-8 名称；UI 已支持在
12 个内置应用后追加最多 8 个已验证程序名称。F407 主循环发布注册表后更新 MENU；
执行链路、运行时限制和当前可用系统调用分别见 [`TF_PROGRAM_ARCHITECTURE.md`](TF_PROGRAM_ARCHITECTURE.md)
与 [`D991_PROGRAM_VM.md`](D991_PROGRAM_VM.md)。

`calculator_ui_render_natural[_with_font]()` 提供分式、根式、上标、积分、行组合
和可伸缩括号的布局树渲染接口；`calculator_formula_parse()` 把普通输入（包括空结构
占位符、分式、幂、积分和括号）转换为同一布局树。扩展程序另有受限 LaTeX 解析器，
支持分式、根式、脚本和数组。

## 字体和 GT21L16S2W 兼容

LCD 菜单使用约 12 x 12 中文字形，西文使用紧凑 5 x 8 点阵。固件内置字体来自
GT21L16S2W 厂商参考表的最小字形子集；PC 模拟器的 LCD 区域直接显示 QEMU 固件
输出的 framebuffer，不另用一套字体。生成脚本在参考表不可用时才使用 OFL 许可的
Cubic 11 TTF。许可边界见 [`third_party/fonts/README.md`](third_party/fonts/README.md)。

渲染器经 `calculator_ui_font_provider_t` 读取 Unicode 码点。正式 F407 固件不初始化
GT21L16S2W 的 SPI3，菜单和公式使用内置中文子集，并按需从 TF 的 VWF 文件读取完整字形；
缺字、TF 字库不存在或读取失败时保持内置回退，不改变 UI 状态。`gt21l16s2w.*` 和
`gt21l16s2w_stm32f407.*` 保留为硬件预留/独立测试驱动，未加入正式 `D991_F407` 目标。
QEMU、F407 回退路径和内置字体使用同一套 12 x 12 点阵；西文仍使用紧凑 5 x 8 内置字体。

硬件固定使用独立 SPI3：PA7=CS、PC10=SCK、PC11=MISO、PC12=MOSI，不与 TF 的 SPI2
共用总线。32 KiB 用户可擦写区不用于计算器数据；相关连接和上电/睡眠时序见
[`GT21L16S2W_HARDWARE_CONNECTION.md`](GT21L16S2W_HARDWARE_CONNECTION.md)。

