//! 表达式解析器(calculator_engine.c 的递归下降求值直译)。
//!
//! 与 C 一致地直接在 NUL 结尾的 C 字符串上移动原始指针,错误位置按字节
//! 偏移记录,供 UI 在出错字符处标错。
#![allow(dead_code)]

use crate::algebra::{factorial_value, permutation, combination, random, random_integer};
use crate::cmath::*;
use crate::types::*;

use core::ffi::c_char;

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
        b'X' => 0,
        b'Y' => 1,
        b'M' => 2,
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

unsafe fn parser_function(
    parser: &mut ExpressionParser,
    name: *const u8,
    name_length: usize,
    mut first: CalcComplex,
) -> CalcComplex {
    let mut second = CalcComplex::new(0.0, 0.0);
    let mut third = CalcComplex::new(0.0, 0.0);
    let mut has_second = false;
    let mut has_third = false;
    if parser_consume(parser, b',') {
        second = parser_expression(parser);
        has_second = true;
        if parser_consume(parser, b',') {
            third = parser_expression(parser);
            has_third = true;
        }
    }
    if !parser_consume(parser, b')') {
        parser_fail(parser, CalcStatus::ErrorSyntax, parser.cursor);
        return CalcComplex::new(0.0, 0.0);
    }
    let status = &mut parser.status;
    if identifier_equal(name, name_length, b"GCD") {
        if !has_second {
            *status = CalcStatus::ErrorSyntax;
            return CalcComplex::new(0.0, 0.0);
        }
        return CalcComplex::new(gcd_value(first.real, second.real, status), 0.0);
    }
    if identifier_equal(name, name_length, b"LCM") {
        if !has_second {
            *status = CalcStatus::ErrorSyntax;
            return CalcComplex::new(0.0, 0.0);
        }
        return CalcComplex::new(lcm_value(first.real, second.real, status), 0.0);
    }
    if identifier_equal(name, name_length, b"Int") {
        return CalcComplex::new(c_trunc(first.real), 0.0);
    }
    if identifier_equal(name, name_length, b"Intg") {
        return CalcComplex::new(c_floor(first.real), 0.0);
    }
    if identifier_equal(name, name_length, b"Frac") {
        return CalcComplex::new(first.real - c_trunc(first.real), 0.0);
    }
    if identifier_equal(name, name_length, b"fact") {
        return CalcComplex::new(factorial_value(first.real, status), 0.0);
    }
    if identifier_equal(name, name_length, b"mix") {
        if !has_second
            || !has_third
            || c_fabs(second.imag) > CALC_EPSILON
            || c_fabs(third.imag) > CALC_EPSILON
            || third.real == 0.0
        {
            *status = CalcStatus::ErrorSyntax;
            return CalcComplex::new(0.0, 0.0);
        }
        return CalcComplex::new(first.real + second.real / third.real, 0.0);
    }
    if identifier_equal(name, name_length, b"dms") {
        let mut value = first.real;
        if has_second {
            value += second.real / 60.0;
        }
        if has_third {
            value += third.real / 3600.0;
        }
        return CalcComplex::new(value, 0.0);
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
        let divisor = CalcComplex::new(c_log(if has_second { second.real } else { 10.0 }), 0.0);
        return complex_div(complex_log_value(first, status), divisor, status);
    }
    if identifier_equal(name, name_length, b"exp") {
        return complex_exp_value(first);
    }
    if identifier_equal(name, name_length, b"Abs") {
        return CalcComplex::new(complex_abs_value(first), 0.0);
    }
    if identifier_equal(name, name_length, b"arg") {
        return CalcComplex::new(radians_to_angle(c_atan2(first.imag, first.real), angle), 0.0);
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
        return complex_pow_value(
            second,
            complex_div(CalcComplex::new(1.0, 0.0), first, status),
            status,
        );
    }
    if identifier_equal(name, name_length, b"Pol") && has_second {
        return CalcComplex::new(c_hypot(first.real, second.real), 0.0);
    }
    if identifier_equal(name, name_length, b"Rec") && has_second {
        return CalcComplex::new(
            first.real * c_cos(angle_to_radians(second.real, angle)),
            0.0,
        );
    }
    if identifier_equal(name, name_length, b"RanInt") && has_second {
        let mut random_value: i32 = 0;
        *status = random_integer(
            parser.engine,
            first.real as i32,
            second.real as i32,
            &mut random_value,
        );
        return CalcComplex::new(random_value as f64, 0.0);
    }
    if identifier_equal(name, name_length, b"Rnd") {
        return CalcComplex::new(
            c_round(first.real * 1.0e9) / 1.0e9,
            c_round(first.imag * 1.0e9) / 1.0e9,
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
        if *p as u8 == b'e' || *p as u8 == b'E' {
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
                exponent = exponent.wrapping_mul(10).wrapping_add((*p as u8 - b'0') as i32);
                p = p.add(1);
            }
            number *= c_pow(10.0, (sign * exponent) as f64);
        }
        parser.cursor = p;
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
            let extra = extra_variable_index(start_byte);
            if extra >= 0 {
                return CalcComplex::new(parser.engine.extra_variable[extra as usize], 0.0);
            }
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

unsafe fn parser_postfix(parser: &mut ExpressionParser) -> CalcComplex {
    let mut value = parser_primary(parser);
    loop {
        if parser_consume(parser, b'!') {
            if c_fabs(value.imag) > CALC_EPSILON {
                parser.status = CalcStatus::ErrorDomain;
            }
            value = CalcComplex::new(factorial_value(value.real, &mut parser.status), 0.0);
        } else if parser_consume(parser, b'%') {
            value.real /= 100.0;
            value.imag /= 100.0;
        } else {
            break;
        }
    }
    value
}

unsafe fn parser_unary(parser: &mut ExpressionParser) -> CalcComplex {
    if parser_consume(parser, b'+') {
        return parser_unary(parser);
    }
    if parser_consume(parser, b'-') {
        let value = parser_unary(parser);
        return CalcComplex::new(-value.real, -value.imag);
    }
    parser_power(parser)
}

unsafe fn parser_power(parser: &mut ExpressionParser) -> CalcComplex {
    let mut left = parser_postfix(parser);
    parser_skip_spaces(parser);
    let operator_position = parser.cursor;
    if parser_consume(parser, b'^') {
        let previous = parser.status;
        let right = parser_unary(parser);
        left = complex_pow_value(left, right, &mut parser.status);
        if previous == CalcStatus::Ok
            && parser.status != CalcStatus::Ok
            && parser.error_cursor.is_null()
        {
            parser.error_cursor = operator_position;
        }
    }
    left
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
    c == b'(' || c == b'.' || is_digit(c) || is_alpha(c) || c == b'#'
}

unsafe fn parser_product(parser: &mut ExpressionParser) -> CalcComplex {
    let mut value = parser_unary(parser);
    loop {
        parser_skip_spaces(parser);
        let operator_position = parser.cursor;
        let previous = parser.status;
        if parser_consume(parser, b'*') {
            value = complex_mul(value, parser_unary(parser));
        } else if parser_consume(parser, b'/') {
            value = complex_div(value, parser_unary(parser), &mut parser.status);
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
    }
    value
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
    loop {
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
        if c_fabs(value.imag) > CALC_EPSILON || c_fabs(right.imag) > CALC_EPSILON {
            parser.status = CalcStatus::ErrorDomain;
        } else if permutation_op {
            parser.status = permutation(
                c_round(value.real) as u32,
                c_round(right.real) as u32,
                &mut calculated,
            );
        } else {
            parser.status = combination(
                c_round(value.real) as u32,
                c_round(right.real) as u32,
                &mut calculated,
            );
        }
        value = CalcComplex::new(calculated, 0.0);
    }
    value
}

unsafe fn parser_expression(parser: &mut ExpressionParser) -> CalcComplex {
    let mut value = parser_combination(parser);
    loop {
        if parser_consume(parser, b'+') {
            value = complex_add(value, parser_combination(parser));
        } else if parser_consume(parser, b'-') {
            value = complex_sub(value, parser_combination(parser));
        } else {
            break;
        }
    }
    value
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
    if engine.is_null() || expression.is_null() || result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let mut parser = ExpressionParser {
        engine: &mut *engine,
        cursor: expression,
        error_cursor: core::ptr::null(),
        has_x: false,
        x: 0.0,
        variable_names: names,
        variable_values: values,
        variable_count: count,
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
    let mut value = CalcComplex::new(0.0, 0.0);
    if result.is_null() {
        if !error.is_null() {
            (*error).status = CalcStatus::ErrorArgument;
            (*error).position = 0;
        }
        return CalcStatus::ErrorArgument;
    }
    let mut status = evaluate_complex_internal(engine, expression, has_x, x, &mut value, error);
    if status == CalcStatus::Ok && c_fabs(value.imag) > CALC_ROOT_EPSILON {
        status = CalcStatus::ErrorDomain;
        if !error.is_null() {
            (*error).status = status;
            (*error).position = crate::format::c_strlen(expression);
        }
    }
    if status == CalcStatus::Ok {
        *result = value.real;
        (*engine).ans = value.real;
        (*engine).complex_ans = value;
    }
    status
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
        (*engine).ans = (*result).real;
    }
    status
}
