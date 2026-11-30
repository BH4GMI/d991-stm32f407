# D991 Rust 可移植核心

当前正式固件联调和烧录状态见 [维护交接](../docs/DOCUMENTATION.md#验证与实机记录)。固定精度与 Flash 保留区以当前源码回归门禁为准。

本目录是 D991 固件可移植层的 Rust 实现，产出单一 C ABI 静态库
`libd991_ffi.a`，同时供两条构建链接：

- **固件**：`keil_project/CMakeLists.txt` 调 `cargo build --target
  thumbv7em-none-eabihf --release`，链入 `D991_F407.elf`。
- **主机测试**：`driver/tests/CMakeLists.txt` 调 `cargo build --release`
  （默认 x86_64-pc-windows-gnu），链入各 CTest 可执行文件。

不需要手工进入本目录构建——`tools/d991.ps1` 的 `test`/`build`/`preflight`
都会经 CMake 自动触发 cargo。

## Crate 结构

| Crate | 替换的 C 文件 | 内容 |
|---|---|---|
| `d991-control-doc` | `control_native_doc.c` 的解答与按需表源码 | 七类31项的无堆解答编排，劳斯四项已展开本科过程；共享数值内核，单独按 `s` 优化冷路径 |
| `d991-engine` | `driver/calculator_engine.c` | 递归下降求值、复数/矩阵/向量/统计、方程求解/积分/导数、Durand–Kerner 求根、回归、Base-N、FX-991 格式化 |
| `d991-storage` | `driver/calculator_storage.c`、`driver/d991_flash_storage.c` | 内部 Flash 双槽 CRC 日志、版本迁移与存储布局 |
| `d991-vm` | `driver/d991_memory_pool.c`、`driver/d991_native_package.c`、`driver/d991_native_runtime.c` | 内存池、ROM 原生应用运行时及保留的原生包 ABI |
| `d991-ui` | `driver/d991_basic_ime.c`、`d991_system_keys.c`、`d991_input_queue.c` | 多击字母输入法、系统键过滤器、SPSC输入队列、数字编辑格几何（`d991_ui_cell.h`）、表格区域（`d991_ui_table.h`）、LCD差异规划（`d991_lcd_diff.h`）、绘图按键（`d991_plot_nav.h`）、墨迹对齐（`d991_ink_layout.h`） |
| `d991-control` | `driver/control_native/src/*.c`（已删除） | 控制工程算法库（control_lib）：劳斯判据/参量 K 扫描/临界增益、二阶时域指标、终值定理稳态误差、根轨迹规则、幅值/相角裕度、Mason 增益公式、状态空间（Faddeev-LeVerrier/Durand-Kerner/复消元特征向量）与 %.6g 格式化。C 契约是 `driver/control_native/include/control_lib.h`；152 例独立基线 + 过程输出单元测试见 `driver/tests/test_control_{baselines,unit}.c`。`embedded-trim` feature 把 Mason 枚举容量裁剪到固件镜像用的 CLIB_MAX_* 值 |
| `d991-typeset` | `driver/calculator_ui_latex.c`（现为 C→Rust 薄转发）、`driver/calculator_ui_math_text.c`（未改） | 行内排版引擎：把一行切成文字段与 `$...$` 公式段，解析公式（`\frac`/`\sqrt`/上下标/数组/命令表），给出整行宽度与墨迹上下界，并把公式画进位平面。C 契约是 `driver/d991_typeset.h`；逐像素对拍见 `driver/tests/test_typeset_parity.c` |
| `d991-sched` | 固件调度层 | SysTick 输入、主循环期限及栈水位 |
| `d991-ui-nav` | C UI 中共用的键位和返回策略 | 按键语义、浮层优先级与页面父级表 |
| `d991-ffi` | —（聚合） | 打包上面各 crate 为一个静态库；提供 panic 处理器与 ABI 布局探针；`control-trim` feature 向 d991-control 透传固件容量裁剪 |

## 排版引擎（d991-typeset）

一行解答是中文与公式混排的（`由 $D(s)=s^3+4s^2+5s+2$ 得`）。引擎解析、度量和绘制公式，字形由共用文字引擎提供。

- 文字段的推进量与墨迹上下界直接调用 C 的 `calculator_ui_text_measure` /
  `calculator_ui_text_vertical_bounds`，因此公式里的文字与正文、菜单、绘图
  共用同一套字形选择规则；
- `$...$` 段由本 crate 解析并度量，间距常数、数学轴位置、4x5 脚标步进逐项
  对齐 `driver/reference/` 中的旧 C 实现；
- 解析结果放在调用方给的 `d991_ts_scratch_t` 里（无堆、无 alloc），布局与
  `calculator_ui_latex_t` 完全相同，接入时可以复用现有静态区而不增加 RAM。

`driver/tests/test_typeset_parity.c` 是这条迁移的验收线：它按与
`test_control_ui.c` 相同的按键序列走完 31 个解答页，逐行比对宽度/墨迹上下界/
是否含公式，逐段比对每条 `$...$` 的宽/高/基线，把整棵解析树（节点、数组、
文本池）逐字段与基线比较，并把两侧各画一次后的**整帧位平面逐字节**比较。
任何一项不等即失败，没有容差。基线是 `driver/reference/` 里冻结的旧 C 实现
（符号加 `reference_`，只编译进这一个测试目标，不进固件）。

现状：**解析、度量、绘制全部在 Rust**。`driver/calculator_ui_latex.c` 只剩
转发（错误码翻译、`d991_lcd_t`→绘制上下文、`diagnose`），`calculator_ui_math_text.c`
与所有调用点一字未改——迁移对上层是透明的。绘制直接写帧缓冲，不再逐像素回调
C；只有"画一段文字"仍交给 `calculator_ui_text_draw_region`，因此字库与汉字
间距只有一份实现。

## 约定

2026-11-11通用控制工程扩展：`d991-control/src/analysis.rs`新增显式未知参数方程、
一至四阶Hurwitz参数边界隔离、标准二阶阶跃响应、经残差核验的多项式根和三级负反馈。
旧`clib_mason_nested`只保留历史ABI/数值基线；UI改用`clib_feedback_nested`。
含参稳定区间不再由K网格给出；非单位反馈页面按明确的误差传递关系求终值。
参数、数学约定与局部搜索限制见根目录`CONTROL_ENGINEERING_WORKED_SOLUTIONS.md`。

CW 矩阵服务见 `d991-engine/src/decimal_matrix.rs` 与
`matrix_expression.rs`：类型化 4×4 Decimal 矩阵、固定调用方工作区、只读变量环境、
组合表达式和不透明上下文结果视图。`matrix_bank.rs` 按需保存 MatA-D/MatAns 的
压缩 Decimal；表达式 v2、单元录入、STO、复制及跨次结果共享该状态。
旧 10×10/binary64 API 保持兼容，独立 bank 的生命周期由调用方管理。

- **C 头文件是唯一 ABI 契约**：Rust 侧 `#[repr(C)]` 结构与 `#[no_mangle]`
  函数逐字段/逐符号对应 `driver/*.h`，C 调用方零改动。
  `driver/tests/test_abi_layout.c` 用 C 侧 `sizeof/offsetof` 比对
  `d991_ffi_abi_probe()` 导出的常量，布局漂移会在主机测试即失败。
- **枚举宽度按平台匹配**：arm-none-eabi-gcc 把枚举打包为最小类型（1 字节），
  主机 mingw 为 int（4 字节）；`c_enum!` 宏按 `target_arch` 选择
  `repr(u8)/repr(i32)`。
- **浮点逐位一致**：libm 函数与 `snprintf("%.*f"/"%.*e")` 一律 `extern "C"`
  调用同平台 libc（固件 newlib-nano + `-u _printf_float`，主机 mingw），
  与被替换的 C 实现同源。
- **整数按 C 环绕语义**：release profile `overflow-checks = false`，显式
  环绕处用 `wrapping_*`。
- **no_std + panic=abort**：主机静态库在 unwind 平台无法脱离 std 链接，
  release 统一 `panic = "abort"`；固件端 panic 处理器不占 RAM，停机表现为屏幕冻结，SWD halt 后 PC 可按 ELF 定位。
- **原 C 文件保留为参考实现**，不参与构建；改行为请改 Rust 并保持与
  C 测试（driver/tests）的黄金对拍绿色。

## 维护命令

控制工程七类 31 页的文案在独立 `d991-control-doc/src/doc_*.rs`，共用 `doc_sink.rs` 的无堆槽位。
该 crate 单独按 `s` 优化冷路径，数值和排版引擎保持原来的优化设置，避免长过程挤满 Flash。
后续可移植计算、解答与校验优先在 Rust 实现；语义修改运行 `cargo test -p d991-control -p d991-control-doc`，
再运行统一 `preflight`。字体工具会扫描 Rust 控制文案，新增汉字须同时生成 12×12、9×9 子集。
长行溢出必须显式报错；长传函/矩阵回退仍须保留完整数据与成对公式定界符。

```powershell
# 只跑 Rust 单测(不常用;主门禁仍是 d991.ps1 test/preflight)
cargo test --manifest-path rust/Cargo.toml --workspace --exclude d991-ffi
```
