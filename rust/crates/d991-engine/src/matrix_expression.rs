//! Matrix/scalar expression evaluator. Operands and elimination scratch belong
//! to the caller's context; parser frames contain only indices and source spans.

use crate::decimal::{evaluate_simple_cw, Decimal, SimpleEvaluation, DECIMAL_CW_DIGITS};
use crate::decimal_matrix::*;
use crate::types::*;
use core::ffi::{c_char, c_void};

const MAGIC: u32 = 0x4d_45_58_31;
const SLOTS: usize = 12;

#[repr(C)]
struct Context {
    magic: u32,
    complete: u8,
    values: [CalcDecimalMatrix; SLOTS],
    scratch: [Decimal; WORKSPACE_CELLS],
}

#[no_mangle]
pub extern "C" fn calculator_matrix_expression_context_size_v1() -> usize {
    core::mem::size_of::<Context>()
}

#[no_mangle]
pub extern "C" fn calculator_matrix_expression_context_alignment_v1() -> usize {
    core::mem::align_of::<Context>()
}

fn valid_context(pointer: *const c_void, size: usize) -> bool {
    !pointer.is_null()
        && size >= core::mem::size_of::<Context>()
        && pointer as usize % core::mem::align_of::<Context>() == 0
}

struct Parser<'a> {
    engine: &'a CalculatorEngine,
    bank: *const c_void,
    bank_size: usize,
    source: &'a [u8],
    position: usize,
    depth: usize,
    used: usize,
    context: &'a mut Context,
}

impl Parser<'_> {
    fn skip(&mut self) {
        while self
            .source
            .get(self.position)
            .is_some_and(u8::is_ascii_whitespace)
        {
            self.position += 1;
        }
    }

    fn take(&mut self, token: u8) -> bool {
        self.skip();
        if self.source.get(self.position) == Some(&token) {
            self.position += 1;
            true
        } else {
            false
        }
    }

    fn scalar(&mut self, index: usize, value: Decimal) -> Result<(), CalcStatus> {
        let mut value = value;
        if !value.is_valid()
            || !value.is_within_cw_range()
            || value.round_precision(DECIMAL_CW_DIGITS).is_none()
        {
            return Err(CalcStatus::ErrorOverflow);
        }
        let output = &mut self.context.values[index];
        output.abi_version = 1;
        output.rows = 0;
        output.columns = 0;
        output.reserved = [0; 2];
        output.value.fill(Decimal::ZERO);
        output.value[0] = value;
        Ok(())
    }

    fn allocate(&mut self) -> Result<usize, CalcStatus> {
        if self.used >= SLOTS {
            return Err(CalcStatus::ErrorCapacity);
        }
        let index = self.used;
        self.used += 1;
        Ok(index)
    }

    fn matrix_operation(
        &mut self,
        left: usize,
        right: Option<usize>,
        scalar: Option<Decimal>,
        operation: u8,
    ) -> Result<(), CalcStatus> {
        let values = self.context.values.as_mut_ptr();
        let scalar_pointer = scalar
            .as_ref()
            .map_or(core::ptr::null(), |v| v as *const Decimal);
        let status = unsafe {
            calculator_matrix_compute_decimal_cw_v1(
                values.add(left),
                right.map_or(core::ptr::null(), |index| values.add(index)),
                scalar_pointer,
                operation,
                self.context.scratch.as_mut_ptr(),
                WORKSPACE_CELLS,
                values.add(left),
            )
        };
        if status == CalcStatus::Ok {
            Ok(())
        } else {
            Err(status)
        }
    }

    fn binary(&mut self, left: usize, right: usize, operator: u8) -> Result<(), CalcStatus> {
        let left_scalar = self.context.values[left].rows == 0;
        let right_scalar = self.context.values[right].rows == 0;
        let l = self.context.values[left].value[0];
        let r = self.context.values[right].value[0];
        if left_scalar && right_scalar {
            let value = match operator {
                b'+' => l.add(r),
                b'-' => l.subtract(r),
                b'*' => l.multiply(r),
                b'/' => {
                    if r.is_zero() {
                        return Err(CalcStatus::ErrorDivideByZero);
                    }
                    l.divide(r)
                }
                b'^' => {
                    if l.is_zero() && (r.is_zero() || r.sign == 2) {
                        return Err(CalcStatus::ErrorDomain);
                    }
                    if l.sign == 2 && r.integer_value().is_none() {
                        return Err(CalcStatus::ErrorDomain);
                    }
                    l.real_power(r)
                }
                _ => return Err(CalcStatus::ErrorSyntax),
            }
            .ok_or(CalcStatus::ErrorOverflow)?;
            self.scalar(left, value)?;
        } else if !left_scalar && !right_scalar {
            let operation = match operator {
                b'+' => 0,
                b'-' => 1,
                b'*' => 2,
                _ => return Err(CalcStatus::ErrorDimension),
            };
            self.matrix_operation(left, Some(right), None, operation)?;
        } else if operator == b'*' {
            if left_scalar {
                // Move the matrix to the surviving slot before scaling.
                self.context.values[left] = self.context.values[right];
                self.matrix_operation(left, None, Some(l), 3)?;
            } else {
                self.matrix_operation(left, None, Some(r), 3)?;
            }
        } else if !left_scalar && operator == b'^' && right_scalar {
            if r.integer_value() == Some(-1) {
                self.matrix_operation(left, None, None, 5)?;
            } else {
                self.matrix_operation(left, None, Some(r), 6)?;
            }
        } else {
            return Err(CalcStatus::ErrorDimension);
        }
        self.used = right;
        Ok(())
    }

    fn expression(&mut self) -> Result<usize, CalcStatus> {
        let left = self.term()?;
        loop {
            self.skip();
            let Some(&operator @ (b'+' | b'-')) = self.source.get(self.position) else {
                break;
            };
            self.position += 1;
            let right = self.term()?;
            self.binary(left, right, operator)?;
        }
        Ok(left)
    }

    fn term(&mut self) -> Result<usize, CalcStatus> {
        let left = self.unary()?;
        loop {
            self.skip();
            let operator = match self.source.get(self.position) {
                Some(&operator @ (b'*' | b'/')) => {
                    self.position += 1;
                    operator
                }
                Some(b'(' | b'A'..=b'Z' | b'a'..=b'z' | b'0'..=b'9' | b'.') => b'*',
                _ => break,
            };
            let right = self.unary()?;
            self.binary(left, right, operator)?;
        }
        Ok(left)
    }

    fn unary(&mut self) -> Result<usize, CalcStatus> {
        self.factor(false)
    }

    fn factor(&mut self, atom_only: bool) -> Result<usize, CalcStatus> {
        if self.take(b'+') || self.take(b'-') {
            let negative = self.source[self.position - 1] == b'-';
            self.depth += 1;
            if self.depth >= SLOTS {
                return Err(CalcStatus::ErrorCapacity);
            }
            let value = self.factor(atom_only)?;
            self.depth -= 1;
            if negative {
                if self.context.values[value].rows == 0 {
                    self.scalar(value, self.context.values[value].value[0].negate())?;
                } else {
                    self.matrix_operation(value, None, Some(Decimal::from_i64(-1)), 3)?;
                }
            }
            return Ok(value);
        }
        let left = self.primary()?;
        if atom_only {
            return Ok(left);
        }
        loop {
            self.skip();
            if matches!(self.source.get(self.position), Some(b'!' | b'%')) {
                let operator = self.source[self.position];
                self.position += 1;
                if self.context.values[left].rows != 0 {
                    return Err(CalcStatus::ErrorDomain);
                }
                let scalar = self.context.values[left].value[0];
                let value = if operator == b'!' {
                    scalar.factorial()?
                } else {
                    scalar
                        .divide(Decimal::from_i64(100))
                        .ok_or(CalcStatus::ErrorOverflow)?
                };
                self.scalar(left, value)?;
            } else if self.take(b'^') {
                self.depth += 1;
                if self.depth >= SLOTS {
                    return Err(CalcStatus::ErrorCapacity);
                }
                let linear = matches!(self.engine.display_settings.output & 3, 1 | 3);
                let right = self.factor(linear)?;
                self.depth -= 1;
                self.binary(left, right, b'^')?;
            } else {
                break;
            }
        }
        Ok(left)
    }

    fn nested(&mut self) -> Result<usize, CalcStatus> {
        self.depth += 1;
        if self.depth >= SLOTS {
            return Err(CalcStatus::ErrorCapacity);
        }
        let value = self.expression()?;
        if !self.take(b')') {
            return Err(CalcStatus::ErrorSyntax);
        }
        self.depth -= 1;
        Ok(value)
    }

    fn primary(&mut self) -> Result<usize, CalcStatus> {
        self.skip();
        if self.take(b'(') {
            return self.nested();
        }
        let start = self.position;
        let token = *self.source.get(start).ok_or(CalcStatus::ErrorSyntax)?;
        if token.is_ascii_digit() || token == b'.' {
            let mut dots = 0;
            let mut digits = 0;
            while self
                .source
                .get(self.position)
                .is_some_and(|c| c.is_ascii_digit() || *c == b'.')
            {
                if self.source[self.position] == b'.' {
                    dots += 1;
                } else {
                    digits += 1;
                }
                self.position += 1;
            }
            if dots > 1 || digits == 0 {
                return Err(CalcStatus::ErrorSyntax);
            }
            if matches!(self.source.get(self.position), Some(b'e' | b'E')) {
                self.position += 1;
                if matches!(self.source.get(self.position), Some(b'+' | b'-')) {
                    self.position += 1;
                }
                let exponent_start = self.position;
                while self
                    .source
                    .get(self.position)
                    .is_some_and(u8::is_ascii_digit)
                {
                    self.position += 1;
                }
                if self.position == exponent_start {
                    return Err(CalcStatus::ErrorSyntax);
                }
            }
            let value = Decimal::parse(&self.source[start..self.position])
                .ok_or(CalcStatus::ErrorOverflow)?;
            let slot = self.allocate()?;
            self.scalar(slot, value)?;
            return Ok(slot);
        }
        if !token.is_ascii_alphabetic() {
            return Err(CalcStatus::ErrorSyntax);
        }
        while self
            .source
            .get(self.position)
            .is_some_and(u8::is_ascii_alphabetic)
        {
            self.position += 1;
        }
        let name = &self.source[start..self.position];
        if name.starts_with(b"Mat") {
            let matrix_index = if name == b"MatAns" {
                4
            } else {
                if name.len() != 4 || !(b'A'..=b'D').contains(&name[3]) {
                    return Err(CalcStatus::ErrorSyntax);
                }
                name[3] - b'A'
            };
            let slot = self.allocate()?;
            let status = unsafe {
                crate::matrix_bank::calculator_matrix_bank_get_v1(
                    self.bank,
                    self.bank_size,
                    self.engine,
                    matrix_index,
                    &mut self.context.values[slot],
                )
            };
            return if status == CalcStatus::Ok {
                Ok(slot)
            } else {
                Err(status)
            };
        }
        if matches!(name, b"Inv" | b"Trn" | b"Abs" | b"Det" | b"Id") {
            if !self.take(b'(') {
                return Err(CalcStatus::ErrorSyntax);
            }
            let slot = self.nested()?;
            let scalar = self.context.values[slot].rows == 0;
            if name == b"Id" {
                if !scalar {
                    return Err(CalcStatus::ErrorDimension);
                }
                let size = self.context.values[slot].value[0]
                    .integer_value()
                    .filter(|n| (1..=4).contains(n))
                    .ok_or(CalcStatus::ErrorDimension)? as u8;
                let value = &mut self.context.values[slot];
                value.rows = size;
                value.columns = size;
                value.value.fill(Decimal::ZERO);
                for row in 0..size as usize {
                    value.value[row * 4 + row] = Decimal::from_i64(1);
                }
            } else if scalar {
                if name != b"Abs" {
                    return Err(CalcStatus::ErrorDimension);
                }
                self.scalar(slot, self.context.values[slot].value[0].absolute())?;
            } else if name == b"Det" {
                let mut determinant = Decimal::ZERO;
                let status = unsafe {
                    calculator_matrix_det_decimal_cw_v1(
                        &self.context.values[slot],
                        self.context.scratch.as_mut_ptr(),
                        WORKSPACE_CELLS,
                        &mut determinant,
                    )
                };
                if status != CalcStatus::Ok {
                    return Err(status);
                }
                self.scalar(slot, determinant)?;
            } else {
                let operation = match name {
                    b"Inv" => 5,
                    b"Trn" => 4,
                    _ => 7,
                };
                self.matrix_operation(slot, None, None, operation)?;
            }
            return Ok(slot);
        }
        // Delegate a scalar function atom to the existing Decimal parser.
        // It reads the environment and does not update Ans, variables or RNG.
        if self.take(b'(') {
            let mut nesting = 1;
            while nesting > 0 {
                match self.source.get(self.position) {
                    Some(b'(') => nesting += 1,
                    Some(b')') => nesting -= 1,
                    None => return Err(CalcStatus::ErrorSyntax),
                    _ => (),
                }
                self.position += 1;
            }
        }
        let value =
            match evaluate_simple_cw(&self.source[start..self.position], self.engine, false, 0.0) {
                SimpleEvaluation::Value(value) => value,
                SimpleEvaluation::Error(status) => return Err(status),
                SimpleEvaluation::Unsupported => return Err(CalcStatus::ErrorUnsupported),
            };
        let slot = self.allocate()?;
        self.scalar(slot, value)?;
        Ok(slot)
    }
}

#[no_mangle]
pub unsafe extern "C" fn calculator_matrix_expression_eval_cw_v1(
    engine: *const CalculatorEngine,
    expression: *const c_char,
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    error: *mut CalcErrorInfo,
) -> CalcStatus {
    eval_with_bank(
        engine,
        expression,
        core::ptr::null(),
        0,
        context,
        context_size,
        abi_version,
        error,
    )
}

#[no_mangle]
pub unsafe extern "C" fn calculator_matrix_expression_eval_cw_v2(
    engine: *const CalculatorEngine,
    expression: *const c_char,
    bank: *const c_void,
    bank_size: usize,
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    error: *mut CalcErrorInfo,
) -> CalcStatus {
    eval_with_bank(
        engine,
        expression,
        bank,
        bank_size,
        context,
        context_size,
        if abi_version == 2 { 1 } else { 0 },
        error,
    )
}

unsafe fn eval_with_bank(
    engine: *const CalculatorEngine,
    expression: *const c_char,
    bank: *const c_void,
    bank_size: usize,
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    error: *mut CalcErrorInfo,
) -> CalcStatus {
    let mut position = 0;
    let status = (|| {
        if !valid_context(context, context_size) {
            return Err(CalcStatus::ErrorArgument);
        }
        core::ptr::write_bytes(context as *mut u8, 0, core::mem::size_of::<Context>());
        let context = &mut *(context as *mut Context);
        // Invalidate any previous result even when this request is rejected.
        context.magic = MAGIC;
        context.complete = 0;
        if engine.is_null() || expression.is_null() || abi_version != 1 {
            return Err(CalcStatus::ErrorArgument);
        }
        crate::matrix_bank::validate_context(bank, bank_size)?;
        let mut length = 0;
        while length < 192 && *expression.add(length) != 0 {
            length += 1;
        }
        if length == 0 {
            return Err(CalcStatus::ErrorSyntax);
        }
        if length >= 192 {
            position = 191;
            return Err(CalcStatus::ErrorCapacity);
        }
        // Initialize in caller memory, without constructing a 9 KiB stack value.
        let source = core::slice::from_raw_parts(expression as *const u8, length);
        let mut parser = Parser {
            engine: &*engine,
            bank,
            bank_size,
            source,
            position: 0,
            depth: 0,
            used: 0,
            context,
        };
        let parsed = parser.expression();
        parser.skip();
        position = parser.position.min(length);
        let slot = parsed?;
        if parser.position != length || slot != 0 {
            return Err(CalcStatus::ErrorSyntax);
        }
        parser.context.complete = 1;
        Ok(())
    })()
    .err()
    .unwrap_or(CalcStatus::Ok);
    if !error.is_null() {
        (*error).status = status;
        (*error).position = position;
    }
    status
}

#[no_mangle]
pub unsafe extern "C" fn calculator_matrix_expression_result_v1(
    context: *const c_void,
    context_size: usize,
    matrix: *mut *const CalcDecimalMatrix,
    scalar: *mut Decimal,
    kind: *mut u8,
) -> CalcStatus {
    if !valid_context(context, context_size)
        || matrix.is_null()
        || scalar.is_null()
        || kind.is_null()
    {
        return CalcStatus::ErrorArgument;
    }
    let context = &*(context as *const Context);
    if context.magic != MAGIC || context.complete != 1 {
        return CalcStatus::ErrorArgument;
    }
    let value = &context.values[0];
    if value.rows == 0 {
        *matrix = core::ptr::null();
        *scalar = value.value[0];
        *kind = 0;
    } else {
        *matrix = value;
        *scalar = Decimal::ZERO;
        *kind = 1;
    }
    CalcStatus::Ok
}

#[cfg(test)]
mod tests {
    use super::*;

    fn environment() -> CalculatorEngine {
        let mut engine: CalculatorEngine = unsafe { core::mem::zeroed() };
        unsafe {
            crate::api::calculator_engine_init(&mut engine);
            assert_eq!(
                crate::linalg::matrix_set(
                    &mut engine.matrix[0],
                    2,
                    2,
                    [1.0, 2.0, 3.0, 4.0].as_ptr()
                ),
                CalcStatus::Ok
            );
            assert_eq!(
                crate::linalg::matrix_set(
                    &mut engine.matrix[1],
                    2,
                    2,
                    [2.0, 0.0, 0.0, 2.0].as_ptr()
                ),
                CalcStatus::Ok
            );
        }
        engine
    }

    fn context() -> std::vec::Vec<u32> {
        std::vec![0; core::mem::size_of::<Context>().div_ceil(4)]
    }

    unsafe fn evaluate(
        engine: &CalculatorEngine,
        expression: &str,
        work: &mut [u32],
    ) -> CalcStatus {
        let mut input = std::vec::Vec::from(expression.as_bytes());
        input.push(0);
        calculator_matrix_expression_eval_cw_v1(
            engine,
            input.as_ptr().cast(),
            work.as_mut_ptr().cast(),
            work.len() * 4,
            1,
            core::ptr::null_mut(),
        )
    }

    #[test]
    fn combined_matrix_expressions_obey_precedence_parentheses_and_unary_signs() {
        let engine = environment();
        let mut work = context();
        for (expression, expected) in [
            ("(MatA+Id(2))*Inv(MatB)", [1.0, 1.0, 1.5, 2.5]),
            ("MatA*2+MatA*3", [5.0, 10.0, 15.0, 20.0]),
            ("-MatA^2", [-7.0, -10.0, -15.0, -22.0]),
            ("2*Trn(MatA)+MatA", [3.0, 8.0, 7.0, 12.0]),
            ("MatA*(1/3+2/3)", [1.0, 2.0, 3.0, 4.0]),
            ("MatA^-1", [-2.0, 1.0, 1.5, -0.5]),
            ("MatA^(1+1)", [7.0, 10.0, 15.0, 22.0]),
            ("2MatA", [2.0, 4.0, 6.0, 8.0]),
            ("MatA*(sin(30)+0.5)", [1.0, 2.0, 3.0, 4.0]),
        ] {
            unsafe {
                assert_eq!(
                    evaluate(&engine, expression, &mut work),
                    CalcStatus::Ok,
                    "{expression}"
                );
                let mut view = core::ptr::null();
                let mut scalar = Decimal::ZERO;
                let mut kind = 99;
                assert_eq!(
                    calculator_matrix_expression_result_v1(
                        work.as_ptr().cast(),
                        work.len() * 4,
                        &mut view,
                        &mut scalar,
                        &mut kind
                    ),
                    CalcStatus::Ok
                );
                assert_eq!(kind, 1);
                for row in 0..2 {
                    for column in 0..2 {
                        assert!(
                            ((*view).value[row * 4 + column].to_f64() - expected[row * 2 + column])
                                .abs()
                                < 1e-14,
                            "{expression} cell {row},{column}"
                        );
                    }
                }
            }
        }
    }

    #[test]
    fn scalar_projection_and_parameters_do_not_change_engine_state() {
        let mut engine = environment();
        crate::decimal::sync_engine_answer_decimal(&mut engine, Decimal::from_i64(42));
        let original = unsafe {
            core::slice::from_raw_parts(
                &engine as *const _ as *const u8,
                core::mem::size_of::<CalculatorEngine>(),
            )
            .to_vec()
        };
        let mut work = context();
        unsafe {
            assert_eq!(
                evaluate(&engine, "Det(MatA)+Det(MatB)*2", &mut work),
                CalcStatus::Ok
            );
            let mut view = core::ptr::null();
            let mut scalar = Decimal::ZERO;
            let mut kind = 99;
            assert_eq!(
                calculator_matrix_expression_result_v1(
                    work.as_ptr().cast(),
                    work.len() * 4,
                    &mut view,
                    &mut scalar,
                    &mut kind
                ),
                CalcStatus::Ok
            );
            assert_eq!(kind, 0);
            assert!(view.is_null());
            assert_eq!(scalar, Decimal::from_i64(6));
            assert_eq!(
                evaluate(&engine, "MatA*(Ans-40)", &mut work),
                CalcStatus::Ok
            );
            assert_eq!(
                original,
                core::slice::from_raw_parts(
                    &engine as *const _ as *const u8,
                    core::mem::size_of::<CalculatorEngine>()
                )
            );
        }
    }

    #[test]
    fn scalar_powers_factorial_and_percent_follow_input_mode_inside_matrices() {
        let mut engine = environment();
        let mut work = context();
        for (mode, expression, expected) in [
            (0, "MatA*(2^3^2)", 512),
            (1, "MatA*(2^3^2)", 64),
            (0, "MatA*(2^3!)", 64),
            (1, "MatA*(2^3!)", 40320),
            (0, "MatA*(300%)", 3),
            (1, "MatA*(300%)", 3),
        ] {
            engine.display_settings.output = mode;
            unsafe {
                assert_eq!(evaluate(&engine, expression, &mut work), CalcStatus::Ok);
                let mut view = core::ptr::null();
                let mut scalar = Decimal::ZERO;
                let mut kind = 99;
                assert_eq!(
                    calculator_matrix_expression_result_v1(
                        work.as_ptr().cast(),
                        work.len() * 4,
                        &mut view,
                        &mut scalar,
                        &mut kind
                    ),
                    CalcStatus::Ok
                );
                assert_eq!((*view).value[0], Decimal::from_i64(expected));
            }
        }
    }

    #[test]
    fn rejected_request_invalidates_previous_result_and_preserves_output_arguments() {
        let engine = environment();
        let mut work = context();
        unsafe {
            assert_eq!(evaluate(&engine, "MatA", &mut work), CalcStatus::Ok);
            for (expression, expected) in [
                ("MatA+1", CalcStatus::ErrorDimension),
                ("MatA/MatB", CalcStatus::ErrorDimension),
                ("MatA*(1/0)", CalcStatus::ErrorDivideByZero),
                ("MatA*", CalcStatus::ErrorSyntax),
                ("(MatA+MatB", CalcStatus::ErrorSyntax),
                ("MatE", CalcStatus::ErrorSyntax),
                ("MatA^1.5", CalcStatus::ErrorArgument),
                ("MatA*1e100", CalcStatus::ErrorOverflow),
                ("MatA*1e-100", CalcStatus::ErrorOverflow),
                ("MatA*1e-", CalcStatus::ErrorSyntax),
                ("MatA*1..2", CalcStatus::ErrorSyntax),
                ("MatA*((-1)^0.5)", CalcStatus::ErrorDomain),
            ] {
                assert_eq!(
                    evaluate(&engine, expression, &mut work),
                    expected,
                    "{expression}"
                );
                let mut view = &work as *const _ as *const CalcDecimalMatrix;
                let saved_view = view;
                let mut scalar = Decimal::from_i64(17);
                let mut kind = 99;
                assert_eq!(
                    calculator_matrix_expression_result_v1(
                        work.as_ptr().cast(),
                        work.len() * 4,
                        &mut view,
                        &mut scalar,
                        &mut kind
                    ),
                    CalcStatus::ErrorArgument
                );
                assert_eq!(view, saved_view);
                assert_eq!(scalar, Decimal::from_i64(17));
                assert_eq!(kind, 99);
            }
        }
    }

    #[test]
    fn context_budget_source_limit_depth_and_error_position_are_explicit() {
        let engine = environment();
        let mut work = context();
        let mut error = CalcErrorInfo {
            status: CalcStatus::Ok,
            position: 99,
        };
        unsafe {
            assert_eq!(
                calculator_matrix_expression_eval_cw_v1(
                    &engine,
                    c"MatA*".as_ptr(),
                    work.as_mut_ptr().cast(),
                    work.len() * 4,
                    1,
                    &mut error
                ),
                CalcStatus::ErrorSyntax
            );
            assert_eq!(error.position, 5);
            assert_eq!(
                calculator_matrix_expression_eval_cw_v1(
                    &engine,
                    c"MatA".as_ptr(),
                    work.as_mut_ptr().cast(),
                    core::mem::size_of::<Context>() - 1,
                    1,
                    &mut error
                ),
                CalcStatus::ErrorArgument
            );
            assert_eq!(
                calculator_matrix_expression_eval_cw_v1(
                    &engine,
                    c"MatA".as_ptr(),
                    work.as_mut_ptr().cast(),
                    work.len() * 4,
                    2,
                    &mut error
                ),
                CalcStatus::ErrorArgument
            );
            let deep = std::format!("{}MatA{}", "(".repeat(SLOTS), ")".repeat(SLOTS));
            assert_eq!(
                evaluate(&engine, &deep, &mut work),
                CalcStatus::ErrorCapacity
            );
            assert_eq!(
                evaluate(&engine, &"1".repeat(192), &mut work),
                CalcStatus::ErrorCapacity
            );
        }
        assert!(core::mem::size_of::<Context>() <= 10 * 1024);
    }
}
