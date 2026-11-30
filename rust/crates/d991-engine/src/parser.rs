//! 表达式解析器(calculator_engine.c 的递归下降求值直译)。
//!
//! 与 C 一致地直接在 NUL 结尾的 C 字符串上移动原始指针,错误位置按字节
//! 偏移记录,供 UI 在出错字符处标错。
#![allow(dead_code)]

use crate::algebra::{combination, factorial_value, permutation, random};
use crate::cmath::*;
use crate::types::*;

use core::ffi::c_char;

/// Let the expression read its own coordinate updates and random draws.
/// Commit those side effects only once the entire CW expression succeeds.
pub(crate) struct EvaluationSideEffects {
    engine: *mut CalculatorEngine,
    binary: [f64; 2],
    decimal: [crate::decimal::Decimal; 2],
    mask: u16,
    random_state: u32,
    restore: bool,
}

impl EvaluationSideEffects {
    pub(crate) unsafe fn new(engine: *mut CalculatorEngine) -> Self {
        Self { engine, binary: [(*engine).extra_variable[0], (*engine).extra_variable[1]],
            decimal: [(*engine).decimal_extra_variable[0], (*engine).decimal_extra_variable[1]],
            mask: (*engine).decimal_valid_mask, random_state: (*engine).random_state,
            restore: true }
    }
    pub(crate) fn commit(&mut self) { self.restore = false; }
}

impl Drop for EvaluationSideEffects {
    fn drop(&mut self) {
        if !self.restore { return; }
        unsafe {
            (&mut (*self.engine).extra_variable)[..2].copy_from_slice(&self.binary);
            (&mut (*self.engine).decimal_extra_variable)[..2].copy_from_slice(&self.decimal);
            let mask = crate::decimal::DECIMAL_EXTRA_VALID_BASE |
                (crate::decimal::DECIMAL_EXTRA_VALID_BASE << 1);
            (*self.engine).decimal_valid_mask = ((*self.engine).decimal_valid_mask & !mask) |
                (self.mask & mask);
            (*self.engine).random_state = self.random_state;
        }
    }
}

/// A diagnostic pass re-evaluates an expression only to recover its error
/// position; its result must not be committed. Cloning the whole engine for
/// that is what the code used to do, and the clone alone is 7,976 bytes: on
/// the 8 KiB Legacy task stack the evaluator died before its first statement
/// and `vApplicationStackOverflowHook` halted the board (2026-11 real-hardware
/// hang). The evaluator commits exactly the result fields below, so stage
/// those and roll them back instead of copying the engine.
pub(crate) struct ResultTransaction {
    engine: *mut CalculatorEngine,
    ans: f64,
    complex_ans: CalcComplex,
    decimal_ans: crate::decimal::Decimal,
    decimal_valid_mask: u16,
    decimal_reserved: u16,
}

impl ResultTransaction {
    pub(crate) unsafe fn new(engine: *mut CalculatorEngine) -> Self {
        Self {
            engine,
            ans: (*engine).ans,
            complex_ans: (*engine).complex_ans,
            decimal_ans: (*engine).decimal_ans,
            decimal_valid_mask: (*engine).decimal_valid_mask,
            decimal_reserved: (*engine).decimal_reserved,
        }
    }
}

impl Drop for ResultTransaction {
    fn drop(&mut self) {
        unsafe {
            (*self.engine).ans = self.ans;
            (*self.engine).complex_ans = self.complex_ans;
            (*self.engine).decimal_ans = self.decimal_ans;
            (*self.engine).decimal_valid_mask = self.decimal_valid_mask;
            (*self.engine).decimal_reserved = self.decimal_reserved;
        }
    }
}

/// Counts diagnostic re-evaluations so the rollback test cannot go vacuous: if
/// the branch stops being reached, the test fails instead of passing silently.
#[cfg(test)]
pub(crate) static DIAGNOSTIC_EVALUATIONS: core::sync::atomic::AtomicUsize =
    core::sync::atomic::AtomicUsize::new(0);

#[inline]
pub fn is_space(c: u8) -> bool {
    matches!(c, b' ' | b'\t' | b'\n' | 0x0b | 0x0c | b'\r')
}

#[inline]
pub fn is_digit(c: u8) -> bool {
    c.is_ascii_digit()
}

#[inline]
pub fn is_alpha(c: u8) -> bool {
    c.is_ascii_alphabetic()
}

#[inline]
pub fn is_alnum(c: u8) -> bool {
    c.is_ascii_alphanumeric()
}

#[inline]
fn to_upper(c: u8) -> u8 {
    c.to_ascii_uppercase()
}

pub(crate) struct ExpressionParser<'a> {
    pub engine: &'a mut CalculatorEngine,
    pub cursor: *const c_char,
    pub error_cursor: *const c_char,
    pub has_x: bool,
    pub x: f64,
    pub variable_names: *const c_char,
    pub variable_values: *const f64,
    pub variable_count: u8,
    pub cw_range: bool,
    pub result_node: CalcComplex,
    pub has_result_node: bool,
    pub result_nodes: *const f64,
    pub result_node_decimals: *const crate::decimal::Decimal,
    pub result_node_count: u8,
    recursion_depth: u8,
    pub status: CalcStatus,
}

fn parser_fail(parser: &mut ExpressionParser, status: CalcStatus, position: *const c_char) {
    if parser.status == CalcStatus::Ok {
        parser.status = status;
    }
    if parser.error_cursor.is_null() {
        parser.error_cursor = position;
    }
}

fn parser_check_cw_result(
    parser: &mut ExpressionParser,
    value: CalcComplex,
    position: *const c_char,
) -> CalcComplex {
    let max_component = CW_MAX_COMPLEX_COMPONENT * (1.0 + 2.0 * DBL_EPSILON);
    let min_component = CW_MIN_NONZERO * (1.0 - 2.0 * DBL_EPSILON);
    if parser.cw_range
        && ((c_fabs(value.real) > max_component)
            || (c_fabs(value.imag) > max_component)
            || (value.real != 0.0 && c_fabs(value.real) < min_component)
            || (value.imag != 0.0 && c_fabs(value.imag) < min_component))
    {
        parser_fail(parser, CalcStatus::ErrorOverflow, position);
    }
    value
}

unsafe fn peek(parser: &ExpressionParser) -> u8 {
    *parser.cursor as u8
}

unsafe fn parser_skip_spaces(parser: &mut ExpressionParser) {
    while is_space(peek(parser)) {
        parser.cursor = parser.cursor.add(1);
    }
}

unsafe fn parser_consume(parser: &mut ExpressionParser, character: u8) -> bool {
    parser_skip_spaces(parser);
    if peek(parser) != character {
        return false;
    }
    parser.cursor = parser.cursor.add(1);
    true
}

fn identifier_equal(identifier: *const u8, length: usize, expected: &[u8]) -> bool {
    expected.len() == length
        && unsafe { core::slice::from_raw_parts(identifier, length) } == expected
}

fn extra_variable_index(name: u8) -> i32 {
    match name {
        b'X' | b'x' => 0,
        b'Y' | b'y' => 1,
        b'M' | b'Z' | b'z' => 2,
        _ => -1,
    }
}

/// 逐字节前缀比较:在 NUL 或首个不匹配字节处停止,不做越界读取。
unsafe fn bytes_at_equal(cursor: *const u8, expected: &[u8]) -> bool {
    for (index, &byte) in expected.iter().enumerate() {
        if *cursor.add(index) != byte {
            return false;
        }
    }
    true
}

fn integral_argument(value: f64) -> Option<f64> {
    let rounded = c_round(value);
    if c_fabs(value) > 9.0e15 || c_fabs(value - rounded) > CALC_EPSILON {
        return None;
    }
    Some(rounded)
}

fn gcd_value(left: f64, right: f64, status: &mut CalcStatus) -> f64 {
    let (Some(a), Some(b)) = (integral_argument(left), integral_argument(right)) else {
        *status = CalcStatus::ErrorDomain;
        return 0.0;
    };
    if a < 0.0 || b < 0.0 || (a == 0.0 && b == 0.0) {
        *status = CalcStatus::ErrorDomain;
        return 0.0;
    }
    let mut a = a;
    let mut b = b;
    while b != 0.0 {
        let remainder = c_fmod(a, b);
        a = b;
        b = remainder;
    }
    a
}

fn lcm_value(left: f64, right: f64, status: &mut CalcStatus) -> f64 {
    let divisor = gcd_value(left, right, status);
    if *status != CalcStatus::Ok {
        return 0.0;
    }
    if divisor == 0.0 {
        return 0.0;
    }
    if (left / divisor) * right > 9.0e15 {
        *status = CalcStatus::ErrorOverflow;
        return 0.0;
    }
    c_fabs((left / divisor) * right)
}

fn round_fixed_places(value: f64, precision: u8) -> f64 {
    if value == 0.0 || !finite_number(value) {
        return value;
    }
    let scale = c_pow(10.0, precision as f64);
    if !finite_number(scale) || scale == 0.0 {
        return value;
    }
    let scaled = value * scale;
    if !finite_number(scaled) {
        return value;
    }
    let rounded = c_round(scaled) / scale;
    if finite_number(rounded) {
        rounded
    } else {
        value
    }
}

fn round_significant_digits(value: f64, precision: u8) -> f64 {
    if value == 0.0 || !finite_number(value) || precision == 0 {
        return value;
    }
    let exponent = c_floor(c_log10(c_fabs(value))) as i32;
    let decimal_scale = c_pow(10.0, exponent as f64);
    let significant_scale = c_pow(10.0, (precision - 1) as f64);
    if !finite_number(decimal_scale)
        || decimal_scale == 0.0
        || !finite_number(significant_scale)
        || significant_scale == 0.0
    {
        return value;
    }
    let normalized = value / decimal_scale;
    let rounded = c_round(normalized * significant_scale) / significant_scale * decimal_scale;
    if finite_number(rounded) {
        rounded
    } else {
        value
    }
}

fn round_to_display(value: f64, number_format: u8) -> f64 {
    match number_format {
        1..=9 => round_fixed_places(value, number_format),
        10..=18 => round_significant_digits(value, number_format - 9),
        19 => round_fixed_places(value, 0),
        20 => round_significant_digits(value, 10),
        _ => round_significant_digits(value, 10), // Norm 1/2 and invalid legacy values.
    }
}

unsafe fn parser_function(
    parser: &mut ExpressionParser,
    name: *const u8,
    name_length: usize,
    mut first: CalcComplex,
) -> CalcComplex {
    if parser.status != CalcStatus::Ok { return first; }
    let mut second = CalcComplex::new(0.0, 0.0);
    let mut third = CalcComplex::new(0.0, 0.0);
    let mut has_second = false;
    let mut has_third = false;
    if parser_consume(parser, b',') {
        second = parser_expression(parser);
        if parser.status != CalcStatus::Ok { return first; }
        has_second = true;
        if parser_consume(parser, b',') {
            third = parser_expression(parser);
            if parser.status != CalcStatus::Ok { return first; }
            has_third = true;
        }
    }
    if !parser_consume(parser, b')') {
        parser_fail(parser, CalcStatus::ErrorSyntax, parser.cursor);
        return CalcComplex::new(0.0, 0.0);
    }
    let status = &mut parser.status;
    if identifier_equal(name, name_length, b"const") {
        if has_second || c_fabs(first.imag) > CALC_EPSILON {
            *status = CalcStatus::ErrorArgument;
            return CalcComplex::new(0.0, 0.0);
        }
        return match crate::catalog::constant(first.real) {
            Ok(value) => CalcComplex::new(value, 0.0),
            Err(error) => {
                *status = error;
                CalcComplex::new(0.0, 0.0)
            }
        };
    }
    if identifier_equal(name, name_length, b"conv") {
        if !has_second
            || has_third
            || c_fabs(first.imag) > CALC_EPSILON
            || c_fabs(second.imag) > CALC_EPSILON
        {
            *status = CalcStatus::ErrorArgument;
            return CalcComplex::new(0.0, 0.0);
        }
        return match crate::catalog::convert(first.real, second.real) {
            Ok(value) => CalcComplex::new(value, 0.0),
            Err(error) => {
                *status = error;
                CalcComplex::new(0.0, 0.0)
            }
        };
    }
    if identifier_equal(name, name_length, b"GCD") {
        if !has_second {
            *status = CalcStatus::ErrorSyntax;
            return CalcComplex::new(0.0, 0.0);
        }
        if c_fabs(first.imag) > CALC_EPSILON || c_fabs(second.imag) > CALC_EPSILON {
            *status = CalcStatus::ErrorDomain;
            return CalcComplex::new(0.0, 0.0);
        }
        return CalcComplex::new(gcd_value(first.real, second.real, status), 0.0);
    }
    if identifier_equal(name, name_length, b"LCM") {
        if !has_second {
            *status = CalcStatus::ErrorSyntax;
            return CalcComplex::new(0.0, 0.0);
        }
        if c_fabs(first.imag) > CALC_EPSILON || c_fabs(second.imag) > CALC_EPSILON {
            *status = CalcStatus::ErrorDomain;
            return CalcComplex::new(0.0, 0.0);
        }
        return CalcComplex::new(lcm_value(first.real, second.real, status), 0.0);
    }
    if identifier_equal(name, name_length, b"Int") {
        if c_fabs(first.imag) > CALC_EPSILON {
            *status = CalcStatus::ErrorDomain;
            return CalcComplex::new(0.0, 0.0);
        }
        return CalcComplex::new(c_trunc(first.real), 0.0);
    }
    if identifier_equal(name, name_length, b"Intg") {
        if c_fabs(first.imag) > CALC_EPSILON {
            *status = CalcStatus::ErrorDomain;
            return CalcComplex::new(0.0, 0.0);
        }
        return CalcComplex::new(c_floor(first.real), 0.0);
    }
    if identifier_equal(name, name_length, b"Frac") {
        if c_fabs(first.imag) > CALC_EPSILON {
            *status = CalcStatus::ErrorDomain;
            return CalcComplex::new(0.0, 0.0);
        }
        return CalcComplex::new(first.real - c_trunc(first.real), 0.0);
    }
    if identifier_equal(name, name_length, b"fact") {
        if c_fabs(first.imag) > CALC_EPSILON {
            *status = CalcStatus::ErrorDomain;
            return CalcComplex::new(0.0, 0.0);
        }
        return CalcComplex::new(factorial_value(first.real, status), 0.0);
    }
    if identifier_equal(name, name_length, b"mix") {
        if !has_second || !has_third {
            *status = CalcStatus::ErrorSyntax;
            return CalcComplex::new(0.0, 0.0);
        }
        if c_fabs(first.imag) > CALC_EPSILON
            || c_fabs(second.imag) > CALC_EPSILON
            || c_fabs(third.imag) > CALC_EPSILON
            || third.real == 0.0
        {
            *status = CalcStatus::ErrorDomain;
            return CalcComplex::new(0.0, 0.0);
        }
        if second.real < 0.0 || third.real < 0.0 {
            *status = CalcStatus::ErrorDomain;
            return CalcComplex::new(0.0, 0.0);
        }
        return CalcComplex::new(
            first.real
                + if first.real < 0.0 {
                    -second.real / third.real
                } else {
                    second.real / third.real
                },
            0.0,
        );
    }
    if identifier_equal(name, name_length, b"dms") {
        if c_fabs(first.imag) > CALC_EPSILON
            || (has_second
                && (c_fabs(second.imag) > CALC_EPSILON || second.real < 0.0 || second.real >= 60.0))
            || (has_third && c_fabs(third.imag) > CALC_EPSILON)
            || (has_third && (third.real < 0.0 || third.real >= 60.0))
        {
            *status = CalcStatus::ErrorDomain;
            return CalcComplex::new(0.0, 0.0);
        }
        let fraction = second.real / 60.0 + third.real / 3600.0;
        return CalcComplex::new(
            first.real
                + if first.real < 0.0 {
                    -fraction
                } else {
                    fraction
                },
            0.0,
        );
    }
    let angle = parser.engine.angle;
    if identifier_equal(name, name_length, b"sin") {
        return complex_sin_value(CalcComplex::new(
            angle_to_radians(first.real, angle),
            angle_to_radians(first.imag, angle),
        ));
    }
    if identifier_equal(name, name_length, b"cos") {
        return complex_cos_value(CalcComplex::new(
            angle_to_radians(first.real, angle),
            angle_to_radians(first.imag, angle),
        ));
    }
    if identifier_equal(name, name_length, b"tan") {
        return complex_tan_value(
            CalcComplex::new(
                angle_to_radians(first.real, angle),
                angle_to_radians(first.imag, angle),
            ),
            status,
        );
    }
    if identifier_equal(name, name_length, b"sinh") {
        return complex_sinh_value(first);
    }
    if identifier_equal(name, name_length, b"cosh") {
        return complex_cosh_value(first);
    }
    if identifier_equal(name, name_length, b"tanh") {
        return complex_tanh_value(first, status);
    }
    if identifier_equal(name, name_length, b"sqrt") {
        return complex_sqrt_value(first);
    }
    if identifier_equal(name, name_length, b"cbrt") {
        if c_fabs(first.imag) < CALC_EPSILON {
            return CalcComplex::new(c_cbrt(first.real), 0.0);
        }
        return complex_pow_value(first, CalcComplex::new(1.0 / 3.0, 0.0), status);
    }
    if identifier_equal(name, name_length, b"ln") {
        return complex_log_value(first, status);
    }
    if identifier_equal(name, name_length, b"log") {
        if has_second {
            if first.real <= 0.0 || first.real == 1.0 || first.imag != 0.0 {
                *status = CalcStatus::ErrorDomain;
                return CalcComplex::new(0.0, 0.0);
            }
            return complex_div(
                complex_log_value(second, status),
                CalcComplex::new(c_log(first.real), 0.0),
                status,
            );
        }
        return complex_div(
            complex_log_value(first, status),
            CalcComplex::new(c_log(10.0), 0.0),
            status,
        );
    }
    if identifier_equal(name, name_length, b"logbase") && has_second {
        if first.real <= 0.0 || first.real == 1.0 || c_fabs(first.imag) > CALC_EPSILON {
            *status = CalcStatus::ErrorDomain;
            return CalcComplex::new(0.0, 0.0);
        }
        return complex_div(
            complex_log_value(second, status),
            CalcComplex::new(c_log(first.real), 0.0),
            status,
        );
    }
    if identifier_equal(name, name_length, b"mod") && has_second {
        if second.real == 0.0 {
            *status = CalcStatus::ErrorDivideByZero;
            return CalcComplex::new(0.0, 0.0);
        }
        if c_fabs(first.imag) > CALC_EPSILON || c_fabs(second.imag) > CALC_EPSILON {
            *status = CalcStatus::ErrorDomain;
            return CalcComplex::new(0.0, 0.0);
        }
        return CalcComplex::new(c_fmod(first.real, second.real), 0.0);
    }
    if identifier_equal(name, name_length, b"exp") {
        return complex_exp_value(first);
    }
    if identifier_equal(name, name_length, b"Abs") {
        return CalcComplex::new(complex_abs_value(first), 0.0);
    }
    if identifier_equal(name, name_length, b"arg") {
        return CalcComplex::new(
            radians_to_angle(complex_argument_radians(first), angle),
            0.0,
        );
    }
    if identifier_equal(name, name_length, b"conj") {
        return CalcComplex::new(first.real, -first.imag);
    }
    if identifier_equal(name, name_length, b"Re") {
        return CalcComplex::new(first.real, 0.0);
    }
    if identifier_equal(name, name_length, b"Im") {
        return CalcComplex::new(first.imag, 0.0);
    }
    if identifier_equal(name, name_length, b"root") && has_second {
        if c_fabs(first.imag) < CALC_EPSILON
            && c_fabs(second.imag) < CALC_EPSILON
            && second.real < 0.0
            && c_floor(first.real) == first.real
            && c_fmod(c_fabs(first.real), 2.0) == 1.0
        {
            return CalcComplex::new(-c_pow(-second.real, 1.0 / first.real), 0.0);
        }
        return complex_pow_value(
            second,
            complex_div(CalcComplex::new(1.0, 0.0), first, status),
            status,
        );
    }
    if identifier_equal(name, name_length, b"Pol") && has_second {
        if c_fabs(first.imag) > CALC_EPSILON || c_fabs(second.imag) > CALC_EPSILON {
            *status = CalcStatus::ErrorDomain;
            return CalcComplex::new(0.0, 0.0);
        }
        let radius = c_hypot(first.real, second.real);
        let theta = radians_to_angle(c_atan2(second.real, first.real), angle);
        parser_check_cw_result(parser, CalcComplex::new(radius, theta), parser.cursor);
        if parser.status != CalcStatus::Ok { return CalcComplex::new(0.0, 0.0); }
        parser.engine.extra_variable[0] = radius;
        parser.engine.extra_variable[1] = theta;
        crate::decimal::sync_engine_variable(parser.engine, b'X', radius);
        crate::decimal::sync_engine_variable(parser.engine, b'Y', theta);
        return CalcComplex::new(radius, 0.0);
    }
    if identifier_equal(name, name_length, b"Rec") && has_second {
        if c_fabs(first.imag) > CALC_EPSILON || c_fabs(second.imag) > CALC_EPSILON {
            *status = CalcStatus::ErrorDomain;
            return CalcComplex::new(0.0, 0.0);
        }
        let radians = angle_to_radians(second.real, angle);
        let x = first.real * c_cos(radians);
        let y = first.real * c_sin(radians);
        parser_check_cw_result(parser, CalcComplex::new(x, y), parser.cursor);
        if parser.status != CalcStatus::Ok { return CalcComplex::new(0.0, 0.0); }
        parser.engine.extra_variable[0] = x;
        parser.engine.extra_variable[1] = y;
        crate::decimal::sync_engine_variable(parser.engine, b'X', x);
        crate::decimal::sync_engine_variable(parser.engine, b'Y', y);
        return CalcComplex::new(x, 0.0);
    }
    if identifier_equal(name, name_length, b"RanInt") && has_second {
        if first.imag != 0.0
            || second.imag != 0.0
            || first.real != c_floor(first.real)
            || second.real != c_floor(second.real)
            || first.real > second.real
            || first.real <= -1e10
            || second.real >= 1e10
        {
            *status = CalcStatus::ErrorArgument;
            return CalcComplex::new(0.0, 0.0);
        }
        let range = (second.real as i64 - first.real as i64 + 1) as u64;
        let threshold = range.wrapping_neg() % range;
        for _ in 0..32 {
            random(parser.engine);
            let high = parser.engine.random_state as u64;
            random(parser.engine);
            let sample = high << 32 | parser.engine.random_state as u64;
            if sample >= threshold {
                return CalcComplex::new((first.real as i64 + (sample % range) as i64) as f64, 0.0);
            }
        }
        *status = CalcStatus::ErrorNotConverged;
        return CalcComplex::new(0.0, 0.0);
    }
    if identifier_equal(name, name_length, b"Rnd") {
        if has_third
            || (has_second
                && (second.imag != 0.0
                    || second.real != c_floor(second.real)
                    || second.real < -10.0
                    || second.real > 9.0))
        {
            *status = CalcStatus::ErrorArgument;
            return CalcComplex::new(0.0, 0.0);
        }
        let number_format = parser.engine.display_settings.number_format;
        let round = |value: f64| -> f64 {
            if !has_second {
                round_to_display(value, number_format)
            } else if second.real < 0.0 {
                round_significant_digits(value, (-second.real) as u8)
            } else {
                round_fixed_places(value, second.real as u8)
            }
        };
        return CalcComplex::new(round(first.real), round(first.imag));
    }
    if identifier_equal(name, name_length, b"deg")
        || identifier_equal(name, name_length, b"rad")
        || identifier_equal(name, name_length, b"grad")
    {
        if c_fabs(first.imag) > CALC_EPSILON {
            *status = CalcStatus::ErrorDomain;
            return CalcComplex::new(0.0, 0.0);
        }
        let source = if identifier_equal(name, name_length, b"deg") {
            CalcAngle::Deg
        } else if identifier_equal(name, name_length, b"rad") {
            CalcAngle::Rad
        } else {
            CalcAngle::Gra
        };
        return CalcComplex::new(
            radians_to_angle(angle_to_radians(first.real, source), angle),
            0.0,
        );
    }
    if identifier_equal(name, name_length, b"asin")
        || identifier_equal(name, name_length, b"acos")
        || identifier_equal(name, name_length, b"atan")
    {
        if c_fabs(first.imag) > CALC_EPSILON {
            *status = CalcStatus::ErrorDomain;
            return CalcComplex::new(0.0, 0.0);
        }
        first.real = if identifier_equal(name, name_length, b"asin") {
            c_asin(first.real)
        } else if identifier_equal(name, name_length, b"acos") {
            c_acos(first.real)
        } else {
            c_atan(first.real)
        };
        if !finite_number(first.real) {
            *status = CalcStatus::ErrorDomain;
            return CalcComplex::new(0.0, 0.0);
        }
        return CalcComplex::new(radians_to_angle(first.real, angle), 0.0);
    }
    if identifier_equal(name, name_length, b"asinh")
        || identifier_equal(name, name_length, b"acosh")
        || identifier_equal(name, name_length, b"atanh")
    {
        if c_fabs(first.imag) > CALC_EPSILON {
            *status = CalcStatus::ErrorDomain;
            return CalcComplex::new(0.0, 0.0);
        }
        first.real = if identifier_equal(name, name_length, b"asinh") {
            c_asinh(first.real)
        } else if identifier_equal(name, name_length, b"acosh") {
            c_acosh(first.real)
        } else {
            c_atanh(first.real)
        };
        if !finite_number(first.real) {
            *status = CalcStatus::ErrorDomain;
        }
        return CalcComplex::new(first.real, 0.0);
    }
    *status = CalcStatus::ErrorSyntax;
    CalcComplex::new(0.0, 0.0)
}

unsafe fn parser_primary(parser: &mut ExpressionParser) -> CalcComplex {
    parser_skip_spaces(parser);
    if parser.result_node_count != 0 && peek(parser) == 0x1d {
        let position = parser.cursor;
        let encoded_index = *parser.cursor.add(1) as u8;
        if encoded_index == 0 || encoded_index > parser.result_node_count {
            parser_fail(parser, CalcStatus::ErrorSyntax, position);
            return CalcComplex::new(0.0, 0.0);
        }
        parser.cursor = parser.cursor.add(2);
        let index = encoded_index - 1;
        let value = if !parser.result_node_decimals.is_null() {
            (*parser.result_node_decimals.add(index as usize)).to_f64()
        } else {
            *parser.result_nodes.add(index as usize)
        };
        return parser_check_cw_result(parser, CalcComplex::new(value, 0.0), position);
    }
    if parser.has_result_node && peek(parser) == 0x1d {
        let position = parser.cursor;
        parser.cursor = parser.cursor.add(1);
        return parser_check_cw_result(parser, parser.result_node, position);
    }
    if bytes_at_equal(parser.cursor as *const u8, b"d/dx(") {
        parser.cursor = parser.cursor.add(5);
        return parser_calculus(parser, 1);
    }
    if parser_consume(parser, b'(') {
        let value = parser_expression(parser);
        if !parser_consume(parser, b')') {
            parser_fail(parser, CalcStatus::ErrorSyntax, parser.cursor);
        }
        return value;
    }
    if is_digit(peek(parser)) || peek(parser) == b'.' {
        let mut p = parser.cursor;
        let mut fraction = 0.1;
        let mut number = 0.0;
        while is_digit(*p as u8) {
            number = number * 10.0 + (*p as u8 - b'0') as f64;
            p = p.add(1);
        }
        if *p as u8 == b'.' {
            p = p.add(1);
            while is_digit(*p as u8) {
                number += (*p as u8 - b'0') as f64 * fraction;
                fraction *= 0.1;
                p = p.add(1);
            }
        }
        let exponent_marker = *p as u8 == b'e' || *p as u8 == b'E';
        let exponent_valid = if exponent_marker {
            let mut exponent_digits = p.add(1);
            if *exponent_digits as u8 == b'+' || *exponent_digits as u8 == b'-' {
                exponent_digits = exponent_digits.add(1);
            }
            is_digit(*exponent_digits as u8)
        } else {
            false
        };
        if exponent_valid {
            let mut exponent: i32 = 0;
            let mut sign: i32 = 1;
            p = p.add(1);
            if *p as u8 == b'+' || *p as u8 == b'-' {
                if *p as u8 == b'-' {
                    sign = -1;
                }
                p = p.add(1);
            }
            if !is_digit(*p as u8) {
                parser_fail(parser, CalcStatus::ErrorSyntax, p);
            }
            while is_digit(*p as u8) {
                exponent = exponent.saturating_mul(10)
                    .saturating_add((*p as u8 - b'0') as i32);
                p = p.add(1);
            }
            if number != 0.0 {
                number *= c_pow(10.0, (sign * exponent) as f64);
                if parser.cw_range && number == 0.0 {
                    parser_fail(parser, CalcStatus::ErrorOverflow, p);
                }
            }
        }
        parser.cursor = p;
        if parser.cw_range
            && number != 0.0
            && (c_fabs(number) > CW_MAX_COMPLEX_COMPONENT * (1.0 + 2.0 * DBL_EPSILON)
                || c_fabs(number) < CW_MIN_NONZERO)
        {
            parser_fail(parser, CalcStatus::ErrorOverflow, p);
        }
        return CalcComplex::new(number, 0.0);
    }
    if is_alpha(peek(parser)) || peek(parser) == b'#' {
        let start = parser.cursor;
        if peek(parser) == b'#' {
            parser.cursor = parser.cursor.add(1);
        } else {
            while is_alnum(peek(parser)) || peek(parser) == b'_' || peek(parser) == b'#' {
                parser.cursor = parser.cursor.add(1);
            }
        }
        let mut identifier_length = parser.cursor as usize - start as usize;
        let start_byte = *start as u8;
        if identifier_length > 1
            && start_byte >= b'A'
            && start_byte <= b'F'
            && !identifier_equal(start as *const u8, identifier_length, b"Ans")
            && !identifier_equal(start as *const u8, identifier_length, b"Abs")
            && !identifier_equal(start as *const u8, identifier_length, b"Frac")
        {
            parser.cursor = start.add(1);
            identifier_length = 1;
        }
        parser_skip_spaces(parser);
        if parser_consume(parser, b'(') {
            if identifier_equal(start as *const u8, identifier_length, b"int") {
                return parser_calculus(parser, 0);
            }
            if identifier_equal(start as *const u8, identifier_length, b"sum") {
                return parser_calculus(parser, 2);
            }
            if identifier_equal(start as *const u8, identifier_length, b"prod") {
                return parser_calculus(parser, 3);
            }
            let value = parser_expression(parser);
            return parser_function(parser, start as *const u8, identifier_length, value);
        }
        let identifier = start as *const u8;
        if identifier_equal(identifier, identifier_length, b"pi") {
            return CalcComplex::new(M_PI, 0.0);
        }
        if identifier_equal(identifier, identifier_length, b"e") {
            return CalcComplex::new(c_exp(1.0), 0.0);
        }
        if identifier_equal(identifier, identifier_length, b"i") {
            return CalcComplex::new(0.0, 1.0);
        }
        if identifier_equal(identifier, identifier_length, b"Ans") {
            return parser.engine.complex_ans;
        }
        if (identifier_equal(identifier, identifier_length, b"x")
            || identifier_equal(identifier, identifier_length, b"X"))
            && parser.has_x
        {
            return CalcComplex::new(parser.x, 0.0);
        }
        if identifier_length == 1 {
            for variable_index in 0..parser.variable_count {
                let name = *parser.variable_names.add(variable_index as usize) as u8;
                if start_byte == name || to_upper(start_byte) == to_upper(name) {
                    return CalcComplex::new(
                        *parser.variable_values.add(variable_index as usize),
                        0.0,
                    );
                }
            }
            let extra = extra_variable_index(start_byte);
            if extra >= 0 {
                return CalcComplex::new(parser.engine.extra_variable[extra as usize], 0.0);
            }
            if start_byte >= b'A' && start_byte <= b'F' {
                return CalcComplex::new(parser.engine.variable[(start_byte - b'A') as usize], 0.0);
            }
        }
        if identifier_equal(identifier, identifier_length, b"Ran")
            || identifier_equal(identifier, identifier_length, b"Ran#")
        {
            return CalcComplex::new(random(parser.engine), 0.0);
        }
    }
    parser_fail(parser, CalcStatus::ErrorSyntax, parser.cursor);
    CalcComplex::new(0.0, 0.0)
}

unsafe fn parser_engineering_scale(parser: &mut ExpressionParser) -> Option<f64> {
    parser_skip_spaces(parser);
    let symbol = peek(parser);
    let next = if symbol == 0u8 {
        0u8
    } else {
        *parser.cursor.add(1) as u8
    };
    let (scale, bytes) = match symbol {
        b'm' if !is_alpha(next) => (1.0e-3, 1usize),
        b'n' if !is_alpha(next) => (1.0e-9, 1usize),
        b'p' if !is_alpha(next) => (1.0e-12, 1usize),
        b'f' if !is_alpha(next) => (1.0e-15, 1usize),
        b'k' if !is_alpha(next) => (1.0e3, 1usize),
        b'M' if !is_alpha(next) => (1.0e6, 1usize),
        b'G' if !is_alpha(next) => (1.0e9, 1usize),
        b'T' if !is_alpha(next) => (1.0e12, 1usize),
        b'P' if !is_alpha(next) => (1.0e15, 1usize),
        b'E' if next == 0x1du8 => (1.0e18, 2usize),
        b'E' if !is_alpha(next) => (1.0e18, 1usize),
        0xceu8 if next == 0xbcu8 => (1.0e-6, 2usize),
        0xc2u8 if next == 0xb5u8 => (1.0e-6, 2usize),
        _ => return None,
    };
    parser.cursor = parser.cursor.add(bytes);
    Some(scale)
}

unsafe fn parser_calculus(parser: &mut ExpressionParser, kind: u8) -> CalcComplex {
    let mut body = [0u8; 192];
    let start = parser.cursor;
    let mut depth = 0u32;
    let mut length = 0usize;
    while *parser.cursor != 0 {
        let c = peek(parser);
        if c == b',' && depth == 0 {
            break;
        }
        if c == b')' && depth == 0 {
            break;
        }
        if c == b'(' {
            depth += 1;
        }
        if c == b')' {
            depth -= 1;
        }
        if length + 1 >= body.len() {
            parser_fail(parser, CalcStatus::ErrorCapacity, start);
            return CalcComplex::new(0.0, 0.0);
        }
        body[length] = c;
        length += 1;
        parser.cursor = parser.cursor.add(1);
    }
    // CW calculus templates do not allow another calculus template inside f.
    if length == 0
        || depth != 0
        || !parser_consume(parser, b',')
        || body[..length]
            .windows(4)
            .any(|w| w == b"int(" || w == b"sum(")
        || body[..length]
            .windows(5)
            .any(|w| w == b"prod(" || w == b"d/dx(")
    {
        parser_fail(parser, CalcStatus::ErrorSyntax, start);
        return CalcComplex::new(0.0, 0.0);
    }
    let lower = parser_expression(parser);
    let upper = if kind != 1 {
        if !parser_consume(parser, b',') {
            parser_fail(parser, CalcStatus::ErrorSyntax, start);
            return CalcComplex::new(0.0, 0.0);
        }
        parser_expression(parser)
    } else {
        CalcComplex::new(0.0, 0.0)
    };
    let linear_input = matches!(parser.engine.display_settings.output & 0x03, 1 | 3);
    let tolerance = if linear_input && parser_consume(parser, b',') {
        parser_expression(parser)
    } else if kind == 0 {
        CalcComplex::new(1.0e-10, 0.0)
    } else if kind == 1 {
        CalcComplex::new(1.0e-16, 0.0)
    } else {
        CalcComplex::new(0.0, 0.0)
    };
    if !parser_consume(parser, b')') {
        parser_fail(parser, CalcStatus::ErrorSyntax, start);
    }
    if parser.status != CalcStatus::Ok {
        return CalcComplex::new(0.0, 0.0);
    }
    if lower.imag != 0.0 || upper.imag != 0.0 || tolerance.imag != 0.0 {
        parser_fail(parser, CalcStatus::ErrorDomain, start);
        return CalcComplex::new(0.0, 0.0);
    }
    /* A nested calculus operation is only a subexpression here. Its public
    engine API synchronizes Ans on success, so restore the caller's Ans
    until the enclosing expression has completed. */
    let previous_ans = (*parser.engine).ans;
    let previous_decimal_ans = (*parser.engine).decimal_ans;
    let previous_decimal_valid_mask = (*parser.engine).decimal_valid_mask;
    let mut value = 0.0;
    let status = if kind == 0 {
        crate::algebra::integrate_with_tolerance(
            parser.engine,
            body.as_ptr() as *const c_char,
            lower.real,
            upper.real,
            tolerance.real,
            &mut value,
        )
    } else if kind == 1 {
        crate::algebra::derivative_with_tolerance(
            parser.engine,
            body.as_ptr() as *const c_char,
            lower.real,
            tolerance.real,
            &mut value,
        )
    } else if lower.real != c_floor(lower.real)
        || upper.real != c_floor(upper.real)
        || upper.real < lower.real
        || upper.real - lower.real > 10000.0
        || c_fabs(lower.real) > 9.0e15
        || c_fabs(upper.real) > 9.0e15
    {
        CalcStatus::ErrorArgument
    } else {
        value = if kind == 3 { 1.0 } else { 0.0 };
        let mut status = CalcStatus::Ok;
        let mut x = lower.real;
        while x <= upper.real {
            let mut term = 0.0;
            status = eval_real(
                parser.engine,
                body.as_ptr() as *const c_char,
                true,
                x,
                &mut term,
            );
            if status != CalcStatus::Ok {
                break;
            }
            if kind == 3 {
                value *= term;
            } else {
                value += term;
            }
            if !finite_number(value) {
                status = CalcStatus::ErrorOverflow;
                break;
            }
            x += 1.0;
        }
        status
    };
    (*parser.engine).ans = previous_ans;
    (*parser.engine).decimal_ans = previous_decimal_ans;
    (*parser.engine).decimal_valid_mask = previous_decimal_valid_mask;
    if status != CalcStatus::Ok {
        parser_fail(parser, status, start);
    }
    CalcComplex::new(value, 0.0)
}

unsafe fn parser_postfix(parser: &mut ExpressionParser) -> CalcComplex {
    let mut value = parser_primary(parser);
    while parser.status == CalcStatus::Ok {
        if parser_consume(parser, b'!') {
            if c_fabs(value.imag) > CALC_EPSILON {
                parser.status = CalcStatus::ErrorDomain;
            }
            value = CalcComplex::new(factorial_value(value.real, &mut parser.status), 0.0);
        } else if parser_consume(parser, b'%') {
            value.real /= 100.0;
            value.imag /= 100.0;
        } else {
            let Some(scale) = parser_engineering_scale(parser) else {
                break;
            };
            value.real *= scale;
            value.imag *= scale;
        }
    }
    parser_check_cw_result(parser, value, parser.cursor)
}

unsafe fn parser_unary(parser: &mut ExpressionParser) -> CalcComplex {
    // Parenthesized expressions and right-associative powers re-enter
    // through this function. Bound the F407 call stack on the fallback path.
    if parser.recursion_depth == 12 {
        parser_fail(parser, CalcStatus::ErrorCapacity, parser.cursor);
        return CalcComplex::new(0.0, 0.0);
    }
    let negative = parser_unary_sign(parser);
    parser.recursion_depth += 1;
    let mut value = parser_power(parser);
    parser.recursion_depth -= 1;
    if negative {
        value.real = -value.real;
        value.imag = -value.imag;
    }
    value
}

unsafe fn parser_unary_sign(parser: &mut ExpressionParser) -> bool {
    let mut negative = false;
    loop {
        if parser_consume(parser, b'+') {
            continue;
        }
        if parser_consume(parser, b'-') {
            negative = !negative;
            continue;
        }
        break;
    }
    negative
}

unsafe fn parser_line_priority_atom(parser: &mut ExpressionParser) -> CalcComplex {
    let negative = parser_unary_sign(parser);
    let mut value = parser_primary(parser);
    if negative {
        value.real = -value.real;
        value.imag = -value.imag;
    }
    value
}

fn parser_power_value(parser: &mut ExpressionParser,
                      base: CalcComplex, exponent: CalcComplex) -> CalcComplex {
    if parser.status != CalcStatus::Ok { return base; }
    let integer = exponent.imag == 0.0 && finite_number(exponent.real) &&
        c_floor(exponent.real) == exponent.real && c_fabs(exponent.real) < 1e10;
    if parser.cw_range && base.imag != 0.0 && !integer {
        parser.status = CalcStatus::ErrorDomain;
        return CalcComplex::new(0.0, 0.0);
    }
    if !parser.cw_range || !integer {
        return complex_pow_value(base, exponent, &mut parser.status);
    }
    if base.real == 0.0 && base.imag == 0.0 && exponent.real <= 0.0 {
        parser.status = CalcStatus::ErrorDomain;
        return CalcComplex::new(0.0, 0.0);
    }
    let valid = |value: CalcComplex| {
        [value.real, value.imag].iter().all(|component| {
            finite_number(*component) && (*component == 0.0 ||
                (c_fabs(*component) >= CW_MIN_NONZERO * (1.0 - 2.0 * DBL_EPSILON) &&
                 c_fabs(*component) <= CW_MAX_COMPLEX_COMPONENT * (1.0 + 2.0 * DBL_EPSILON)))
        })
    };
    let mut factor = base;
    if exponent.real < 0.0 {
        factor = complex_div(CalcComplex::new(1.0, 0.0), base, &mut parser.status);
        if parser.status != CalcStatus::Ok { return factor; }
        if !valid(factor) { parser.status = CalcStatus::ErrorOverflow; return factor; }
    }
    let mut power = c_fabs(exponent.real) as u64;
    let mut value = CalcComplex::new(1.0, 0.0);
    while power != 0 {
        if power & 1 != 0 {
            value = complex_mul(value, factor);
            if !valid(value) { parser.status = CalcStatus::ErrorOverflow; return value; }
        }
        power >>= 1;
        if power != 0 {
            factor = complex_mul(factor, factor);
            if !valid(factor) { parser.status = CalcStatus::ErrorOverflow; return factor; }
        }
    }
    value
}

unsafe fn parser_power(parser: &mut ExpressionParser) -> CalcComplex {
    if matches!(parser.engine.display_settings.output & 0x03, 1 | 3) {
        let mut value = parser_line_priority_atom(parser);
        while parser.status == CalcStatus::Ok {
            parser_skip_spaces(parser);
            let operator_position = parser.cursor;
            let previous = parser.status;
            if parser_consume(parser, b'^') {
                let right = parser_line_priority_atom(parser);
                value = parser_power_value(parser, value, right);
            } else if parser_consume(parser, b'!') {
                if c_fabs(value.imag) > CALC_EPSILON {
                    parser.status = CalcStatus::ErrorDomain;
                }
                value = CalcComplex::new(factorial_value(value.real, &mut parser.status), 0.0);
            } else if parser_consume(parser, b'%') {
                value.real /= 100.0;
                value.imag /= 100.0;
            } else if let Some(scale) = parser_engineering_scale(parser) {
                value.real *= scale;
                value.imag *= scale;
            } else {
                break;
            }
            if previous == CalcStatus::Ok
                && parser.status != CalcStatus::Ok
                && parser.error_cursor.is_null()
            {
                parser.error_cursor = operator_position;
            }
        }
        return parser_check_cw_result(parser, value, parser.cursor);
    }
    let mut left = parser_postfix(parser);
    parser_skip_spaces(parser);
    let operator_position = parser.cursor;
    if parser_consume(parser, b'^') {
        let previous = parser.status;
        let right = parser_unary(parser);
        left = parser_power_value(parser, left, right);
        if previous == CalcStatus::Ok
            && parser.status != CalcStatus::Ok
            && parser.error_cursor.is_null()
        {
            parser.error_cursor = operator_position;
        }
    }
    parser_check_cw_result(parser, left, parser.cursor)
}

unsafe fn parser_starts_primary(parser: &ExpressionParser) -> bool {
    let mut p = parser.cursor;
    while is_space(*p as u8) {
        p = p.add(1);
    }
    let p_bytes = p as *const u8;
    if bytes_at_equal(p_bytes, b"nPr") || bytes_at_equal(p_bytes, b"nCr") {
        return false;
    }
    let c = *p as u8;
    if c == b'R' && !is_alpha(*p.add(1) as u8) {
        return false;
    }
    c == b'(' || c == b'.' || is_digit(c) || is_alpha(c) || c == b'#' ||
        (c == 0x1d && (parser.has_result_node || parser.result_node_count != 0))
}

unsafe fn parser_product(parser: &mut ExpressionParser) -> CalcComplex {
    let mut value = parser_unary(parser);
    while parser.status == CalcStatus::Ok {
        parser_skip_spaces(parser);
        let operator_position = parser.cursor;
        let previous = parser.status;
        if parser_consume(parser, b'*') {
            value = complex_mul(value, parser_unary(parser));
        } else if parser_consume(parser, b'/') {
            let right = parser_unary(parser);
            if parser.status == CalcStatus::Ok {
                value = complex_div(value, right, &mut parser.status);
            }
        } else if parser_word(parser, "∠".as_bytes()) {
            let angle = parser_unary(parser);
            if parser.status != CalcStatus::Ok {
                break;
            } else if value.imag != 0.0 || angle.imag != 0.0 {
                parser.status = CalcStatus::ErrorDomain;
            } else {
                value = crate::algebra::polar_to_rect(value.real, angle.real, parser.engine.angle);
            }
        } else if peek(parser) == b'R' && !is_alpha(*parser.cursor.add(1) as u8) {
            parser.cursor = parser.cursor.add(1);
            let right = parser_unary(parser);
            if parser.status != CalcStatus::Ok {
                break;
            } else if value.imag != 0.0 || right.imag != 0.0 {
                parser.status = CalcStatus::ErrorDomain;
            } else {
                match crate::catalog::divide_remainder(value.real, right.real) {
                    Ok((q, _, _)) => value = CalcComplex::new(q, 0.0),
                    Err(error) => parser.status = error,
                }
            }
        } else if parser_starts_primary(parser) {
            value = complex_mul(value, parser_unary(parser));
        } else {
            break;
        }
        if previous == CalcStatus::Ok
            && parser.status != CalcStatus::Ok
            && parser.error_cursor.is_null()
        {
            parser.error_cursor = operator_position;
        }
        value = parser_check_cw_result(parser, value, operator_position);
    }
    parser_check_cw_result(parser, value, parser.cursor)
}

unsafe fn parser_word(parser: &mut ExpressionParser, word: &[u8]) -> bool {
    parser_skip_spaces(parser);
    if !bytes_at_equal(parser.cursor as *const u8, word) {
        return false;
    }
    parser.cursor = parser.cursor.add(word.len());
    true
}

unsafe fn parser_combination(parser: &mut ExpressionParser) -> CalcComplex {
    let mut value = parser_product(parser);
    while parser.status == CalcStatus::Ok {
        let mut calculated = 0.0;
        let permutation_op;
        if parser_word(parser, b"nPr") {
            permutation_op = true;
        } else if parser_word(parser, b"nCr") {
            permutation_op = false;
        } else {
            break;
        }
        let right = parser_product(parser);
        if parser.status != CalcStatus::Ok { return value; }
        let integer_operand = |z: CalcComplex| {
            z.imag == 0.0 && (0.0..=u32::MAX as f64).contains(&z.real)
                && z.real == c_floor(z.real)
        };
        if !integer_operand(value) || !integer_operand(right) {
            parser.status = CalcStatus::ErrorDomain;
        } else if permutation_op {
            parser.status = permutation(
                value.real as u32,
                right.real as u32,
                &mut calculated,
            );
        } else {
            parser.status = combination(
                value.real as u32,
                right.real as u32,
                &mut calculated,
            );
        }
        value = CalcComplex::new(calculated, 0.0);
        value = parser_check_cw_result(parser, value, parser.cursor);
    }
    value
}

unsafe fn parser_expression(parser: &mut ExpressionParser) -> CalcComplex {
    let mut value = parser_combination(parser);
    while parser.status == CalcStatus::Ok {
        if parser_consume(parser, b'+') {
            value = complex_add(value, parser_combination(parser));
        } else if parser_consume(parser, b'-') {
            value = complex_sub(value, parser_combination(parser));
        } else {
            break;
        }
        value = parser_check_cw_result(parser, value, parser.cursor);
    }
    parser_check_cw_result(parser, value, parser.cursor)
}

// ---------------------------------------------------------------------------
// 求值入口
// ---------------------------------------------------------------------------

pub unsafe fn evaluate_complex_internal(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    has_x: bool,
    x: f64,
    result: *mut CalcComplex,
    error: *mut CalcErrorInfo,
) -> CalcStatus {
    evaluate_complex_with_policy(engine, expression, has_x, x, false, None,
                                 core::ptr::null(), core::ptr::null(), 0,
                                 result, error)
}

pub unsafe fn evaluate_complex_cw_internal(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    result: *mut CalcComplex,
    error: *mut CalcErrorInfo,
) -> CalcStatus {
    evaluate_complex_with_policy(engine, expression, false, 0.0, true, None,
                                 core::ptr::null(), core::ptr::null(), 0,
                                 result, error)
}

unsafe fn evaluate_complex_with_policy(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    has_x: bool,
    x: f64,
    cw_range: bool,
    result_node: Option<f64>,
    result_nodes: *const f64,
    result_node_decimals: *const crate::decimal::Decimal,
    result_node_count: u8,
    result: *mut CalcComplex,
    error: *mut CalcErrorInfo,
) -> CalcStatus {
    if !error.is_null() {
        (*error).status = CalcStatus::Ok;
        (*error).position = 0;
    }
    if engine.is_null() || expression.is_null() || result.is_null() || *expression == 0 {
        if !error.is_null() {
            (*error).status = CalcStatus::ErrorArgument;
        }
        return CalcStatus::ErrorArgument;
    }
    let mut parser = ExpressionParser {
        engine: &mut *engine,
        cursor: expression,
        error_cursor: core::ptr::null(),
        has_x,
        x,
        variable_names: core::ptr::null(),
        variable_values: core::ptr::null(),
        variable_count: 0,
        cw_range,
        result_node: CalcComplex::new(result_node.unwrap_or(0.0), 0.0),
        has_result_node: result_node.is_some(),
        result_nodes,
        result_node_decimals,
        result_node_count,
        recursion_depth: 0,
        status: CalcStatus::Ok,
    };
    *result = parser_expression(&mut parser);
    parser_skip_spaces(&mut parser);
    if parser.status == CalcStatus::Ok && *parser.cursor != 0 {
        parser.status = CalcStatus::ErrorSyntax;
    }
    if parser.status == CalcStatus::Ok
        && (!finite_number((*result).real) || !finite_number((*result).imag))
    {
        parser.status = CalcStatus::ErrorOverflow;
    }
    if !error.is_null() {
        (*error).status = parser.status;
        let cursor = if !parser.error_cursor.is_null() {
            parser.error_cursor
        } else {
            parser.cursor
        };
        (*error).position = cursor as usize - expression as usize;
    }
    parser.status
}

pub unsafe fn evaluate_with_variables(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    names: *const c_char,
    values: *const f64,
    count: u8,
    result: *mut f64,
) -> CalcStatus {
    evaluate_with_variables_policy(engine, expression, names, values, count, result, false)
}

pub unsafe fn evaluate_with_variables_cw(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    names: *const c_char,
    values: *const f64,
    count: u8,
    result: *mut f64,
) -> CalcStatus {
    evaluate_with_variables_policy(engine, expression, names, values, count, result, true)
}

unsafe fn evaluate_with_variables_policy(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    names: *const c_char,
    values: *const f64,
    count: u8,
    result: *mut f64,
    cw_range: bool,
) -> CalcStatus {
    if engine.is_null() || expression.is_null() || result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let mut coordinates = if cw_range {
        Some(EvaluationSideEffects::new(engine))
    } else { None };
    let mut parser = ExpressionParser {
        engine: &mut *engine,
        cursor: expression,
        error_cursor: core::ptr::null(),
        has_x: false,
        x: 0.0,
        variable_names: names,
        variable_values: values,
        variable_count: count,
        cw_range,
        result_node: CalcComplex::new(0.0, 0.0),
        has_result_node: false,
        result_nodes: core::ptr::null(),
        result_node_decimals: core::ptr::null(),
        result_node_count: 0,
        recursion_depth: 0,
        status: CalcStatus::Ok,
    };
    let parsed = parser_expression(&mut parser);
    parser_skip_spaces(&mut parser);
    if parser.status == CalcStatus::Ok && *parser.cursor != 0 {
        parser.status = CalcStatus::ErrorSyntax;
    }
    if parser.status == CalcStatus::Ok && c_fabs(parsed.imag) > CALC_ROOT_EPSILON {
        parser.status = CalcStatus::ErrorDomain;
    }
    if parser.status == CalcStatus::Ok {
        if let Some(transaction) = coordinates.as_mut() { transaction.commit(); }
        *result = parsed.real;
    }
    parser.status
}

/// `calculator_engine_eval_real_detailed` 的内部实现。
pub unsafe fn eval_real_detailed(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    has_x: bool,
    x: f64,
    result: *mut f64,
    error: *mut CalcErrorInfo,
) -> CalcStatus {
    eval_real_detailed_policy(engine, expression, has_x, x, result, error, false, None,
                              core::ptr::null(), core::ptr::null(), 0)
}

pub unsafe fn eval_real_cw_detailed(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    has_x: bool,
    x: f64,
    result: *mut f64,
    error: *mut CalcErrorInfo,
) -> CalcStatus {
    eval_real_detailed_policy(engine, expression, has_x, x, result, error, true, None,
                              core::ptr::null(), core::ptr::null(), 0)
}

pub unsafe fn eval_real_cw_result_node(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    node_start: u16,
    node_end: u16,
    node_value: f64,
    result: *mut f64,
    error: *mut CalcErrorInfo,
) -> CalcStatus {
    if expression.is_null() || !finite_number(node_value) {
        if !error.is_null() {
            (*error).status = CalcStatus::ErrorArgument;
            (*error).position = 0;
        }
        return CalcStatus::ErrorArgument;
    }
    let length = crate::format::c_strlen(expression);
    let start = node_start as usize;
    let end = node_end as usize;
    if length > 191 || start >= end || end > length {
        if !error.is_null() {
            (*error).status = CalcStatus::ErrorArgument;
            (*error).position = start.min(length);
        }
        return CalcStatus::ErrorArgument;
    }
    let mut substituted = [0 as c_char; 192];
    let source = core::slice::from_raw_parts(expression as *const u8, length);
    let prefix = &mut substituted[..start];
    for (target, source) in prefix.iter_mut().zip(source[..start].iter()) {
        *target = *source as c_char;
    }
    substituted[start] = 0x1d as c_char;
    let suffix_length = length - end;
    for offset in 0..suffix_length {
        substituted[start + 1 + offset] = source[end + offset] as c_char;
    }
    let substituted_length = length - (end - start) + 1;
    substituted[substituted_length] = 0;
    let status = eval_real_detailed_policy(engine, substituted.as_ptr(), false,
        0.0, result, error, true, Some(node_value), core::ptr::null(),
        core::ptr::null(), 0);
    if !error.is_null() && (*error).position >= start + 1 {
        (*error).position = (*error).position - 1 + (end - start);
    }
    status
}

pub unsafe fn eval_real_cw_result_nodes(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    starts: *const u16,
    ends: *const u16,
    values: *const f64,
    count: u8,
    result: *mut f64,
    error: *mut CalcErrorInfo,
) -> CalcStatus {
    eval_real_cw_result_nodes_inner(engine, expression, starts, ends,
        values, core::ptr::null(), count, result, error)
}

pub unsafe fn eval_real_cw_decimal_result_nodes(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    starts: *const u16,
    ends: *const u16,
    values: *const crate::decimal::Decimal,
    count: u8,
    result: *mut f64,
    error: *mut CalcErrorInfo,
) -> CalcStatus {
    eval_real_cw_result_nodes_inner(engine, expression, starts, ends,
        core::ptr::null(), values, count, result, error)
}

unsafe fn eval_real_cw_result_nodes_inner(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    starts: *const u16,
    ends: *const u16,
    values: *const f64,
    decimal_values: *const crate::decimal::Decimal,
    count: u8,
    result: *mut f64,
    error: *mut CalcErrorInfo,
) -> CalcStatus {
    if expression.is_null() || starts.is_null() || ends.is_null() ||
        (values.is_null() == decimal_values.is_null()) || count == 0 || count > 21 {
        if !error.is_null() {
            (*error).status = CalcStatus::ErrorArgument;
            (*error).position = 0;
        }
        return CalcStatus::ErrorArgument;
    }
    let length = crate::format::c_strlen(expression);
    if length > 191 {
        if !error.is_null() {
            (*error).status = CalcStatus::ErrorArgument;
            (*error).position = length;
        }
        return CalcStatus::ErrorArgument;
    }
    let source = core::slice::from_raw_parts(expression as *const u8, length);
    let mut projected_length = length;
    let mut validation_end = 0usize;
    for index in 0..count as usize {
        let start = *starts.add(index) as usize;
        let end = *ends.add(index) as usize;
        let valid_value = if !decimal_values.is_null() {
            let value = *decimal_values.add(index);
            value.is_valid() && value.is_within_cw_range()
        } else {
            finite_number(*values.add(index))
        };
        if start < validation_end || start >= end || end > length || !valid_value {
            if !error.is_null() {
                (*error).status = CalcStatus::ErrorArgument;
                (*error).position = start.min(length);
            }
            return CalcStatus::ErrorArgument;
        }
        let original_span = end - start;
        if original_span < 2 {
            projected_length += 2 - original_span;
        } else {
            projected_length -= original_span - 2;
        }
        if projected_length > 191 {
            if !error.is_null() {
                (*error).status = CalcStatus::ErrorCapacity;
                (*error).position = start;
            }
            return CalcStatus::ErrorCapacity;
        }
        validation_end = end;
    }
    let mut substituted = [0 as c_char; 192];
    let mut source_position = 0usize;
    let mut output_position = 0usize;
    let mut previous_end = 0usize;
    for index in 0..count as usize {
        let start = *starts.add(index) as usize;
        let end = *ends.add(index) as usize;
        if start < previous_end || start >= end || end > length {
            if !error.is_null() {
                (*error).status = CalcStatus::ErrorArgument;
                (*error).position = start.min(length);
            }
            return CalcStatus::ErrorArgument;
        }
        let prefix_length = start - source_position;
        core::ptr::copy_nonoverlapping(
            source.as_ptr().add(source_position),
            substituted.as_mut_ptr().add(output_position).cast::<u8>(),
            prefix_length);
        output_position += prefix_length;
        substituted[output_position] = 0x1d as c_char;
        substituted[output_position + 1] = (index + 1) as c_char;
        output_position += 2;
        source_position = end;
        previous_end = end;
    }
    let suffix_length = length - source_position;
    core::ptr::copy_nonoverlapping(
        source.as_ptr().add(source_position),
        substituted.as_mut_ptr().add(output_position).cast::<u8>(),
        suffix_length);
    output_position += suffix_length;
    substituted[output_position] = 0;

    let status = eval_real_detailed_policy(engine, substituted.as_ptr(), false,
        0.0, result, error, true, None, values, decimal_values, count);
    if !error.is_null() {
        let transformed_position = (*error).position;
        let mut adjusted = transformed_position;
        let mut removed = 0isize;
        let mut inside_node = false;
        for index in 0..count as usize {
            let start = *starts.add(index) as usize;
            let end = *ends.add(index) as usize;
            let marker_start = (start as isize - removed) as usize;
            if transformed_position >= marker_start + 2 {
                removed += (end - start) as isize - 2;
            } else if transformed_position >= marker_start {
                adjusted = start;
                inside_node = true;
                break;
            } else {
                break;
            }
        }
        if !inside_node { adjusted = (adjusted as isize + removed) as usize; }
        (*error).position = adjusted.min(length);
    }
    status
}

unsafe fn eval_real_detailed_policy(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    has_x: bool,
    x: f64,
    result: *mut f64,
    error: *mut CalcErrorInfo,
    cw_range: bool,
    result_node: Option<f64>,
    result_nodes: *const f64,
    result_node_decimals: *const crate::decimal::Decimal,
    result_node_count: u8,
) -> CalcStatus {
    let mut coordinates = if cw_range && !engine.is_null() {
        Some(EvaluationSideEffects::new(engine))
    } else { None };
    if result.is_null() {
        if !error.is_null() {
            (*error).status = CalcStatus::ErrorArgument;
            (*error).position = 0;
        }
        return CalcStatus::ErrorArgument;
    }
    if !engine.is_null() && !expression.is_null() && *expression != 0 {
        let length = crate::format::c_strlen(expression);
        if length <= 191 {
            let input = core::slice::from_raw_parts(expression as *const u8, length);
            let references_decimal_result = !result_node_decimals.is_null()
                && contains_decimal_result_reference(input, result_node_count);
            if cw_range && result_node.is_none()
                && crate::decimal::cw_literal_ranges_valid(input) == Some(false)
            {
                if !error.is_null() {
                    (*error).status = CalcStatus::ErrorOverflow;
                    (*error).position = 0;
                }
                return CalcStatus::ErrorOverflow;
            }
            let decimal_evaluation = if !result_node_decimals.is_null() {
                crate::decimal::evaluate_simple_cw_decimal_result_nodes(
                    input, &*engine, result_node_decimals, result_node_count)
            } else if result_node_count != 0 {
                crate::decimal::evaluate_simple_cw_result_nodes(
                    input, &*engine, result_nodes, result_node_count)
            } else if let Some(value) = result_node {
                match crate::decimal::Decimal::from_f64(value) {
                    Some(node) => crate::decimal::evaluate_simple_cw_result_node(
                        input, &*engine, node),
                    None => crate::decimal::SimpleEvaluation::Error(
                        CalcStatus::ErrorOverflow),
                }
            } else if cw_range {
                crate::decimal::evaluate_simple_cw(input, &*engine, has_x, x)
            } else {
                crate::decimal::evaluate_simple(input, &*engine, has_x, x)
            };
            if let Some(status) = decimal_result_fallback_status(
                input, result_node_count, references_decimal_result, decimal_evaluation)
            {
                if !error.is_null() {
                    (*error).status = status;
                    (*error).position = 0;
                }
                return status;
            }
            match decimal_evaluation {
                crate::decimal::SimpleEvaluation::Value(decimal) => {
                    if cw_range && !decimal.is_within_cw_range() {
                        if !error.is_null() {
                            (*error).status = CalcStatus::ErrorOverflow;
                            (*error).position = 0;
                        }
                        return CalcStatus::ErrorOverflow;
                    }
                    let binary = decimal.to_f64();
                    if !finite_number(binary) {
                        if !error.is_null() {
                            (*error).status = CalcStatus::ErrorOverflow;
                            (*error).position = 0;
                        }
                        return CalcStatus::ErrorOverflow;
                    }
                    *result = binary;
                    if !has_x {
                        (*engine).ans = binary;
                        (*engine).complex_ans = CalcComplex::new(binary, 0.0);
                        (*engine).decimal_ans = decimal;
                        (*engine).decimal_valid_mask |= crate::decimal::DECIMAL_ANS_VALID;
                    }
                    if !error.is_null() {
                        (*error).status = CalcStatus::Ok;
                        (*error).position = 0;
                    }
                    return CalcStatus::Ok;
                }
                crate::decimal::SimpleEvaluation::Error(status)
                    if status == CalcStatus::ErrorCapacity ||
                        (result_node.is_none() && result_node_count == 0 &&
                         (status == CalcStatus::ErrorOverflow || cw_range)) =>
                {
                    if !error.is_null() {
                        (*error).status = status;
                        (*error).position = 0;
                    }
                    return status;
                }
                crate::decimal::SimpleEvaluation::Error(status)
                    if references_decimal_result =>
                {
                    /* Preserve the legacy parser's source cursor for the
                       diagnostic only. The transaction keeps its binary64
                       result and side effects out of the committed engine
                       without cloning the engine onto the task stack. */
                    let error_position = {
                        let _transaction = ResultTransaction::new(engine);
                        #[cfg(test)]
                        DIAGNOSTIC_EVALUATIONS.fetch_add(
                            1, core::sync::atomic::Ordering::Relaxed);
                        let mut diagnostic_value = CalcComplex::new(0.0, 0.0);
                        let mut diagnostic_error = CalcErrorInfo {
                            status: CalcStatus::Ok,
                            position: 0,
                        };
                        let diagnostic_status = evaluate_complex_with_policy(
                            engine,
                            expression,
                            has_x,
                            x,
                            true,
                            result_node,
                            result_nodes,
                            result_node_decimals,
                            result_node_count,
                            &mut diagnostic_value,
                            &mut diagnostic_error,
                        );
                        if diagnostic_status == status {
                            diagnostic_error.position
                        } else {
                            0
                        }
                    };
                    if !error.is_null() {
                        (*error).status = status;
                        (*error).position = error_position;
                    }
                    return status;
                }
                crate::decimal::SimpleEvaluation::Error(_) => {}
                crate::decimal::SimpleEvaluation::Unsupported => {}
            }
        }
    }
    let mut value = CalcComplex::new(0.0, 0.0);
    let mut status = if cw_range {
        evaluate_complex_with_policy(engine, expression, has_x, x, true, result_node,
                                     result_nodes, result_node_decimals,
                                     result_node_count, &mut value, error)
    } else {
        evaluate_complex_internal(engine, expression, has_x, x, &mut value, error)
    };
    if status == CalcStatus::Ok && c_fabs(value.imag) > CALC_ROOT_EPSILON {
        status = CalcStatus::ErrorDomain;
        if !error.is_null() {
            (*error).status = status;
            (*error).position = crate::format::c_strlen(expression);
        }
    }
    if status == CalcStatus::Ok {
        if let Some(transaction) = coordinates.as_mut() { transaction.commit(); }
        *result = value.real;
        if !has_x {
            crate::decimal::sync_engine_answer(&mut *engine, value.real);
            (*engine).complex_ans = value;
        }
    }
    status
}

fn contains_decimal_result_reference(expression: &[u8], result_node_count: u8) -> bool {
    expression.windows(2).any(|token| {
        token[0] == 0x1d && token[1] != 0 && token[1] <= result_node_count
    })
}

fn decimal_result_fallback_status(
    expression: &[u8], result_node_count: u8, has_decimal_array: bool,
    evaluation: crate::decimal::SimpleEvaluation,
) -> Option<CalcStatus> {
    if !has_decimal_array ||
        !contains_decimal_result_reference(expression, result_node_count) {
        return None;
    }
    match evaluation {
        crate::decimal::SimpleEvaluation::Value(_) => None,
        crate::decimal::SimpleEvaluation::Error(_) => None,
        crate::decimal::SimpleEvaluation::Unsupported => Some(CalcStatus::ErrorUnsupported),
    }
}

#[cfg(test)]
mod decimal_result_reference_tests {
    use super::{contains_decimal_result_reference, decimal_result_fallback_status};
    use crate::decimal::{Decimal, SimpleEvaluation};
    use crate::types::{CalcStatus};
    use core::ffi::c_char;

    /// The diagnostic re-evaluation must leave the engine byte-identical: it
    /// runs on the caller's engine now (a 7,976-byte clone overflows every
    /// firmware task stack), so the rollback has to cover every committed
    /// field. `size_of` is the whole point: a partial rollback shows up here.

    #[test]
    fn test_failed_typed_decimal_result_commits_nothing() {
        let mut engine = core::mem::MaybeUninit::<crate::types::CalculatorEngine>::zeroed();
        let mut before = [0u8; core::mem::size_of::<crate::types::CalculatorEngine>()];
        let status;
        unsafe {
            crate::api::calculator_engine_init(engine.as_mut_ptr());
            let mut engine = engine.assume_init();
            engine.ans = 12.5;
            engine.complex_ans = crate::types::CalcComplex::new(12.5, 0.0);
            engine.decimal_ans = Decimal::parse(b"12.5").unwrap();
            engine.decimal_valid_mask |= crate::decimal::DECIMAL_ANS_VALID;
            let length = before.len();
            before.copy_from_slice(core::slice::from_raw_parts(
                &engine as *const _ as *const u8, length));            let node = Decimal::from_i64(-1);
            let expression = b"ln(\x1d\x01)\0";
            let starts = [3u16];
            let ends = [5u16];
            let mut result = -99.0;
            let mut error = crate::types::CalcErrorInfo {
                status: CalcStatus::Ok,
                position: 0,
            };
            status = super::eval_real_cw_decimal_result_nodes(
                &mut engine,
                expression.as_ptr() as *const c_char,
                starts.as_ptr(),
                ends.as_ptr(),
                &node,
                1,
                &mut result,
                &mut error,
            );
            assert_ne!(status, CalcStatus::Ok);
            assert_eq!(super::DIAGNOSTIC_EVALUATIONS.load(
                core::sync::atomic::Ordering::Relaxed), 1,
                "the diagnostic re-evaluation must have run");
            assert_eq!(before[..], *core::slice::from_raw_parts(
                &engine as *const _ as *const u8, length));
        }
    }

    #[test]
    fn error_positions_survive_a_one_byte_replacement() {
        unsafe {
            let mut engine = core::mem::MaybeUninit::<crate::types::CalculatorEngine>::zeroed();
            crate::api::calculator_engine_init(engine.as_mut_ptr());
            let mut result = -99.0;
            let mut error = crate::types::CalcErrorInfo { status: CalcStatus::Ok, position: 0 };
            let status = super::eval_real_cw_result_nodes(engine.as_mut_ptr(),
                b"2+1/0\0".as_ptr().cast::<c_char>(), &[0u16] as *const u16,
                &[1u16] as *const u16, &4.0, 1, &mut result, &mut error);
            assert_eq!(status, CalcStatus::ErrorDivideByZero);
            assert_eq!(error.position, 3);
            assert_eq!(result, -99.0);
        }
    }

    #[test]
    fn test_only_valid_decimal_result_tokens_force_typed_evaluation() {
        assert!(contains_decimal_result_reference(b"1+\x1d\x01", 1));
        assert!(contains_decimal_result_reference(b"\x1d\x02*3", 2));
        assert!(!contains_decimal_result_reference(b"1+2", 2));
        assert!(!contains_decimal_result_reference(b"\x1d\x00", 2));
        assert!(!contains_decimal_result_reference(b"\x1d\x03", 2));
    }

    #[test]
    fn test_typed_result_nodes_never_fall_back_to_binary64_after_decimal_failure() {
        let expression = b"1+\x1d\x01";
        assert_eq!(decimal_result_fallback_status(expression, 1, true,
            SimpleEvaluation::Unsupported), Some(CalcStatus::ErrorUnsupported));
        assert_eq!(decimal_result_fallback_status(expression, 1, true,
            SimpleEvaluation::Error(CalcStatus::ErrorDomain)), None);
        assert_eq!(decimal_result_fallback_status(expression, 1, true,
            SimpleEvaluation::Value(Decimal::from_i64(2))), None);
        assert_eq!(decimal_result_fallback_status(expression, 1, false,
            SimpleEvaluation::Unsupported), None);
        assert_eq!(decimal_result_fallback_status(b"1+2", 1, true,
            SimpleEvaluation::Unsupported), None);
    }

    #[test]
    fn test_decimal_result_node_survives_real_projection_without_f64_round_trip() {
        let mut engine = core::mem::MaybeUninit::<crate::types::CalculatorEngine>::uninit();
        unsafe {
            crate::api::calculator_engine_init(engine.as_mut_ptr());
            let mut engine = engine.assume_init();
            let node = Decimal::parse(b"1.0000000000000000000001").unwrap();
            let expression = b"Re(1)\0";
            let starts = [3u16];
            let ends = [4u16];
            let mut result = -99.0;
            let mut error = crate::types::CalcErrorInfo {
                status: CalcStatus::ErrorArgument,
                position: usize::MAX,
            };
            let status = super::eval_real_cw_decimal_result_nodes(
                &mut engine,
                expression.as_ptr() as *const c_char,
                starts.as_ptr(),
                ends.as_ptr(),
                &node,
                1,
                &mut result,
                &mut error,
            );
            assert_eq!(status, CalcStatus::Ok);
            assert_eq!(error.status, CalcStatus::Ok);
            assert_eq!(result, 1.0);
            assert_eq!(engine.decimal_ans, node);
        }
    }
}

/// `calculator_engine_eval_real`。
pub unsafe fn eval_real(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    has_x: bool,
    x: f64,
    result: *mut f64,
) -> CalcStatus {
    eval_real_detailed(engine, expression, has_x, x, result, core::ptr::null_mut())
}

/// `calculator_engine_eval_complex_detailed` 的内部实现。
pub unsafe fn eval_complex_detailed(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    result: *mut CalcComplex,
    error: *mut CalcErrorInfo,
) -> CalcStatus {
    let status = evaluate_complex_internal(engine, expression, false, 0.0, result, error);
    if status == CalcStatus::Ok {
        (*engine).complex_ans = *result;
        crate::decimal::sync_engine_answer(&mut *engine, (*result).real);
    }
    status
}
