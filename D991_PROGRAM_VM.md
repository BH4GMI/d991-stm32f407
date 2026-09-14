# D991 受限程序虚拟机

TF 卡中的 `.BIN` 文件是 `D991PRG1` 程序包，不是 STM32 ARM 固件。加载器先验证魔数、ABI、长度、
权限、CRC32、边界和 UTF-8 名称；只有通过验证的包会进入菜单。扩展虚拟机的可移植核心位于 Rust
crate `rust/crates/d991-vm`（连同 d991-engine、d991-storage，经聚合 crate d991-ffi 以静态库
`libd991_ffi.a` 链入固件）；`driver/d991_program_vm.c`、`d991_program_runtime.c`、
`d991_vm_services.c` 等同名 C 文件仅作行为参考保留，不参与任何构建；`driver/d991_program_vm.h`
等 C 头文件是唯一 ABI 契约。

代码不经整段复制：进入扩展时固件把 VM 状态绑定到静态缓冲，字节码由 VM 经包读取回调从 TF
流式取指（`d991_program_loader_open_code_stream`），
因此扩展程序无法直接访问 SPI、FatFs、GPIO、DMA、NVIC、内部 Flash 或任意存储物理地址。

## 资源限制

执行资源由包头声明（偏移 `0x34/0x38/0x3A` 的 `ram_size/stack_words/call_depth`）；
声明为 0 时回退 ABI 1 传统默认值。固件侧静态缓冲是硬上限，超过即拒绝启动
（`D991_EXTENSION_RAM_SIZE`、`D991_EXTENSION_STACK_WORDS`、`D991_EXTENSION_CALL_DEPTH`）：

| 项目 | 声明为 0 时的默认值 | 固件上限 |
|---|---:|---:|
| 程序私有 RAM | 2 KiB | 48 KiB |
| 操作数栈 | 64 个 `int32_t` | 256 字 |
| 调用深度 | 16 | 64 |
| 单包大小 | - | 5 MiB（视频资源包上限） |
| 扩展注册表 | - | 8 项（`D991_PROGRAM_MAX_COUNT`） |

内置 `CONTROL.BIN` 按上限满配声明（48 KiB RAM / 256 字栈 / 64 层调用深度）。

超出栈、调用深度、RAM 地址、代码地址或权限时，解释器立即终止该程序并将错误交给 UI；
不会让程序留在后台继续运行。

`HALT` 是正常结束，不会额外覆盖程序最后一次 `SYSTEM` 调用提交到屏幕的内容；只有异常终止才显示
虚拟机错误。

菜单切换、复位、关机、读取失败、异常终止和正常 `HALT` 都会结束当前运行时。每次切换分配新的
generation，排队中的旧启动请求会被丢弃，正在执行的旧程序会在解释器指令边界取消。退出时统一清零
操作数栈、调用栈、私有 RAM 和流式读取缓存，然后把绑定状态恢复为零。

## 执行模型：时间片而非总预算

扩展 VM 运行在 FreeRTOS Legacy 任务上，每次最多执行 512 条指令
（`D991_VM_SLICE_INSTRUCTIONS`），时间片之间重新扫描矩阵并
处理 UI；只要程序 `YIELD` 或尚未结束，就按时间片无限期继续执行，不存在总的指令预算。
`D991_PROGRAM_VM_INSTRUCTION_BUDGET`（20000）是调用
`d991_program_vm_run/run_slice` 时传入 budget=0 的回退默认值，固件始终显式传 512。

`CONTROL` 在输入循环显式 `YIELD`；原生（native）扩展和 `VID0` 视频包走各自的专用路径，
不占用字节码解释器。

## 内存池

固件不使用 `malloc/free`。应用共享池为内部 SRAM 中的 32 KiB、256 字节页分配器
（`D991_INTERNAL_POOL_SIZE`、`D991_MEMORY_INTERNAL_PAGE_SIZE`），可选外接 PSRAM
作为第二区域（探测成功后并入）。该池服务扩展程序的 `MEMORY_ALLOC/FREE/READ/WRITE/SIZE`
（SYSTEM 31-35）系统调用、存储层保存/载入与 KV scratch 等按需申请；所有路径在返回前清零并释放。
扩展 VM 自身的栈、调用栈和私有 RAM 不占用该池，来自静态 `.bss`/CCM 缓冲。

## ABI 1 字节码

多字节立即数均为小端序。跳转和调用目标是相对于程序代码起点的字节偏移。基础整数子集：

| 操作码 | 指令 | 行为 |
|---:|---|---|
| `00` | `HALT` | 正常结束 |
| `01 i32` | `PUSH_I32` | 压入 32 位整数 |
| `02`-`06` | `ADD SUB MUL DIV MOD` | 两操作数整数运算 |
| `07` | `NEG` | 取负 |
| `08` / `09` | `DUP` / `DROP` | 复制或弹出栈顶 |
| `0A u16` | `LOAD8` | 从私有 RAM 读取一个字节并压栈 |
| `0B u16` | `STORE8` | 弹栈并写入私有 RAM 的一个字节 |
| `10 u16` | `JUMP` | 无条件跳转 |
| `11 u16` | `JUMP_ZERO` | 弹栈；值为零时跳转 |
| `12 u16` / `13` | `CALL` / `RETURN` | 受限子程序调用 |
| `20 u8` | `SYSTEM` | 请求一个已声明权限的系统服务 |

在此之上 ABI 1 还定义了比较/位运算、checked 算术、F64 浮点运算与转换、32 位跳转/调用
（`JUMP32/CALL32`）、间接寻址加载/存储、`YIELD`、`ERROR_GET/ERROR_CLEAR`、`CODE_COPY`、
`EXIT_HANDLER_SET/EXIT` 等扩展操作码；完整列表见 `driver/d991_program_vm.h`。
F64 值占两个栈字，低 32 位在前。

## SYSTEM 系统调用

系统调用编号 0-45 定义在 `driver/d991_program_vm.h`，包内 `0x16` 处的 16 位权限位图
必须覆盖所调用的编号；固件只接受掩码 `0x07ff` 内的 11 种权限位
（`D991_PROGRAM_PERMISSION_MASK`），未知位直接拒绝加载。
主要分组：

- `0` `CALC_EVAL`（表达式求值，结果写入私有 RAM）、`1` `DRAW_TEXT`（显示私有 RAM 中的 UTF-8 文本）。
- `2` `READ_KEY`、`21` `INPUT_POLL`、`28` `INPUT_STATE`、`30` `INPUT_POLL_TIMED`：接收矩阵事件。
- `3` `READ_RESOURCE`：读取包内资源目录；`27` `FILE_READ`：按声明权限读取 TF 只读共享文件。
- `4/5` `KV_GET/KV_SET`：本程序持久化 KV（见下节）。
- `6-8` GPIO、`9/10` 时钟 profile 查询/切换（空闲/计算两档）、`23-26` UART、`36-38` SPI。
- `11-13` `MATH_EXEC`/`STRING_FORMAT`/`BIGINT_EXEC`：委托给 Rust `d991-vm` 服务。
- `14-20` 画布（清屏、像素、线、矩形、文本、BLIT、提交）、`44` `CANVAS_POWER`（上标排版）、
  `45` `CANVAS_LATEX`。
- `22` `UI_TITLE`、`29` `TIME_MILLIS`、`31-35` 内存池、`39-41` 扩展枚举/信息/打开、
  `42` `BASIC_IME`、`43` `DOCUMENT_VIEW`。

### 两层错误约定

系统调用失败按成因分两层，二者共存是有意设计：

- **硬错误（终止会话）**：固件或契约被破坏时，`vm_system_call` 返回
  `D991_VM_ERROR_STACK/FORMAT/IO/PERMISSION` 等状态，
  解释器停止并把错误交给 UI 显示，扩展会话结束。典型成因：参数根本不在私有 RAM 内、
  调用了未声明权限的服务、操作数栈下溢。
- **软错误（压入 `-1`，程序继续）**：访客程序本应自行处理的运行期失败，以 `-1` 压回操作数栈，
  不终止会话。典型成因：TF 缺失或 KV 介质不可用（`KV_GET/KV_SET`）、当前没有按键
  （`READ_KEY`/`INPUT_POLL`）、资源读取越界失败、内存池分配失败。程序据此选择易失运行或重试。

判断标准：凡是"固件实现或包声明有问题"走硬错误；凡是"环境暂时不满足、程序可以预期并处理"
走软 `-1`。

### 程序私有 KV

| 调用 | 入栈顺序（从先到后） | 返回栈顶 |
|---|---|---|
| `SYSTEM 4` KV_GET | `key, address, capacity` | 成功为实际字节数；键不存在、存储介质缺失或读取失败为 `-1` |
| `SYSTEM 5` KV_SET | `key, address, length` | 成功为 `1`；存储介质缺失或写入失败为 `-1` |

`key` 范围为 `0-14`，`address` 和长度必须落在程序私有 RAM 内，`capacity/length` 最大 64
字节（`CALC_STORAGE_KV_KEY_COUNT`/`CALC_STORAGE_KV_VALUE_CAPACITY`）。第一次成功写入会把
包内 `display_name`（最多 24 个 UTF-8 字节）
保存在同一命名空间；该名称和所有键值可从 `SHIFT + MENU -> 存储管理 -> 程序数据 管理` 查看或按
程序清除。清除不要求 TF 中仍有该 `.BIN`，依据持久化存储中的 `program_id` 完成。

缺少 TF 或用户状态文件不会终止扩展程序（软 `-1`），程序可根据返回值选择易失运行。

## 运行链路

```text
SHIFT + RESET -> 启动阶段挂载 TF、扫描并建立 8 项注册表快照
菜单选择 -> Legacy 任务绑定流式运行时 -> 512 指令时间片循环 -> HALT/错误/取消 -> 清理 -> LCD
```

正式固件默认启用 FreeRTOS（`D991_ENABLE_RTOS`），任务划分为
Input（矩阵扫描）、Legacy（UI/计算/扩展 VM/TF）、Display、Storage（延迟保存）与 Native
（原生扩展池）。任务栈全部位于 CCM。FatFs 的所有权在 Legacy 任务内串行化，不会并发访问。
运行期间不检测热插拔；拔卡后启动扩展会报告文件读取错误，内置计算器数据不会丢失。

## 数值结果格式约定

扩展程序经 `MATH_EXEC`（EVAL_REAL/SOLVE/INTEGRATE/DERIVATIVE/FORMAT_REAL）与
`STRING_EXEC` 的 `FORMAT_F64`（options=0 默认格式）得到的数值文本遵循统一产品约定：
整数值保持整数输出（如 `2`），非整数四舍五入固定 3 位小数（如 `2.667`）。
`FORMAT_F64` 显式指定 options=1..12 时按调用方要求的小数位输出。
实现位于 Rust `d991_engine::format::format_real_result`，由 `d991-vm` 服务调用。

程序包的完整文件格式和目录扫描流程见
[`TF_PROGRAM_ARCHITECTURE.md`](TF_PROGRAM_ARCHITECTURE.md)。
