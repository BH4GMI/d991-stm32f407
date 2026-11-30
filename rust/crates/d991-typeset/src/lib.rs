//! 行内排版引擎:把 `$...$` 行切分为文字段与公式段,解析公式并测量整行。
//!
//! 替换 `driver/calculator_ui_latex.c`(解析 + 测量 + 绘制)与
//! `driver/calculator_ui_math_text.c`(行内混排)。字形仍然全部由 C 侧字库
//! 提供 —— 本 crate 只做结构与度量,不读写点阵,因此不复制任何字体数据:
//!
//! * 文字段的推进量/墨迹上下界直接调用 C 的
//!   `calculator_ui_text_measure` / `calculator_ui_text_vertical_bounds`,
//!   与公式编辑器、菜单、绘图共用同一套字形选择规则;
//! * 公式段由本 crate 自行解析与度量,刻度、间距常数逐项对齐 C 基线。
//!
//! 两个不变量必须与 C 侧一致,否则滚动锚点(`doc_height`)、劳斯表高度和
//! 换行宽度会整体漂移:
//!
//! 1. 度量结果逐像素相同(`driver/tests/test_typeset_parity.c` 对拍全部
//!    31 个解答页的每一行);
//! 2. 容量与错误码相同(`driver/d991_typeset.h` 的 `D991_TS_CAPACITY_*`),
//!    容量不足时的回退路径(整段按字面文本量)也必须一致。
//!
//! 没有堆:解析结果直接写进调用方提供的 `calculator_ui_latex_t`(布局相同)。
#![cfg_attr(not(test), no_std)]

pub mod abi;
pub mod arena;
pub mod capi;
pub mod draw;
pub mod line;
pub mod fragment;
pub mod measure;
pub mod parse;
