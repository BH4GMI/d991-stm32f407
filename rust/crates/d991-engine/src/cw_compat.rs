//! fx-991CN CW application policy.
//!
//! These limits describe the calculator's front-end contract. The general
//! engine keeps its own capacities so future D991 applications can request a
//! larger workspace without changing CW behavior.

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(u8)]
pub enum CwApplication {
    Calculate = 0,
    Statistics = 1,
    FunctionTable = 2,
    Equation = 3,
    Inequality = 4,
    Complex = 5,
    BaseN = 6,
    Matrix = 7,
    Vector = 8,
    Ratio = 9,
}

pub const CW_APPLICATION_COUNT: usize = 10;
pub const CW_STAT_SINGLE_COLUMN_ROWS: usize = 160;
pub const CW_STAT_TWO_COLUMN_ROWS: usize = 80;
pub const CW_STAT_THREE_COLUMN_ROWS: usize = 53;
pub const CW_TABLE_SINGLE_FUNCTION_ROWS: usize = 45;
pub const CW_TABLE_TWO_FUNCTION_ROWS: usize = 30;
pub const CW_MATRIX_MAX_DIMENSION: usize = 4;

pub const CW_APPLICATION_ORDER: [CwApplication; CW_APPLICATION_COUNT] = [
    CwApplication::Calculate,
    CwApplication::Statistics,
    CwApplication::FunctionTable,
    CwApplication::Equation,
    CwApplication::Inequality,
    CwApplication::Complex,
    CwApplication::BaseN,
    CwApplication::Matrix,
    CwApplication::Vector,
    CwApplication::Ratio,
];

/// Return the maximum data rows supported by the CW statistics editor for
/// its selected column layout (x; x/Freq; or x/y/Freq).
pub const fn statistics_row_capacity(columns: usize) -> Option<usize> {
    match columns {
        1 => Some(CW_STAT_SINGLE_COLUMN_ROWS),
        2 => Some(CW_STAT_TWO_COLUMN_ROWS),
        3 => Some(CW_STAT_THREE_COLUMN_ROWS),
        _ => None,
    }
}

/// Return the CW table limit for one or two visible functions.
pub const fn function_table_row_capacity(function_count: usize) -> Option<usize> {
    match function_count {
        1 => Some(CW_TABLE_SINGLE_FUNCTION_ROWS),
        2 => Some(CW_TABLE_TWO_FUNCTION_ROWS),
        _ => None,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn application_order_matches_cn_cw_991() {
        assert_eq!(CW_APPLICATION_COUNT, 10);
        assert_eq!(CW_APPLICATION_ORDER[0], CwApplication::Calculate);
        assert_eq!(CW_APPLICATION_ORDER[1], CwApplication::Statistics);
        assert_eq!(CW_APPLICATION_ORDER[2], CwApplication::FunctionTable);
        assert_eq!(CW_APPLICATION_ORDER[9], CwApplication::Ratio);
    }

    #[test]
    fn editor_capacities_follow_column_and_function_count() {
        assert_eq!(statistics_row_capacity(1), Some(160));
        assert_eq!(statistics_row_capacity(2), Some(80));
        assert_eq!(statistics_row_capacity(3), Some(53));
        assert_eq!(statistics_row_capacity(4), None);
        assert_eq!(function_table_row_capacity(1), Some(45));
        assert_eq!(function_table_row_capacity(2), Some(30));
        assert_eq!(function_table_row_capacity(3), None);
        assert_eq!(CW_MATRIX_MAX_DIMENSION, 4);
    }

    #[test]
    fn cw_table_capacity_is_exactly_distinct_from_engine_capacity() {
        assert_eq!(function_table_row_capacity(1), Some(45));
        assert_eq!(function_table_row_capacity(2), Some(30));
        assert!(crate::types::CALC_ENGINE_TABLE_CAPACITY > CW_TABLE_SINGLE_FUNCTION_ROWS);
    }
}
