//! Fixed-workspace Decimal matrix service for CW. The legacy 10x10 binary64
//! matrix ABI remains available to extensions; these values never pass through it.

use crate::decimal::{Decimal, DECIMAL_CW_DIGITS};
use crate::types::{CalcDecimalMatrix, CalcMatrix, CalcStatus};
use core::cmp::Ordering;

const CELLS: usize = 16;
pub const WORKSPACE_CELLS: usize = 48;

pub(crate) fn validate(matrix: &CalcDecimalMatrix) -> Result<(), CalcStatus> {
    if matrix.abi_version != 1 || matrix.reserved != [0; 2] {
        return Err(CalcStatus::ErrorArgument);
    }
    if !(1..=4).contains(&matrix.rows) || !(1..=4).contains(&matrix.columns) {
        return Err(CalcStatus::ErrorDimension);
    }
    for row in 0..matrix.rows as usize {
        for column in 0..matrix.columns as usize {
            let value = matrix.value[row * 4 + column];
            if !value.is_valid() || !value.is_within_cw_range() {
                return Err(CalcStatus::ErrorDomain);
            }
        }
    }
    Ok(())
}

fn finish(value: Decimal) -> Result<Decimal, CalcStatus> {
    let mut value = value;
    if !value.is_valid()
        || !value.is_within_cw_range()
        || value.round_precision(DECIMAL_CW_DIGITS).is_none()
        || !value.is_within_cw_range()
    {
        return Err(CalcStatus::ErrorOverflow);
    }
    Ok(value)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_matrix_import_decimal_cw_v1(
    source: *const CalcMatrix,
    result: *mut CalcDecimalMatrix,
) -> CalcStatus {
    if source.is_null() || result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let source = &*source;
    if !(1..=4).contains(&source.rows) || !(1..=4).contains(&source.columns) {
        return CalcStatus::ErrorDimension;
    }
    // Validate before modifying the destination, including the last cell.
    for row in 0..source.rows as usize {
        for column in 0..source.columns as usize {
            let Some(value) = Decimal::from_f64(source.value[row][column]) else {
                return CalcStatus::ErrorDomain;
            };
            if !value.is_within_cw_range() {
                return CalcStatus::ErrorDomain;
            }
        }
    }
    (*result).abi_version = 1;
    (*result).rows = source.rows;
    (*result).columns = source.columns;
    (*result).reserved = [0; 2];
    (*result).value.fill(Decimal::ZERO);
    for row in 0..source.rows as usize {
        for column in 0..source.columns as usize {
            (*result).value[row * 4 + column] =
                Decimal::from_f64(source.value[row][column]).unwrap();
        }
    }
    CalcStatus::Ok
}

#[no_mangle]
pub unsafe extern "C" fn calculator_matrix_export_decimal_cw_v1(
    source: *const CalcDecimalMatrix,
    result: *mut CalcMatrix,
) -> CalcStatus {
    if source.is_null() || result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let source = &*source;
    if let Err(status) = validate(source) {
        return status;
    }
    core::ptr::write_bytes(result, 0, 1);
    (*result).rows = source.rows;
    (*result).columns = source.columns;
    for row in 0..source.rows as usize {
        for column in 0..source.columns as usize {
            (*result).value[row][column] = source.value[row * 4 + column].to_f64();
        }
    }
    CalcStatus::Ok
}

// All pointers are disjoint 16-cell regions, so multiplication can stage a
// complete result without rounding each individual summand to display precision.
unsafe fn multiply(
    left: *const Decimal,
    right: *const Decimal,
    rows: usize,
    inner: usize,
    columns: usize,
    output: *mut Decimal,
) -> Result<(), CalcStatus> {
    for row in 0..rows {
        for column in 0..columns {
            let mut sum = Decimal::ZERO;
            for index in 0..inner {
                let product = (*left.add(row * 4 + index))
                    .multiply(*right.add(index * 4 + column))
                    .ok_or(CalcStatus::ErrorOverflow)?;
                sum = sum.add(product).ok_or(CalcStatus::ErrorOverflow)?;
            }
            *output.add(row * 4 + column) = sum;
        }
    }
    Ok(())
}

unsafe fn compute(
    left: &CalcDecimalMatrix,
    right: Option<&CalcDecimalMatrix>,
    scalar: Option<Decimal>,
    operation: u8,
    work: *mut Decimal,
) -> Result<(u8, u8), CalcStatus> {
    let (rows, columns) = (left.rows as usize, left.columns as usize);
    let output = work.add(32);
    core::slice::from_raw_parts_mut(work, WORKSPACE_CELLS).fill(Decimal::ZERO);
    match operation {
        0 | 1 | 2 => {
            let right = right.ok_or(CalcStatus::ErrorArgument)?;
            validate(right)?;
            if operation == 2 {
                if left.columns != right.rows {
                    return Err(CalcStatus::ErrorDimension);
                }
                multiply(
                    left.value.as_ptr(),
                    right.value.as_ptr(),
                    rows,
                    columns,
                    right.columns as usize,
                    output,
                )?;
                return Ok((left.rows, right.columns));
            }
            if left.rows != right.rows || left.columns != right.columns {
                return Err(CalcStatus::ErrorDimension);
            }
            for row in 0..rows {
                for column in 0..columns {
                    let index = row * 4 + column;
                    *output.add(index) = if operation == 0 {
                        left.value[index].add(right.value[index])
                    } else {
                        left.value[index].subtract(right.value[index])
                    }
                    .ok_or(CalcStatus::ErrorOverflow)?;
                }
            }
        }
        3 => {
            let scalar = scalar.ok_or(CalcStatus::ErrorArgument)?;
            if !scalar.is_valid() || !scalar.is_within_cw_range() {
                return Err(CalcStatus::ErrorDomain);
            }
            for row in 0..rows {
                for column in 0..columns {
                    let index = row * 4 + column;
                    *output.add(index) = left.value[index]
                        .multiply(scalar)
                        .ok_or(CalcStatus::ErrorOverflow)?;
                }
            }
        }
        4 => {
            for row in 0..rows {
                for column in 0..columns {
                    *output.add(column * 4 + row) = left.value[row * 4 + column];
                }
            }
            return Ok((left.columns, left.rows));
        }
        5 => {
            if rows != columns {
                return Err(CalcStatus::ErrorDimension);
            }
            // Gauss-Jordan on a 4x8 augmented matrix, with magnitude pivoting.
            for row in 0..rows {
                for column in 0..columns {
                    *work.add(row * 8 + column) = left.value[row * 4 + column];
                }
                *work.add(row * 8 + columns + row) = Decimal::from_i64(1);
            }
            for column in 0..columns {
                let mut pivot_row = column;
                for row in column + 1..rows {
                    if (*work.add(row * 8 + column))
                        .absolute()
                        .compare_magnitude((*work.add(pivot_row * 8 + column)).absolute())
                        == Ordering::Greater
                    {
                        pivot_row = row;
                    }
                }
                if (*work.add(pivot_row * 8 + column)).is_zero() {
                    return Err(CalcStatus::ErrorSingular);
                }
                if pivot_row != column {
                    for entry in 0..columns * 2 {
                        core::ptr::swap(
                            work.add(column * 8 + entry),
                            work.add(pivot_row * 8 + entry),
                        );
                    }
                }
                let pivot = *work.add(column * 8 + column);
                for entry in 0..columns * 2 {
                    *work.add(column * 8 + entry) = (*work.add(column * 8 + entry))
                        .divide(pivot)
                        .ok_or(CalcStatus::ErrorOverflow)?;
                }
                *work.add(column * 8 + column) = Decimal::from_i64(1);
                for row in 0..rows {
                    if row == column {
                        continue;
                    }
                    let factor = *work.add(row * 8 + column);
                    if factor.is_zero() {
                        continue;
                    }
                    for entry in 0..columns * 2 {
                        if entry == column {
                            continue;
                        }
                        let product = factor
                            .multiply(*work.add(column * 8 + entry))
                            .ok_or(CalcStatus::ErrorOverflow)?;
                        *work.add(row * 8 + entry) = (*work.add(row * 8 + entry))
                            .subtract(product)
                            .ok_or(CalcStatus::ErrorOverflow)?;
                    }
                    *work.add(row * 8 + column) = Decimal::ZERO;
                }
            }
            for row in 0..rows {
                for column in 0..columns {
                    *output.add(row * 4 + column) = *work.add(row * 8 + columns + column);
                }
            }
        }
        6 => {
            if rows != columns {
                return Err(CalcStatus::ErrorDimension);
            }
            let exponent = scalar
                .filter(|v| v.is_valid())
                .and_then(Decimal::integer_value)
                .ok_or(CalcStatus::ErrorArgument)?;
            if !(0..=99).contains(&exponent) {
                return Err(CalcStatus::ErrorArgument);
            }
            core::ptr::copy_nonoverlapping(left.value.as_ptr(), work.add(16), CELLS);
            for row in 0..rows {
                *work.add(row * 4 + row) = Decimal::from_i64(1);
            }
            let mut exponent = exponent as u32;
            while exponent != 0 {
                if exponent & 1 != 0 {
                    multiply(work, work.add(16), rows, rows, rows, output)?;
                    core::ptr::copy_nonoverlapping(output, work, CELLS);
                }
                exponent >>= 1;
                if exponent != 0 {
                    multiply(work.add(16), work.add(16), rows, rows, rows, output)?;
                    core::ptr::copy_nonoverlapping(output, work.add(16), CELLS);
                }
            }
            core::ptr::copy_nonoverlapping(work, output, CELLS);
        }
        7 => {
            for row in 0..rows {
                for column in 0..columns {
                    let index = row * 4 + column;
                    *output.add(index) = left.value[index].absolute();
                }
            }
        }
        _ => return Err(CalcStatus::ErrorArgument),
    }
    Ok((left.rows, left.columns))
}

#[no_mangle]
pub unsafe extern "C" fn calculator_matrix_compute_decimal_cw_v1(
    left: *const CalcDecimalMatrix,
    right: *const CalcDecimalMatrix,
    scalar: *const Decimal,
    operation: u8,
    workspace: *mut Decimal,
    workspace_count: usize,
    result: *mut CalcDecimalMatrix,
) -> CalcStatus {
    if left.is_null() || workspace.is_null() || result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    if workspace_count < WORKSPACE_CELLS {
        return CalcStatus::ErrorCapacity;
    }
    if let Err(status) = validate(&*left) {
        return status;
    }
    let dimensions = compute(
        &*left,
        right.as_ref(),
        scalar.as_ref().copied(),
        operation,
        workspace,
    );
    let (rows, columns) = match dimensions {
        Ok(value) => value,
        Err(status) => return status,
    };
    for row in 0..rows as usize {
        for column in 0..columns as usize {
            let cell = workspace.add(32 + row * 4 + column);
            match finish(*cell) {
                Ok(value) => *cell = value,
                Err(status) => return status,
            }
        }
    }
    // All fallible operations completed; the result can now replace an operand.
    (*result).abi_version = 1;
    (*result).rows = rows;
    (*result).columns = columns;
    (*result).reserved = [0; 2];
    core::ptr::copy_nonoverlapping(workspace.add(32), (*result).value.as_mut_ptr(), CELLS);
    CalcStatus::Ok
}

#[no_mangle]
pub unsafe extern "C" fn calculator_matrix_det_decimal_cw_v1(
    matrix: *const CalcDecimalMatrix,
    workspace: *mut Decimal,
    workspace_count: usize,
    result: *mut Decimal,
) -> CalcStatus {
    if matrix.is_null() || workspace.is_null() || result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let matrix = &*matrix;
    if let Err(status) = validate(matrix) {
        return status;
    }
    if matrix.rows != matrix.columns {
        return CalcStatus::ErrorDimension;
    }
    if workspace_count < CELLS {
        return CalcStatus::ErrorCapacity;
    }
    core::ptr::copy_nonoverlapping(matrix.value.as_ptr(), workspace, CELLS);
    determinant_in_workspace(workspace, matrix.rows as usize, result)
}

/// Shared by the typed API and the binary64 compatibility importer. The caller
/// has validated all active cells and supplied a four-column workspace.
pub(crate) unsafe fn determinant_in_workspace(
    workspace: *mut Decimal,
    n: usize,
    result: *mut Decimal,
) -> CalcStatus {
    let mut determinant = Decimal::from_i64(1);
    let mut exponent = 0i32;
    for column in 0..n {
        let mut pivot_row = column;
        for row in column + 1..n {
            if (*workspace.add(row * 4 + column))
                .absolute()
                .compare_magnitude((*workspace.add(pivot_row * 4 + column)).absolute())
                == Ordering::Greater
            {
                pivot_row = row;
            }
        }
        if (*workspace.add(pivot_row * 4 + column)).is_zero() {
            *result = Decimal::ZERO;
            return CalcStatus::Ok;
        }
        if pivot_row != column {
            for entry in 0..n {
                core::ptr::swap(
                    workspace.add(column * 4 + entry),
                    workspace.add(pivot_row * 4 + entry),
                );
            }
            determinant = determinant.negate();
        }
        let pivot = *workspace.add(column * 4 + column);
        // Accumulate pivot exponents separately. A balanced diagonal such as
        // 1e-60,1e-60,1e60,1e60 has determinant one, even though a sequential
        // unscaled product would temporarily leave the representable range.
        let mut significand = pivot;
        exponent += significand.exponent as i32;
        significand.exponent = 0;
        let Some(value) = determinant.multiply(significand) else {
            return CalcStatus::ErrorOverflow;
        };
        determinant = value;
        for row in column + 1..n {
            let Some(factor) = (*workspace.add(row * 4 + column)).divide(pivot) else {
                return CalcStatus::ErrorOverflow;
            };
            for entry in column + 1..n {
                let value = factor
                    .multiply(*workspace.add(column * 4 + entry))
                    .and_then(|v| (*workspace.add(row * 4 + entry)).subtract(v));
                let Some(value) = value else {
                    return CalcStatus::ErrorOverflow;
                };
                *workspace.add(row * 4 + entry) = value;
            }
            *workspace.add(row * 4 + column) = Decimal::ZERO;
        }
    }
    exponent += determinant.exponent as i32;
    if !(-99..=99).contains(&exponent) {
        return CalcStatus::ErrorOverflow;
    }
    determinant.exponent = exponent as i16;
    match finish(determinant) {
        Ok(value) => {
            *result = value;
            CalcStatus::Ok
        }
        Err(status) => status,
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use core::ptr::{null, null_mut};

    fn matrix(rows: u8, columns: u8, entries: &[&[u8]]) -> CalcDecimalMatrix {
        let mut matrix = CalcDecimalMatrix {
            abi_version: 1,
            rows,
            columns,
            reserved: [0; 2],
            value: [Decimal::ZERO; 16],
        };
        for row in 0..rows as usize {
            for column in 0..columns as usize {
                matrix.value[row * 4 + column] =
                    Decimal::parse(entries[row * columns as usize + column]).unwrap();
            }
        }
        matrix
    }

    #[test]
    fn typed_inputs_keep_cancellation_and_determinant_beyond_binary64() {
        let left = matrix(1, 3, &[b"1e20", b"1", b"-1e20"]);
        let right = matrix(3, 1, &[b"1", b"1", b"1"]);
        let mut result = left;
        let mut work = [Decimal::ZERO; WORKSPACE_CELLS];
        unsafe {
            assert_eq!(
                calculator_matrix_compute_decimal_cw_v1(
                    &left,
                    &right,
                    null(),
                    2,
                    work.as_mut_ptr(),
                    work.len(),
                    &mut result
                ),
                CalcStatus::Ok
            );
        }
        assert_eq!((result.rows, result.columns), (1, 1));
        assert_eq!(result.value[0], Decimal::from_i64(1));
        let matrix = matrix(2, 2, &[b"1", b"1", b"1", b"1.00000000000000000001"]);
        let mut determinant = Decimal::ZERO;
        unsafe {
            assert_eq!(
                calculator_matrix_det_decimal_cw_v1(
                    &matrix,
                    work.as_mut_ptr(),
                    work.len(),
                    &mut determinant
                ),
                CalcStatus::Ok
            );
        }
        assert_eq!(determinant, Decimal::parse(b"1e-20").unwrap());
    }

    #[test]
    fn determinant_balances_extreme_pivot_exponents_before_range_check() {
        let mut matrix = matrix(4, 4, &[b"0".as_slice(); 16]);
        let mut work = [Decimal::ZERO; WORKSPACE_CELLS];
        let mut result = Decimal::ZERO;
        for diagonal in [
            [b"1e-60".as_slice(), b"1e-60", b"1e60", b"1e60"],
            [b"1e60".as_slice(), b"1e60", b"1e-60", b"1e-60"],
        ] {
            for index in 0..4 {
                matrix.value[index * 5] = Decimal::parse(diagonal[index]).unwrap();
            }
            unsafe {
                assert_eq!(
                    calculator_matrix_det_decimal_cw_v1(
                        &matrix,
                        work.as_mut_ptr(),
                        work.len(),
                        &mut result
                    ),
                    CalcStatus::Ok
                );
            }
            assert_eq!(result, Decimal::from_i64(1));
        }
    }

    #[test]
    fn inverse_preserves_last_digit_of_nearly_dependent_typed_rows() {
        let left = matrix(2, 2, &[b"1", b"1", b"1", b"1.00000000000000000001"]);
        let mut inverse = left;
        let mut product = left;
        let mut work = [Decimal::ZERO; WORKSPACE_CELLS];
        unsafe {
            assert_eq!(
                calculator_matrix_compute_decimal_cw_v1(
                    &left,
                    null(),
                    null(),
                    5,
                    work.as_mut_ptr(),
                    work.len(),
                    &mut inverse
                ),
                CalcStatus::Ok
            );
            assert_eq!(
                inverse.value[0],
                Decimal::parse(b"100000000000000000001").unwrap()
            );
            assert_eq!(
                calculator_matrix_compute_decimal_cw_v1(
                    &left,
                    &inverse,
                    null(),
                    2,
                    work.as_mut_ptr(),
                    work.len(),
                    &mut product
                ),
                CalcStatus::Ok
            );
        }
        assert_eq!(product.value[0], Decimal::from_i64(1));
        assert_eq!(product.value[5], Decimal::from_i64(1));
        assert!(product.value[1].is_zero() && product.value[4].is_zero());
    }

    #[test]
    fn hilbert_inverse_matches_independent_integer_reference() {
        let mut hilbert = matrix(4, 4, &[b"0".as_slice(); 16]);
        let expected = [
            16, -120, 240, -140, -120, 1200, -2700, 1680, 240, -2700, 6480, -4200, -140, 1680,
            -4200, 2800,
        ];
        for row in 0..4 {
            for column in 0..4 {
                hilbert.value[row * 4 + column] = Decimal::from_i64(1)
                    .divide(Decimal::from_i64((row + column + 1) as i64))
                    .unwrap();
            }
        }
        let mut result = hilbert;
        let mut work = [Decimal::ZERO; WORKSPACE_CELLS];
        unsafe {
            assert_eq!(
                calculator_matrix_compute_decimal_cw_v1(
                    &hilbert,
                    null(),
                    null(),
                    5,
                    work.as_mut_ptr(),
                    work.len(),
                    &mut result
                ),
                CalcStatus::Ok
            );
        }
        for (cell, expected) in result.value.iter().zip(expected) {
            assert_eq!(*cell, Decimal::from_i64(expected));
        }
    }

    #[test]
    fn inverse_uses_nonzero_pivots_and_row_swaps_at_every_cw_dimension() {
        let mut work = [Decimal::ZERO; WORKSPACE_CELLS];
        for size in 1..=4u8 {
            let mut left = CalcDecimalMatrix {
                abi_version: 1,
                rows: size,
                columns: size,
                reserved: [0; 2],
                value: [Decimal::ZERO; 16],
            };
            for row in 0..size as usize {
                for column in row..size as usize {
                    left.value[row * 4 + column] = Decimal::from_i64(1);
                }
            }
            // Swap first and last rows to require pivoting for sizes > 1.
            for column in 0..size as usize {
                left.value.swap(column, (size as usize - 1) * 4 + column);
            }
            let mut inverse = left;
            let mut product = left;
            unsafe {
                assert_eq!(
                    calculator_matrix_compute_decimal_cw_v1(
                        &left,
                        null(),
                        null(),
                        5,
                        work.as_mut_ptr(),
                        work.len(),
                        &mut inverse
                    ),
                    CalcStatus::Ok
                );
                assert_eq!(
                    calculator_matrix_compute_decimal_cw_v1(
                        &left,
                        &inverse,
                        null(),
                        2,
                        work.as_mut_ptr(),
                        work.len(),
                        &mut product
                    ),
                    CalcStatus::Ok
                );
            }
            for row in 0..size as usize {
                for column in 0..size as usize {
                    assert_eq!(
                        product.value[row * 4 + column],
                        Decimal::from_i64((row == column) as i64)
                    );
                }
            }
        }
        let tiny = matrix(2, 2, &[b"1e-20", b"0", b"0", b"2e-20"]);
        let mut result = tiny;
        unsafe {
            assert_eq!(
                calculator_matrix_compute_decimal_cw_v1(
                    &tiny,
                    null(),
                    null(),
                    5,
                    work.as_mut_ptr(),
                    work.len(),
                    &mut result
                ),
                CalcStatus::Ok
            );
        }
        assert_eq!(result.value[0], Decimal::parse(b"1e20").unwrap());
        assert_eq!(result.value[5], Decimal::parse(b"5e19").unwrap());
    }

    #[test]
    fn rectangular_add_subtract_scale_transpose_abs_and_in_place_commit() {
        let mut left = matrix(2, 3, &[b"1", b"-2", b"3", b"4", b"5", b"6"]);
        let right = left;
        let mut result = left;
        let scalar = Decimal::parse(b"0.5").unwrap();
        let mut work = [Decimal::ZERO; WORKSPACE_CELLS];
        unsafe {
            assert_eq!(
                calculator_matrix_compute_decimal_cw_v1(
                    &left,
                    &right,
                    null(),
                    0,
                    work.as_mut_ptr(),
                    work.len(),
                    &mut result
                ),
                CalcStatus::Ok
            );
            assert_eq!(result.value[1], Decimal::from_i64(-4));
            assert_eq!(
                calculator_matrix_compute_decimal_cw_v1(
                    &left,
                    &right,
                    null(),
                    1,
                    work.as_mut_ptr(),
                    work.len(),
                    &mut result
                ),
                CalcStatus::Ok
            );
            assert!(result.value.iter().all(|value| value.is_zero()));
            assert_eq!(
                calculator_matrix_compute_decimal_cw_v1(
                    &left,
                    null(),
                    &scalar,
                    3,
                    work.as_mut_ptr(),
                    work.len(),
                    &mut result
                ),
                CalcStatus::Ok
            );
            assert_eq!(result.value[0], scalar);
            assert_eq!(
                calculator_matrix_compute_decimal_cw_v1(
                    &left,
                    null(),
                    null(),
                    7,
                    work.as_mut_ptr(),
                    work.len(),
                    &mut result
                ),
                CalcStatus::Ok
            );
            assert_eq!(result.value[1], Decimal::from_i64(2));
            let pointer = &mut left as *mut CalcDecimalMatrix;
            assert_eq!(
                calculator_matrix_compute_decimal_cw_v1(
                    pointer,
                    null(),
                    null(),
                    4,
                    work.as_mut_ptr(),
                    work.len(),
                    pointer
                ),
                CalcStatus::Ok
            );
            assert_eq!((left.rows, left.columns), (3, 2));
            assert_eq!(left.value[4], Decimal::from_i64(-2));
            assert_eq!(left.value[9], Decimal::from_i64(6));
        }
    }

    #[test]
    fn matrix_powers_keep_decimal_intermediates_and_cover_zero_and_upper_bound() {
        let left = matrix(2, 2, &[b"1", b"1", b"0", b"1"]);
        let mut result = left;
        let mut work = [Decimal::ZERO; WORKSPACE_CELLS];
        for power in [0, 1, 2, 3, 99] {
            let exponent = Decimal::from_i64(power);
            unsafe {
                assert_eq!(
                    calculator_matrix_compute_decimal_cw_v1(
                        &left,
                        null(),
                        &exponent,
                        6,
                        work.as_mut_ptr(),
                        work.len(),
                        &mut result
                    ),
                    CalcStatus::Ok
                );
            }
            assert_eq!(result.value[0], Decimal::from_i64(1));
            assert_eq!(result.value[1], exponent);
            assert_eq!(result.value[5], Decimal::from_i64(1));
        }
    }

    #[test]
    fn errors_preserve_entire_output_for_last_cell_overflow_singular_and_bad_abi() {
        let left = matrix(2, 2, &[b"1", b"0", b"0", b"9e99"]);
        let sentinel = matrix(1, 1, &[b"37"]);
        let mut result = sentinel;
        let mut work = [Decimal::ZERO; WORKSPACE_CELLS];
        let scalar = Decimal::from_i64(2);
        let singular = matrix(2, 2, &[b"1", b"2", b"2", b"4"]);
        let mut wrong_abi = singular;
        wrong_abi.abi_version = 2;
        unsafe {
            for (input, operation, capacity, expected) in [
                (&left, 3, WORKSPACE_CELLS, CalcStatus::ErrorOverflow),
                (&singular, 5, WORKSPACE_CELLS, CalcStatus::ErrorSingular),
                (&left, 3, WORKSPACE_CELLS - 1, CalcStatus::ErrorCapacity),
                (&wrong_abi, 3, WORKSPACE_CELLS, CalcStatus::ErrorArgument),
                (&left, 255, WORKSPACE_CELLS, CalcStatus::ErrorArgument),
                (&left, 2, WORKSPACE_CELLS, CalcStatus::ErrorArgument),
            ] {
                assert_eq!(
                    calculator_matrix_compute_decimal_cw_v1(
                        input,
                        null(),
                        &scalar,
                        operation,
                        work.as_mut_ptr(),
                        capacity,
                        &mut result
                    ),
                    expected
                );
                assert_eq!(result.abi_version, sentinel.abi_version);
                assert_eq!(
                    (result.rows, result.columns),
                    (sentinel.rows, sentinel.columns)
                );
                assert_eq!(result.reserved, sentinel.reserved);
                assert_eq!(result.value, sentinel.value);
            }
            assert_eq!(
                calculator_matrix_compute_decimal_cw_v1(
                    null(),
                    null(),
                    null(),
                    0,
                    work.as_mut_ptr(),
                    work.len(),
                    &mut result
                ),
                CalcStatus::ErrorArgument
            );
            assert_eq!(
                calculator_matrix_compute_decimal_cw_v1(
                    &left,
                    null(),
                    null(),
                    0,
                    null_mut(),
                    work.len(),
                    &mut result
                ),
                CalcStatus::ErrorArgument
            );
        }
    }

    #[test]
    fn legacy_conversion_validates_last_cell_without_partial_writes() {
        let source = matrix(2, 2, &[b"1", b"2", b"3", b"4"]);
        let mut legacy: CalcMatrix = unsafe { core::mem::zeroed() };
        let mut imported = source;
        unsafe {
            assert_eq!(
                calculator_matrix_export_decimal_cw_v1(&source, &mut legacy),
                CalcStatus::Ok
            );
            assert_eq!(legacy.value[1][1], 4.0);
            assert_eq!(
                calculator_matrix_import_decimal_cw_v1(&legacy, &mut imported),
                CalcStatus::Ok
            );
            assert_eq!(imported.value, source.value);
            legacy.value[1][1] = f64::NAN;
            assert_eq!(
                calculator_matrix_import_decimal_cw_v1(&legacy, &mut imported),
                CalcStatus::ErrorDomain
            );
            assert_eq!(imported.value, source.value);
        }
    }
}
