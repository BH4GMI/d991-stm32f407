//! Caller-owned compact CW matrix state. Legacy matrix mirrors remain available
//! to old APIs; matching mirrors never replace a higher precision stored value.

use crate::decimal::Decimal;
use crate::decimal_matrix::{calculator_matrix_export_decimal_cw_v1, validate};
use crate::types::*;
use core::ffi::c_void;

const MAGIC: u32 = 0x4d_42_4b_31;

#[repr(C)]
struct Slot {
    rows: u8,
    columns: u8,
    valid: u16,
    values: [CalcDecimalCompact; 16],
}

#[repr(C)]
struct Bank {
    magic: u32,
    slots: [Slot; 5],
}

fn memory_valid(memory: *const c_void, size: usize) -> bool {
    !memory.is_null()
        && size >= core::mem::size_of::<Bank>()
        && memory as usize % core::mem::align_of::<Bank>() == 0
}

unsafe fn bank<'a>(memory: *const c_void, size: usize) -> Result<Option<&'a Bank>, CalcStatus> {
    if memory.is_null() && size == 0 {
        return Ok(None);
    }
    if !memory_valid(memory, size) {
        return Err(CalcStatus::ErrorArgument);
    }
    let bank = &*(memory as *const Bank);
    if bank.magic != MAGIC {
        return Err(CalcStatus::ErrorArgument);
    }
    Ok(Some(bank))
}

pub(crate) unsafe fn validate_context(
    memory: *const c_void,
    size: usize,
) -> Result<(), CalcStatus> {
    bank(memory, size).map(|_| ())
}

unsafe fn matrix(
    engine: *const CalculatorEngine,
    slot: u8,
) -> Result<*const CalcMatrix, CalcStatus> {
    if engine.is_null() || slot > 4 {
        return Err(CalcStatus::ErrorArgument);
    }
    Ok(if slot == 4 {
        &(*engine).matrix_ans
    } else {
        &(*engine).matrix[slot as usize]
    })
}

fn dimensions(matrix: &CalcMatrix) -> Result<(), CalcStatus> {
    if !(1..=4).contains(&matrix.rows) || !(1..=4).contains(&matrix.columns) {
        return Err(CalcStatus::ErrorDimension);
    }
    Ok(())
}

fn component(
    bank: Option<&Bank>,
    matrix: &CalcMatrix,
    slot: u8,
    row: u8,
    column: u8,
) -> Result<Decimal, CalcStatus> {
    dimensions(matrix)?;
    if row >= matrix.rows || column >= matrix.columns {
        return Err(CalcStatus::ErrorArgument);
    }
    let binary = matrix.value[row as usize][column as usize];
    let index = row as usize * 4 + column as usize;
    if let Some(bank) = bank {
        let saved = &bank.slots[slot as usize];
        if saved.rows == matrix.rows
            && saved.columns == matrix.columns
            && saved.valid & (1 << index) != 0
        {
            let value =
                Decimal::from_compact(saved.values[index]).ok_or(CalcStatus::ErrorDomain)?;
            if !value.is_within_cw_range() {
                return Err(CalcStatus::ErrorDomain);
            }
            if value.to_f64() == binary {
                return Ok(value);
            }
        }
    }
    let value = Decimal::from_f64(binary).ok_or(CalcStatus::ErrorDomain)?;
    if !value.is_within_cw_range() {
        return Err(CalcStatus::ErrorDomain);
    }
    Ok(value)
}

#[no_mangle]
pub extern "C" fn calculator_matrix_bank_context_size_v1() -> usize {
    core::mem::size_of::<Bank>()
}

#[no_mangle]
pub extern "C" fn calculator_matrix_bank_context_alignment_v1() -> usize {
    core::mem::align_of::<Bank>()
}

#[no_mangle]
pub unsafe extern "C" fn calculator_matrix_bank_init_v1(
    memory: *mut c_void,
    size: usize,
    abi_version: u32,
) -> CalcStatus {
    if !memory_valid(memory, size) || abi_version != 1 {
        return CalcStatus::ErrorArgument;
    }
    core::ptr::write_bytes(memory as *mut u8, 0, core::mem::size_of::<Bank>());
    (*(memory as *mut Bank)).magic = MAGIC;
    CalcStatus::Ok
}

#[no_mangle]
pub unsafe extern "C" fn calculator_matrix_bank_get_component_v1(
    memory: *const c_void,
    size: usize,
    engine: *const CalculatorEngine,
    slot: u8,
    row: u8,
    column: u8,
    result: *mut Decimal,
) -> CalcStatus {
    if result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let value = (|| {
        component(
            bank(memory, size)?,
            &*matrix(engine, slot)?,
            slot,
            row,
            column,
        )
    })();
    match value {
        Ok(value) => {
            *result = value;
            CalcStatus::Ok
        }
        Err(status) => status,
    }
}

#[no_mangle]
pub unsafe extern "C" fn calculator_matrix_bank_get_v1(
    memory: *const c_void,
    size: usize,
    engine: *const CalculatorEngine,
    slot: u8,
    result: *mut CalcDecimalMatrix,
) -> CalcStatus {
    if result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let status = (|| {
        let bank = bank(memory, size)?;
        let matrix = &*matrix(engine, slot)?;
        dimensions(matrix)?;
        for row in 0..matrix.rows {
            for column in 0..matrix.columns {
                component(bank, matrix, slot, row, column)?;
            }
        }
        (*result).abi_version = 1;
        (*result).rows = matrix.rows;
        (*result).columns = matrix.columns;
        (*result).reserved = [0; 2];
        (*result).value.fill(Decimal::ZERO);
        for row in 0..matrix.rows {
            for column in 0..matrix.columns {
                (*result).value[row as usize * 4 + column as usize] =
                    component(bank, matrix, slot, row, column)?;
            }
        }
        Ok::<(), CalcStatus>(())
    })();
    status.err().unwrap_or(CalcStatus::Ok)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_matrix_bank_set_component_v1(
    memory: *mut c_void,
    size: usize,
    engine: *mut CalculatorEngine,
    slot: u8,
    row: u8,
    column: u8,
    value: *const Decimal,
) -> CalcStatus {
    let status = (|| {
        if value.is_null() || bank(memory, size)?.is_none() {
            return Err(CalcStatus::ErrorArgument);
        }
        let matrix = &mut *(matrix(engine, slot)? as *mut CalcMatrix);
        dimensions(matrix)?;
        if row >= matrix.rows || column >= matrix.columns {
            return Err(CalcStatus::ErrorArgument);
        }
        let value = *value;
        if !value.is_valid() || !value.is_within_cw_range() {
            return Err(CalcStatus::ErrorDomain);
        }
        let compact = value.to_compact().ok_or(CalcStatus::ErrorDomain)?;
        let saved = &mut (*(memory as *mut Bank)).slots[slot as usize];
        if saved.rows != matrix.rows || saved.columns != matrix.columns {
            saved.valid = 0;
            saved.rows = matrix.rows;
            saved.columns = matrix.columns;
        }
        let index = row as usize * 4 + column as usize;
        saved.values[index] = compact;
        saved.valid |= 1 << index;
        matrix.value[row as usize][column as usize] = value.to_f64();
        Ok::<(), CalcStatus>(())
    })();
    status.err().unwrap_or(CalcStatus::Ok)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_matrix_bank_commit_v1(
    memory: *mut c_void,
    size: usize,
    engine: *mut CalculatorEngine,
    slot: u8,
    source: *const CalcDecimalMatrix,
) -> CalcStatus {
    let status = (|| {
        if source.is_null() || bank(memory, size)?.is_none() {
            return Err(CalcStatus::ErrorArgument);
        }
        let destination = matrix(engine, slot)? as *mut CalcMatrix;
        let source = &*source;
        validate(source)?;
        let status = calculator_matrix_export_decimal_cw_v1(source, destination);
        if status != CalcStatus::Ok {
            return Err(status);
        }
        let saved = &mut (*(memory as *mut Bank)).slots[slot as usize];
        saved.rows = source.rows;
        saved.columns = source.columns;
        saved.valid = 0;
        for row in 0..source.rows as usize {
            for column in 0..source.columns as usize {
                let index = row * 4 + column;
                saved.values[index] = source.value[index].to_compact().unwrap();
                saved.valid |= 1 << index;
            }
        }
        Ok::<(), CalcStatus>(())
    })();
    status.err().unwrap_or(CalcStatus::Ok)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_matrix_bank_clear_v1(
    memory: *mut c_void,
    size: usize,
    slot: u8,
) -> CalcStatus {
    if slot > 4 {
        return CalcStatus::ErrorArgument;
    }
    match bank(memory, size) {
        Ok(Some(_)) => {
            core::ptr::write_bytes(&mut (*(memory as *mut Bank)).slots[slot as usize], 0, 1);
            CalcStatus::Ok
        }
        Ok(None) => CalcStatus::Ok,
        Err(status) => status,
    }
}

#[no_mangle]
pub unsafe extern "C" fn calculator_matrix_bank_copy_v1(
    memory: *mut c_void,
    size: usize,
    engine: *mut CalculatorEngine,
    source_slot: u8,
    destination_slot: u8,
) -> CalcStatus {
    let status = (|| {
        let bank = bank(memory, size)?.ok_or(CalcStatus::ErrorArgument)?;
        let source = matrix(engine, source_slot)?;
        let destination = matrix(engine, destination_slot)? as *mut CalcMatrix;
        dimensions(&*source)?;
        let mut saved = Slot {
            rows: (*source).rows,
            columns: (*source).columns,
            valid: 0,
            values: [CalcDecimalCompact::ZERO; 16],
        };
        for row in 0..saved.rows {
            for column in 0..saved.columns {
                let index = row as usize * 4 + column as usize;
                saved.values[index] = component(Some(bank), &*source, source_slot, row, column)?
                    .to_compact()
                    .ok_or(CalcStatus::ErrorDomain)?;
                saved.valid |= 1 << index;
            }
        }
        core::ptr::copy(source, destination, 1);
        (*(memory as *mut Bank)).slots[destination_slot as usize] = saved;
        Ok::<(), CalcStatus>(())
    })();
    status.err().unwrap_or(CalcStatus::Ok)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn compact_bank_retains_typed_cells_copies_and_answer_continuation() {
        let mut engine: CalculatorEngine = unsafe { core::mem::zeroed() };
        let mut bank = std::vec![0u32; core::mem::size_of::<Bank>().div_ceil(4)];
        let size = bank.len() * 4;
        let memory = bank.as_mut_ptr().cast();
        let precise = Decimal::parse(b"100000000000000000001").unwrap();
        let mut value = Decimal::ZERO;
        unsafe {
            crate::api::calculator_engine_init(&mut engine);
            crate::linalg::matrix_set(&mut engine.matrix[0], 1, 1, [0.0].as_ptr());
            assert_eq!(
                calculator_matrix_bank_init_v1(memory, size, 1),
                CalcStatus::Ok
            );
            assert_eq!(
                calculator_matrix_bank_set_component_v1(
                    memory,
                    size,
                    &mut engine,
                    0,
                    0,
                    0,
                    &precise
                ),
                CalcStatus::Ok
            );
            assert_eq!(engine.matrix[0].value[0][0], 1e20);
            assert_eq!(
                calculator_matrix_bank_get_component_v1(memory, size, &engine, 0, 0, 0, &mut value),
                CalcStatus::Ok
            );
            assert_eq!(value, precise);
            assert_eq!(
                calculator_matrix_bank_copy_v1(memory, size, &mut engine, 0, 1),
                CalcStatus::Ok
            );
            assert_eq!(
                calculator_matrix_bank_get_component_v1(memory, size, &engine, 1, 0, 0, &mut value),
                CalcStatus::Ok
            );
            assert_eq!(value, precise);

            let context_size =
                crate::matrix_expression::calculator_matrix_expression_context_size_v1();
            let mut context = std::vec![0u32; context_size.div_ceil(4)];
            assert_eq!(
                crate::matrix_expression::calculator_matrix_expression_eval_cw_v2(
                    &engine,
                    c"MatA-1e20*Id(1)".as_ptr(),
                    memory,
                    size,
                    context.as_mut_ptr().cast(),
                    context_size,
                    2,
                    core::ptr::null_mut()
                ),
                CalcStatus::Ok
            );
            let mut view = core::ptr::null();
            let mut kind = 0;
            assert_eq!(
                crate::matrix_expression::calculator_matrix_expression_result_v1(
                    context.as_ptr().cast(),
                    context_size,
                    &mut view,
                    &mut value,
                    &mut kind
                ),
                CalcStatus::Ok
            );
            assert_eq!(kind, 1);
            assert_eq!((*view).value[0], Decimal::from_i64(1));
            assert_eq!(
                calculator_matrix_bank_commit_v1(memory, size, &mut engine, 4, view),
                CalcStatus::Ok
            );
            assert_eq!(
                calculator_matrix_bank_get_component_v1(memory, size, &engine, 4, 0, 0, &mut value),
                CalcStatus::Ok
            );
            assert_eq!(value, Decimal::from_i64(1));
        }
        assert!(core::mem::size_of::<Bank>() <= 1700);
    }

    #[test]
    fn legacy_mutation_invalidates_only_the_changed_mirror_and_rejections_are_atomic() {
        let mut engine: CalculatorEngine = unsafe { core::mem::zeroed() };
        let mut bytes = std::vec![0u32; core::mem::size_of::<Bank>().div_ceil(4)];
        let size = bytes.len() * 4;
        let memory = bytes.as_mut_ptr().cast();
        unsafe {
            crate::api::calculator_engine_init(&mut engine);
            crate::linalg::matrix_set(&mut engine.matrix[0], 1, 2, [0.0, 0.0].as_ptr());
            assert_eq!(
                calculator_matrix_bank_init_v1(memory, size, 1),
                CalcStatus::Ok
            );
            let third = Decimal::from_i64(1).divide(Decimal::from_i64(3)).unwrap();
            for column in 0..2 {
                assert_eq!(
                    calculator_matrix_bank_set_component_v1(
                        memory,
                        size,
                        &mut engine,
                        0,
                        0,
                        column,
                        &third
                    ),
                    CalcStatus::Ok
                );
            }
            engine.matrix[0].value[0][1] = 17.0;
            let mut result = Decimal::ZERO;
            assert_eq!(
                calculator_matrix_bank_get_component_v1(
                    memory,
                    size,
                    &engine,
                    0,
                    0,
                    0,
                    &mut result
                ),
                CalcStatus::Ok
            );
            assert_eq!(result, third);
            assert_eq!(
                calculator_matrix_bank_get_component_v1(
                    memory,
                    size,
                    &engine,
                    0,
                    0,
                    1,
                    &mut result
                ),
                CalcStatus::Ok
            );
            assert_eq!(result, Decimal::from_i64(17));
            let saved = bytes.clone();
            assert_eq!(
                calculator_matrix_bank_set_component_v1(memory, size, &mut engine, 0, 0, 2, &third),
                CalcStatus::ErrorArgument
            );
            assert_eq!(bytes, saved);
            assert_eq!(
                calculator_matrix_bank_copy_v1(memory, size, &mut engine, 0, 5),
                CalcStatus::ErrorArgument
            );
            assert_eq!(bytes, saved);
            assert_eq!(
                calculator_matrix_bank_clear_v1(memory, size, 0),
                CalcStatus::Ok
            );
            assert_eq!(
                calculator_matrix_bank_get_component_v1(
                    memory,
                    size,
                    &engine,
                    0,
                    0,
                    0,
                    &mut result
                ),
                CalcStatus::Ok
            );
            assert_eq!(
                result,
                Decimal::from_f64(engine.matrix[0].value[0][0]).unwrap()
            );
        }
    }
}
