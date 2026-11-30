# D991 驱动与界面

本目录包含正式固件和主机回归共用的 C 界面、硬件适配层、ABI 头文件及 Rust 移植前的参考实现。各 Rust crate 的职责见 [Rust 工作区](../rust/README.md)。

| 模块 | 作用 |
| --- | --- |
| `d991_lcd.*`、`d991_lcd_stm32f407_hal.*` | LCD 帧缓冲、图标、刷新与 F407 GPIO 总线 |
| `d991_keypad.h`、`d991_keypad_stm32f407_hal.*` | 键盘矩阵契约与 F407 行列引脚适配 |
| `calculator_ui.*`、`calculator_controller.*` | 界面状态和计算业务入口 |
| `calculator_ui_view.*`、`calculator_ui_text_engine.*` | 区域布局、内置字库、文字测量及绘制 |
| `d991_typeset.h`、`calculator_ui_latex.*` | 行内公式的 C 接口及 Rust 转发 |
| `calculator_engine.h`、`calculator_storage.h`、`d991_flash_storage.h` | 计算接口、状态记录和内部 Flash 双槽后端 |
| `d991_native_task.*`、`control_native/` | ROM 控制工程的注册、绘制和输入 |
| `reference/` | 排版对拍使用的冻结 C 基线 |

## LCD 刷新

帧缓冲共 1536 字节，按 8 个原始页组织，原始第 0 行是专用图标行。正式固件使用兼容总线写入模式。差异刷新按页计算脏列区间，同一矩形由 `d991_lcd_refresh_region()` 成功传输后写回发送缓存。控制工程直接提交画布也使用同一缓存更新路径。

`tools/d991.ps1 screen` 的 `diagnostic.txt` 包含 DWT 整屏和局部刷新耗时。像素坐标、刷新时序、墨迹布局及键盘去抖分别见 [LCD 驱动](../docs/hardware/SCREEN_D991_LCD.md)、[界面渲染](../docs/ui/UI_RENDERING.md) 和 [键盘布局](../docs/hardware/KEYPAD_LAYOUT.md)。

## 主机验证

在仓库根目录执行以下命令。

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 test
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 layout-preview -Open
```

主机 CTest 覆盖求值、存储掉电回退、ABI 布局、按键事件、LCD、控制工程数值和界面、排版对拍及像素回归。布局预览复用固件的文字引擎，输出位于 `tmp/layout_validation.bmp`。
