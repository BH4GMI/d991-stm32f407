# D991 PC QEMU 模拟器

## 目录与运行数据

- `main.cpp` 是 Windows 图形外壳，`sim_cli.c` 是批量按键入口，两者共用 QEMU 客户端与状态快照。
- `qemu/` 提供当前固件的仿真板、串口和时序插件。整机回归从这里构建 Cortex-M4 固件。
- `build_current/` 保存本机构建产物、运行日志和 `calculator-flash.bin`。这个 BIN 是桌面模拟器的计算状态文件。
- `external/`、`qemu/tools/` 是本机依赖目录。`build/`、`build_cli_verify/`、`build_inspector/` 是旧构建缓存。以上本机目录均由 Git 忽略。

## Release 压缩包

Windows x64 用户可从 [Release](https://github.com/BH4GMI/d991-stm32f407/releases/latest) 下载模拟器 ZIP。先安装 Windows QEMU，并确认命令行可以执行 `qemu-system-arm --version`。解压到可写目录，再双击 `d991_pc_simulator.exe`。同包的 `d991_sim_cli.exe` 可用于批量按键。无需从源码编译模拟器。实时计时插件按下方源码构建流程安装。

## 构建与启动

使用 [项目首页](../README.md) 的 Windows 工具链，并将 [供应商记录](../docs/VENDOR_SOURCES.md)
所列版本的 Dear ImGui 放入 `pc_simulator/external/imgui`。将 `qemu-system-arm` 加入 PATH，
或用 `qemu/install_qemu.ps1` 安装随项目固定的 QEMU 版本。


课程专项按键回归：`python ../D991_STM_archive/tools/test_control_course_qemu.py`，覆盖 Q03 静态表和 Q13/Q14 的代入、滚动及返回。脚本见 [本地归档](../docs/DOCUMENTATION.md#本地归档)。
TCP串口连接使用非阻塞短轮询，避免QEMU监听尚未建立时单次系统connect阻塞超过启动预算。

显示布局当前由公共区域/画布模块支持，说明见[UI_RENDERING.md](../docs/ui/UI_RENDERING.md)。
必要时使用全高菜单/网格；公式与曲线使用同一裁剪规则。新版固件需重启GUI装载，测试不烧录。

矩阵和向量的网格显示已确认值，未确认的输入在左下角编辑，当前格的已确认值在右下角用大字显示。
等号确认当前格并移到下一格，确认末格后保留选择。向量按列显示，上下键切换分量。
AC 取消当前未确认的输入，再按 AC 回运算页。运算页的 OPTN 可调用
已定义变量，直接执行 MatA 或 VctA 也会生成 MatAns 或 VctAns。复数页的 OPTN 可直接
选取辐角、共轭、实部和虚部。数表在数学输出模式下使用公式排版显示幂和根式。

Windows 键盘外壳和 CLI 都运行由 `keil_project` 编译的 `D991_F407_QEMU.elf`，共享当前固件的
`main.c`、Rust 单上下文调度、矩阵扫描、HOME 应用和 ROM 控制工程。QEMU 使用 `mps2-an386` Cortex‑M4，
键盘、LCD 和内部 Flash 由仿真板接口提供。现行固件使用单主栈。
实机验证与烧录前门禁仍走 `tools/d991.ps1 preflight` 和 DAPLink。

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File pc_simulator/qemu/build_pc.ps1
pc_simulator/run_simulator.cmd
```

在 Windows 上比较不同频率的响应时，用 `pc_simulator\run_simulator.cmd --timing`。
CLI 可在运行前设置 `$env:D991_QEMU_REALTIME_CLOCK='1'`。模式需要有 TCG 插件接口和
开发头文件的 QEMU（已用 MSYS2 UCRT64 的 QEMU 11.0.1 验证）。
继续用计算器频率设置页调整交互、计算与静置频率。插件监听固件实际请求的频率，
并对 Cortex-M4 翻译块按已执行的指令数限制速度。虚拟板 SysTick 保留原 1 ms
设定。普通回归模式仍用原有执行速度，时序模式优先于 `D991_QEMU_DETERMINISTIC`。
桌面会话的 `logs/qemu_process.log` 会列出本次已启用的频率档位。

时序模式将每条 ARM 指令按一个模拟周期估算。同一段 800 万条指令的
Cortex-M4 测试循环在本机 16/160 MHz 档分别约为 500/50 ms。
SysTick 实际触发仍受宿主机调度影响。Flash 等待周期、多周期指令、
总线和电流仍需实机测量。

计算器的「设备工具 → 性能测试」按 `=` 开始。固件读取频率设置中的静置、交互、
计算 MHz，每档运行 32 次基础求值（四则、分数、开方与三角函数）。
静置档计 1000 分，其他档按耗时倒数折算。实机和模拟器使用同一程序，
模拟器比较耗时需以 `--timing` 启动。

### 批量 CLI

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File pc_simulator/qemu/build_pc.ps1 -CliOnly
$sim = 'pc_simulator/build_current/d991_sim_cli.exe'
& $sim 1 + 2 EXE
& $sim SHIFT ALPHA EXE OPTN
& $sim --each SHIFT ALPHA EXE OPTN EXE
& $sim --bmp tmp/control-course.bmp SHIFT ALPHA EXE OPTN
```

每个位置参数代表一次物理按键。可以传 `UP DOWN LEFT RIGHT`、`MENU`、`OPTN`、`EXE`、
`AC`、`DEL`、数字、运算符、`MUL`、`DIV` 或带引号的矩阵位置如 `'8,4'`。
`ON`、`RESET` 和 `SHIFT-RESET` 执行仿真复位，`ON` 可唤醒关机等待状态。
桌面外壳的 ON 键也接受 `Home` 键。`WAIT:500` 等待 500 毫秒再读屏。
每次调用启动一台临时计算器，参数从左到右在同一会话执行。CLI 与已打开的 GUI 各用一台仿真机。
可以用 `VALUE:-1.25e-3` 一次键入一个数，在控制工程中也可用 `VALUE:1/2/1` 键入系数、
`VALUE:-1:2` 键入复数。它沿用当前字段的按键编辑规则，`EXE` 单独确认。
`--each` 在整项输入结束后输出一次画面。

默认输出一行 UTF‑8 JSON，`lcd.children` 是 LCD 上的文本项，包含横坐标、基线、墨色和内容。
坐标来自固件绘字路径，文字、公式输入与结果可直接断言。曲线、图标和部分公式图元用
`--bmp` 导出真实 192×64 像素检查。Windows 图形界面把显存首行的 20 个状态位绘制成可缩放的 LCD 图标，正文继续显示 192×63 点阵。
`--each` 每步输出一行 JSON，`--bmp` 始终保存最后一帧。没有按键时读开机画面。

仿真回归使用 `ctest --test-dir pc_simulator/build_current --output-on-failure`。

控制工程前七类通用解题的新操作见[通用解题手册](../docs/control/CONTROL_ENGINEERING_WORKED_SOLUTIONS.md)。
结果页上下读过程、左右平移长公式；参数页CALC求未知量并确认填回；图中上下约10%小步缩放，
按住持续缩放，放大后增加采样与刻度。整机按键回归：`python ../D991_STM_archive/tools/test_control_worked_cli.py`，
逐步文本树、表单内部值及故障状态保存在`tmp/control_rework/qemu`。该回归只发送矩阵按键。
结果正文采用13像素行距与按实际高度排布的公式，无常驻底栏；右侧细滚动条表示位置，SHIFT查看按键说明。
`control.result_scroll`是正文像素偏移，`result_lines`仍表示内部逻辑项数，两者不再以相同单位比较。
屏幕及CLI帮助显示`=`，CLI输入`=`与原`EXE`别名对应同一个矩阵按键。数学符号字体见
[UI实现说明](../docs/ui/UI_IMPLEMENTATION.md)，本次像素检查在`tmp/control_compact/after`。

### 读取正在运行的桌面模拟器

点击左上角的「内部数据」或按 `Ctrl+I`。面板可以复制当前实例的 JSON 文件路径。文件位于
模拟器可执行文件旁的 `logs/current_state.json`，GUI 运行时会自动更新。PowerShell 中可用
`Get-Content -Raw -Encoding UTF8 <文件路径> | ConvertFrom-Json` 读取。也可以运行同目录的
`d991_sim_cli.exe --live`，直接输出桌面实例最近一次快照。关闭 GUI 后，最后一份快照会标为断开。

桌面快照和 CLI 共用格式。`control.fields` 来自控制工程内部表单，包含当前没有显示的字段，
`control.page` 和 `control.result_scroll` 是应用的页面和结果滚动位置。
`internal` 包含按键、输入队列、内存池、主栈预留和高水位和最近一次快照的时间差。
`last_input` 是主机最近发送的矩阵命令，`last_matrix_press` 是最近一次快照中固件确实收到的按下事件。

卡死时先看 `internal.fault` 和 `sample_age_ms`，再从同目录的 `qemu_protocol.log` 末尾向上查
`TX` 按键命令和最近一条 `RX DIAG`。固件捕获到异常时还会记录 `fault_last_matrix_press`。
CLI 超时时会报出未完成的参数，并保留该次运行的快照和日志。

## 当前 LCD 布局验证

为了验证正式 F407 使用的文本布局，不再依赖本目录的旧 QEMU 固件。工作区提供一个纯 PC
帧缓冲模拟屏，直接编译当前 `driver` 文本引擎，生成 192x64 放大 BMP，覆盖纯 ASCII、中文
混排、数字 `5/3/8`、中文标点、`-9` 和乘号：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 layout-preview -Open
```

输出默认位于 `tmp/layout_validation.bmp`。该命令不连接 DAPLink、不读取或写入 MCU，适合每次
调整布局后先检查像素结果。

## 历史资料

旧版 QEMU 实验使用 FreeRTOS、TF 程序包和 EEPROM 镜像。旧版入口与场景移入 [本地归档](../docs/DOCUMENTATION.md#本地归档)。
运行旧场景请使用相应历史源码，例如 `221b73f`。旧场景的构建说明、协议字段及测量记录可用
`git show 221b73f:pc_simulator/README.md` 查阅。
