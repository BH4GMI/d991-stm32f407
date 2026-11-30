//! calculator_engine.h 的 `#[repr(C)]` 镜像类型。
//!
//! 枚举宽度:arm-none-eabi-gcc 默认把枚举打包为能容纳所有值的最小类型
//! (2026-09 实测 1 字节),主机 mingw gcc 则为 int(4 字节)。这里按
//! `target_arch` 选择显式 repr 与两侧 C ABI 对齐;布局由
//! driver/tests/test_abi_layout.c 在主机端锁死,固件端由链接后的符号核对。
#![allow(dead_code)]

use crate::decimal::Decimal;
use core::ffi::c_char;

pub const CALC_ENGINE_MAX_MATRIX_SIZE: usize = 10;
pub const CALC_ENGINE_MATRIX_SLOTS: usize = 4;
pub const CALC_ENGINE_VECTOR_SLOTS: usize = 4;
pub const CALC_ENGINE_STAT_CAPACITY: usize = 160;
/// Statistics arrays in persisted format v1 from the 128-row firmware.
pub const CALC_ENGINE_LEGACY_STAT_CAPACITY: usize = 128;
pub const CALC_ENGINE_TABLE_CAPACITY: usize = 128;
pub const CALC_ENGINE_MAX_ROOTS: usize = 4;
pub const CALC_ENGINE_MAX_INTERVALS: usize = 5;
pub const CW_MAX_COMPLEX_COMPONENT: f64 = 9.999_999_999e99;
pub const CW_MIN_NONZERO: f64 = 1.0e-99;
pub const CALC_ENGINE_CAPABILITIES_ABI_VERSION: u32 = 1;
pub const CALC_RESULT_NODE_ABI_VERSION: u32 = 1;
pub const CALC_NUMERIC_JOB_RESULT_NODE_CAPACITY: usize = 21;
pub const CALC_CAP_COMPLEX: u32 = 1 << 0;
pub const CALC_CAP_EXACT_FORMAT: u32 = 1 << 1;
pub const CALC_CAP_DECIMAL_REAL: u32 = 1 << 2;
pub const CALC_CAP_CUSTOM_FUNCTIONS: u32 = 1 << 3;
pub const CALC_CAP_STATISTICS: u32 = 1 << 4;
pub const CALC_CAP_SOLVE_JOB: u32 = 1 << 5;
pub const CALC_CAP_INTEGRATE_JOB: u32 = 1 << 6;
pub const CALC_CAP_DERIVATIVE_JOB: u32 = 1 << 7;
pub const CALC_CAP_CW_RANGE: u32 = 1 << 8;
pub const CALC_CAP_RESULT_NODE: u32 = 1 << 9;
pub const CALC_CAP_SUM_PRODUCT_JOB: u32 = 1 << 10;
pub const CALC_CAP_DECIMAL_VECTOR: u32 = 1 << 11;
pub const CALC_CAP_DECIMAL_MATRIX: u32 = 1 << 12;

/// Versioned CW matrix value. Row-major entries use a fixed stride of four;
/// unused entries are zero. Kept outside CalculatorEngine to avoid permanent RAM.
#[repr(C)]
#[derive(Clone, Copy)]
pub struct CalcDecimalMatrix {
    pub abi_version: u32,
    pub rows: u8,
    pub columns: u8,
    pub reserved: [u8; 2],
    pub value: [Decimal; 16],
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct CalcEngineCapabilities {
    pub abi_version: u32,
    pub feature_flags: u32,
    pub max_expression_bytes: u16,
    pub max_statistics_rows: u16,
    pub max_table_rows: u16,
    pub max_matrix_dimension: u8,
    pub max_vector_dimension: u8,
    pub max_polynomial_degree: u8,
    pub numeric_job_state_count: u8,
    pub reserved: [u32; 2],
}

macro_rules! c_enum {
    ($(#[$meta:meta])* $name:ident { $($variant:ident $(= $value:expr)?),* $(,)? }) => {
        $(#[$meta])*
        #[cfg_attr(target_arch = "arm", repr(u8))]
        #[cfg_attr(not(target_arch = "arm"), repr(i32))]
        #[derive(Clone, Copy, PartialEq, Eq, Debug)]
        pub enum $name { $($variant $(= $value)?),* }
    };
}

c_enum! {
    /// `calc_status_t`
    CalcStatus {
        Ok = 0,
        ErrorArgument,
        ErrorSyntax,
        ErrorDomain,
        ErrorDivideByZero,
        ErrorOverflow,
        ErrorSingular,
        ErrorNoSolution,
        ErrorNotConverged,
        ErrorCapacity,
        ErrorDimension,
        ErrorCancelled,
        ErrorUnsupported,
    }
}

c_enum! {
    /// `calc_angle_t`
    CalcAngle {
        Deg = 0,
        Rad,
        Gra,
    }
}

c_enum! {
    /// `calc_regression_type_t`
    CalcRegressionType {
        Linear = 0,
        Logarithmic,
        Exponential,
        Power,
        Inverse,
        Quadratic,
        ExponentialBase,
    }
}

c_enum! {
    /// `calc_base_operation_t`
    CalcBaseOperation {
        Add = 0,
        Subtract,
        Multiply,
        Divide,
        And,
        Or,
        Xor,
        Xnor,
    }
}

c_enum! {
    /// `calc_relation_t`
    CalcRelation {
        Less = 0,
        LessEqual,
        Greater,
        GreaterEqual,
    }
}

c_enum! {
    /// `calc_equation_solution_type_t`
    CalcEquationSolutionType {
        Roots = 0,
        AllReal,
        NoSolution,
    }
}

/// `calc_error_info_t`
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct CalcErrorInfo {
    pub status: CalcStatus,
    pub position: usize,
}

/// `calc_complex_t`
#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct CalcComplex {
    pub real: f64,
    pub imag: f64,
}

impl CalcComplex {
    pub const fn new(real: f64, imag: f64) -> Self {
        Self { real, imag }
    }
}

/// `calc_matrix_t`(固定 10x10 满数组,与 C 完全一致)
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct CalcMatrix {
    pub rows: u8,
    pub columns: u8,
    pub value: [[f64; CALC_ENGINE_MAX_MATRIX_SIZE]; CALC_ENGINE_MAX_MATRIX_SIZE],
}

/// `calc_vector_t`
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct CalcVector {
    pub dimension: u8,
    pub value: [f64; 3],
}

/// 36-digit Decimal packed as sign, signed decimal exponent, and 18 BCD bytes.
#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct CalcDecimalCompact {
    pub sign: u8,
    pub exponent: i8,
    pub digits_bcd: [u8; 18],
}

impl CalcDecimalCompact {
    pub const ZERO: Self = Self { sign: 0, exponent: 0, digits_bcd: [0; 18] };
}

/// `calc_statistics_t`
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct CalcStatistics {
    pub count: usize,
    pub paired: bool,
    pub x: [f64; CALC_ENGINE_STAT_CAPACITY],
    pub y: [f64; CALC_ENGINE_STAT_CAPACITY],
    pub frequency: [u16; CALC_ENGINE_STAT_CAPACITY],
}

/// `calc_display_settings_t`: stored in the bytes reserved by v1 records.
/// `contrast` (LCD electronic volume, 0..63) was added in storage v8; older
/// records load the 0x25 default.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct CalcDisplaySettings {
    pub number_format: u8,
    pub flags: u8,
    pub output: u8,
    pub contrast: u8,
    pub idle_frequency_mhz: u8,
    pub compute_frequency_mhz: u8,
    pub quiet_frequency_mhz: u8,
}

impl Default for CalcDisplaySettings {
    fn default() -> Self {
        Self {
            number_format: 0,
            flags: 0,
            output: 0x08, // CALC_DISPLAY_OUTPUT_LARGE_FONT
            contrast: 0x25,
            idle_frequency_mhz: 100,
            compute_frequency_mhz: 160,
            quiet_frequency_mhz: 4,
        }
    }
}

/// `calc_statistics_summary_t`
#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct CalcStatisticsSummary {
    pub n: usize,
    pub sum_x: f64,
    pub sum_x2: f64,
    pub mean_x: f64,
    pub population_variance_x: f64,
    pub population_stddev_x: f64,
    pub sample_variance_x: f64,
    pub sample_stddev_x: f64,
    pub sum_y: f64,
    pub sum_y2: f64,
    pub sum_xy: f64,
    pub mean_y: f64,
    pub population_variance_y: f64,
    pub population_stddev_y: f64,
    pub sample_variance_y: f64,
    pub sample_stddev_y: f64,
}

/// `calc_regression_t`
#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct CalcRegression {
    pub a: f64,
    pub b: f64,
    pub c: f64,
    pub correlation: f64,
}

/// `calc_table_row_t`
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct CalcTableRow {
    pub x: f64,
    pub f: f64,
    pub g: f64,
    pub has_g: bool,
}

/// `calc_inequality_solution_t` 内的区间项(匿名 struct)
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct CalcInterval {
    pub lower: f64,
    pub upper: f64,
    pub lower_infinite: bool,
    pub upper_infinite: bool,
    pub lower_closed: bool,
    pub upper_closed: bool,
}

/// `calc_inequality_solution_t`
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct CalcInequalitySolution {
    pub all_real: bool,
    pub empty: bool,
    pub count: usize,
    pub interval: [CalcInterval; CALC_ENGINE_MAX_INTERVALS],
}

/// `calculator_engine_t`(约 6.2 KiB,由 controller 内嵌持有)
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct CalculatorEngine {
    pub angle: CalcAngle,
    pub ans: f64,
    pub complex_ans: CalcComplex,
    pub variable: [f64; 6],
    /// A-F 之外的 FX-991 记忆:X、Y 与运行中的 M 寄存器。
    pub extra_variable: [f64; 3],
    pub random_state: u32,
    pub matrix: [CalcMatrix; CALC_ENGINE_MATRIX_SLOTS],
    pub matrix_ans: CalcMatrix,
    pub vector: [CalcVector; CALC_ENGINE_VECTOR_SLOTS],
    pub vector_ans: CalcVector,
    pub statistics: CalcStatistics,
    pub display_settings: CalcDisplaySettings,
    pub decimal_ans: Decimal,
    pub decimal_variable: [Decimal; 6],
    pub decimal_extra_variable: [Decimal; 3],
    pub decimal_valid_mask: u16,
    pub decimal_reserved: u16,
    /* VctAns is not part of the persistent vector-variable record. Keep its
       CW Decimal shadow in the live engine for subsequent vector operations. */
    pub decimal_vector_ans: [Decimal; 3],
    pub decimal_vector_ans_valid: bool,
    /// Packed Decimal shadows for persistent VctA–D components (one bit per vector).
    pub decimal_vector: [[CalcDecimalCompact; 3]; CALC_ENGINE_VECTOR_SLOTS],
    pub decimal_vector_valid_mask: u8,
}

/// `calc_equation_solution_t`
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct CalcEquationSolution {
    pub solution_type: CalcEquationSolutionType,
    pub degree: u8,
    pub root_count: u8,
    pub polynomial: bool,
    pub roots: [CalcComplex; CALC_ENGINE_MAX_ROOTS],
}

impl CalcAngle {
    /// C 侧允许把任意整数强转为 `calc_angle_t`;调用方保证值域时使用。
    #[inline]
    pub fn from_u8_unchecked(value: u8) -> Self {
        match value % 3 {
            1 => CalcAngle::Rad,
            2 => CalcAngle::Gra,
            _ => CalcAngle::Deg,
        }
    }
}

/// 供 SWD/诊断工具使用的 c_char 类型别名导出。
pub type EngineChar = c_char;
