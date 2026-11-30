# D991 字体资源与许可边界

## 历史 PC 字体资源：Zpix

- 来源：[Zpix](https://github.com/SolidZORO/zpix-pixel-font)
- 本地文件：`zpix/zpix.bdf`
- 用法：资源保留用于离线字体实验；当前 PC Win32 外壳使用系统字体绘制窗口标题、
  键盘标签和日志，LCD 区域不使用
  Windows 字体，而是直接显示 QEMU 固件输出的 192 x 64 framebuffer。
- 许可：个人项目免费；完整条款见 `zpix/README.md`。

Zpix 不会被转换、拆分、嵌入或烧录到 STM32F407 固件。这样既避免多兆字库占用 MCU
Flash，也保持与个人项目许可范围一致。

## 固件内置字体：GT21L16S2W 子集

- 来源：GT21L16S2W 厂商示例中的 `GB2312_12_12.c` 参考点阵表。
- 用法：`tools/generate_zh_font.py` 从参考表提取 UI 实际使用的 12 x 12、1 bpp
  中文字形，输出为 `driver/calculator_ui_zh_font.c/.h`。生成文件只包含 UI 子集，
  不会把整张字库表编译进固件。
- 参考表缺失时，脚本回退到本地 Fusion Pixel/Cubic 11 TTF；该回退仅用于重新生成，
  运行时固件不解析 TTF/WOFF2。

固件只链接生成后的最小字形子集，不解析 TTF/WOFF2，也不包含完整中文字体。
因此 QEMU、未安装字库芯片时的 F407 回退路径，以及 GT21L16S2W 中常用 UI 字符
使用同一套 12 x 12 点阵；芯片安装且字符存在时，F407 直接读取芯片中的相同字形。
如需重建字形，在仓库根目录执行：

```powershell
python tools/generate_zh_font.py
```

## GT21L16S2W 外置字库

渲染器的 `calculator_ui_font_provider_t` 可从外置字库读出 Unicode 对应的点阵。
本机选用 `GT21L16S2W`（SOP8-A、横置横排），可提供 12 x 12 和 16 x 16 GB2312
字形、ASCII 字形及 Unicode/GB2312 查询表。硬件使用独立 SPI3：PA7 为 CS，PC10-PC12
分别为 SCK、MISO、MOSI，不与 TF 卡的 SPI2 共享总线。F407 构建已接入厂家
`UnicodeToGB2312()`、`gt_12_GetData()` 与项目的只读 `r_dat_bat()` SPI3 转接层；UI 会优先
使用芯片的 12 x 12 中文点阵，并在缺字、芯片未装或通信失败时回退到固件内置字形。

厂家 API 二进制及本项目声明位于 `third_party/genitop/GT21L16S2W`。该库由 MindCraft
面向 ARM32 生成，只有整数和指针接口；替换芯片型号或最终编译配置后必须重新生成，不能
沿用其他 GT21 型号的 `.lib`。

连接、电气和上板校验要求见
[`GT21L16S2W_HARDWARE_CONNECTION.md`](../../docs/hardware/GT21L16S2W_HARDWARE_CONNECTION.md)。

## 公式符号

自然布局渲染器使用内置的小型西文与数学点阵，以及分式、根式、上标、积分、横向组合
和可伸缩括号节点。它不是 TeX/LaTeX 引擎。需要扩展符号时，优先从 OFL-1.1 的
[STIX Two Math](https://github.com/stipub/stixfonts) 生成所需 1 bpp 子集，而不在
STM32F407 上嵌入完整轮廓字体或 TeX 引擎。

大字数学变量 `X/Y/Z/x/y/z` 使用 [STIX Two Math v2.13b171](https://github.com/stipub/stixfonts/releases/tag/v2.13b171)
的 Unicode 数学斜体轮廓。生成器按 17/18 px 渲染，保留共同基线及 y 的下伸部，输出 1 bpp
子集。对应的 OFL 见 [stix_two_math/OFL.txt](stix_two_math/OFL.txt)。
数字和其他拉丁字母的大字点阵源见 `assets/fonts/ascii/ascii_font_7x13.h`。

从官方发布包解压 `STIXTwoMath-Regular.otf` 后，运行
`python tools/generate_large_formula_font.py --math-font <路径>` 可生成变量子集。
