# D991 字体资源与许可

## Zpix

- 来源：[Zpix](https://github.com/SolidZORO/zpix-pixel-font)
- 本地文件：`zpix/zpix.bdf`
- 用法：保留用于离线字体实验；LCD 区域使用固件内置点阵，不使用 PC/Win32 外壳的系统字体。
- 许可：个人项目和教育项目免费，商业产品需购买授权；完整条款见 `zpix/README.md`。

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
如需重建字形，在仓库根目录执行：

```powershell
python tools/generate_zh_font.py
```

## 打包的字体文件与许可

| 字体 | 位置 | 许可 |
|---|---|---|
| Fusion Pixel 12px | `fusion_pixel_12/` | SIL OFL 1.1（`LICENSE-OFL`，Copyright (c) 2022 TakWolf）与 MIT（`LICENSE-MIT`） |
| Cubic 11 | `fusion_pixel_12/Cubic_11.ttf` | 免费软件声明（`Cubic_11-OFL.txt`）：允许商用与非商用使用、复制和修改，无担保；文件同时保留 M+ BITMAP FONTS 与 JF Dot M+H 12 的版权署名 |
| VonwaonBitmap-12px | `vonwaon/VonwaonBitmap-12px.ttf` | 字体元数据记录 Copyright (c) 2021 Haoyu Qiu、版本 1.00；本仓库未随附该字体的许可文本 |
| Zpix | `zpix/zpix.bdf` | 见上方 Zpix 一节 |

## GT21L16S2W 外置字库

GT21L16S2W 在板上为硬件预留：SPI3 使用 PA7（CS）与 PC10-PC12（SCK/MISO/MOSI），不与
TF 卡的 SPI2 共享总线。正式 F407 固件不初始化该总线，所有中文显示来自固件内置的
12 x 12 子集；芯片自身可提供 12 x 12 和 16 x 16 GB2312 字形、ASCII 字形及
Unicode/GB2312 查询表。

厂家 API 二进制及本项目声明位于 `third_party/genitop/GT21L16S2W`。该库由 MindCraft
面向 ARM32 生成，只有整数和指针接口。许可情况见该目录的 `README.md` 与
[`../../docs/THIRD_PARTY_NOTICES.md`](../../docs/THIRD_PARTY_NOTICES.md)。

连接、电气和上板校验要求见
[`GT21L16S2W_HARDWARE_CONNECTION.md`](../../GT21L16S2W_HARDWARE_CONNECTION.md)。

## 公式符号

自然布局渲染器使用内置的小型西文与数学点阵，以及分式、根式、上标、积分、横向组合
和可伸缩括号节点。它不是 TeX/LaTeX 引擎。需要扩展符号时，优先从 OFL-1.1 的
[STIX Two Math](https://github.com/stipub/stixfonts) 生成所需 1 bpp 子集，而不在
STM32F407 上嵌入完整轮廓字体或 TeX 引擎。
