//! calculator_engine.h 的 `#[repr(C)]` 镜像类型。
//!
//! 枚举宽度:arm-none-eabi-gcc 默认把枚举打包为能容纳所有值的最小类型
//! (1 字节),主机 mingw gcc 则为 int(4 字节)。这里按
//! `target_arch` 选择显式 repr 与两侧 C ABI 对齐;布局由
//! driver/tests/test_abi_layout.c 在主机端锁死,固件端由链接后的符号核对。
#![allow(dead_code)]

use core::ffi::c_char;

pub const CALC_ENGINE_MAX_MATRIX_SIZE: usize = 10;
pub const CALC_ENGINE_MATRIX_SLOTS: usize = 4;
pub const CALC_ENGINE_VECTOR_SLOTS: usize = 4;
pub const CALC_ENGINE_STAT_CAPACITY: usize = 128;
pub const CALC_ENGINE_TABLE_CAPACITY: usize = 128;
pub const CALC_ENGINE_MAX_ROOTS: usize = 4;
pub const CALC_ENGINE_MAX_INTERVALS: usize = 5;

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

/// `calc_statistics_t`
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct CalcStatistics {
    pub count: usize,
    pub paired: bool,
    pub x: [f64; CALC_ENGINE_STAT_CAPACITY],
    pub y: [f64; CALC_ENGINE_STAT_CAPACITY],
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
    pub statistics: CalcStatistics,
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
