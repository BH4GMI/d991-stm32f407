# D991 计算内核

当前计算器的按键和各应用输入流程见 [界面与交互](../ui/UI_IMPLEMENTATION.md)。编辑器和渲染角色的变化见 [UI 排版](../ui/UI_RENDERING.md)。

按键派发与页面业务在 C 控制器，求值与数值算法由 Rust 提供。实际计算层位于 `rust/crates/d991-engine`，经 `d991-ffi` 静态库供 F407 固件和
主机测试调用。`driver/calculator_engine.h` 是唯一 C ABI 契约；同名 `.c` 仅保留
为历史行为参考，不参与构建。内核不依赖窗口系统、HAL 或动态内存。

## 容量和持久状态

| 项目 | 当前值 |
|---|---:|
| 表达式、结果、提示容量 | 各 192 字节 |
| 矩阵 | `MatA`-`MatD`、`MatAns`，每个最大 10 x 10 |
| 向量 | 4 个，二维或三维 |
| 通用统计数据 | 最多 160 组单变量或双变量数据 |
| 通用表格行 | 最多 128 行；CW 页面按函数数限制为 45/30 行 |
| 多项式根 | 最多四次、4 个复根 |

`calculator_engine_t` 保存角度制、Ans、复数 Ans、A-F 变量、X/Y/M 三个扩展
记忆、随机状态、矩阵、向量和统计数据，并保存 Ans/A-F/X/Y/Z 的十进制影子及 VctA-D 的压缩十进制影子。
计算记录 v3 持久化 X/Y/Z（M 为 Z 别名），v4 还保存 f(x)/g(x) 定义，v5 明确保存语言和复数格式，
v6 写入完整标量十进制影子，v7 追加 VctA-D 的 36 位 BCD 压缩影子。若通用扩展状态超出记录容量，
保存返回容量错误且保留旧有效槽，禁止静默省略影子。v1–v6 均可读取；旧向量从 binary64 恢复，
旧标量状态按其版本规则重建十进制影子。
持久化回归覆盖了完整 CW 上限状态的写入/读回，以及更大 10×10 通用矩阵导致容量不足时保留旧槽；记录多字节字段现显式按小端编码，保持既有 F407/Windows 文件格式。
F407 通过内部 Flash sector 1/2 写入双槽 CRC32 计算状态；TF `0:/Data/STORAGE.BIN`
仅供可选硬件变体。运行时统计最多 160 行；历史主槽保留 128 行区，较新 32 行
的 x/y/frequency 存放在 KV 区之后的专用双槽记录，generation 与 CRC 和主记录配对，擦除扩展区会一并清除）；
没有 TF 或介质失效时继续使用 RAM。基础实数四则、百分比、阶乘、排列/组合、GCD/LCM、实数幂（负底数仅支持整数指数）、
平方根/立方根、一般整数次 root、Int/Intg/Frac、deg/rad/grad、dms/mix、fact、Rnd、带底 log、mod、绝对值、exp/ln、三角/反三角及双曲/反双曲函数、科学记数输入现用
32 位工作十进制并按 CW 23 位兼容精度舍入；复数应用中的实数表达式已有 Decimal 快路，含虚部的复数运算仍走既有 binary64 路径，CW SOLVE 的 Newton
迭代和结果状态改为十进制，CW 积分与微分的样本、数值估计、误差比较及停止判断改为十进制；超出十进制
三角范围时主计算求值仍会回退到通用求值器。因此完整高精度改造尚未完成，且这些十进制超越函数尚未完成
原机逐位校准。CW 兼容求值现在会直接返回十进制路径识别出的溢出、定义域及除零错误，
避免这些已确定错误被 binary64 重算覆盖；暂未由十进制求值器支持的表达式仍沿用通用求值器，
这条过渡路径的精度差异仍需在后续数值内核重构中消除。
AT24C256 后端仅供独立硬件变体使用，详见
[`CALCULATOR_STORAGE.md`](CALCULATOR_STORAGE.md)。

## 已实现的底层能力

### 异常输入与工作栈

十进制求值的括号和普通运算使用定长栈。需递归计算实参的 `Rnd` 等专用函数最多保留三层求值帧，
binary64 契约的回退解析最多保留十二层递归操作数。达到上限返回容量错误，连续正负号迭代处理。
极端排列组合在溢出时立即结束，科学记数法指数按饱和累加以避免回绕。CW 整式求值失败时恢复
原有 Ans、坐标状态和随机数状态。

### 基础计算减少重复工作

十进制乘法只遍历两个有效尾数，保留原来的乘积列与 32 位工作舍入。
例如 `12.34 × 56.78` 的逐位乘法从 36 × 36 次减到 4 × 4 次。
除数最多 8 位有效数字时走 32 位整数长除法，逐位生成原来的十进制商。
尾数已用尽且余数为零时结束，循环小数仍生成全部舍入位。更长的除数沿用完整十进制除法。
CW 范围检查按指数与固定边界比较，无需为每次运算重解析上下界。

表达式中的 `f/g` 替换和 `Rnd` 注入只在匹配到需转换的调用时构造临时字符串。
普通原地求值的这两步跳过缓冲区复制。容量检查、嵌套调用、错误返回和别名规则保持一致。
4096 组新旧乘除法对拍比较完整十进制结果及失败状态。

Windows release 基准每项执行 10,000 次，取五轮用时中位数：
`12.34 × 56.78` 从 17.61 ms 到 0.45 ms，`1 ÷ 3` 从 32.34 ms 到 1.53 ms，
`123.456 ÷ 0.25` 从 10.89 ms 到 0.32 ms。基准仅计十进制运算，
F407 按键到出结果的延迟和电流仍需实测。

### CW 矩阵十进制服务与表达式入口

`decimal_matrix.rs` 提供独立于旧 10×10 ABI 的 `calc_decimal_matrix_v1_t`：
版本号 1、1–4 行/列、固定四列步长及 16 个类型化 Decimal。加、减、乘、数乘、
转置、Gauss–Jordan 求逆、绝对值及 0–99 次整数乘方使用 48 单元调用方工作区。
求逆按主元绝对值选行，以 Decimal 零判断奇异，不再用固定 `1e-12` 阈值。
行列式与旧 CW Det 入口复用同一消元实现，主元指数独立累计，避免最终值合法但
中途主元乘积越界；最终结果按 23 位有效数字提交。旧通用矩阵 ABI 保留原行为。

`matrix_expression.rs` 提供不透明上下文的尺寸/对齐查询、求值和结果读取接口。
求值只读引擎，支持 MatA–D/MatAns、括号、加减乘、数乘、整数幂、`^-1`、
`Inv/Trn/Abs/Det/Id` 嵌套及 Decimal 标量子表达式。标量科学函数交给现有
Decimal 求值器；不支持的标量命令明确返回 Unsupported，不走 binary64 回退。
MathI 与 LineI 的乘方/阶乘结合顺序分别处理，支持标量阶乘及百分比。
公式限定 191 源字节和 12 个同时存活操作数/嵌套层预算，超限返回容量错误；
这些工程上限尚未与原机输入容量对照。此上下文小于 10 KiB，从 NUMERIC_JOB
所有者的池按需申请，成功、失败均释放，不增加常驻 SRAM。

类型化服务允许调用方直接传入 Decimal 矩阵，结果在失败时保持不变；成功结果
可覆盖操作数。表达式上下文的结果视图只在下次求值或释放前有效；失败请求会
使已有结果失效。表达式计算成功前不提交 Ans、MatAns、变量或随机状态。
控制器已替换原单运算符字符串分支；矩阵结果验证后写 MatAns，标量结果先格式化
成功，再提交 Decimal Ans。错误保留旧答案并释放工作区。

`matrix_bank.rs` 为 CW 的 MatA–D/MatAns 提供调用方持有的压缩 Decimal 状态，
每格保存 36 位 BCD。控制器首次编辑或产生矩阵答案时按需申请约 1.6 KiB；
编辑、查看、清洁/脏草稿 STO、复制、表达式 v2 和跨次 MatAns 续算都读取该状态。
旧 `calc_matrix_t` 保留同步的 binary64 镜像，旧扩展及存储 ABI 的布局没有变化。
未建立影子的旧矩阵显式导入；旧调用方修改镜像后，仅失配的格按新 binary64 值
导入，其他格继续保留 Decimal。直接调用旧接口本身不提供新增精度保证。
矩阵状态内存保留原分配器的释放回调，之后更换运行期工作区分配器也能正确清理。
离开矩阵应用只清除 MatAns；新建/删除清除对应格影子；关机、设置和数据复位、
全部初始化及 controller deinit 释放整个状态。变量存储器复位保留矩阵状态。
该状态遵循 CW 矩阵不跨电源周期保留的现行策略，不加入旧 v7 计算记录；
通用服务直接保存旧 engine ABI 时仍保存 binary64，扩展若使用独立 bank 需管理其生命周期。
标量 Det 及其组合结果以 Decimal 保留。回归包括严重抵消、1e-20 非零主元、
近相关行、Hilbert 4×4 的整数逆矩阵、极端主元指数平衡、组合表达式、输入模式优先级、
版本/容量拒绝、错误位置及分配失败事务。CW 编辑/复制入口会在写入前拒绝通用服务
产生的超 4×4 状态或非法焦点，避免越过 16 格快照；单元格参数求值不替换原 Ans。
资源峰值、板端响应和原机数值方法仍待验收。

复位事务还保留/清除对应的标量 Decimal 影子：设置和数据复位保留 Ans 与九变量的
原有 Decimal，变量存储器复位和电源清理同步清零 binary64 与 Decimal，避免重现旧值。
矩阵 16 字节单元快照仍不能容纳所有超长 Fix 输出，完整查看/滚动适配独立登记为
显示待办；验证类型化超大输入时使用 Norm，不将这项显示缺口当作后端数值完成。

| 模式 | 核心接口和能力 |
|---|---|
| COMP | 实数表达式、数值 SOLVE、定积分、导数、随机数、排列组合、坐标转换 |
| CMPLX | 复数表达式、共轭、辐角、实虚部、直角/极坐标转换与格式化 |
| STAT | 数据增删改、统计汇总、线性/对数/指数/幂/倒数/二次回归 |
| BASE-N | CW 32 位 BIN/OCT/DEC/HEX 整数算术、and/or/xor/xnor、Not、Neg，及 d/h/b/o 单值数制前缀；整数除法截断小数，不接受小数或指数输入 |
| EQN | 一至四次多项式、任意等号两侧形式、数值方程和 2 至 4 元线性方程组 |
| MATRIX | 建立、加减乘、数乘、转置、行列式、逆矩阵、单位矩阵 |
| TABLE | `f(x)` 和可选 `g(x)` 数表生成 |
| VECTOR | 加减、数乘、点积、叉积、模、单位向量、夹角 |
| INEQ | 二至四次不等式，`<`、`<=`、`>`、`>=` |
| RATIO | `A:B=X:D` 和 `A:B=C:X` |

实数表达式支持四则、输入模式相关的乘方结合性、隐式乘法、阶乘、百分比、`nPr`、`nCr`、
三角/反三角/双曲函数、`sqrt/cbrt/root`、`log/ln/exp`、`Abs`、`pi/e/Ans/x`、
`GCD`、`LCM`、`Int`、`Intg`、`Frac`、`fact`、`mix(带分数)`、`dms(度分秒)`、
`Ran#`、`RanInt` 与 `Rnd`。复数表达式额外支持 `i`、`conj`、`arg`、`Re`、`Im`。
`calculator_engine_eval_real_cw_detailed()` 是 CN CW 普通实数计算入口：对不适用十进制快速路径的表达式使用同一解析器的 CW 范围策略，非零输入及每个中间实/虚数分量均限制在 `1e-99` 至 `9.999999999e99`；快速十进制路径在每个运算符归约时执行同一限制。越界会报告溢出并保留原 Ans。主机端 CW 控制器的公式、单元格、变量参数和表格数值均调用此入口。CW 的 SOLVE 使用 `calculator_engine_solve_variable_cw()`，分步接口另提供 `calculator_engine_solve_job_init_cw()`；二者对每次目标函数/导数采样执行范围策略，且失败时不提交 Ans 或目标变量。原 `calculator_engine_eval_real_detailed()` 与通用 SOLVE ABI 不变，仍由 D991 通用服务和扩展调用。复数页面使用 `calculator_engine_eval_complex_cw_detailed()`，并在极坐标输出时另检查半径。复数主辐角（`arg`、复数对数分支及极坐标输出）统一到 `-π < θ ≤ π`，再按当前角度设置转换成度或百分度；因此负实轴的 `-π` 表示统一为 `+π`，符合 CN CW 的 `-180° < θ ≤ 180°` 显示区间。
兼容格式化 ABI 保留 ASCII `<` 作为角分隔标记，LCD 渲染器只在复数/多项式根极坐标结果中将其绘为 `∠`，避免改变旧扩展读取的格式字符串。
单字母变量解析优先级：函数变量 `x`（TABLE/求导上下文）> `X`/`Y`/`M` 扩展记忆
> A-F 变量。
实数专用的 `GCD`、`LCM`、`Int`、`Intg`、`Frac` 和 `fact` 在复数表达式中遇到非零虚部时返回数学错误，不再静默丢弃虚部。

CW 非实复数的整数乘方按[第一代复数章节](https://support.casio.com/global/cn/calc/manual/fx-991CNCW_999CNCW_cn/using_calculator_apps/complex_number_calculations.html)
限制为 `-1e10 < n < 1e10`；非整数和复指数的拒绝按当前 CW 功能口径实现，仍需原机
核验，不能从整数范围说明推断为已经对照。CW 整数幂使用最多 34 次移位的
平方乘法，每次乘法检查 CW 分量范围，避免 `i^9999999999` 经 log/exp 引入相位误差，
同时能在下溢成 binary64 零之前报告越界。MathI/LineI 均覆盖边界、错误位置和
失败保留答案；前序除零/溢出错误不会被乘方错误覆盖。旧通用复数幂仍使用原算法。
该改动仍使用 binary64 复数分量，完整 Decimal 复数和可存储复数的九变量尚未实现。

Pol/Rec 写入 x/y 时同步 Decimal 镜像，并先检查两个输出的 CW 范围。CW 普通实数、
复数和指定变量求值入口对坐标写入采用事务：同一表达式后续可以读取新坐标，整条
表达式成功才保留；除零、语法错误、实数入口拒绝虚部或后续极坐标范围失败时恢复
原 x/y 及其 Decimal 有效位。该工程事务口径的原机副作用仍待逐项对照。
求解初值和旧会话清空也同步变量影子，非法初值不会改写旧初值或变量。

## 显示格式

统计通用 ABI 已增加边界与输出事务：拒绝超出 160 行的结构、非法位置和有效观测中的
非有限数；单元修改失败不改写数据，摘要、回归、分位数及 x/y 估值失败不覆盖调用方
已有输出。结果聚合为 NaN/Infinity 时明确返回溢出。偶数项中位数在同号极大值时先
分别减半，避免合法中位数被求和溢出破坏，同时保留普通与极小数的既有平均顺序。
这些检查不等于统计 Decimal 迁移完成；当前统计主路径仍为 binary64。

显示以 fx-991CN CW 为基线：Norm 使用 10 位有效数字；Norm 1 在绝对值小于
`1e-2` 或大于等于 `1e10` 时用科学记数，Norm 2 把小数阈值改为 `1e-9`。
Fix 0–9 保留指定小数位和尾零，Sci 1–10 指定有效数字（面板 Sci 0 表示 10 位）。
底层旧 `calculator_engine_format_real` 保留 12 位格式以维持扩展 ABI；UI 使用
新增 `calculator_engine_format_norm`。科学记数在屏幕上绘为 `×10` 加上标。
显示记录的 `output` 字节低两位保存四种输入/输出模式，bit 2 保存复数结果格式
（代数 `a+bi` 或极坐标 `r∠θ`）；旧记录未设置此位时默认代数格式。

数学输入/数学输出默认尝试精确格式，支持整数与有限位小数（含科学记数法）的有理数、
π 的有理倍数、四项以内的平方根组合及特殊角三角函数；如 `sqrt(2)+sqrt(8)` 显示
`3√2`，`pi/6` 显示 `1/6 π`。精确模块使用固定容量的迭代解析，不将浮点近似猜成根式；
有理数分子/分母上限为 10⁹。更长小数、超范围指数和不能表示的运算回退小数。
计算工具可以把有理数约分设为自动或手动；手动时保留分子、分母，
`Simp` 对有理结果按最小公因数的最小质因子约分一次，也可显式指定因子。
S⇔D 打开按当前结果类型过滤的 FORMAT 菜单，提供标准、小数、假分数、带分数、
六十进制、质因数分解、工程记数与复数直角/极坐标等可用转换；它不直接切换两种状态。
SHIFT+= 执行近似求值。默认结果格式由 SETTINGS 管理，单次 FORMAT 转换不改写该偏好。
ENG 与 SHIFT+ENG 向相反方向按三位移动指数；设置中可开工程符号和数字分隔。
工程符号目录可在数值后插入 `m`、`μ`、`n`、`p`、`f`、`k`、`M`、`G`、`T`、`P`、`E`，
求值时按 SI 前缀尺度处理，也接受微符号的 `µ` UTF-8 变体。目录输入的 `E` 带独立
内部标记，可继续参与加减而不被当成科学记数法。入口和优先级依据[CN CW 官方工程符号章节](https://support.casio.com/global/cn/calc/manual/fx-991CNCW_999CNCW_cn/advanced_calculations/engineering_symbols.html)
及[官方计算优先顺序](https://support.casio.com/global/cn/calc/manual/fx-991CNCW_999CNCW_cn/technical_information/calculation_priority_sequence.html)；
MathI 的连续乘方保持右嵌套；LineI 按优先级表将乘方、阶乘、百分比和工程前缀
作为同级运算从左到右执行，例如 `2^3k` 得 `8000`、`2^3!` 得 `40320`。
这与[第一代 CN CW 官方优先级表](https://support.casio.com/global/cn/calc/manual/fx-991CNCW_999CNCW_cn/technical_information/calculation_priority_sequence.html)
一致；MathI/LineI 的复杂嵌套键流仍需真机最终校准。

## CW 变量与函数入口

CW 比例求解使用 `calculator_ratio_solve_decimal_cw_v1()`，两种形式均直接接收和
返回 Decimal；已知系数通过只读参数求值，不经 CSV/`strtod`，结果及 STO 保留
十进制来源。指数独立累计，避免中间乘积超界但最终比例合法时误报溢出。
第一代[官方比例说明](https://support.casio.com/global/cn/calc/manual/fx-991CNCW_999CNCW_cn/using_calculator_apps/ratio.html)
明确任何已知系数为零都应报数学错误，CW 入口现按此执行；此前允许非分母零值
的 CW 回归已修正。旧通用 `calculator_ratio_solve_*` double 接口仍保留旧语义。
`test_ratio_decimal_input_and_sto_preserve_source` 验证大数最低位、Fix2、STO、两种
形式及失败不改写变量/Ans；原机结果赋值副作用和全部页面仍待对照。

实体键先映射为 CW 语义：STO 打开 VARIABLE，M+ 打开 FUNCTION，CALC 打开当前页 TOOLS，
ALPHA 打开 fx-991 字母层（锁存后按带字母的键插入该字母并自动释放），AC 执行“取消/上一级”；
ALPHA → SHIFT → = 直接启动控制工程（单个 ROM 扩展时不显示列表）。VARIABLE 菜单支持变量查看、调用、
赋值、编辑和清空；变量名与运算符由目录或对应功能页输入。CW 的 `z/Z` 与 D991 原有 M
共用第九个寄存器，`x/y` 同时接受大小写。旧 STO/RCL 等 C ABI 仍作为兼容接口保留，
不再代表 CW 页面上的按键状态。

CW 标量结果在 VARIABLE 赋值、STO 及 `->A` 等写入路径中保留来源十进制影子：
`calculator_engine_set_variable_decimal_v1()` 接受经过结构验证的 `calc_decimal_t`，同时同步
旧 ABI 使用的 `double` 镜像；`calculator_engine_get_variable_decimal_v1()` 可在变量复制时
读取该影子，旧 `calculator_engine_set_variable()` 保持原行为。
控制器只有在赋值源明确是当前显示的标量结果时才采用类型化写入，矩阵/向量单元格和
用户修改的草稿仍按其各自底层数值写入。键流 `test_sto_preserves_displayed_decimal_result`
在结果 `1/3` 显示后改变 Ans、再将仍显示的结果 STO 到 A，并通过 `A*3` 检查 Decimal
变量影子未被 `double` 往返替换。矩阵仍以 `double` 保存；向量保留既有 `double` ABI 镜像，同时为 VctA-D 保存 36 位 BCD Decimal 影子。CW 向量编辑器的有效草稿以 Decimal 提交；干净草稿、格式切换和 STO 读取底层 Decimal。v7 持久记录保存这些影子，v1–v6 加载时明确回退为 binary64 来源。CW `Det(MatA-D)` 使用 4×4 Decimal 消元。向量 `VctA-D ± VctA-D`、标量与向量乘法、向量叉积、`DotP`、`Abs`、`UnitV` 和 `AngleV` 在影子可用时以 Decimal 运算，并以类型化 Decimal 写入 VctAns 或 Ans；这些向量运算按需申请六个共享 Decimal 工作单元。加/减、缩放、叉积、模和点积的结果按 23 位 CW 精度提交；夹角计算在中间步骤保留工作保护位，避免接近共线时余弦舍入为 1 而丢掉小角度，最后将角度舍入到 23 位。矩阵编辑单元、矩阵其他运算及 MatAns 延续值仍未迁移 Decimal。

复数应用中仅包含实数语义、且在 Decimal evaluator 能力范围内的 CW 表达式会优先由 Decimal 求值并保留 Decimal Ans；实数域失败而复数域可能有效的表达式（如 `ln(-1)`）仍交由复数解析器。含虚部或其他复数运算目前继续使用 binary64 复数内核。

`d/dx(f,a)`、`int(f,a,b)`、`sum(f,a,b)`、`prod(f,a,b)` 可出现在普通实数表达式中；仅线性输入允许将导数/积分写成 `d/dx(f,a,tol)` 或 `int(f,a,b,tol)`，省略容差时分别使用 `1e-16` 和 `1e-10`。
积分、微分、求和和求积内部取样不会覆盖父表达式的 Ans。单个积分/微分/求和/求积任务完成后，控制器把原
公式中的任务范围替换为内部数值结果节点，再交给 CW 求值器；不把中间值格式化为 `%.17g`
后重新解析。求值错误位置会映射回原公式。CW 求和/求积用 32 位工作十进制、23 位兼容精度累计，结果以 `calc_decimal_t` 保存在任务尾部；每项必须由十进制 evaluator 计算，当前尚未支持的函数项返回独立的 `CALC_ERROR_UNSUPPORTED`，不会转经 binary64 后回填。CW SOLVE、积分和微分的函数样本同样经十进制 evaluator；未实现的样本函数显式失败。CW 积分另以十进制计算采样坐标、Gauss–Kronrod 权重、加权样本与区间面积，结果由 `calculator_engine_integrate_job_decimal_result()` 返回；CW job v1 以 Decimal 比较面板误差与子区间容差，边界和用户容差均由 Decimal evaluator 解析。CW 微分的步长、样本、五点差分、误差估值、用户容差与停止比较均采用 Decimal，只有旧结果兼容字段仍提供 binary64 影子。非 CW 积分和微分保留旧 binary64 流程。CW 求和/求积作业拒绝非整数边界，并按[官方函数分析规格](https://support.casio.com/global/cn/calc/manual/fx-991CNCW_999CNCW_cn/advanced_calculations/function_analysis.html)
限制为 `-1e10 < lower <= upper < 1e10`；作业以 64 位计数并可由调用方分步取消。
通用同步解析器目前仍保留 10001 项工作上限，跨应用的异步接入尚未完成。
求和/求积也使用版本化数值任务上下文，每个 step 最多处理调用方指定数量的项；
成功后才提交 Ans，失败或取消保留原 Ans。被积/求和函数中不允许嵌套另一个微积分/求和模板。

CW 控制器现在使用独立积分 Decimal job ABI v1：积分上下限、用户容差、Gauss–Kronrod
误差估值、区间容差分配、区间中点和累计值都保留 Decimal；成功后类型化结果直接写入公式
Decimal 结果节点。旧的 integrate job v2、f64 容差接口和同步接口保持不变，供已有扩展继续使用。

## CW 目录和函数记忆

OPTN 打开中文目录；SHIFT+7/8 直达 47 个科学常数/40 个方向的单位换算。
常数采用 CODATA 2018 SI 值，`const(1..47)`、`conv(value,1..40)` 的编号与
`driver/calculator_catalog.h` 同序，数值实现位于 Rust `catalog.rs`。普通 CW 实数求值
把 `const()` 和 `conv()` 参数保留为十进制数，科学常数使用与目录浮点表逐项对应的十进制字面量，
单位换算的因子、正反运算及华氏温度仿射转换不再先转成 binary64；源值仍采用当前目录数据精度，
尚未原机逐位校准。温度使用
仿射换算；常数中的微小非零量不会被显示为零。

目录可注册当前输入为 f(x)/g(x)，每个定义上限 47 字节；调用与数表共用定义，
支持有限复合调用，递归或展开超过 191 字节时报告错误。定义仅存 RAM。
`log(base,value)` 与 `logbase(base,value)` 均遵循 CW 参数顺序；单参 log 为常用对数。
`Rnd(x)` 依据当前显示格式修改后续计算值：Norm 1/2 舍入到 10 位有效数字，Fix 舍入到所设小数位数，Sci 舍入到所设有效数字；Fix/Sci 的选择会保存在引擎计算设置中。行为按[官方算术运算章节](https://support.casio.com/global/cn/calc/manual/fx-991CNCW_999CNCW_cn/advanced_calculations/numeric_calculations.html)实现。
`aRb` 给出商与余数，Ans 只保存商；不适合余数除法的负数/大数回退普通除法。
当前 UI 从 CATALOG 插入该运算符，不使用 ALPHA 字符层。

多语句使用 `:` 分隔、连续按 = 顺序执行，`->A` 等后缀赋值。每条成功语句立即提交；
后续语句失败时保留前序 Ans/变量，焦点仍指向失败语句以便修正后重试。运算验证须在目录
中显式开启，支持 `= != < <= > >=` 与比较链；关闭时保留项目原有等式求解行为。

## 方程规则

`calculator_engine_solve_equation()` 不要求输入标准多项式形式。它将等号两侧
转换为 `左式-右式=0`，可识别例如 `2*x^2=5*x-2`、`Ax^2=Bx-C` 和因式表达式。
可化为一至四次多项式时返回全部复根；不能化简时执行数值 SOLVE。恒等式返回
“全部实数”，矛盾式返回“无解”。计算模式与方程模式输入包含 `=` 时都经由该接口。
方程应用的 SOLVE 另使用 `calculator_engine_solve_variable_cw()` 和版本化的
`calculator_engine_solve_job_init_cw()`：允许显式等式或默认等于零的表达式，按所选变量
运行中心差分 Newton，并返回左右差残差。固件控制器把求解按每个 Legacy 周期一轮 Newton
迭代推进，结果页显示“正在求解”，AC、HOME 或 BACK 可取消；取消和失败都不提交 Ans 或
目标变量。未收敛时进入继续/退出页，继续从最后的近似值重新开始。导数使用带误差估计的
五点中心差分，逐步缩小采样步长；CW 控制器调用独立的
`calculator_engine_derivative_job_*_decimal_v1()`，求值坐标、步长、采样值、差分分子/分母、
估值与最终 Ans 使用 Decimal，误差估计和容差停止判断仍转为 binary64；旧 derivative job v2
保留原 f64 语义。积分对用户容差运行自适应 Gauss–Kronrod，并设 4096 个区间估计的工作上限，
超限返回“不收敛”。容差需大于等于 `1e-22`。CW 导数结果通过 Decimal 结果节点回填，避免
先转 f64 再写回结果节点。选中 `A` 到 `F`
时使用命名变量覆盖，保留同时出现的 `x/y/z` 存储值；仅成功时写入目标变量和 Ans。
导数及积分暂不支持嵌套模板。

比例两种形式按交叉乘积计算：`A:B=X:D` 得 `X=A×D/B`，`A:B=C:X` 得 `X=B×C/A`。
只有实际除数 `B` 或 `A` 等于零时返回除零；其他已知值为零时结果允许为零，任何有限非零除数
都不受通用内核的绝对 epsilon 阈值误拒。CN CW 原机对零比例的具体提示仍待实机确认。

不等式求解先按实际非零最高次项降次，再对缩放后的多项式递归求导隔离实根，在单调区间内二分求根；偶重根从临界点的浮点误差界识别。二次式使用补偿判别式，避免固定虚部/绝对差阈值把临近实根合并。关系区间依据根的奇偶重数翻转符号；非严格关系会加入孤立重根端点并合并相接的闭区间，零多项式按全实数/空集处理。回归覆盖二次重根、约 `1e-8` 间隔的两个实根、降次、四个根、四次重根及常数零式；显示端点仍需原机对照。

数值作业 ABI 版本 2 的 `calculator_engine_solve_job_*`、`calculator_engine_integrate_job_*` 和 `calculator_engine_derivative_job_*` 提供调用方持有的分步计算上下文。版本 2 为 CW SOLVE 上下文增加十进制当前值、残差和有效性状态；版本 1 上下文会被拒绝。调用方通过 size/alignment 查询申请满足对齐的内存，初始化时绑定引擎与不可变 NUL 结尾表达式；每次 step 使用非零预算，SOLVE 预算按 Newton 迭代计、积分按 Gauss–Kronrod 区间计、微分按五点中心差分细化次数计。step 之间可读取状态或取消。CW SOLVE 的表达式采样与 Newton 差分/更新使用固定十进制值，成功时将 Decimal 根和残差影子直接提交给 Ans 与目标变量，再同步 binary64 兼容字段；`calculator_engine_solve_job_decimal_result()` 在成功后提供类型化根/残差，`calculator_engine_format_decimal_real()` 按当前 Fix/Sci/Norm 设置直接格式化 Decimal。计算器 SOLVE 结果页使用 Decimal 值生成根与 L-R 文案，不经 binary64 往返；非 CW 求解保留原 binary64 路径。SOLVE 的兼容结果 API 仍返回 binary64 根、残差和迭代次数；积分返回部分或最终估计值与已处理区间数；微分返回当前最佳估计值与细化次数。引擎和表达式须在作业生命周期内保持有效且不被并发修改。成功完成时才提交 Ans（SOLVE 还提交目标变量）；失败或取消不提交。状态为运行、完成、失败或取消；终态重复推进保持终态。旧同步 API 保留；同步 SOLVE、积分与微分都复用对应 job 实现。
CW 微分控制器改用独立的 Decimal job ABI v1，因而无需改变既有数值作业 ABI v2 的布局和行为；上下文内部以 Decimal 保存 tolerance 与 observed error，并基于 23 位兼容工作精度估计舍入停止下限；显式与默认容差通过 Decimal evaluator 解析。通用微分 v2 继续返回 binary64 结果。CW SOLVE 初值现可通过 `calculator_engine_solve_job_init_cw_decimal_v1()` 以 `calc_decimal_t` 初始化，旧 `double` 初始化入口和 job v2 上下文保持不变；控制器仅为旧页面预览维护 binary64 影子，求解状态、目标变量、Ans 和结果均保留 Decimal。`calculator_engine_solve_job_decimal_snapshot()` 提供运行或失败作业的只读十进制近似值/残差，供 SOLVE 的“继续”流程保留当前迭代值；`calculator_engine_decimal_to_roundtrip_text_v1()` 生成可由 CW 输入解析器重读的科学记数文本。Decimal 幅值比较显式处理零，确保零残差能在容差判断中正确收敛。

CW 积分面板的 Gauss–Kronrod 误差估值现保留为 Decimal，并与 Decimal 化的区间容差比较；v2 上下文仍存储 binary64 容差和 0.5 细分因子，因而这些参数来源及细分调度还未做到全 Decimal。非 CW 积分继续使用 binary64 误差估计。
控制器会为具有已验证来源的标量结果保留 `calc_decimal_t` 副本，并在新结果或清空时更新来源有效位。结果 FORMAT 选项的 Norm/Fix/Sci 使用该副本，避免再次经过 binary64；尚无 Decimal 标量来源的矩阵和扩展输出继续使用各自的类型路径。向量变量/答案另有 Decimal 影子，供查看、编辑和向量运算使用。
四类数值作业均通过版本化上下文执行；SOLVE、积分和微分提供通用及 `_cw` 初始化入口，求和/求积提供 `_cw` 入口。CW 作业逐次对函数采样及最终数值施加 fx-991CN CW 范围限制，通用初始化入口保留原行为。CW 任务样本和求和/求积项必须由十进制 evaluator 求值；未实现的函数返回独立 `CALC_ERROR_UNSUPPORTED`，不再经 binary64 求值后回填或加入累计值。计算页面对不重叠的 `int(...)` / `d/dx(...)` / `sum(...)` / `prod(...)` 子表达式按原始出现顺序复用同一上下文分步运行，Legacy 每周期最多推进一个面板、细化轮次或求和项；各子任务间恢复进入计算前的 Ans，全部成功后通过多个结果节点一次性求值和提交。退出会取消当前子任务并丢弃之前的暂存结果。数值分析可处于多语句中的独立语句，并在异步计算成功后提交该语句的赋值、推进下一语句；失败或取消保留原变量和当前语句。嵌套任务和运算验证模式下的数值分析目前在计算页显示“请拆分数值分析运算”，防止回退到同步求值；官方手册没有明确说明嵌套模板是否允许，此项保留原机待核验。通用引擎 ABI 仍保留原同步能力。其他应用中的函数分析目前尚未统一接入异步任务调度。

CW `d/dx` 现由 `CwDerivativeDecimalJobV1` 提供新增 ABI v1 上下文：x、步长、采样位置、函数样本、五点差分估值和最终 Decimal 结果都不通过 binary64 往返；自适应误差估计和容差停止比较仍使用 binary64。CW `int` 使用 Decimal job v1，只有旧 v2 兼容结果和容差接口经过 binary64。控制器将 typed result 直接写入公式 Decimal 结果节点；原 `calculator_engine_derivative_job_*` 和 integrate job v2/synchronous 接口继续保留原行为。

控制器使用 `calculator_engine_numeric_job_size()` 和
`calculator_engine_numeric_job_alignment()` 为四类互斥作业申请统一的上下文；在查询的作业区之后预留 21 个 `calc_decimal_t` 结果槽，供多节点公式暂存任务结果，不在 UI 侧复制任何 Rust 作业结构尺寸。F407 从加锁的 32 KiB 内部池按作业生命周期申请并释放；主机回放使用对齐检查后的宿主分配器。申请失败时作业不启动，Ans 与其十进制影子保持不变。上下文分配及取消的主机回归覆盖了失败、成功和活动作业退出路径。
`calculator_engine_get_capabilities()` 提供版本 1 的稳定能力描述：功能位、最大表达式字节数、通用统计/数表行数、矩阵/向量/多项式上限与数值作业状态数。能力位可向后兼容追加，`CALC_CAP_DECIMAL_VECTOR` 表示 VctA-D 具有经 ABI getter/setter 维护的 Decimal 影子，并支持 Decimal 向量运算；仅检查 `abi_version` 的旧客户端仍可读取原布局。新增的结果节点求值接口使用独立 ABI 版本 1，并由 `CALC_CAP_RESULT_NODE` 能力位声明；单节点与 binary64 批量接口保留，新增的十进制批量接口接受最多 21 个按源位置递增且互不重叠的操作区间，覆盖 191 字节表达式中最密集的 `d/dx(x,0)` 模板组合，转换后的语法错误映射回原输入。十进制 evaluator 的多参数函数递归沿用同一 CW 范围、X 环境与结果节点表；参数运算越界时不会因外层 `log`、`mod` 等结果较小而绕过检查。求和/求积通过 decimal-result API 返回 23 位兼容精度累计值，主机回归覆盖 `Σ(0.1,1,20)=2`；控制器把结果存在作业上下文尾部，避免通过 binary64 或显示文本传递。矩阵 10×10 和表格 128 行是通用引擎上限；CN CW 界面可以施加更低的机型容量限制。结构布局在 C/Rust ABI 测试中锁定。

## UI 接入范围

`driver/calculator_controller.c/.h` 是计算 UI 的唯一业务层。COMP、CMPLX、BASE-N、
矩阵以及向量、统计、函数表、不等式和比例均通过实际按键流程接入。
EQN 模式先提供线性方程组、多项式方程和求解方程选择；求解方程使用 EXE 登记、目标
变量、初始值/执行和求根结果页。线性方程组仍进入高级页，提供 an+bn 录入
（未知数个数 + 每行 `a,b,c` 系数）；多项式方程进入系数页（最高次到常数项，自动由
系数个数确定 2–4 次）。
多项式也可在 COMP 中输入含 `=` 的表达式触发；多根结果使用可滚动结果页。
高级页面把字段保存在 `calculator_ui_t` 的固定容量缓冲中；控制器负责 CSV/表达式解析、
维数和范围校验，并将结果写回页面结果区。扩展程序仍只能通过受限 VM 系统调用访问内核。

统计 UI 提供逐格 x/y/Freq 编辑、单/双变量汇总、七种回归和频数模式；编辑器路径由
统计内核直接按权重计算，不扩展成临时样本数组，160 行均可使用完整 `uint16` 频数。
CW 页面按列数限制为 160/80/53 行。回归 ABI 的 a/b/c 保留既有常数项在前的定义，UI 单独映射为
CN CW 的 `y=ax+b`、`y=ax²+bx+c` 系数顺序。统计内核将 e 指数模型
`a·e^(bx)` 与任意底模型 `a·b^x` 分开拟合，并分别以斜率和底数返回第二系数。
数表页面按 CN CW 限制为单函数 45 行、
双函数 30 行，x/f/g 同行显示；通用引擎仍保留 128 行容量，
上下键浏览全部数据，不再只显示前四行。逐页求值不分配整表静态缓冲。

完整来源、型号差异、已实现键流与未完全对齐的范围见
[`FX991CW_FUNCTIONS.md`](../ui/FX991CW_FUNCTIONS.md)。基础四则和部分实数函数已使用固定内存
十进制路径，按 23 位兼容精度舍入；含虚部的复数运算、统计、矩阵及部分数值分析仍有 f64
计算路径，不宣称整体与 Casio 内部精度逐位一致。统计编辑器仍使用项目固定容量字段输入。积分采用
嵌入式 7/15 点自适应 Gauss–Kronrod，默认容差 `1e-10`；导数采用带步长细化的
五点差分，默认容差 `1e-16`。两者现均接受可选显式容差并受固定计算上限约束；
原机节点、舍入、停止及用户指定容差的显示结果仍未完成对照。

## 验证

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/d991.ps1 preflight
```

该入口运行全部 CTest 和当前 F407 GNU Arm 构建。预览使用正式 C 控制器、Rust
计算库和 LCD 渲染器：

```powershell
python tools/make_fx991cw_preview.py
```

输出位于 `ui_previews/fx991cw/`，固件位于
`keil_project/gcc_ninja_windows/D991_F407.elf/.hex/.bin`。实际资源占用以本次
preflight 链接输出和 map 为准；pc_simulator 仍不能作为当前固件的等价验证。
