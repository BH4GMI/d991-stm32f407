# fx-991CN CW 页面注册表

本文件是 CW 参考页面注册表。D991 的 HOME 编号见 [项目首页](../../README.md)，CN X 对照见 [原机对照](#原机对照)。

本表是 [功能对齐清单](FX991CW_FUNCTIONS.md) 的页面索引，不另立功能完成口径。页面 ID 保持稳定；实现映射到当前 `calculator_ui_screen_t`，并由 `tools/check_fx991cw_traceability.py` 核对源码与测试引用。一个 enum 页面承载多种应用或焦点状态时，需用独立键流和标准帧验证各状态。表中的 `已锁帧` 仅表示至少有对应代表帧，不代表该页所有焦点/滚动/语言组合都验收。

状态说明：`部分帧` 表示已有预览或代表帧，但无完整像素基线；`未登记` 表示还没有对应的稳定页证据。原机对照统一尚未完成。

| 页面 ID | enum 页面 | 页面职责及覆盖状态 |
|---|---|---|
| `P-CALCULATE` | `CALCULATE` | 输入、结果、公式模板、光标、历史；有锁帧，只有代表表达式 |
| `P-HOME` | `MENU` | 十项 CW 应用；首页与第二页（Vector/Ratio）代表帧已锁，右移至第 9/10 项键流回归通过；所有中间焦点/边界仍未逐帧覆盖 |
| `P-SETTINGS-ROOT` | `SETUP_ROOT` | 计算/系统/复位分类；有中英文代表帧 |
| `P-SETTINGS-OPTIONS` | `SETUP` | 计算设置列表；部分帧，焦点未全覆盖 |
| `P-SETTINGS-DETAIL` | `SETUP_DETAIL` | 系统设置选项；部分帧 |
| `P-RESET` | `RESET` | 三类复位、确认与取消；代表帧已有 |
| `P-CATALOG` | `CATALOG` | 上下文命令目录；有中英文代表帧，未覆盖所有应用上下文 |
| `P-VARIABLE` | `CATALOG` | VARIABLE 值列表及调用/赋值/编辑/清空动作页；中英文值/操作代表帧已锁，Decimal 显示/复制有主机键流；全变量滚动、编辑与返回焦点仍未覆盖 |
| `P-FUNCTION` | `CATALOG` | FUNCTION f/g 管理；中英文代表帧已锁，定义/复合引用的完整键流未闭环 |
| `P-FORMAT` | `CATALOG` / `ADVANCED_RESULT` | 按结果类型过滤格式及转换；代表帧已有，完整返回流未覆盖 |
| `P-TOOLS` | `ADVANCED` / `CATALOG` | 当前应用工具；计算、统计、数表有代表帧，其余按应用补齐 |
| `P-STAT-TYPE` | `STATISTICS_TYPE` | 单/双变量选择与类型切换；代表帧及主机回归 |
| `P-STAT-EDITOR` | `STATISTICS_EDITOR` | x/y/Freq 网格、首尾和滚动；多种代表帧及主机回归 |
| `P-STAT-TOOLS` | `ADVANCED` | 频数、行操作、排序和统计计算入口；工具与行编辑菜单有中英文锁帧及主机回归，列表按 12 px 行距分隔 |
| `P-STAT-REGRESSION` | `ADVANCED_RESULT` | 七类回归选择、分页和结果；两页选择菜单有中英文锁帧及主机回归 |
| `P-STAT-CALC` | `CATALOG` / `ADVANCED` | 统计命令、估值目录和双页操作；代表帧，命令覆盖未完成 |
| `P-TABLE-TYPE` | `ADVANCED` | f(x)/g(x) 类型选择；部分帧 |
| `P-TABLE-RANGE` | `ADVANCED` | 起点、终点、步长输入；部分帧 |
| `P-TABLE-EDITOR` | `ADVANCED_RESULT` | x/f(x)/g(x) 行编辑、验证、追加删除；代表帧及部分主机回归 |
| `P-TABLE-TOOLS` | `ADVANCED` | 数表工具和运算验证；有中英文代表帧 |
| `P-EQUATION-TYPE` | `EQUATION_TYPE` | 联立、多项式、SOLVE 三入口；代表帧 |
| `P-EQUATION-SIZE` | `EQUATION_SIZE` | 元数/次数选择；代表帧 |
| `P-EQUATION-COEFFICIENTS` | `EQUATION_COEFFICIENTS` | 联立/多项式系数录入；多种代表帧及主机回归 |
| `P-EQUATION-VERIFY` | `ADVANCED` / `ADVANCED_RESULT` | 答案输入、反馈和解；代表帧及主机回归 |
| `P-SOLVE-TARGET` | `EQUATION_SOLVE_TARGET` | 目标变量选择；部分帧 |
| `P-SOLVE-INITIAL` | `ADVANCED` | 初值/执行焦点；代表帧 |
| `P-SOLVE-RUNNING` | `ADVANCED` | 分步运行、未收敛继续/返回、取消；运行与继续提示有中英文代表帧，键焦点和板端响应待验收 |
| `P-SOLVE-RESULT` | `ADVANCED_RESULT` | 解、残差、赋值及返回编辑；代表帧 |
| `P-COMPLEX` | `CALCULATE` | 复数表达式、格式和错误；极坐标结果有锁帧，其余部分覆盖 |
| `P-BASE-N` | `CALCULATE` / `CATALOG` | 四进制输入、转换和逻辑目录；逻辑/前缀代表帧 |
| `P-MATRIX-TARGETS` | `MATRIX_TARGET` | MatA–D 与 MatAns 列表；部分帧 |
| `P-MATRIX-OPTIONS` | `MATRIX_TARGET_OPTIONS` | 新建/编辑/查看/复制/删除；代表帧 |
| `P-MATRIX-DIMENSIONS` | `MATRIX_DIMENSIONS` | 行列尺寸选择；代表帧 |
| `P-MATRIX-EDITOR` | `MATRIX_EDITOR` | 单元格草稿和焦点；基础/Fix/Sci 代表帧及数据保护回归 |
| `P-MATRIX-VIEWER` | `MATRIX_VIEWER` | 矩阵与 MatAns 浏览/STO；MatAns 代表帧 |
| `P-VECTOR-TARGETS` | `VECTOR_TARGET` | VctA–D 列表；中英文代表帧 |
| `P-VECTOR-OPTIONS` | `VECTOR_TARGET_OPTIONS` | 新建/编辑/查看/复制/删除；中英文代表帧 |
| `P-VECTOR-DIMENSIONS` | `VECTOR_DIMENSIONS` | 二/三维选择；中英文代表帧 |
| `P-VECTOR-EDITOR` | `VECTOR_EDITOR` | 分量输入、焦点和数值格式；中英文代表帧及数据保护回归 |
| `P-VECTOR-VIEWER` | `VECTOR_VIEWER` | 向量/VctAns 浏览和 STO；代表帧 |
| `P-INEQUALITY-DEGREE` | `ADVANCED` | 次数选择；部分帧 |
| `P-INEQUALITY-RELATION` | `INEQUALITY_RELATION` | `<、≤、>、≥` 选择；代表帧 |
| `P-INEQUALITY-COEFFICIENTS` | `ADVANCED` | 系数编辑；代表帧 |
| `P-INEQUALITY-RESULT` | `ADVANCED_RESULT` | 数学输出显示区间不等式；其他输出显示边界字母、右对齐数值；空集和全实数保留专用结果，内置 ≤ 字形及两种布局有锁帧/主机回归 |
| `P-RATIO-TYPE` | `RATIO_TYPE` | 两种比例形式；代表帧 |
| `P-RATIO-EDITOR` | `ADVANCED` | 已知项/未知槽编辑；两种形式代表帧 |
| `P-RATIO-RESULT` | `ADVANCED_RESULT` | X 结果、格式、赋值和返回；代表帧及主机键流 |
| `P-D991-TOOLS` | `D991_TOOLS` | D991 系统工具；有预览，不属于 CW 功能页面 |
| `P-STORAGE` | `STORAGE` | 内部 Flash 计算状态页（清除计算数据/全部数据）；独立 D991 入口，不属于 CW HOME |
| `P-TUTORIAL` | `TUTORIAL` | 设备教程；D991 页面，语言覆盖未完成 |
| `P-STATUS` | 消息/运行子状态 | 错误、忙碌、取消、待机、自动关机和身份；仅部分错误/忙碌帧 |

## 帧与回放维护规则

- 目前锁定帧以 `driver/tests/ui_frame_baselines.json` 为准；未在该文件出现的图片只能作为预览，不能登记为像素验收。
- 每个 `P-*` 都应至少关联一个正常、边界、非法或取消键流；同一页面有多个应用上下文时分别建立 `K-*`。
- 生成帧时固定光标闪烁阶段。帧差异须人工检查布局后才能更新哈希。
- 页面注册表描述当前实现映射，不会把 enum 枚举全覆盖当作完整复刻；每项原机对照仍需实机或可靠官方模拟器证据。

## 原机对照

CW 页面按使用指南逐页对照，把按键顺序、LCD 正文和反色状态作为核对项。
项目的实际覆盖和剩余差异见[功能清单](FX991CW_FUNCTIONS.md)。
复核可用[模拟器 CLI](../../pc_simulator/README.md#批量-cli)逐键输出并导出 BMP，
历史逐页记录和 CN X 对照工具见[本地归档](../DOCUMENTATION.md#本地归档)。
