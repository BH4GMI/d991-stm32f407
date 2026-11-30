# fx-991CN CW（fx-991CW ClassWiz）功能对齐清单

本清单按 CW 参考机编排。实际 D991 HOME 编号按 [当前交互](../DOCUMENTATION.md#验证与实机记录) 使用。

本文由 Luna 查阅 Casio **fx-991CN CW** 官方手册整理，常数数值另核对 NIST。
本文是 fx-991CN CW 兼容性的唯一覆盖台账。研究记录、现状和验证状态分开填写；
通过某类测试不等于该功能已经完成，更不等于已经通过原机对照。

## 覆盖台账与证据规则

每项规格均按目标型号 **fx-991CN CW 第一代**记录。手册中标为仅 fx-999CN CW 的分布和电子表格不属于本目标。单色屏的灰阶差异属于显示硬件适配，不改变信息和操作语义。

台账 ID 固定使用以下前缀，条目编号追加到对应功能域，不因源代码重构而复用：

| 前缀 | 覆盖对象 | 示例 |
|---|---|---|
| `F` | 用户可见功能及计算能力 | `F-CALC`、`F-STAT`、`F-UNIT` |
| `P` | 稳定页面及焦点状态 | `P-HOME`、`P-STAT-EDITOR` |
| `K` | 可回放按键序列 | `K-CALC-FORMAT`、`K-SOLVE-CANCEL` |
| `N` | 数值、范围、精度及错误 | `N-CW-RANGE`、`N-REGRESSION` |
| `S` | 状态保留、复位和存储迁移 | `S-ANS-RESET`、`S-V6-MIGRATION` |

每条记录包含：型号与手册章节、初始设置/数据、输入或键序列、预期页面/焦点/结果/错误、副作用、实现模块、验证记录和原机差异。用例只在对应范围全部验证后标记通过。

验证状态采用独立列：

| 状态 | 含义 |
|---|---|
| `规格确认` | 手册要求与 991/999 型号边界已确认 |
| `实现完成` | 页面和行为已接通；尚不代表测试通过 |
| `主机验收` | 指定源码散列下的键流、数值或帧验证通过 |
| `F407验收` | 匹配固件已在目标板完成对应检查 |
| `原机对照` | 对照第一代 fx-991CN CW 的页面、结果和副作用通过 |
| `待核验` | 手册未明确或缺少实机证据；需记录具体问题 |

证据必须能追溯到源码散列、固件 ELF/HEX 散列、测试记录及对应的页面/数值/状态用例。25 个 CTest 测试组和固件构建通过，仅证明这些自动检查通过，不代表逐功能覆盖完成。

当前代码页面角色按稳定 `P-*` ID 编入 [页面注册表](FX991CW_PAGE_REGISTRY.md)。该注册表区分像素帧、预览和未登记状态；页面 ID 存在不代表键流或原机对照通过。

## 稳定功能和键流追踪索引

`F-*` 是用户可见功能域 ID；具体页面见 `P-*` 注册表，数值边界见后文 `N-*`，数据副作用见 `S-*`。以下测试名是当前可复现证据，不代表该功能域所有要求都已覆盖。

| 功能 ID | 功能域 | 当前实现入口 | 当前主机证据 | 实现状态 |
|---|---|---|---|---|
| `F-CALC` | 计算、历史、变量、结果与连续计算 | `calculator_ui.c`, `calculator_controller.c`, `d991-engine` | `test_cw_key_workflows`, `test_memory_keys`, `test_cw_history_scope_and_clear_rules` | 部分复刻 |
| `F-SETTINGS` | 计算设置、系统设置、复位 | `calculator_ui.c`, `calculator_controller.c`, storage | `test_language_setting_and_persistence`, `test_cw_reset_workflow` | 部分复刻 |
| `F-CATALOG` | 上下文目录、常数、换算及符号 | `calculator_catalog.h`, Rust `catalog.rs` | `test_engineering_symbol_catalog`, `every_constant_and_conversion_id_is_validated` | 部分复刻 |
| `F-FORMAT` | 结果格式转换与格式偏好 | `calculator_controller.c`, Rust `format.rs` | `test_format_menu_filters_convertibility`, `typed_decimal_format_matches_cw_fix_sci_and_norm_modes` | 部分复刻 |
| `F-FUNCTION` | f/g 定义、调用、复合引用 | `calculator_controller.c`, `rust/crates/d991-engine/src/parser.rs` | `test_cw_function_table_verification_cells`（部分） | 部分复刻 |
| `F-VERIFY` | 计算/表格/方程/复数运算验证 | `calculator_ui.c`, `calculator_controller.c` | `test_cw_verification_app_state_and_menu_filter`, `test_cw_equation_verification_workflows` | 部分复刻 |
| `F-STAT` | 统计编辑、频数、七种回归及估值 | `calculator_ui.c`, `calculator_controller.c`, `d991-engine` | `test_cw_statistics_grid_and_frequency`, `test_statistics_row_capacity_and_navigation` | 部分复刻 |
| `F-TABLE` | 函数表格类型、范围、行编辑和验证 | `calculator_ui.c`, `calculator_controller.c` | `test_cw_table_limits`, `test_cw_table_settings_retention` | 部分复刻 |
| `F-EQUATION` | 联立方程、多项式方程、SOLVE | `calculator_ui.c`, `calculator_controller.c`, `d991-engine` | `test_equation_type_selector_and_solve_entry`, `test_equation_solve_continue_prompt` | 部分复刻 |
| `F-INEQUALITY` | 二至四次不等式与区间结果 | `calculator_controller.c`, `d991-engine` | `test_inequality_selector_and_coefficient_editor`, `test_inequality_cubic_and_quartic_keyflows` | 部分复刻 |
| `F-COMPLEX` | 复数表达式、分支及直角/极坐标格式 | `calculator_controller.c`, Rust `cmath.rs` | `test_cw_complex_numeric_range`, `test_complex_result_setting_persistence` | 部分复刻 |
| `F-BASE-N` | BIN/OCT/DEC/HEX、补码、逻辑操作 | `calculator_controller.c`, `d991-engine` | `test_cw_base_n_width_and_integer_rules` | 部分复刻 |
| `F-MATRIX` | 矩阵变量、编辑、运算及 MatAns | `calculator_ui.c`, `calculator_controller.c`, `d991-engine` | `test_matrix_variable_workflow`, `test_matrix_result_uses_selected_number_format` | 部分复刻 |
| `F-VECTOR` | 向量变量、编辑、运算及 VctAns | `calculator_ui.c`, `calculator_controller.c`, `d991-engine` | `test_vector_variable_workflow`, `test_vector_result_uses_selected_number_format` | 部分复刻 |
| `F-RATIO` | 两种比例输入形式、解与格式 | `calculator_ui.c`, `calculator_controller.c`, `d991-engine` | `test_ratio_type_and_coefficient_editor` | 部分复刻 |
| `F-EXTENSION` | D991 扩展入口及与 CW 状态隔离 | Native/VM runtime | `test_d991_tools_are_separate_from_cw_settings`, extension service tests | 独立扩展域；不计为 CW 应用 |

`K-*` 按键流 ID 与测试函数名绑定；扩展时只追加新 ID，不改名复用：

| 键流 ID | 场景及测试证据 | 覆盖层级 |
|---|---|---|
| `K-CALC-STO-DECIMAL` | `test_sto_preserves_displayed_decimal_result`：1/3 显示、Ans 改写、STO、Fix2 变量查看、原值复制、A*3 计算及 `1/3->B` 赋值 | 主机按键 + ABI |
| `K-HOME-ORDER` | `test_cw_home_application_order`：十应用顺序、标签和图标映射；同一测试向右移动至第 9/10 项，断言 HOME 窗口切至第二页并可选择 Vector/Ratio | 主机按键与页面状态 |
| `K-RESET-SCOPE` | `test_cw_reset_workflow` | 主机页面/状态 |
| `K-HISTORY-SCOPE` | `test_cw_history_scope_and_clear_rules` | 主机页面/状态 |
| `K-FORMAT-FILTER` | `test_format_menu_filters_convertibility` | 主机按键/数值 |
| `K-BASE-N-BOUNDARY` | `test_cw_base_n_width_and_integer_rules` | 主机按键/数值 |
| `K-STAT-GRID` | `test_cw_statistics_grid_and_frequency`、`test_statistics_scientific_cell_entry` | 主机按键/页面 |
| `K-STAT-CAPACITY` | `test_statistics_row_capacity_and_navigation` | 主机边界/焦点 |
| `K-TABLE-LIMITS` | `test_cw_table_limits` | 主机按键/容量 |
| `K-TABLE-RETENTION` | `test_cw_table_settings_retention` | 主机状态 |
| `K-EQUATION-ENTRY` | `test_equation_type_selector_and_solve_entry` | 主机按键/页面 |
| `K-SOLVE-CONTINUE` | `test_equation_solve_continue_prompt` | 主机按键/状态 |
| `K-SOLVE-CANCEL` | `test_equation_solve_async_cancel` | 主机取消/事务 |
| `K-ANALYSIS-CANCEL` | `test_calculus_jobs_are_incremental_and_cancelable` | 主机分步/取消 |
| `K-CALC-DERIVATIVE-DECIMAL` | `test_decimal_derivative_job_v1`, `test_derivative_result_keeps_decimal_for_formatting` | Decimal 数值、控制器结果节点、FORMAT 与取消 |
| `K-CALC-DECIMAL-NODE-PROJECTION` | Rust `test_decimal_result_node_survives_real_projection_without_f64_round_trip`、`test_typed_result_nodes_never_fall_back_to_binary64_after_decimal_failure`；Decimal 结果节点经过 Re/conj/Im/arg 时保持十进制值，Decimal evaluator 不支持的节点表达式明确返回 Unsupported，不用 binary64 结果替代 | Rust 主机 |
| `K-CALC-INTEGRATE-UNSUPPORTED-BOUND` | `test_integral_result_keeps_decimal_for_formatting`：对二进制兼容解析器可求值、CW Decimal 参数 evaluator 不支持的 `Pol(3,4)` 边界明确报错，不启动任务且保留 Ans | 主机按键/错误/事务 |
| `K-MATRIX-VALUE` | `test_matrix_variable_workflow`, `test_matrix_result_uses_selected_number_format` | 主机按键/数值 |
| `K-MATRIX-DECIMAL-EXPRESSION` | `test_matrix_decimal_arithmetic_and_workspace_transactions`：严重抵消、极小主元求逆、99 次幂、括号与嵌套命令、行列式组合、分配/数学错误保留答案；每条路径检查工作区释放 | 主机按键/事务；矩阵存储精度、F407 动态和原机待验收 |
| `K-MATRIX-CW-LIMITS` | `test_matrix_cw_limits_reject_generic_state_before_writing`：通用 5×1 状态进入 CW 查看/复制、非法尺寸/焦点均在修改数据前拒绝；单元参数提交保留 Ans | 主机状态/边界；原机错误类型待对照 |
| `K-MATRIX-TYPED-STATE` | `test_matrix_decimal_cells_copy_and_cross_result_precision`、`test_matrix_bank_allocation_failure_preserves_values`：Fix2 下 1/3 STO、1e20+1 单元、复制、MatAns 跨次抵消、切换应用及分配失败/复位释放 | 主机按键/精度/资源 |
| `K-VECTOR-VALUE` | `test_vector_variable_workflow`, `test_vector_result_uses_selected_number_format` | 主机按键/数值 |
| `K-VECTOR-ANGLE-DECIMAL` | `cw_decimal_vector_angle_preserves_small_angles_lost_by_binary64` 验证 1e-13 rad 偏角经 Decimal `AngleV` 得到约 5.73e-12°，旧 f64 算法得到 0°；`test_vector_angle_decimal_path` 覆盖控制器、类型化 Ans 和工作区释放 | Rust/C 主机；F407 构建 |
| `K-VECTOR-ARITHMETIC-DECIMAL` | `cw_decimal_vector_add_subtract_and_scale_are_transactional` 覆盖 Decimal 加/减、1/3 标量缩放、CW 舍入和错误原子性；`test_vector_variable_workflow` 覆盖 VctAns Decimal 链算与科学记数标量缩放 | Rust/C 主机；F407 全预检 |
| `K-INEQUALITY-FLOWS` | `test_inequality_selector_and_coefficient_editor`, `test_inequality_cubic_and_quartic_keyflows` | 主机按键/数值 |
| `K-RATIO-FLOWS` | `test_ratio_type_and_coefficient_editor` | 主机按键/数值 |
| `K-RATIO-DECIMAL` | `test_ratio_decimal_input_and_sto_preserve_source`：两种比例形式的大数末位、Fix2 结果、STO 和零值错误保持变量/Ans | 主机按键/精度/事务 |
| `K-LANGUAGE-PERSIST` | `test_language_setting_and_persistence` | 主机设置/持久化 |

| 状态 ID | 事件/对象 | 当前证据 |
|---|---|---|
| `S-HISTORY-CLEAR` | HOME、输入输出模式变化与复位清历史 | `test_cw_history_scope_and_clear_rules` |
| `S-TABLE-RETENTION` | HOME、AC、输入输出模式变化分别保留表格类型/范围/f/g | `test_cw_table_settings_retention` |
| `S-VERIFY-APP` | 切换验证支持应用及记忆启用状态 | `test_cw_verification_app_state_and_menu_filter` |
| `S-SOLVE-TRANSACTION` | SOLVE 失败/取消不提交解，成功更新目标变量与 Ans | `test_equation_solve_async_cancel`, `test_equation_solve_continue_prompt` |
| `S-DECIMAL-ASSIGN` | STO/变量复制保留标量 Decimal shadow | `test_sto_preserves_displayed_decimal_result`, `test_decimal_variable_transfer_abi` |
| `S-MATRIX-APP-SWITCH` | 离开矩阵应用清 MatAns，MatA–D 保留 | `test_matrix_answer_memory_clears_on_app_change` |
| `S-VECTOR-APP-SWITCH` | 离开向量应用清 VctAns 及其 Decimal 影子，VctA–D 及持久 Decimal 影子保留 | `test_vector_variable_workflow` 覆盖切应用后答案清除、VctA 影子保留并可读 |
| `S-ANS-TRANSACTION` | 普通运算成功提交 Ans；数值作业失败/取消恢复原 Ans 与 Decimal 影子 | `test_calculus_jobs_are_incremental_and_cancelable`, `test_numeric_workspace_failure_is_transactional` |
| `S-MATRIX-DECIMAL` | CW 运行期 bank 保留 MatA-D/MatAns 的 Decimal；离开应用只清除 MatAns，新建/删除清对应槽，变量存储器复位保留矩阵，电源清理/设置和数据复位/deinit 释放整个状态；旧通用存储 ABI 不包含 bank | `test_matrix_decimal_cells_copy_and_cross_result_precision`, `test_matrix_bank_allocation_failure_preserves_values` |
| `S-SCALAR-DECIMAL-RESET` | 设置和数据复位保留原有 Ans/九变量的 Decimal；变量存储器复位、电源清理同步清零双精度镜像与 Decimal，避免旧值经变量入口恢复 | `test_cw_resets_keep_decimal_state_coherent` |
| `S-COORDINATE-TRANSACTION` | Pol/Rec 成功写入 x/y 时同步 Decimal；CW 外层表达式失败时恢复两种表示及有效位；表达式成功可继续读取刚写入的坐标。求解初值/旧会话清空也同步缓存 | `test_coordinate_conversion_keeps_variable_shadows_coherent`, `test_cw_resets_keep_decimal_state_coherent`；工程契约通过后仍需原机副作用对照 |
| `S-STAT-OUTPUT-TRANSACTION` | 非法统计计数/位置/有效非有限观测先拒绝；摘要、回归、分位数、估值失败保留调用方输出；大同号中位数不因求和溢出而损坏 | `test_statistics_rejects_invalid_state_and_preserves_outputs`；通用 ABI 工程边界，统计 Decimal/原机数值规则仍待完成 |
| `S-DECIMAL-PERSISTENCE` | v7 状态保存必须写入完整有效且处于 CW 范围内的 Ans/A–F/X/Y/Z 及 VctA-D Decimal 影子；保存拒绝被序列化的非有限 binary64 状态、非法 Decimal、矩阵/向量维度且不推进 generation；加载器在反序列化前校验范围、BCD 规范性、掩码、double 镜像及所有有效数值 | `test_persistent_storage` 注入 Decimal 损坏及 NaN Ans，验证容量错误/generation 保持不变；Rust `valid_decimal_shadows_must_remain_inside_cw_range` 与 `v7_payload_range_validation_precedes_deserialization` 覆盖范围、NaN、非规范零、矩阵/向量维度；`v7_vector_decimal_state_round_trips_and_v6_migrates_as_binary64` 覆盖向量 Decimal 往返、v6 迁移及非法 BCD/掩码；`serializer_rejects_non_finite_binary_state` 覆盖实际序列化字段的 NaN/Infinity 拒绝 |
| `S-VECTOR-DECIMAL` | VctA-D 编辑提交、无修改确认、格式变化、取消与 STO 保留 Decimal 来源；Fix2 显示 `0.33` 不得替换底层 `1/3`，明确编辑 `0.33` 才提交该值；旧 ABI 镜像与 Decimal 影子不一致时复制必须失败且目标不变；能力查询公开 `CALC_CAP_DECIMAL_VECTOR` | `test_vector_result_uses_selected_number_format` 通过编辑器键流验证 Fix2 快照、无修改确认、清洁单元格 STO 到 D 后 `D*3=1`、明确提交 `0.33` 及取消不提交 `0.34`；`vector_decimal_copy_validates_legacy_mirror_and_commits_atomically` 验证失配拒绝和事务性复制；`test_engine_capability_query` 锁定扩展能力位；Rust v7 往返测试覆盖压缩状态 | 主机和 F407 全预检通过；v6 迁移回退精度为既有 binary64 的行为已明确，原机显示和赋值规则待对照 |
| `S-ANSWER-FORMAT` | FORMAT/显示格式变化只改变结果呈现，不改写 Ans 或源 Decimal | `test_format_menu_filters_convertibility`, `test_integral_result_keeps_decimal_for_formatting` |
| `S-VARIABLE-RESET` | 变量存储器复位范围及计算设置保留 | `test_cw_reset_workflow` |
| `S-FUNCTION-RETENTION` | f/g 跨应用、模式变化、复位与重启的保留规则 | 有定义/调用测试；完整事件矩阵待补 |
| `S-STAT-RETENTION` | 统计类型切换保留/清空数据及统计工具返回 | `test_statistics_type_selection_and_retention`, `test_cw_statistics_grid_and_frequency` |
| `S-MATRIX-POWER` | MatA–D 跨应用保留，MatAns 离开矩阵应用时清除，掉电时清除矩阵/向量存储器 | `test_matrix_answer_memory_clears_on_app_change`; Flash 故障和掉电恢复待板端验收 |
| `S-VECTOR-POWER` | VctA–D 跨应用保留，VctAns 离开向量应用时清除，掉电时同时清除向量 binary64 镜像及 Decimal 影子 | `test_matrix_answer_memory_clears_on_app_change` 覆盖模拟关机清除；Flash 故障/物理掉电仍待板端验收 |
| `S-FLASH-MIGRATION` | 持久记录版本迁移、CRC 失败、写入/搬迁中断恢复 | `test_persistent_storage` 覆盖 v1–v7 记录读取迁移；`d991_flash_storage_tests` 验证 v7 精确向量值在部分写入及新记录 CRC 损坏后回退至最新有效快照；擦除/搬迁各阶段断电故障矩阵尚未齐全 |
| `S-POOL-OWNER-LIFETIME` | 池分配标注数值作业、存储、扩展运行时/视图、VM 程序 owner；成功释放回收 owner 占用，非法 owner 和重复释放失败 | `memory_pool_tests` 覆盖 owner 字节/计数、非法 owner 与重复释放；F407 每 100 ms 采样 owner 当前占用，主机无法替代板端并发高水位和栈测量 |

## 本次实现与可操作入口

- OPTN：中文目录，包含科学函数、11 个工程前缀、47 个 CODATA 2018 常数、40 个方向的单位
  换算、结果格式、九变量列表、f/g 定义、多语句赋值和运算验证。
- SHIFT+7 / SHIFT+8：直接进入常数 / 换算；条目逐项选择或按当前页 1–4。
- S⇔D：根据当前结果类型打开 FORMAT 菜单。包含标准、小数、质因数分解、
  假分数、带分数、工程记数法、六十进制；复数模式提供直角/极坐标格式。
- 主计算：保守精确分数、π 系数、平方根组合、特殊角三角函数；任意底对数、
  微分、积分、求和/求积、余数、双曲/反双曲、排列组合、DMS、Rnd、随机函数
  可从原键盘或目录输入。科学计数、log 底数、Σ 上下限、d/dx 求值竖线自然排版。
  精确三角表包含 15°/75°；`sin(60)+tan(75)` 的标准输出按公式树精确合并为
  `(3√3+4)/2`（与指南 `(4+3√3)/2` 数学等价，沿用表达式词项顺序）。Rust 与 C API 回归覆盖负角、象限反射、周期、RAD `π/12`、GRA `50/3`、
  `tan(90)` 域错误及 16°数值求值回退；这是主机验收，第一代原机显示仍待对照。
  DMS度/分/秒槽可省略分或秒并默认补零（输入式会显式显示补入的0，PDF示例省略该0）；
  顶层DMS角量加减默认显示六十进制结果，
  S⇔D可切换小数再切回。格式判别仅覆盖DMS常量加减，乘除和函数嵌套仍按普通数值显示。
  DMS结果通过真实矩阵键QEMU流程与主机回归验收，截图和JSONL记录见
  tmp/casio_pdf/dms_root/。最终preflight日志与代码/测试、ELF/HEX散列见
  tmp/casio_pdf/dms_preflight_final.log 和 tmp/casio_pdf/dms_artifact_hashes.json；
  第一代原机对照仍待验收。
  Shift+LN输入的 exp(...) 在编辑式中按 e 的上标绘制，底层表达式与数值求值仍是 exp(...)；
  编辑、插入/删除、长上标及完整指数键流由 QEMU 和 advanced_apps_tests 覆盖。
  Pol/Rec 坐标结果使用共享数学字库θ，保留单行逗号和10位格式；QEMU帧见
  tmp/casio_pdf/exp_superscript.png、exp_superscript_edit.png、exp_edit_insert_delete.png、
  exp_long_edit.png、pol_theta_symbol.png 与 pol_theta_wide.png。
- 变量：A–F/x/y/z 的查看、调用、赋值、编辑、清空；z 与 D991 原 M 为同一槽。
  STO 打开变量列表后选择调用/赋值/编辑/清空，M+ 打开 f/g 管理；不再走 ALPHA 字母层。
- 基数：CATALOG 提供 BIN/OCT/DEC/HEX 选择、位运算、单值前缀和 HEX A–F 输入；格式
  切换时当前结果直接按目标进制重绘，整数仍保持 32 位补码规则。
- f/g：先输入定义，再在目录中“定义 f/g”；可在计算与函数数表调用，支持
  有限复合调用。定义超过 47 字节、递归或展开超过 191 字节会报告错误。
- 多语句：如 `2->A:A+3`，按两次 = 得 2、5；开启运算验证后，比较链显示真/假。
- 统计：七类回归、可选频数、x/y 估值、单/双变量摘要与四分位数；结果页滚动。
  线性/二次回归显示系数按 CN CW 的 `y=ax+b` / `y=ax²+bx+c` 命名。
- 向量：OPTN 打开 VctA–D 列表，设置二维/三维，逐元素创建/编辑并回看；使用通用
  向量槽保留值，切换到其他应用后再返回可继续编辑。
- 数表：x / f(x) / g(x) 三列、黑底单元格；当前页面按一个函数 45 行、两个函数 30 行拒绝超限范围。
  方程应用按启动菜单分别进入线性方程组、多项式方程和 SOLVE 流程；系数编辑器可录入线性方程组和二次到四次多项式。
- TOOLS 中的撤消恢复最近一次编辑；线性模式 SHIFT+DEL 切换插入/覆盖；SHIFT+= 小数结果。
- 菜单/SHIFT+菜单为 HOME/SETTINGS，OPTN/CALC 为 CATALOG/当前页 TOOLS，ALPHA 为字母层，
  S⇔D 为 FORMAT，等号/SHIFT+等号为 EXE/近似结果；ALPHA → SHIFT → = 直接启动控制工程。
  AC 承担取消/上一级：先关浮层、再清输入，无可清内容时才返回上一级。
- 普通 HOME 仅包含 CN CW 十项应用；ALPHA → SHIFT → = 直接启动唯一的 ROM 扩展。普通菜单不随
  ROM 内置扩展变化；固件只链接一个原生应用，直接由 ALPHA → SHIFT → = 启动，没有扩展选择列表，
不再有 TF 扫描。

### 公式字体与上下限排版

| ID | 规格与键流 | 实现和主机证据 | 状态 |
|---|---|---|---|
| `P-CW-FORMULA-LIMIT-TYPOGRAPHY` | 定积分限值使用紧凑字形；求和/求积绘制专用 Σ/Π 点阵，上下限与 `x=` 统一使用 6×10 ASCII 字形，包含常用数学标点；字号测量、绘制和光标定位一致 | `calculator_ui_text_engine.c` 与 `calculator_ui_small_ascii_font.c`；标准帧 `ui_calculate.bmp`、`ui_cw_sum_limits_typography.bmp`、`ui_cw_product_limits_typography.bmp` 逐像素确认比例和行距；`d991_lcd_tests` 断言 `x=1` 字高/步进一致；求和限值光标帧验证定位；固件与预检证据见 `reports/fx991cw/baseline.json` 和 `preflight.log` | 主机渲染验收；F407 构建验收通过；实体屏与原机字形比例待对照 |

### 数值分析任务新增覆盖记录

| ID | 规格与键流 | 实现和主机证据 | 状态 |
|---|---|---|---|
| `F-CALC-ANALYSIS-COMPOSE` | 单项或同表达式中不重叠的 `int`、`d/dx`、`sum`、`prod` 按源码顺序求值；计算页面最大容纳 21 个最短任务 | `driver/calculator_controller.c` 调度互斥作业；Rust 结果节点批量接口最多处理 21 个区间；`test_calculus_jobs_are_incremental_and_cancelable` 覆盖多求和、混合求和/积分和 21 个导数任务 | 主机验收；F407 构建验收；板端按键与原机结果待验收 |
| `K-CALC-ANALYSIS-CANCEL` | 输入多个分析模板→执行→在第二项运行时按 AC；取消后回计算页、Ans 保持初值且不提交首项部分结果 | `test_calculus_jobs_are_incremental_and_cancelable`；工作区释放断言；页面帧 `ui_cw_integral_running.bmp`、`ui_cw_derivative_running.bmp`、`ui_cw_sum_running.bmp`、`ui_cw_product_running.bmp` 及英文帧 | 主机键流和渲染验收；F407/原机待验收 |
| `K-CALC-ANALYSIS-MULTISTATEMENT` | `sum(x,1,2)->A:A+3` 连续按 EXE；第一条异步完成后提交 A/Ans，再进入第二条；后续异步语句出错时错误焦点映射到整条输入且保留前序值 | `test_calculus_jobs_are_incremental_and_cancelable` 覆盖异步赋值后继续、后续同步错误保留前序值，以及前序同步赋值后异步任务错误位置和变量保留 | 主机键流验收；F407/原机待验收 |
| `N-CW-SIGMA-BOUNDS` | 根据[官方函数分析规格](https://support.casio.com/global/cn/calc/manual/fx-991CNCW_999CNCW_cn/advanced_calculations/function_analysis.html)，输入整数边界 `-1e10 < a ≤ b < 1e10`，测试两端越界和 65536 项计数 | `calculator_engine_sum_product_job_init_cw()`；`test_versioned_sum_product_job_context`；固定工作上下文、64 位累计计数 | 主机边界验收；具体原机停止/显示行为待对照 |
| `N-CW-SIGMA-DECIMAL` | 连续累加 20 个 `0.1`；要求十进制工作数累加为 2，Ans 十进制影子保持精确，不引入 binary64 重复加法漂移；无十进制求值实现的项必须以 `CALC_ERROR_UNSUPPORTED` 失败，不能静默经 binary64 回填 | `CwSumProductJob` 用 32 位工作十进制和 23 位兼容舍入；`test_versioned_sum_product_job_context` 与 `test_calculus_jobs_are_incremental_and_cancelable` 验证精确累计、三角函数累计、缺少 Ans 十进制影子时拒绝 binary64 回退，并检查状态消息和失败不提交 Ans | 主机数值验收；原机舍入规则待逐位对照 |
| `N-CW-NUMERIC-SAMPLES` | CW SOLVE、积分、微分每次函数采样走十进制 evaluator；未支持的采样表达式返回独立 `CALC_ERROR_UNSUPPORTED`，不回退 binary64；SOLVE 迭代、残差、目标变量覆盖、Ans/变量影子及结果页 Fix/Sci/Norm 文案均使用 Decimal。CW 积分边界、采样坐标、Gauss–Kronrod 节点/权重、加权样本、面板误差、容差细分与总值使用 Decimal；CW 微分的初始位置、容差、步长、样本、五点估值、误差比较及停止下限使用 Decimal，兼容结果字段保留 binary64 影子 | `calculator_engine_integrate_job_init_cw_decimal_v1()`、`CwIntegrateDecimalJobV1` 与 `gauss_kronrod_15_cw_decimal()`；`calculator_engine_derivative_job_init_cw_decimal_v1()` 接收 Decimal x/tolerance；`test_decimal_integrate_job_v1`、`test_decimal_derivative_job_v1` 与 `test_calculus_jobs_are_incremental_and_cancelable` 覆盖边界、误差和取消；`test_integral_result_keeps_decimal_for_formatting` 与 `test_derivative_result_keeps_decimal_for_formatting` 验证结果类型保留；源清单/ELF/HEX 哈希与预检见 `reports/fx991cw/baseline.json`、`preflight.log` | 主机与 F407 全预检通过；Gauss–Kronrod 和微分差分停止细节仍需原机校准 |
| `N-CW-FORMAT-DECIMAL` | 结果菜单的 Norm/Fix/Sci 使用当前结果保留的十进制值，不从显示字符串重解析，也不因 S⇔D 格式转换而丢掉计算精度；没有 Decimal 来源的矩阵/向量/扩展等结果保持各自类型格式化路径 | `calculator_controller_t.scalar_result_decimal` 在 CW 实数求值、SOLVE、积分组合结果及明确同步的矩阵标量结果中记录已提交的 Decimal 来源；其他结果写入或失效时清除标记；`format_result_selection()` 使用 `calculator_engine_format_decimal_real()`；`typed_decimal_format_matches_cw_fix_sci_and_norm_modes` 覆盖 Norm/Fix/Sci 和阈值；`test_format_menu_filters_convertibility` 用 `1.005` 验证 Fix2 从二进制近似的 `1.00` 转换为 Decimal 兼容的 `1.01`，并确认 Ans 不变 | Rust/C 主机验收；页面实机对照及 Casio 对 1.005 舍入细节仍待确认 |
| `N-CW-DECIMAL-ASSIGN` | 将当前显示的 CW 标量结果通过 VARIABLE、STO、`->A` 写入变量时保留完整 Decimal 来源，不经 `double` 或显示文本往返；矩阵脏草稿继续按用户输入求值，向量值由 `S-VECTOR-DECIMAL` 覆盖 | 新增版本化 ABI `calculator_engine_set_variable_decimal_v1()` / `calculator_engine_get_variable_decimal_v1()`：校验并复制 Decimal，同时同步旧 double 镜像；控制器仅对有明确 Decimal 来源的标量结果或变量副本使用类型化 API。`test_sto_preserves_displayed_decimal_result`：求得 `1/3` 后改写 Ans，仍把显示结果 STO 到 A，再以 `A*3` 对照直接表达式的 Decimal 结果，并验证 VARIABLE 无表达式的原值复制；覆盖主机 C ABI 和按键路径 | 主机及 F407 全预检通过；原机赋值行为待对照 |
| `N-CW-DECIMAL-VARIABLE-VIEW` | VARIABLE 查看、值列表及原值复制使用 Decimal 影子；Fix/Sci/Norm 只影响可见文本，不能改写变量内容 | `calculator_controller_variable_value()` 和 `calc_next_variable()` 首选 `calculator_engine_get_variable_decimal_v1()`，按当前数值格式显示；`test_sto_preserves_displayed_decimal_result` 核对 1/3 在 Fix2 下显示 `0.33`、影子不变，随后变量原值复制及 `A*3` 计算仍基于 Decimal | 主机回归及 F407 全预检通过；原机菜单显示与赋值操作待对照 |
| `N-CW-DECIMAL-RECURSION` | 在 `const/conv`、`Rnd`、带底 `log`、`mod`、`GCD/LCM`、`dms/mix` 的参数中嵌入求值结果节点；递归参数必须沿用 CW 范围、X 环境与节点表，参数越界不得因外层结果较小而通过 | `decimal::evaluate_simple_with_range()` 向递归调用传递全部求值上下文；`simple_expression_path_preserves_cancellation_and_state_values` 覆盖上述函数的节点传递及带底对数参数中间溢出；完整主机/F407 预检与对应产物哈希见 `reports/fx991cw/baseline.json` 和 `preflight.log` | Rust/C 主机与 F407 全预检；原机逐位待对照 |
| `N-CW-DECIMAL-RESULT-NODE` | 分步数值分析结果节点参与外层复数投影/参数运算时沿 Decimal 求值；目前 Decimal 路径不支持的表达式必须显式失败，不能悄悄转成 binary64 并覆盖 Decimal Ans；仅在诊断错误位置时可用克隆引擎调用旧解析器，诊断值和副作用不得提交 | `eval_real_detailed_policy()` 对引用 Decimal 节点的 Unsupported 返回显式状态；错误状态借助隔离的引擎副本恢复源码位置；`real_complex_projection_functions_preserve_decimal_values`、`decimal_result_node_survives_real_projection_without_f64_round_trip`、`typed_result_nodes_never_fall_back_to_binary64_after_decimal_failure` 覆盖 Re/Im/conj/arg、Decimal Ans 保留和回退判定；`advanced_apps_tests` 覆盖分析节点后 `/0` 的错误定位与语句事务 | Rust/C 主机定向回归通过；F407 全预检及原机对照待本轮后续整合验收 |
| `N-CW-COMPLEX-REAL-PROJECTION` | 复数应用中完全为实数且由 CW Decimal 求值器支持的表达式也须保留 Decimal Ans；可能产生复数结果的实数域错误仍交给复数解析器，例如 `ln(-1)` | `calculator_engine_eval_complex_cw_detailed()` 先尝试只读 Decimal 实数求值；成功后以 Decimal 提交 Ans 与实部，错误/Unsupported 保留复数解析路径；`test_cw_complex_numeric_range` 验证 `1/3` 的 Decimal 影子及 `ln(-1)` 的复数回退；`test_complex_app_real_decimal_answer_is_not_rewritten` 覆盖控制器调用和后续状态 | 主机 C API 与 F407 全预检通过；具有非零虚部的复数运算仍走 binary64，尚未达到 CW 内部精度 |
| `N-CW-CATALOG-DECIMAL` | 科学常数与 40 个方向的单位换算在 CW 实数表达式中保留十进制参数及转换算术；覆盖全部 ID、温度仿射转换、正反转换、精度抵消、范围边界和数值分析项求值 | `catalog::constant_decimal()`、`catalog::convert_decimal()`；`catalog::tests::every_constant_and_conversion_id_is_validated` 遍历 47 个常数及 40 个换算方向并逐对往返；`simple_expression_path_preserves_cancellation_and_state_values` 与 `test_calculus_jobs_are_incremental_and_cancelable` 覆盖表达式精度、溢出以及 `sum(conv(...))` / `sum(const(...))` | Rust 主机、C API 键流与 F407 全预检通过；目录源值精度及原机显示位待对照 |
| `S-CALC-ANALYSIS-TRANSACTION` | 执行失败、计算结果后续表达式出错或在后续子任务取消；Ans 与其十进制影子恢复，成功完整计算才提交 | 控制器快照/恢复和结果节点事务；键流覆盖第二项失败、第二项取消，内核覆盖取消与成功提交 | 主机状态验收；断电/复位及 F407 持久状态另行验收 |

`tools/d991.ps1 preflight` 覆盖全部 CTest、Rust workspace 可移植 crate 单元测试、已登记数值边界、
实际矩阵键流、ABI 与固件链接；
`python tools/make_fx991cw_preview.py` 生成同一渲染器的 BMP 和总览 PNG。
主机回归通过不能替代未执行的实机逐项比对，未进行烧录。

### 当前边界

统计页已改为逐格 x/y/Freq 编辑器，按配置限制为 160/80/53 行；统计汇总、回归和
四分位数按频数加权计算，不再将频数展开到临时样本数组。统计计算屏目录现包含手册
列出的和、均值/方差/标准差、极值/四分位数、P/Q/R/t 标准正态函数及七类回归参数和估值；
频数仍受编辑器 uint16 输入上限约束。现在可经 EXE 打开统计操作菜单，并从 CALC 工具
进入频数、行编辑和列排序；统计数据在离开后返回时保留。结果已按统计变量分页显示，
具体顺序、数值格式和菜单文字仍需原机逐项比对。统计计算屏现可经工具菜单返回单/双变量结果、打开回归结果类型选择，并保留双变量计算类型；结果页返回统计计算屏，按 AC 清空输入后再次按 AC 回编辑器。数表运行时按 45/30 行限制，结果页
可上下滚动显示三行视口；范围设置、直接编辑 x、按步值快捷填充、插入/删除、清空、类型选择及 f/g 刷新已接入，
范围和类型在应用切换时保留，生成的数据行在重进应用时清空。统计选项页、摘要
页和七类回归结果页已可操作。统计计算表达式屏现支持手册列出的统计量、正态分布
函数和回归估值；编辑器与计算屏的统计操作菜单、结果页返回和回归类型选择已有主机键流覆盖，
具体菜单顺序和原机按键行为仍待对照。
设置入口现分为计算设置、系统设置与复位三个页面组；计算设置新增复数结果格式，系统设置按对比度、语言、多行字体排序。English/中文选项、代数/极坐标偏好、设置根页/设置项/主 HOME 应用名翻译均接入计算状态 v5；v1–v4 旧记录使用中文和代数形式默认值。“设置 & 数据”和“全部初始化”保留语言并重置计算格式。其他应用页面与错误消息的英文翻译仍不完整；逐项原机菜单顺序/焦点及复位副作用仍待核对。ALPHA → SHIFT → = 直接启动控制工程；内部 Flash 存储、频率与性能测试位于“系统设置 → 设备工具”。TF 卡与视频已在 2026-11 全部删除，设置中不再出现视频项，存储页也不再有扩展/程序条目。设备工具的进入、返回和设置分组隔离已有主机键流回归。多行字体与复位流程已接入；手动 Simp 由计算应用 TOOLS 菜单管理。f/g、X/Y/Z 的兼容保存规则与应用切换数据保留仍需逐项原机确认。

精确模块最多四项、八个值槽、64 个操作符槽，系数/分母上限 10⁹；有限位小数和范围内科学记数法现在按有理数参与标准精确输出（如 `0.5→1/2`、`1.25E-1→1/8`）；能够在现有根式表示中化简的有理指数幂会保留精确结果，如 `2^(1/2)→sqrt(2)`、`64^(1/6)→2`；完全立方的立方根保留精确形式（如 `cbrt(8/27)→2/3`），两个平方根项构成的分母可用共轭式精确化简。超界或未支持
的符号运算回退小数。基础实数四则、百分比、阶乘、排列/组合、GCD/LCM、正底实数幂（负底仅允许整数指数）和科学记数输入已接入固定内存的
32 位工作十进制路径，并按 23 位兼容精度舍入；Rnd、带底 log、mod、deg/rad/grad、一般整数次 root、Int/Intg/Frac、dms/mix、fact/阶乘、平方根、立方根、绝对值、exp/ln/log、三角/反三角
及双曲/反双曲函数也使用该路径。复数应用支持的纯实表达式现由 Decimal 路径求值并保留 Ans；含虚部的复数运算仍使用 f64。CW 矩阵算术/组合表达式和主要向量算术、数量积、模、单位向量及夹角已增加 Decimal 计算及类型化结果；MatA-D/MatAns 使用运行期压缩 Decimal bank，VctA-D 编辑值通过压缩 Decimal 影子存储，复数虚部运算、统计和部分数值分析仍使用 f64，尚不能声称整体达到
Casio 23 位内部精度；十进制超越函数尚未进行原机逐位校准。Ans、变量影子状态在格式 v6 保存；v7 增加 VctA-D 压缩 Decimal 影子，并按实际矩阵尺寸紧凑保存。超出 v7 单记录容量的扩展态会明确返回容量错误并保留旧有效槽，不会静默遗漏十进制影子；超大矩阵与全部统计数据同时持久化仍需扩展记录格式。积分现使用嵌入 7 点误差估计的 15 点自适应
Gauss–Kronrod，默认容差 1e-10；导数使用五点中心差分并逐步细化采样步长，默认容差 1e-16。
两者支持显式线性输入容差，受固定工作上限约束；SOLVE、积分、微分及求和/求积目前均有可取消的版本化作业上下文，计算页中不重叠的任务按出现顺序分步执行，成功后统一求值并提交 Ans，取消/失败恢复原 Ans。Σ/Π 上下限按官方范围 `-1e10 < a ≤ b < 1e10` 校验，并以 64 位计数项数。嵌套任务和运算验证组合尚未接入任务图，计算页明确提示拆分，避免退回同步执行；多语句中独立的数值分析语句支持成功后赋值并推进下一条，后续语句失败保留先前成功语句的 Ans/变量。说明书没有明确嵌套模板是否允许，保留原机待核验状态；其他应用的函数分析尚未迁入异步调度。对应键流 `test_calculus_jobs_are_incremental_and_cancelable` 覆盖积分/微分/求和取消、求积成功、多求和顺序执行、求和与积分混合执行、多语句异步赋值后继续、后续语句失败保留前序值、中途取消、21 个最短导数模板的容量边界与嵌套表达式拒绝；内核 `test_versioned_sum_product_job_context` 覆盖 sum/product 分步、上下文版本、65536 项计数和上下限。binary64 下的极小容差、舍入和停止细节仍待原机校准。显示尽量对齐文字、符号与信息层级，
保留既有字形和十项主菜单，单色屏无法复现 CW 灰阶。

## 型号边界

CN CW 991 的主屏幕固定为十项，顺序是计算、统计、函数表格、方程、不等式、复数、基数、矩阵、向量、比例。其官方手册把**分布**与**电子数据表**明确标为“仅适用于 fx-999CN CW”。国际版 fx-991CW 则包含分布和电子表格应用；不能把国际版应用清单直接当作 CN CW 991 功能清单。应用顺序、图标索引和中文名称已由主机回归逐项锁定。

CN CW 官方资料：

- [fx-991CN CW 官方用户手册目录与章节](https://support.casio.com/global/cn/calc/manual/fx-991CNCW_999CNCW_cn/)
- [CN CW 已安装应用列表](https://support.casio.com/global/cn/calc/manual/fx-991CNCW_999CNCW_cn/calculator_apps_and_menus/calculator_apps.html)
- [CN CW 产品功能与规格](https://www.casio.com.cn/scientific-calculators/product.FX-991CNCW)
- [国际 fx-991CW 应用列表](https://support.casio.com/global/en/calc/manual/fx-991CW%2BUK_en/calculator_apps_and_menus/calculator_apps.html)
- [fx-991EX 官方手册](https://support.casio.com/en/manual/004/fx-570_991EX_EN.pdf)

CN CW 与 EX 的界面操作代际不同：CN CW 用 HOME 图标应用和方向键导航，并提供 SETTINGS、CATALOG、TOOLS、FORMAT 等功能控制；EX 主要使用 MENU/OPTN/SHIFT 键流。两者都支持自然书写显示。CW 设置项区分 MathI/MathO、MathI/DecimalO、LineI/LineO、LineI/DecimalO；自然格式可用分数/幂/根式/对数模板，结果可在标准精确形式与小数间切换。CW 用函数定义 f(x)/g(x)、变量管理和方程 SOLVE 工作流；EX 的 CALC 按表达式变量逐个提示赋值的重复求值操作不应误认为 CW 有独立 CALC 键功能。

## 按官方手册逐项核对的结果

| 功能域 | 状态 | 核对结果 |
|---|---|---|
| 基本计算与存储 | 部分复刻 | 常见四则、百分比、阶乘、nPr/nCr、三角/反三角、双曲、GCD/LCM、Rnd/RanInt、Ans、撤消和变量可用。所有 CW UI 实数输入现统一经 `calculator_engine_eval_real_cw_detailed()`：计算表达式、参数、表格 x/f/g、统计单元格、矩阵和向量元素均执行 CW 指数范围策略；覆盖 `1e-99` 至 `9.999999999e99` 的非零字面值、快速十进制路径中的操作中间值及最后结果，越界显示溢出且不改写 Ans；通用实数 ABI 保持原样。边界回归含上下限、上下限外、超限后抵消及实际计算页键流。历史仅在计算、复数、基数应用中启用；上下键浏览历史结果，左右键保留表达式编辑用途；HOME、输入/输出设置变化和复位会清空历史。实现缓存 8 组表达式，结果快照最多 71 字节，并与矩阵显示快照复用内存；历史条数、格式状态与重启保留规则仍需原机核验。九变量查看/赋值可用，X/Y/Z 值、D991 原 M 别名及 f/g 定义已写入计算状态 v4，无卡也会保留。设置与复数偏好使用 v5；旧记录按默认值读取。复位范围与原机按键副作用仍需逐项核验。 |
| 自然输入与格式 | 部分复刻 | 四种输入/输出组合、分数/根式/幂/上下限/导数模板和科学数显示已经接入。精确结果解析支持受限有理数（含有限位小数与范围内科学记数法）、π、平方根组合和少数精确三角角度；其余回退小数。FORMAT 菜单按结果可转换性过滤实数/复数选项；方程应用的当前根选择、代数/极坐标转换与返回结果列表已有主机键流和单色焦点渲染，仍需原机核对菜单次序及格式结果舍入。历史导航已补入结果恢复和上下指示，但容量及长结果行为仍未达到规格。 |
| 设置 | 部分复刻 | 现有设置根页面分为计算设置、系统设置和复位；角度、Norm/Fix/Sci（Sci 1–10）、工程符号、分数结果、复数结果（a+bi/r∠θ）、千位分隔、小数点显示、对比度及普通/小字体（线性模式最多 4/6 行）可操作；English/中文语言选项已加入系统组，设置根页、设置项和主 HOME 应用名随语言切换，偏好写入现有显示设置记录，v1–v4 旧记录默认中文和代数形式；对比度自计算状态 v8 起持久化（0–63），重启后恢复并重新写入 LCD，旧记录按默认 0x25；“设置 & 数据”和“全部初始化”保留语言并重置复数格式。已增加统计工具与结果、数表操作、方程入口、矩阵和向量变量页、基数/格式选项及常见错误的英文文案，并纳入相应英文页面图；D991 教程页仍未翻译，动态格式文案依赖子串替换，尚未迁移为消息 ID。D991 内部 Flash 存储、频率与性能测试位于系统设置的“设备工具”页（TF 与视频已删除）。菜单次序、焦点细节及全部复位副作用尚未原机对照。 |
| 科学函数 | 部分数值路径已提升 | 基本三角/反三角、双曲/反双曲、对数、根式、坐标转换、微分、积分、求和及求积有入口。实数表达式中基础运算、`sin/cos/tan`、`asin/acos/atan`、`sinh/cosh/tanh` 与 `asinh/acosh/atanh` 优先走固定内存十进制路径；超出十进制三角约化范围的输入仍走 binary64 通用求值。测试覆盖常见角度、弧度、百分度和反函数代表值，但尚无原机逐位对照，不能宣称显示结果完全一致。TOOLS 已可切换分数化简自动/手动；手动模式保留未约分精确分数，CATALOG 的 Simp 对显示分数按一个公因数因子约分并显示因子，可指定因子。工程符号目录新增 m/μ/n/p/f/k/M/G/T/P/E 十一个前缀及后缀求值，主机覆盖倍率、微符号 UTF-8 变体、nPr 词法区分和 E 科学记数边界。LineI 已按同优先级从左到右处理乘方、阶乘、百分比与工程前缀；MathI 连续乘方保持嵌套。积分改用 15 点 Gauss–Kronrod，迭代细节仍未校准；微积分不支持嵌套模板；输入模式复杂嵌套仍需原机核验。 |
| 常数与换算 | 目录和核心已实现 | 47 项 CODATA 2018 常数和 40 个方向换算可从 OPTN/SHIFT+7/8 调用。主机测试检查了数量、范围、代表值与成对反向换算；还未把每项与实机逐项读数比对，不能称逐值一致。 |
| 统计 | 部分复刻 | 已补入官方流程要求的应用启动类型选择页；可选择单/双变量模式，选回当前类型保留数据，切换类型清空统计数据后进入逐格 x/y/Freq 编辑器。单元格键流接受十进制和科学记数法（含负指数），重复指数和非法指数位置不会进入草稿。编辑器为三行视口，支持频数工具、行插入/删除/清空、按 x/y/Freq 排序、按 EXE 打开的统计操作菜单、分页统计值结果和七类回归。频数以权重参与汇总、回归和四分位数，不展开到临时数组。统计计算目录支持手册列出的统计量、P/Q/R/t 正态函数、回归系数及 yhat/xhat/xhat1/xhat2 估值。运行时行数按 CW 限制为 160/80/53；编辑频数当前限制为 uint16。摘要和回归结果已使用当前 Fix/Sci/Norm 格式器；列表顺序、菜单文字、舍入位数及返回/重选回归类型键流仍需原机逐项比对。编辑器、统计工具、双变量计算菜单、两页回归选择及结果返回由 `test_cw_statistics_grid_and_frequency`、`test_statistics_type_selection_and_retention`、`test_statistics_scientific_cell_entry`、`test_statistics_row_capacity_and_navigation` 覆盖；页面输出包括统计计算菜单、回归选择、结果与滚动边界帧，见 `ui_previews/fx991cw/`。旧存储记录的前128行兼容，额外32行与频数存于独立双槽记录。 |
| 函数数表 | 部分复刻 | x/f(x)/g(x) 表格类型、范围设置、重新计算、直接编辑 x 单元格、按 `+/-` 从上一行 x 值加减步长、插入/删除行、清空及 f/g 定义同步已有入口；按 CW 限制为单函数 45 行、双函数 30 行，通用引擎容量为 128 行。已按官方数据保留表处理 HOME 换应用、AC、输入/输出设置变化：换应用清空生成行与范围、保留类型和 f/g；AC 清空生成行、范围和 f/g、退出运算验证并保留类型；输入/输出模式变化清空生成行并保留范围和类型，仅在 MathI/LineI 切换时清除 f/g。数表中的 x、f(x)、g(x) 及运算验证提交值现在按当前 Fix/Sci/Norm 设置格式化；Fix2 键流验证 `x/3` 显示为 `0.00`、`0.33`。当前表格结果单屏 3 行；严格焦点滚动、方程验证输入及页面键流仍未逐项对照原机。 |
| 方程与 SOLVE | 部分复刻 | 方程应用提供“线性方程组 / 多项式方程 / 求解方程”启动类型页；线性方程组先选 2–4 个未知数，再进入逐格系数编辑器；多项式方程先选 2–4 次，再逐格编辑系数。输入后按 EXE 前进单元格并在最后一格求解；AC 清空全部系数、DEL 将焦点系数清零、方向键移动焦点；AC 先清空系数，再次按下返回元数/次数菜单。求解方程支持输入等式或默认等于零的表达式；按 EXE 登记后选择目标变量，在“初始值 / 执行”焦点页设置初值，再执行 Newton 求解。CW SOLVE 的每次采样现走范围受控的求值器；超出 `1e-99` 至 `9.999999999e99` 报溢出且不写回 Ans/变量。结果页显示解与左右差残差，可返回修改初值或目标变量，解写回所选变量；初值焦点默认在“执行”。未收敛时显示继续/退出确认，继续以当前近似值重新开始迭代。通用方程根列表仍服务于直接等式计算；不再把该多根流程冒充 SOLVE。系数页面的焦点细节、复根开关及结果版式尚未逐项真机比对。 |
| 不等式 | 部分复刻 | 已改为次数菜单→关系菜单→逐格系数编辑器，覆盖二至四次和 `<、≤、>、≥`。`EXE` 前进单元格并在最后一格求解，AC 先清空、再次按下返回关系菜单，DEL 清零。结果显示含开闭端点的区间，空集与全实数用中文提示；有限端点现在按当前 Fix/Sci/Norm 格式设置显示，主机键流覆盖 Fix2 根值舍入。内核改用导数临界点隔离和单调区间二分，二次判别式使用补偿计算；不再用固定虚部阈值合并临近根，处理重根孤立端点、降次和相接区间。主机基线覆盖二次重根、约 `1e-8` 间隔根、三/四次、四个根、四次双重根及常数零式。非 MathO 输出版式和原机焦点仍待对照。 |
| 复数 | 部分复刻 | 复数应用改走 `calculator_engine_eval_complex_cw_detailed()`，按 CW 上限检查输入字面值与实/虚部结果，极坐标另检查半径；通用 binary64 API 仍不受该前端限制。`arg`、复数对数分支与极坐标角按 CN CW 规定归一到 `-180° < θ ≤ 180°`（弧度/百分度对应边界同步处理），负实轴遇到负零虚部显示正边界；加入上限、超限不写 Ans、`arg(-1)`、`ln(-1)` 及角度边界回归。LCD 将兼容输出字符串中的 ASCII `<` 显示为 `∠`，已加入实际渲染预览。格式菜单只接入主要两项；复杂格式、错误/验证边界仍未逐项原机对照。依据[官方复数计算说明](https://support.casio.com/global/cn/calc/manual/fx-991CNCW_999CNCW_cn/using_calculator_apps/complex_number_calculations.html)。 |
| 基数 | 部分复刻 | BIN/OCT/DEC/HEX 使用 CW 32 位二进制补码范围；十进制有符号范围为 int32，二进制/八进制/十六进制结果按 32 位格式化。整数除法截断小数，拒绝小数与指数输入。目录提供 and/or/xor/xnor、Not/Neg 及 d/h/b/o 单值进制前缀；核心与控制器回归覆盖位宽临界、超范围、负数表示、前缀混合计算及非法小数/指数；十进制计算结果切换为 HEX/BIN 的实际键流也已覆盖。模式焦点、其他方向转换和原机错误文案/边界行为仍待逐项对照。 |
| 矩阵 | 部分复刻 | CW 页面限制为最高 4×4，并在维度键入时拒绝 5–10；通用引擎仍可处理 10×10。OPTN 可选 MatA–D/MatAns，并将 Det、Inv、Trn、Abs 命令应用到所选矩阵；A⁰/A²/A³、加减乘、数乘和 1–4 阶单位矩阵已有操作入口。MatA–D 列表显示维度/空状态，已定义项提供新建、编辑、删除、复制；支持从 MatAns 或变量页通过 STO 复制到目标矩阵。矩阵表达式结果进入 MatAns。矩阵查看器及编辑器快照现按 Fix/Sci/Norm 设置格式化；单元格草稿标脏前确认/移动不写回显示舍入值；查看器与干净编辑器的 STO 读取底层单元值。现已按手册在离开矩阵应用时清除 MatAns，同时保留 MatA–D；设置 & 数据及全部初始化通过重置引擎清除矩阵状态；关机保存前和状态恢复后清除用户、矩阵及向量存储器。故 MatA–D 只跨应用保留，不跨电源周期保留。页面键流仍需逐项验收。 |
| 向量 | 部分复刻 | OPTN 向量目录可插入 VctA–D/VctAns、数量积、向量积、夹角、单位化和模长；SHIFT+OPTN 打开 VctA–D 列表，支持二维/三维、逐元素创建/编辑/删除和回看。查看器及编辑器快照现按 Fix/Sci/Norm 格式化；单元格草稿标脏前确认/移动不写回舍入值；查看器与干净编辑器 STO 读取底层分量，脏草稿 STO 求值用户输入。查看/编辑页 STO 将高亮标量值送入变量赋值流程，SHIFT+STO 复制整个向量；表达式支持向量加减、向量积、标量乘法、数量积、夹角、单位化；向量结果写入 VctAns，标量结果更新 Ans，离开向量应用时清除 VctAns。现按手册在电源关闭/重启时清除 VctA–D 与 VctAns，应用切换期间保留 VctA–D。复制/赋值的原机键流、精确目录顺序、表达式显示和其他数据保留细节仍未完成原机对照。 |
| 比例 | 部分复刻 | 已加入独立比例形式选择页和逐格输入页，初始已知系数为 0、未知槽留空；分别处理 A:B=X:D 与 A:B=C:X，EXE 移动并在最后一格求解，DEL 清当前值，AC 清空。CW 现按第一代官方手册拒绝任一已知系数为零的计算；此前允许部分零值的描述和 CW 测试已修正，旧通用 double ABI 保留原策略。已知值、结果、格式化和 STO 走 Decimal，非零小系数不会被固定 epsilon 当作零。结果以 `X=` 标注，端点使用 SETTINGS 当前 Fix/Sci/Norm 格式；Fix2 键流验证结果 `X=8.00`。可返回输入页或比例形式页，也可通过 STO+变量名保存解。两种形式、零值条件、近零分母、结果回写变量的主机键流和页面预览已纳入回归；端点定义及按钮行为仍待原机对照。依据[官方比例应用说明](https://support.casio.com/global/cn/calc/manual/fx-991CNCW_999CNCW_cn/using_calculator_apps/ratio.html)。 |
| 运算验证与多语句 | 部分复刻 | 运算验证入口按手册限制在计算、函数表格、方程、复数四个应用，并按应用保存启用状态；计算与复数执行关系表达式判断，复数只接受等式/不等式相等比较，True/False 同步写入 Ans；函数表格支持逐格核验 f(x)/g(x)，改 x 清除该行答案、关闭验证后按 x 重算；方程支持二元一次系统的解/无解/无数解答案，以及二次方程的根数、根和极值点核验，确认正确答案后显示解。三/四元、三/四次和 SOLVE 在验证模式下提示不可用。`:` 多语句按 EXE 分段执行，`->A` 赋值和比较链已有主机键流；后续失败保留此前成功语句的变量与 Ans，并继续定位到失败段，可修正后重试。比较容差、复杂根设置、原机菜单焦点与错误文案仍需实机对照。 |
| 机型清单 | 已按 CN CW 991 处理 | 内置十项应用与 CN CW 991 一致；分布和电子表格只属于 fx-999CN CW，因此不计入 991 缺项。 |

矩阵单元格录入支持带正号或负号的指数形式，矩阵变量全流程回归 `test_matrix_variable_workflow` 用 `1E+0` 与 `2E-0` 实际键流验证后续矩阵计算结果。
向量编辑器复用矩阵数字键输入，支持正/负指数符号；`test_vector_variable_workflow` 覆盖 `1E+0`、`2E-0` 写入向量后继续加减、点积及回看。
方程系数编辑器现在也能输入带正号的科学记数系数（例如 `2E+0`），并在提交后保留原输入文本、正常求解；此键流纳入 `test_equation_type_selector_and_solve_entry`。

函数数表的 x 单元格键流也接受小数及带正/负指数符号的科学记数法（如 `2.5E-3`、`2E+3`），重复 `E` 和 `E` 后的小数点会被忽略；`test_cw_table_limits` 覆盖输入后重算该行 f/g 的结果。

数值分析接口现支持手册线性语法中的可选容差：`d/dx(f(x),a,tol)` 默认 `1e-16`，`int(f(x),a,b,tol)` 默认 `1e-10`；容差限制为不小于 `1e-22`。导数使用误差估计驱动的五点差分步长细化，积分使用自适应 7/15 Gauss–Kronrod，并限制最多 4096 个区间估计。原有无容差 C ABI 保持兼容，新增带容差 C ABI。变量 SOLVE、积分、导数和求和/求积使用版本 2 的调用方上下文，统一查询 size/alignment，支持分步推进、状态读取、取消及结果接口；旧版本 1 作业上下文会被拒绝；旧同步 SOLVE/积分/导数 API 复用对应 job 算法。CW SOLVE 的目标迭代与最终 Ans/变量影子直接使用十进制值，非 CW 求解继续走 binary64；当前采样科学函数和停止容差仍需原机逐项校准。主机回归覆盖显式容差、语法求值、边界拒绝、正常结果、积分分段推进、导数细化、求和/求积十进制累计、取消、失败时不提交 Ans/变量和无导数不收敛；原机舍入和停止行为仍待对照。

**结论：没有逐项完全复刻。** 内核和部分按键显示已实现；统计编辑器、数表操作、变量/矩阵/向量应用屏、设置菜单、精确算法与若干边界行为有明确差异或缺项。当前已通过主机回归和 F407 编译，但尚未烧录后在目标屏逐功能验收。

运算验证功能的入口和特殊工作流对照了 [官方运算验证总览](https://support.casio.com/global/cn/calc/manual/fx-991CNCW_999CNCW_cn/using_verify/verify_overview.html)、[计算应用](https://support.casio.com/global/cn/calc/manual/fx-991CNCW_999CNCW_cn/using_verify/using_verify_with_the_calculate_app.html)、[函数表格应用](https://support.casio.com/global/cn/calc/manual/fx-991CNCW_999CNCW_cn/using_calculator_apps/creating_a_number_table.html)、[方程应用](https://support.casio.com/global/cn/calc/manual/fx-991CNCW_999CNCW_cn/using_calculator_apps/equation_calculations.html)与[复数应用](https://support.casio.com/global/cn/calc/manual/fx-991CNCW_999CNCW_cn/using_calculator_apps/complex_number_calculations.html)。D991 的答案页使用单色适配；比较容差及真机按键差异仍需原机实测。

统计官方界面可输入数据行数：一列160行、两列80行、三列53行。七种回归为线性 `y=ax+b`、二次 `y=ax²+bx+c`、对数 `y=a+b·ln(x)`、e 指数 `y=a·e^(bx)`、ab 指数 `y=a·b^x`、乘方 `y=a·x^b`、逆回归 `y=a+b/x`；包含系数/相关系数与估计值。参见[官方统计章节](https://support.casio.com/global/cn/calc/manual/fx-991CNCW_999CNCW_cn/using_calculator_apps/statistical_calculations.html)。

## 47 个科学常数

CN CW 手册说明常数值依据 **CODATA 2018**。以下数值/单位取自 NIST 2018 表，采用 SI 表达；带 `…` 的项在 NIST 标注为由定义关系得到的精确循环小数，表中只列便于软件使用的显示精度。Casio ROM 的具体舍入位数仍需用真机读数逐项比对后才可声称逐位一致。

| 类别 | 符号 | 量名 | CODATA 2018 数值 | 单位 |
|---|---:|---|---:|---|
| 通用 | h | 普朗克常数 | 6.62607015e-34 | J·s |
| 通用 | ħ | 约化普朗克常数 | 1.054571817e-34 | J·s |
| 通用 | c | 真空光速 | 299792458 | m/s |
| 通用 | ε₀ | 真空电容率 | 8.8541878128e-12 | F/m |
| 通用 | μ₀ | 真空磁导率 | 1.25663706212e-6 | N/A² |
| 通用 | Z₀ | 真空特性阻抗 | 376.730313668 | Ω |
| 通用 | G | 牛顿引力常数 | 6.67430e-11 | m³/(kg·s²) |
| 通用 | lP | 普朗克长度 | 1.616255e-35 | m |
| 通用 | tP | 普朗克时间 | 5.391247e-44 | s |
| 电磁 | μN | 核磁子 | 5.0507837461e-27 | J/T |
| 电磁 | μB | 玻尔磁子 | 9.2740100783e-24 | J/T |
| 电磁 | e | 元电荷 | 1.602176634e-19 | C |
| 电磁 | Φ₀ | 磁通量子 | 2.067833848e-15 | Wb |
| 电磁 | G₀ | 电导量子 | 7.748091729e-5 | S |
| 电磁 | KJ | 约瑟夫森常数 | 483597.8484e9 | Hz/V |
| 电磁 | RK | 冯·克利青常数 | 25812.80745 | Ω |
| 原子与核 | mp | 质子质量 | 1.67262192369e-27 | kg |
| 原子与核 | mn | 中子质量 | 1.67492749804e-27 | kg |
| 原子与核 | me | 电子质量 | 9.1093837015e-31 | kg |
| 原子与核 | mμ | μ子质量 | 1.883531627e-28 | kg |
| 原子与核 | a₀ | 玻尔半径 | 5.29177210903e-11 | m |
| 原子与核 | α | 精细结构常数 | 7.2973525693e-3 | 1 |
| 原子与核 | re | 经典电子半径 | 2.8179403262e-15 | m |
| 原子与核 | λC | 电子康普顿波长 | 2.42631023867e-12 | m |
| 原子与核 | γp | 质子旋磁比 | 2.6752218744e8 | s⁻¹·T⁻¹ |
| 原子与核 | λCp | 质子康普顿波长 | 1.32140985539e-15 | m |
| 原子与核 | λCn | 中子康普顿波长 | 1.31959090581e-15 | m |
| 原子与核 | R∞ | 里德伯常数 | 10973731.568160 | m⁻¹ |
| 原子与核 | μp | 质子磁矩 | 1.41060679736e-26 | J/T |
| 原子与核 | μe | 电子磁矩 | -9.2847647043e-24 | J/T |
| 原子与核 | μn | 中子磁矩 | -9.6623651e-27 | J/T |
| 原子与核 | μμ | μ子磁矩 | -4.49044830e-26 | J/T |
| 原子与核 | mτ | τ子质量 | 3.16754e-27 | kg |
| 物理与化学 | mu | 原子质量常数 | 1.66053906660e-27 | kg |
| 物理与化学 | F | 法拉第常数 | 96485.33212… | C/mol |
| 物理与化学 | NA | 阿伏伽德罗常数 | 6.02214076e23 | mol⁻¹ |
| 物理与化学 | k | 玻尔兹曼常数 | 1.380649e-23 | J/K |
| 物理与化学 | Vm | 理想气体摩尔体积（273.15 K，100 kPa） | 22.71095464e-3 | m³/mol |
| 物理与化学 | R | 摩尔气体常数 | 8.314462618… | J/(mol·K) |
| 物理与化学 | c₁ | 第一辐射常数 | 3.741771852…e-16 | W·m² |
| 物理与化学 | c₂ | 第二辐射常数 | 1.438776877…e-2 | m·K |
| 物理与化学 | σ | 斯忒藩–玻尔兹曼常数 | 5.670374419…e-8 | W/(m²·K⁴) |
| 采用值 | gn | 标准重力加速度 | 9.80665 | m/s² |
| 采用值 | atm | 标准大气压 | 101325 | Pa |
| 采用值 | RK-90 | 1990约定冯·克利青常数 | 25812.807 | Ω |
| 采用值 | KJ-90 | 1990约定约瑟夫森常数 | 483597.9e9 | Hz/V |
| 其他 | t | 摄氏温度基准常数 | 273.15 | K |

常数符号/分类来自[Casio CN CW 科学常数手册](https://support.casio.com/global/cn/calc/manual/fx-991CNCW_999CNCW_cn/advanced_calculations/scientific_constants.html)；数值核对依据[NIST CODATA 2018 全值表](https://physics.nist.gov/cuu/Constants/ArchiveASCII/allascii_2018.txt)。注意当前 NIST 主站已发布 2022 值，不能拿 2022 数据替代 CN CW 手册的 2018 版本。

## 单位换算：20 对、40 个方向命令

Casio 手册声明换算数据基于 NIST SP 811 (2008)。下表写成 `y = a·x+b`；除温度外 b=0。反向系数列出精确倒数表达式，避免手工小数舍入；工程实现可保存系数或按比值运算。pc 使用 `1 pc = 648000/π AU`、`1 AU = 149597870700 m`。英制马力按 mechanical horsepower；`cal15` 为 15°C calorie。实现常量须与 Casio 实机结果做显示精度内的验收。

| 类别 | 方向命令 | 转换式 |
|---|---|---|
| 长度 | in → cm | `y=2.54x` |
| 长度 | cm → in | `y=x/2.54` |
| 长度 | ft → m | `y=0.3048x` |
| 长度 | m → ft | `y=x/0.3048` |
| 长度 | yd → m | `y=0.9144x` |
| 长度 | m → yd | `y=x/0.9144` |
| 长度 | mile → km | `y=1.609344x` |
| 长度 | km → mile | `y=x/1.609344` |
| 长度 | n mile → m | `y=1852x` |
| 长度 | m → n mile | `y=x/1852` |
| 长度 | pc → km | `y=(648000/π)·149597870700/1000·x` |
| 长度 | km → pc | `y=x/((648000/π)·149597870700/1000)` |
| 面积 | acre → m² | `y=4046.8564224x` |
| 面积 | m² → acre | `y=x/4046.8564224` |
| 体积 | gal(US) → L | `y=3.785411784x` |
| 体积 | L → gal(US) | `y=x/3.785411784` |
| 体积 | gal(UK) → L | `y=4.54609x` |
| 体积 | L → gal(UK) | `y=x/4.54609` |
| 质量 | oz → g | `y=28.349523125x` |
| 质量 | g → oz | `y=x/28.349523125` |
| 质量 | lb → kg | `y=0.45359237x` |
| 质量 | kg → lb | `y=x/0.45359237` |
| 速度 | km/h → m/s | `y=x/3.6` |
| 速度 | m/s → km/h | `y=3.6x` |
| 压强 | atm → Pa | `y=101325x` |
| 压强 | Pa → atm | `y=x/101325` |
| 压强 | mmHg → Pa | `y=133.322387415x` |
| 压强 | Pa → mmHg | `y=x/133.322387415` |
| 压强 | kgf/cm² → Pa | `y=98066.5x` |
| 压强 | Pa → kgf/cm² | `y=x/98066.5` |
| 压强 | lbf/in² → kPa | `y=6.894757293168361x` |
| 压强 | kPa → lbf/in² | `y=x/6.894757293168361` |
| 能量 | kgf·m → J | `y=9.80665x` |
| 能量 | J → kgf·m | `y=x/9.80665` |
| 能量 | J → cal15 | `y=x/4.18580` |
| 能量 | cal15 → J | `y=4.18580x` |
| 功率 | hp → kW | `y=0.7456998715822702x` |
| 功率 | kW → hp | `y=x/0.7456998715822702` |
| 温度 | °F → °C | `y=(x-32)·5/9` |
| 温度 | °C → °F | `y=x·9/5+32` |

命令清单及分类以[Casio CN CW 单位换算章节](https://support.casio.com/global/cn/calc/manual/fx-991CNCW_999CNCW_cn/advanced_calculations/unit_conversions.html)为准。NIST 参考：[SP 811 表B.9](https://www.nist.gov/pml/special-publication-811/nist-guide-si-appendix-b-conversion-factors/nist-guide-si-appendix-b9)列出 `cal15 = 4.18580 J`；不要替换成旧来源中出现的 4.1855 J。Vm 依据 Casio 科学常数菜单的 `Vm` 符号和 CODATA 2018 定义，采用 273.15 K、100 kPa 的标准态摩尔体积 0.02271095464 m³/mol；101.325 kPa 对应的是另一个数 0.02241396954 m³/mol，非此 `Vm` 项。CODATA 2018 中两者均列出，参见[NIST 2018 ASCII全值表](https://physics.nist.gov/cuu/Constants/ArchiveASCII/allascii_2018.txt)与其[V_m定义来源说明](https://physics.nist.gov/cuu/pdf/JPCRD2018CODATA.pdf)。40方向计数为：长度12、面积2、体积4、质量4、速度2、压强8、能量4、功率2、温度2。

## 基础显示与交互验收项

在正式宣称“对齐 fx-991CN CW”前，至少逐项实机录屏/输入输出核对：

1. HOME 十应用顺序、图标选择、返回 HOME；菜单名称和状态角标。
2. SETTINGS 中 MathI/MathO、MathI/DecimalO、LineI/LineO、LineI/DecimalO；Deg/Rad/Gra；Norm/Fix/Sci；分数格式、数字分隔、工程记数。
3. 分数、混合数、根式、幂、对数、括号模板的进入/退出/光标移动/DEL/撤消；屏幕窄时滚动与编辑位置高亮。
4. 标准精确结果与小数切换，整数/分数/π/根式/循环小数、复数、矩阵/向量结果格式与无法精确化简时的退化显示。
5. 变量管理器 A-F/x/y/z 的查看、赋值、调用、清除；Ans 连续计算；f(x)/g(x) 的注册、替换、赋值调用以及 Table 联动。
6. 统计编辑器列型、Freq 开关、数据删除行为、数据上限、统计结果与七类回归系数/估值。
7. 方程与 SOLVE 输入、解列表滚动、初值、无解/多解/未收敛提示；不等式区间/根号端点显示。
8. 科学常数 47 项的类别与数值（确认目标设备为 CN CW 991 且采用 CODATA 2018）；40 个单位方向命令及正负温度、零值和大/小数值边界。
9. CATALOG/TOOLS 中项目随当前应用变化；多语句、运算验证仅在手册列出的应用中可用。

## 显示内容复刻基准（按官方 CN CW PDF）

以下内容以 [fx-991CN CW / fx-999CN CW 官方中文用户说明书 PDF](https://www.casio.com/content/dam/casio/global/support/manuals/calculators/pdf/004-zh-cn/f/fx-991CNCW_999CNCW_CN.pdf) 为准，面向“交互语义和信息层级尽量一致”。CN CW 屏幕、字库和菜单布局与 D991 硬件不同，因此不要承诺逐像素一致。

1. **计算屏默认值和结果样式**：默认 `[数学输入/数学输出]`、角度 `度(D)`、`常规(Norm) 1`、工程符号关、分数结果假分数、小数点句点、数字分隔符关。标准形式保留分数/π/√；例如 `π÷6` 显示 `1/6 π`，切换小数显示 `0.5235987756`。自然模板中空输入区域应清楚强调；输入区域比其他表达式内容更深，光标/选区有明确层级。

2. **显示位数和科学记数阈值**：手册给出的内部计算精度为 23 位；一般单次计算第 10 位有 ±1 误差，指数显示精确度为有效位末位 ±1。产品规格“10+2 位”不是要求固定呈现 12 位有效数字。`常规(Norm) 1` 在 `|x| < 10⁻²` 或 `|x| ≥ 10¹⁰` 时用指数格式；`常规(Norm) 2` 将小数阈值改为 `|x| < 10⁻⁹`，大数阈值仍为 `10¹⁰`。设置菜单 `[显示格式]` 已提供 `[位数(Fix)]`（0–9位小数）、`[科学(Sci)]`（1–10位有效数字）、`[常规(Norm)]`（Norm1/Norm2）；格式化器和 `calculator_engine_tests` 已覆盖 `π/6` 精确格式及 Norm1/2 的小数/指数分界值和 `10¹⁰` 临界值。基础算术逐步使用 23 位兼容十进制工作精度，但统计、矩阵、复数、数值分析及显示部分仍经过 binary64；显示末位和内部舍入尚无原机逐位基线，不能由阈值测试替代原机校准。

3. **FORMAT 是结果上下文菜单，不是单一切换**：按结果格式键后，菜单项目按当前结果类型动态出现；可能有 `[标准]`、`[小数]`、`[质因数分解]`、`[代数形式(a+bi)]`、`[极坐标形式(r∠θ)]`、`[假分数]`、`[带分数]`、`[工程记数法]`、`[六十进制]`。不可转换的结果不出现菜单。恢复原始结果可撤销转换。建议结果行旁的格式入口显示短标签“格式”，弹层逐条用这些中文项目并按结果过滤；对资源紧张的 D991 可在 192×64 单色屏分屏/滚动显示同一选项，避免将格式操作压缩成只有 S⇔D 的二态按钮。

4. **设置/目录菜单的中文层级**：SETUP 对应 `[计算设置]`、`[系统设置]`、`[复位]`；计算设置至少显示 `[输入/输出]`、`[角度单位]`、`[显示格式]`、`[工程符号]`、`[分数结果]`、`[复数结果]`、`[小数点显示]`、`[数字分隔符]`；系统设置有 `[对比度]`、`[语言]`、`[多行字体]`。CATALOG 按当前应用和屏幕过滤，只列当下可用的函数命令，通用一级类目包括 `[函数与分析]`、`[概率]`、`[数值计算]`、`[角度/坐标转换/六十进制]`、`[双曲线/三角函数]`、`[工程符号]`、`[科学常数]`、`[单位换算]`、`[多语句/赋值]`、`[其他]`。TOOLS 也随屏幕变化，常见可见项有 `[撤消]`、`[运算验证开启]`/`[运算验证关闭]`。D991 已实现设置分组和主要中文菜单层级；逐项动态过滤、菜单文字、焦点及返回路径仍按功能清单中的主机/F407/原机状态分别跟踪，不把这段基准描述当作全部功能已完成。

5. **统计编辑器与结果页结构**：统计类型选择标签是 `[单变量统计]`、`[双变量统计]`；编辑器列名为 `x`、`y`、`Freq`，工具菜单路径 `[频数] > [开/关]`。一列/两列/三列分别最多 160/80/53 行；每格最多显示六位数字，当前单元格突出显示。录入后不是直接把摘要挤在编辑屏，而是先给 `[单变量结果]`、`[双变量结果]`、`[回归计算结果]`、`[统计计算]` 入口。统计结果以变量列表形式纵向浏览，命令名如 `x`、`σx`、`sx`、`Q1`、`Med`、`Q3`、`max(x)`；统计计算屏保留可继续输入表达式的区域，CATALOG 选择统计符号插入表达式。建议 D991 用滚动结果列表+公式输入行层级，保留字段符号和量名，不把它们重写成大段摘要文字。

6. **函数数表和硬件呈现边界**：数表列标题为 `x`、`f(x)`、可选 `g(x)`；工具菜单标签 `[表格类型]`、`[定义f(x)/g(x)]`、`[表格范围]`、`[编辑]`、`[全部删除]`。仅显示一列函数最多 45 行，同时显示 `f(x),g(x)` 最多 30 行；改变 `x` 会即时更新同行函数值，`↑/↓` 可按步长移动。CW 有高分辨率四色灰度显示、原生高密度图标及更宽文本布局；D991 是 192×64 单色 LCD，中文依赖约 12×12 点阵子集/可选外部字库，菜单图标、屏宽和可见行数均受板级资源约束。建议对齐标签、列顺序、选中/非选中层级、滚动规则、错误与空态、结果保留方式；允许改成分页、截断/滚动文本和单色反相焦点，不承诺字形、灰阶或像素位置逐点相同。

数值显示建议依手册的 `π÷6` 样例和 `Norm` 阈值验收；自然显示的渲染边界（分数/积分/求和模板，变量与运算符，溢出滚动）、FORMAT 项的动态可用性、统计表格和数表的单元格焦点/滚动，应通过实机截图逐例比对后再标为完成。手册中特定模板空槽/焦点使用深色反白强调、其余表达式为深灰；D991 只能用单色明暗/反白模拟信息层级。

## 数值分析后端新增状态

矩阵算术及组合表达式已迁入独立 Decimal 服务，细节见 `CALCULATOR_ENGINE.md`。
typed 4×4 API 保留 23 位结果，不修改旧扩展的 10×10 ABI；CW 控制器使用按需分配的
压缩 Decimal bank 保留输入和跨次结果。原机方法、范围/容量、完整命令和显示仍待验收。

| ID | 实现与证据 | 验收边界 |
|---|---|---|
| `N-CW-MATRIX-DECIMAL-SERVICE` | `decimal_matrix.rs`、`matrix_expression.rs`、`matrix_bank.rs`；`test_matrix_decimal_arithmetic_and_workspace_transactions`、`test_matrix_decimal_cells_copy_and_cross_result_precision`、Rust Hilbert/近相关行/平衡指数/组合表达式/模式优先级回归；ABI 探针对齐与偏移验证 | 定向主机回归通过；板端峰值、响应与原机方法待对照 |
| `N-CW-RATIO-DECIMAL` | `calculator_ratio_solve_decimal_cw_v1` 保留 23 位结果，独立累计指数；两种形式任一已知系数为零按第一代官方比例章节报数学错误；Rust 两形式/六个零值位置/指数平衡及 `test_ratio_decimal_input_and_sto_preserve_source` | 定向回归通过；通用 double 比例 ABI 保持旧零值策略；原机结果及状态待对照 |
| `N-CW-COMPLEX-INTEGER-POWER` | `test_cw_complex_integer_power_range_and_exact_unit_cycles`：CW 非实复数幂须为整数且严格在 ±1e10 内；四种输入输出设置验证 `i^±9999999999`、官方算例、非法指数、下溢、前序错误与失败保留答案；通用复数指数 ABI 不变 | 主机回归；分量仍为 binary64，完整 Decimal/复数变量和原机舍入待实现/对照 |

CW UI 积分使用独立 Decimal job ABI v1，积分上下限、用户容差、区间容差减半、面板误差、累计和最终结果均使用 Decimal；CW 微分 job ABI v1 也以 Decimal 保存误差估值、容差与舍入停止下限。旧积分/微分 job v2/f64 ABI 保持不变。

| ID | 规格/实现与证据 | 状态 |
|---|---|---|
| `N-CW-DERIVATIVE-DECIMAL` | CW 微分 job ABI v1 使用 Decimal 保存输入位置、容差、步长、采样点、五点中心差分估值、两次估值误差及最终结果；舍入停止下限按 Decimal 工作精度计算，旧数值作业 v2/f64 接口不变。CW 控制器以 Decimal evaluator 解析显式/默认容差，不支持的 tolerance 不得回退 binary64，并把类型化结果写入表达式结果节点；`test_decimal_derivative_job_v1` 覆盖 `x²`、`sin(x)`、Decimal Ans、错误版本、负/过小容差及取消；`test_derivative_result_keeps_decimal_for_formatting` 覆盖控制器节点、FORMAT、显式 tolerance、Unsupported 拒绝、Ans 保留和资源释放；`test_calculus_jobs_are_incremental_and_cancelable` 覆盖顺序/取消流程 | 主机与 F407 全预检通过，证据见 `reports/fx991cw/baseline.json` 与 `preflight.log`；差分误差准则和显示末位仍待原机校准 |
| `N-CW-INTEGRATE-DECIMAL-ERROR` | CW Gauss–Kronrod 面板误差估值和误差阈值比较保留 Decimal，避免转 binary64 决定接收/细分；新 job v1 的 tolerance 与子区间减半同为 Decimal；零宽区间执行一步后也提交 Decimal 零至 Ans | `gauss_kronrod_15_cw_decimal()` 返回 Decimal 误差；新 `CwIntegrateDecimalJobV1` 的 stack interval 保存 Decimal bounds/tolerance/total；旧 integrate job v2 维持原 ABI。`test_decimal_integrate_job_v1` 覆盖版本检查、取消无副作用、多面板 `∫₀¹x^16 dx=1/17`、反向区间结果和零宽区间 Ans 提交 | 主机与 F407 全预检通过，日志/产物散列见 `reports/fx991cw/baseline.json`；算法收敛细节与原机待对照 |
| `N-CW-INTEGRATE-DECIMAL-TOLERANCE` | CW 计算应用的上下限和显式/默认容差均以 Decimal 求值；逐次细分后容差仍为 Decimal，结果返回 Decimal 节点；不支持的边界/容差表达式明确失败，不回退 binary64 | `calculator_engine_integrate_job_init_cw_decimal_v1()`；`calculator_controller.c` 对边界和容差只使用 CW Decimal evaluator；`test_decimal_integrate_job_v1` 及 `test_integral_result_keeps_decimal_for_formatting` 覆盖主机内核与 UI 流程；`Pol(3,4)` 边界键流确认 Unsupported 不经 f64 fallback；旧 f64/v2 API 不变 | 主机与 F407 全预检通过，日志/产物散列见 `reports/fx991cw/baseline.json`；原机容差阈值及页面停止行为待校准 |
| `N-CW-SOLVE-DECIMAL-INITIAL` | CW SOLVE 初值与继续迭代近似值以 Decimal 进入作业，避免 binary64 和显示舍入往返；旧 job v2/f64 ABI 保持兼容；零残差通过容差判定并原子提交目标变量与 Ans | `calculator_engine_solve_job_init_cw_decimal_v1()`、只读 `calculator_engine_solve_job_decimal_snapshot()` 和 `calculator_engine_decimal_to_roundtrip_text_v1()`；控制器用 Decimal evaluator 解析初值，失败时精确保存当前近似文本供继续；成功时结果以 Decimal 写入目标变量和 Ans；`test_versioned_solve_job_context` 覆盖高精度初值、CW 范围/ABI 拒绝、精确零残差、3x−1=0 Decimal 迭代、失败快照和变量/Ans 不提交；`test_equation_solve_keeps_decimal_initial_value` 与 `test_equation_solve_continue_prompt` 覆盖控制器提交及继续初值；Decimal magnitude 单测覆盖零与非零排序 | 主机与 F407 全预检通过，证据见 `reports/fx991cw/baseline.json` 与 `preflight.log`；原机初值精度及停止准则仍需对照 |

## 原机待核验登记

以下项目没有从说明书推出具体内部行为，保持为待核验，不能以当前实现作为原机证据。

| ID | 问题 | 需要的原机证据 | 影响范围 |
|---|---|---|---|
| `N-CW-ROUND-INTERMEDIATE` | 多步运算、函数和高精度常数运算的中间舍入位置及守护位 | 23 位有效精度边界、抵消、连算及函数组合的完整显示结果 | 实数、复数、统计、矩阵及向量结果 |
| `N-ROOT-ORDER` | 联立与多项式求根时复根/实根的排序、重根显示和近重根判定 | 2–4 次方程根列表、重根和近重根对照 | 方程应用及通用根列表 |
| `N-SOLVE-STOP` | SOLVE 的迭代停止阈值、残差定义、初值及继续迭代规则 | 同一方程的初值扫描、残差页和不收敛输入 | SOLVE 页面与变量副作用 |
| `N-INTEGRAL-TOL` | 积分/微分误差界、默认容差和资源耗尽时的显示 | 奇点附近、振荡函数、不同容差及不可收敛样例 | 计算与数值分析 |
| `F-INPUT-CAPACITY` | 表达式字节/令牌/嵌套深度上限及超限提示 | 逐步增加输入长度和模板嵌套深度，记录拒绝位置 | 计算、函数、各应用单元格 |
| `F-HISTORY-CAPACITY` | 计算历史条数、长结果保存和应用间共享范围 | 超过容量后逐项浏览、编辑、AC、HOME 与应用切换 | 历史及结果恢复 |
| `P-CATALOG-TOOLS-ORDER` | 各应用与子页面的目录/工具项顺序、禁用项和焦点 | 全应用菜单录屏，逐页记录项目顺序和返回焦点 | CATALOG、TOOLS、FORMAT |
| `P-EDITOR-FOCUS` | 表格、系数、矩阵和向量编辑器的边缘移动与滚动规则 | 首末行列导航、长内容、错误恢复的页面录屏 | 九个非计算应用 |
| `S-ANS-RESET` | AC、HOME、模式切换、复位及关机后 Ans 保留 | 每个事件前后读取 Ans 与复数 Ans，并重启复核 | Ans、复数 Ans、历史 |
| `S-USER-MEMORY` | 变量、f/g、统计、数表、矩阵/向量的复位及跨电源保留；SETTINGS & DATA/全部初始化清除 Vct Decimal 影子，变量存储器复位保留 VctA-D 及其影子 | `test_cw_reset_workflow` 覆盖三类复位中的变量值、矩阵与向量影子保留/清除；`test_matrix_answer_memory_clears_on_app_change` 覆盖关机清除向量影子；HOME/AC 与实机断电事件矩阵仍待补 | 持久状态与所有应用 |
| `F-RANDOM-STATE` | 随机函数的范围、位数、副作用及初始化状态 | 多次抽样、端点与复位/重新开机对照 | Ran#、RanInt、随机种子 |
| `P-ERROR-RECOVERY` | 错误页的返回键、光标恢复、清除时机和可继续编辑状态 | 对语法、定义域、容量、溢出分别录制错误与恢复键流 | 全部页面与错误路径 |

每项只有附上机型确认、原机设置、键序列、画面/数值记录和复测结果，才能将原机对照状态改为通过。

## 来源说明

- Casio： [CN CW 官方中文 PDF](https://www.casio.com/content/dam/casio/global/support/manuals/calculators/pdf/004-zh-cn/f/fx-991CNCW_999CNCW_CN.pdf)、[CN CW 手册总目录](https://support.casio.com/global/cn/calc/manual/fx-991CNCW_999CNCW_cn/)、[应用清单](https://support.casio.com/global/cn/calc/manual/fx-991CNCW_999CNCW_cn/calculator_apps_and_menus/calculator_apps.html)、[统计](https://support.casio.com/global/cn/calc/manual/fx-991CNCW_999CNCW_cn/using_calculator_apps/statistical_calculations.html)、[常数](https://support.casio.com/global/cn/calc/manual/fx-991CNCW_999CNCW_cn/advanced_calculations/scientific_constants.html)、[换算](https://support.casio.com/global/cn/calc/manual/fx-991CNCW_999CNCW_cn/advanced_calculations/unit_conversions.html)。
- NIST： [CODATA 2018 全值 ASCII 表](https://physics.nist.gov/cuu/Constants/ArchiveASCII/allascii_2018.txt)、[SP 811](https://www.nist.gov/pml/special-publication-811)。
- 本地静态核对：[UI_IMPLEMENTATION.md](UI_IMPLEMENTATION.md)、[CALCULATOR_ENGINE.md](../firmware/CALCULATOR_ENGINE.md)、`driver/calculator_ui.c`、`driver/calculator_controller.c`、`rust/crates/d991-engine/`。
