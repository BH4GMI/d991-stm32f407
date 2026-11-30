# 控制工程 Rust 迁移与计算性能

当前课程及通用功能见 [控制工程范围](CONTROL_ENGINEERING.md)。公式速查内容在 `d991-control-doc/src/quick_reference.rs`，因子展开复用 `d991-control` 的多项式卷积。正式版通过 ROM 描述符直接启动控制工程，C 与 Rust 的维护边界见[文档索引](../DOCUMENTATION.md#c-与-rust-的分工)。

2026-11-17 电池场景：`doc_course::cn_rust_doc_conversion`提供Q03静态八行对照，
UI在解析字段/生成模型之前直接返回；不再计算或输出传递函数。
Rust `plot_nav::d991_ui_plot_progress_changed`用M4原生32位运算决定整数百分比
更新，固定HUD每视窗一次；默认根轨迹实机257点完成时计数1/101。
导数点与长数学段支持在Rust排版中实现，新语义同步C参考，不降低逐帧门禁。
完整验收与实机记录见`DYNAMIC_FREQUENCY.md`最新节，电流/续航仍未实测。

2026-11-17 排版热点：原生处理142 ms经分段计时定位为文档排版/首屏绘制，
`d991-typeset::fragment`接管原C换行扫描，并为完整短行加一次测量通路；
`line_width`跳过无用的纯文字墨迹高度扫描，布局复用已返回的宽度。
`d991-ui::lcd_diff::d991_ui_lcd_or`以字节OR替代逐像素显存合成。
同一F407流程poll最大142→40 ms、layout79→15 ms；所有最终画面、换行和
排版零容差对拍通过，详见`DYNAMIC_FREQUENCY.md`最新节。

2026-11-17 功耗/绘图续作：`course.rs::clib_plot_log_grid` 接管 Bode/根轨迹
对数网格生成，同批共用 log，保持旧式 exp 的运算次序；257/513/1025 点逐位对拍。
主机基准入口 `cargo test -p d991-control --release plot_grid_benchmark -- --ignored --nocapture`，
100000×32 点旧式44.25 ms、新式11.02 ms，仅代表网格阶段。
原生绘图现已按实际工作升频并复用LCD差异传输，204张控制UI图逐字节相同；
静置降频、40/250 ms租期和实测边界见 `DYNAMIC_FREQUENCY.md`。根求解精度与采样数量未改。

2026-11-16：后续控制工程相关算法全面移入 Rust。顺序为数值计算优化、
剩余计算与课程编排迁移，之后再处理绘图算法与绘制性能。

## 当前边界与迁移清单

| 范围 | 当前实现 | 后续工作 |
|---|---|---|
| 劳斯、Hurwitz 参数边界、时域、稳态、根轨迹、裕度、Mason、状态空间 | `rust/crates/d991-control/src/` | 直接优化现有 Rust，保留数学适用条件与失败状态 |
| 多项式根、未知参数、三级负反馈、课程模型与频响采样 | 同 crate 的 `analysis.rs`、`course.rs` | 共用数值内核，避免在 C 页面重写算法 |
| 原七类31页解答、Q13/Q14范围解答 | `rust/crates/d991-control-doc/src/` | 延续无堆 sink，计算热路径与文案冷路径分开 |
| 其他课程解答与通用系统分析编排 | `driver/control_native/control_native_course.c` 的 `steady`、`frequency`、`general`、`cn_course_document` 等 | 后续迁移到 `d991-control-doc`；闭环系数拼接、结果分类等可移植计算进入 `d991-control` |
| 字段解析、输入检查、次数规范化及结果桥接 | `control_native_doc.c`、`control_native_course.c` | 后续按独立输入/输出结构逐项迁移可移植逻辑；C 逐步收敛为设备与 UI 适配壳 |
| 参数求解文案与方法元数据 | `control_native.c` 的 `cn_parameter_document` 等 | 数值已由 `clib_parameter_solve` 转发 Rust；文案和方法表后续迁移 |
| 采样调度、坐标变换、刻度、线段裁剪及图形导航 | 主要在 `control_native_course.c`；导航映射已在 Rust `plot_nav.rs` | 留待计算阶段之后；本轮未改绘图和排版 |

接口继续以 `driver/control_native/include/control_lib.h` 和
`driver/d991_control_doc.h` 为契约，Rust 使用 `repr(C)`，新增字段须有 ABI 回归。
迁移按功能提交调用方提供的定长输入、结果和工作区，不把整个 `cn_context_t`
镜像到 Rust，不引入堆或新的静态大缓存；原生 context 保持40 KiB上限。
固件裁剪容量与主机默认容量都必须验证。

每次迁移先冻结当前状态码、数值及文案，再切换调用方。异常输入、退化阶次、
无解、不收敛与非有限数值必须保留可区分的结果。数学修正与纯性能优化应分别验收。
现有局部裕度搜索、有限频带 Nyquist 的适用限制不随迁移消失。

## 本轮计算优化

- 通用系统分析的表单、预览和求解使用同一份次数校验，整数的科学记数法等价写法读取一致。
  时域指标与频响幅值在数值溢出时返回状态码。极大或极小复数分母经缩放再求商，
  多项式根只有在有限残差和尺度下通过校验才作为结果输出。

- `core.rs::bisect` 保留200次上限与原运算顺序。中点舍入到任一端点时提前返回，
  后续重复计算已无法改变确定性函数的最终返回值。没有新增误差阈值。
  平方根对照样本的函数求值从201次降到不超过56次；极小区间仍允许走满上限。
- `margin.rs::clib_margin_kmax` 把固定角的 sin/cos 移到闭包外；残差和增益复用
  已计算的复响应与幅值。
- `state_space.rs` 不再计算未使用的最后一个 Krylov 向量；Faddeev 最后一轮
  只计算矩阵乘积的对角线以取得迹，省掉后续不再使用的矩阵更新。
  参与输出的求和顺序保持原样。

新增 `optimization_tests.rs`：二分与固定200次旧实现逐位比较，覆盖端点根、
次正规区间、大/小尺度等；目标裕度五组参数逐位比较；1至8阶、每阶64组
确定性矩阵的传函系数逐位比较，并逐格检查可控/可观矩阵。
旧实现只存在于测试编译中。

## 可重复的主机测量

在仓库根目录运行：

```powershell
& "$env:USERPROFILE\.cargo\bin\cargo.exe" test --manifest-path rust/Cargo.toml -p d991-control --release numerical_kernel_benchmark -- --ignored --nocapture
```

`performance_tests.rs` 仅测数值调用，不包含绘图、排版、设备 I/O 或堆分配；
通过 `black_box` 保留真实计算。基准显式运行，普通测试忽略耗时测试，不把时间阈值作为门禁。
同机 release 可执行文件各运行五次的中位数（每项1万次调用）：

| 样本 | 优化前 | 优化后 | 耗时减少 |
|---|---:|---:|---:|
| 三极点、45°目标相角裕度反求K | 20.2094 ms | 2.7241 ms | 约86.5% |
| 8阶状态空间转传函 | 22.1261 ms | 19.9587 ms | 约9.8% |

这些是 Windows 主机结果，不能换算为已验证的 F407 最低运行频率。
实机下一步应在相同输入下测纯计算周期及键盘响应，再逐档降低计算频率；
排版、LCD传输与绘图延迟应分别测量。默认100/160 MHz本轮未修改，也未烧录。

验收入口仍为 `tools/d991.ps1 preflight`：152例独立数值基线、过程与非法输入测试、
ABI、UI与整帧排版对拍、Rust workspace、F407构建、Flash布局和SRAM/栈门槛。

## 全面 C→Rust 迁移（2026-11-17 起）

目标：把**仍在构建**的剩余 C 实现全面迁到 Rust，功能不变（整帧像素/数值基线零容差），
实现方式允许适当优化；硬件 HAL 胶水保留最小 C 或经 `extern "C"` 调用。

**起点备份**：`backup/D991_STM_source_20261117_002523.zip`（989 文件，含 driver/rust/
keil Core+Drivers+构建配置/tools/pc_simulator/assets/根文档；排除 build、
target、`_cube_f4` 冗余、esp32 编程器等产物，仅保留被引用的那一个 `_cube_f4` HAL dma 源）。

### 优化是一等目标

迁移不是逐行照抄，热路径要在**保持逐位/逐像素一致**的前提下优化：
- 数值计算：沿用 `optimization_tests.rs` 的"旧实现逐位对照"模式，先冻结结果再优化。
- 绘制/扫描：用整帧像素哈希或事件序列对拍锁死输出，再优化算法（如位计数内禀、
  按字节掩码填充替代逐像素、减少重复度量）。
- 每项优化给出主机可重复测量（`black_box` 防消除），并说明 F407 上的预期收益；
  主机耗时不能直接换算成已验证的最低频率。数学修正与纯性能优化分开验收。
- 不得以放宽容差、缩减固定精度预算或降低零容差对拍要求来"换取"性能。

### 仍在构建的 C 清单（据 keil_project/CMakeLists.txt 的 D991_F407 目标）

| 模块 | 行数 | 状态/计划 |
|---|---:|---|
| `d991_keypad.c` 扫描/去抖/连发 | 150 | **已迁** `d991-ui/src/keypad.rs`（2026-11-17），C 文件转参考 |
| `d991_lcd.c` 帧缓冲/刷新 | 569 | 待迁；diff 规划已在 Rust，刷新/兼容寻址是优化点 |
| `calculator_ui_text_engine.c` 文字度量/绘制 | 1254 | 待迁；渲染热路径，度量缓存/墨迹计算可优化 |
| `calculator_ui_view.c` 区域/网格/surface | 171 | 待迁；surface_fill/line 逐像素→按字节掩码是优化点 |
| `calculator_ui_render.c` 页面渲染 | 4262 | 待迁；最大绘制面，随 text_engine/view 之后 |
| `calculator_ui.c` 状态机/按键 | 5736 | 待迁；导航语义已在 Rust，页面状态机逐步搬 |
| `calculator_controller.c` 编排 | 5843 | 待迁；求值/任务编排，数值已在 Rust |
| `calculator_formula.c` | 511 | 待迁 |
| `calculator_ui_document_view.c` | 459 | 待迁 |
| `calculator_ui_math_layout.c`/`math_text.c`/`font.c` | 37/77/30 | 待迁；与文字引擎类型耦合，随其一起 |
| `control_native{,_doc,_course}.c` UI 壳 | 1194/1245/932 | 课程编排/字段校验/绘图准备逐步进 Rust（见上表） |
| `d991_flash_storage.c` 底层闪存 | 425 | **已迁** `d991-storage/src/flash_storage.rs`（2026-11-17），CRC 查表优化，C 转参考 |
| `gt21l16s2w.c` | 137 | 字库硬件预留与主机测试 |
| 字体数据 `zh/zh9/latin/small_ascii` | 773/608/218/69 | 数据表，迁为 Rust 常量或保留生成产物 |
| `main.c`/`stm32_board.c`/IRQ/msp/syscalls | 1022/282/… | 硬件胶水/启动，保留最小 C |
| `d991_lcd_stm32f407_hal.c`/`keypad_stm32f407_hal.c` | 133/67 | HAL 总线适配，保留 C；行选择/延时可优化 |

已是「仅参考、不参与构建」的 C（引擎/存储/内存池/IME/系统键/输入环/native 包/运行时）
不再重复迁移。

### 迁移顺序与每块验收

顺序：自包含、有测试的小模块先行（keypad 已示范），再热路径（text_engine/view/lcd），
最后大状态机（ui/controller/render）与 control_native 壳。每块：
1. 冻结当前行为（数值逐位 / 整帧像素哈希 / 事件序列）。
2. Rust 实现 + `repr(C)` 契约 + ABI 探针字段（`d991-ffi` 与 `test_abi_layout.c` 同步）。
3. 从 F407 与主机测试 CMake 移除该 `.c`（多固件目标共用的同步补链 Rust），C 文件转参考。
4. 通过既有 CTest/Rust 回归 + `preflight`；涉及固件的块烧录前必须 preflight。
5. 热路径附主机性能测量与优化说明。

### 首块验收记录：keypad（2026-11-17）

- Rust：`d991-ui/src/keypad.rs`，7 个 `#[no_mangle]` C ABI 函数 + 4 个单元测试
  （含 `count_ones` 对全部 6 位值与逐位循环逐一相等）。
- ABI：`d991-ffi` 探针与 `test_abi_layout.c` 新增 keypad/bus/repeat 尺寸与偏移断言。
- 构建：从 F407、CONTRAST_TEST、主机 `d991_lcd_tests` 移除 `d991_keypad.c`
  （CONTRAST_TEST 补链 Rust），C 文件转「仅参考」。
- 回归：24/24 CTest + Rust workspace + `preflight` 全过；F407 text 852680，较迁移前
  853032 **减少 352 字节**，SRAM/栈/Flash 门禁不变。
- 优化：采样计数用 `count_ones` 内禀替代数据依赖的逐位循环，结果逐位相同，
  消除"按键列越高循环越久"的中断最坏延迟（实时性收益，平均耗时相当）。
- 实机（PROBE_UID）：烧录后启动 DONE、CFSR/HFSR=0、无栈溢出；扫描计数约
  9 行×1 kHz 满速递增；菜单按住右键 1.5 s，`menu_index` 0→4（首发+3 连发），
  验证 Rust `repeat_update`/`repeat_poll`。物理按键手感留待用户确认。

### 第二块验收记录：flash_storage（2026-11-17）

- Rust：`d991-storage/src/flash_storage.rs`，快照日志后端（双扇区×2 快照、
  generation 奇偶分槽、撕裂写保护、统计尾记录、扩展后端透传）+ `d991_flash_storage_init`。
  复用 crate 常量/`CalcStorageBackend`/`generation_newer`，无跨 crate 重复。
- **优化**：CRC32 由逐位 8 迭代/字节升级为编译期查表 1 次/字节（`crc32_update`），
  同时惠及 storage save/load。新增测试证明查表与逐位参考对空/全 0/全 ff/递增/
  伪随机/真实记录长度逐位一致，分块累加==一次性。主机基准 5 次中位数：
  6416 B×20000，表 ~173 ms vs 逐位 ~587 ms，**约 3.39×**。
- ABI：`d991-ffi` 探针与 `test_abi_layout.c` 新增 flash storage/ops 尺寸与偏移断言
  及几何常量、init 空指针守卫检查。
- 构建：从 F407 与主机 `d991_flash_storage_tests` 移除 `d991_flash_storage.c`，C 转参考。
- 回归：24/24 CTest（含 `d991_flash_storage_tests` 的 save/load 往返、撕裂写恢复、
  精确扇区擦除计数、CRC 损坏回退）+ Rust workspace + `preflight` 全过。
  F407 text 860072（含 1 KB CRC 表），固件区仍余 ~135 KB，SRAM/栈/Flash 门禁不变。
- 实机（PROBE_UID）：烧录后启动 DONE、对比度 21 自存储载入（Rust 读）；
  计算 `7=` 触发延迟保存（Rust 写）；复位后对比度 21 仍持久、CFSR/HFSR=0、
  无栈溢出、`ui.error=0`。真实 Flash 写/读/持久化往返正常。
