//! 解析结果的数据结构与容量。
//!
//! 布局与 `driver/calculator_ui_latex.h` 的 `calculator_ui_latex_t` 逐字段
//! 相同(`#[repr(C)]`,节点 16 字节),因此工作区可以直接复用现有的
//! `calculator_ui_latex_t` 静态区而不增加 RAM。
//!
//! 索引 `NONE` 表示"没有该子节点",与 C 的 `UINT16_MAX` 一致。

pub const NONE: u16 = u16::MAX;

/// 与 `CALCULATOR_UI_LATEX_MAX_*` 同步,`driver/d991_typeset.h` 里各有一份
/// 宏,`driver/tests/test_abi_layout.c` 断言两侧数字相等。
pub const MAX_INPUT: usize = 2048;
pub const MAX_NODES: usize = 384;
pub const MAX_TEXT: usize = 2048;
pub const MAX_ARRAYS: usize = 4;
pub const MAX_ROWS: usize = 13;
pub const MAX_COLUMNS: usize = 8;

pub const NODE_TEXT: u8 = 0;
pub const NODE_ROW: u8 = 1;
pub const NODE_SCRIPT: u8 = 2;
pub const NODE_FRACTION: u8 = 3;
pub const NODE_ROOT: u8 = 4;
pub const NODE_ARRAY: u8 = 5;
pub const NODE_DOTS: u8 = 6;

pub const STATUS_OK: u8 = 0;
pub const STATUS_ARGUMENT: u8 = 1;
pub const STATUS_SYNTAX: u8 = 2;
pub const STATUS_UNSUPPORTED: u8 = 3;
pub const STATUS_CAPACITY: u8 = 4;
pub const STATUS_GLYPH: u8 = 5;

/// `calculator_ui_latex_metrics_t`。
#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct Metrics {
    pub width: u16,
    pub height: u16,
    pub baseline: u16,
}

/// `calculator_ui_latex_node_t`。
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Node {
    pub first: u16,
    pub second: u16,
    pub next: u16,
    pub text_offset: u16,
    pub metrics: Metrics,
    pub node_type: u8,
    pub option: u8,
}

/// `calculator_ui_latex_array_t`。
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Array {
    pub cells: [[u16; MAX_COLUMNS]; MAX_ROWS],
    pub column_widths: [u16; MAX_COLUMNS],
    pub row_heights: [u16; MAX_ROWS],
    pub row_baselines: [u16; MAX_ROWS],
    pub alignment: [u8; MAX_COLUMNS],
    pub rows: u8,
    pub columns: u8,
    pub rules_after: u8,
    pub row_rules: u16,
}

impl Array {
    /// 每条横线独占 1px，上下各留 1px；没有线的数组保留原几何。
    pub fn rule_before(&self, row: usize) -> bool {
        self.row_rules & (1 << row) != 0
    }

    pub fn row_start(&self, row: usize) -> u32 {
        let mut top = 0;
        for r in 0..=row {
            if self.rule_before(r) {
                top += 3;
            }
            if r < row {
                top += u32::from(self.row_heights[r]);
            }
        }
        top
    }

    pub fn height(&self) -> u32 {
        self.row_start(self.rows as usize)
    }
}

/// `calculator_ui_latex_t` 的 Rust 版本,同时充当排版工作区。
#[repr(C)]
pub struct Document {
    pub nodes: [Node; MAX_NODES],
    pub arrays: [Array; MAX_ARRAYS],
    pub text: [u8; MAX_TEXT],
    pub node_count: u16,
    pub text_used: u16,
    pub root: u16,
    pub array_count: u8,
}

impl Document {
    /// 开始一次解析:只重置计数器。节点表与数组表按需初始化(每个被分配的
    /// 节点都会整块清零,每个新数组整块写入),因此不必清零整个工作区 ——
    /// C 基线对每行做 `memset(document, 0, sizeof)` 的 9 KiB 写入在这里省掉。
    pub fn reset(&mut self) {
        self.node_count = 0;
        self.text_used = 0;
        self.root = NONE;
        self.array_count = 0;
    }

    #[inline]
    pub fn node(&self, index: u16) -> &Node {
        &self.nodes[index as usize]
    }

    #[inline]
    pub fn node_mut(&mut self, index: u16) -> &mut Node {
        &mut self.nodes[index as usize]
    }
}

const _: () = assert!(core::mem::size_of::<Document>() <= 9600);
const _: () = assert!(core::mem::size_of::<Node>() == 16);
const _: () = assert!(core::mem::size_of::<Array>() == 290);
