#![allow(dead_code)]
use crate::cmath::*;
use crate::format::c_strlen;
use crate::parser::evaluate_with_variables;
use crate::types::*;
use core::ffi::{c_char, c_void};
use core::ptr;

pub fn factorial_value(input: f64, status: &mut CalcStatus) -> f64 {
    let mut result = 1.0;
    let rounded = c_round(input);
    if input < 0.0 || c_fabs(input - rounded) > CALC_EPSILON || rounded > 170.0 {
        *status = CalcStatus::ErrorDomain;
        return 0.0;
    }
    for index in 2..=(rounded as u32) {
        result *= index as f64;
    }
    result
}

pub fn random(engine: &mut CalculatorEngine) -> f64 {
    let mut x = engine.random_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    engine.random_state = x;
    (x >> 8) as f64 / 16777216.0
}
pub fn random_integer(
    engine: &mut CalculatorEngine,
    lower: i32,
    upper: i32,
    result: &mut i32,
) -> CalcStatus {
    if lower > upper {
        return CalcStatus::ErrorArgument;
    }
    let range = (upper as i64 - lower as i64) as u64 + 1;
    *result = (lower as i64 + (random(engine) * range as f64) as i64) as i32;
    if *result > upper {
        *result = upper;
    }
    CalcStatus::Ok
}
pub fn permutation(n: u32, r: u32, result: &mut f64) -> CalcStatus {
    let mut value = 1.0;
    if r > n {
        return CalcStatus::ErrorArgument;
    }
    for i in 0..r {
        value *= (n - i) as f64;
        if !finite_number(value) {
            return CalcStatus::ErrorOverflow;
        }
    }
    *result = value;
    CalcStatus::Ok
}
pub fn combination(n: u32, mut r: u32, result: &mut f64) -> CalcStatus {
    let mut value = 1.0;
    if r > n {
        return CalcStatus::ErrorArgument;
    }
    if r > n - r {
        r = n - r;
    }
    for i in 1..=r {
        value = value * (n - r + i) as f64 / i as f64;
        if !finite_number(value) {
            return CalcStatus::ErrorOverflow;
        }
    }
    *result = value;
    CalcStatus::Ok
}
pub fn rect_to_polar(value: CalcComplex, angle: CalcAngle, radius: *mut f64, theta: *mut f64) {
    unsafe {
        if !radius.is_null() {
            *radius = complex_abs_value(value);
        }
        if !theta.is_null() {
            let radians = complex_argument_radians(value);
            *theta = radians_to_angle(radians, angle);
        }
    }
}
pub fn polar_to_rect(radius: f64, theta: f64, angle: CalcAngle) -> CalcComplex {
    let radians = angle_to_radians(theta, angle);
    CalcComplex::new(radius * c_cos(radians), radius * c_sin(radians))
}

unsafe fn c_strchr(text: *const c_char, ch: u8) -> *const c_char {
    let mut p = text;
    while *p != 0 {
        if *p as u8 == ch {
            return p;
        }
        p = p.add(1);
    }
    ptr::null()
}

pub unsafe fn evaluate_equation(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    x: f64,
    value: *mut f64,
) -> CalcStatus {
    let equals = c_strchr(expression, b'=');
    if !equals.is_null() {
        let mut left = [0u8; 192];
        let mut right = [0u8; 192];
        let left_length = equals as usize - expression as usize;
        if !c_strchr(equals.add(1), b'=').is_null() || left_length == 0 || *equals.add(1) == 0 {
            return CalcStatus::ErrorSyntax;
        }
        if left_length >= left.len() || c_strlen(equals.add(1)) >= right.len() {
            return CalcStatus::ErrorCapacity;
        }
        ptr::copy_nonoverlapping(expression as *const u8, left.as_mut_ptr(), left_length);
        left[left_length] = 0;
        let right_length = c_strlen(equals.add(1));
        ptr::copy_nonoverlapping(equals.add(1) as *const u8, right.as_mut_ptr(), right_length);
        right[right_length] = 0;
        let mut a = 0.0;
        let mut b = 0.0;
        let status =
            crate::parser::eval_real(engine, left.as_ptr() as *const c_char, true, x, &mut a);
        if status != CalcStatus::Ok {
            return status;
        }
        let status =
            crate::parser::eval_real(engine, right.as_ptr() as *const c_char, true, x, &mut b);
        if status != CalcStatus::Ok {
            return status;
        }
        *value = a - b;
        return CalcStatus::Ok;
    }
    crate::parser::eval_real(engine, expression, true, x, value)
}

pub unsafe fn evaluate_equation_with_variables(
    engine: *mut CalculatorEngine,
    equation: *const c_char,
    names: *const c_char,
    values: *const f64,
    count: u8,
    result: *mut f64,
) -> CalcStatus {
    evaluate_equation_with_variables_policy(
        engine, equation, names, values, count, result, false)
}

unsafe fn evaluate_equation_with_variables_policy(
    engine: *mut CalculatorEngine,
    equation: *const c_char,
    names: *const c_char,
    values: *const f64,
    count: u8,
    result: *mut f64,
    cw_range: bool,
) -> CalcStatus {
    let equals = c_strchr(equation, b'=');
    let mut left = [0u8; 192];
    let mut right = [0u8; 192];
    if equals.is_null() || !c_strchr(equals.add(1), b'=').is_null() {
        return CalcStatus::ErrorSyntax;
    }
    let left_length = equals as usize - equation as usize;
    if left_length == 0
        || *equals.add(1) == 0
        || left_length >= left.len()
        || c_strlen(equals.add(1)) >= right.len()
    {
        return CalcStatus::ErrorSyntax;
    }
    ptr::copy_nonoverlapping(equation as *const u8, left.as_mut_ptr(), left_length);
    left[left_length] = 0;
    let right_length = c_strlen(equals.add(1));
    ptr::copy_nonoverlapping(equals.add(1) as *const u8, right.as_mut_ptr(), right_length);
    right[right_length] = 0;
    let mut left_value = 0.0;
    let mut right_value = 0.0;
    let evaluate = if cw_range {
        crate::parser::evaluate_with_variables_cw as unsafe fn(
            *mut CalculatorEngine, *const c_char, *const c_char, *const f64, u8,
            *mut f64) -> CalcStatus
    } else {
        evaluate_with_variables
    };
    let status = evaluate(engine, left.as_ptr() as *const c_char,
        names, values, count, &mut left_value);
    if status != CalcStatus::Ok {
        return status;
    }
    let status = evaluate(engine, right.as_ptr() as *const c_char,
        names, values, count, &mut right_value);
    if status == CalcStatus::Ok {
        *result = left_value - right_value;
    }
    status
}
fn evaluate_power_polynomial(coefficients: &[f64; 5], x: f64) -> f64 {
    let mut value = coefficients[4];
    for index in (0..4).rev() {
        value = value * x + coefficients[index];
    }
    value
}

pub unsafe fn extract_polynomial(
    engine: *mut CalculatorEngine,
    equation: *const c_char,
    coefficients: &mut [f64; 5],
    degree: &mut u8,
    is_polynomial: &mut bool,
) -> CalcStatus {
    const NODES: [f64; 5] = [-2.0, -1.0, 0.0, 1.0, 2.0];
    const CHECKS: [f64; 5] = [-3.25, -0.5, 0.375, 2.75, 4.5];
    let mut augmented = [[0.0f64; 6]; 5];
    let mut scale = 0.0;
    *is_polynomial = false;
    for row in 0..5usize {
        let mut power = 1.0;
        let status = evaluate_equation(engine, equation, NODES[row], &mut augmented[row][5]);
        if status != CalcStatus::Ok {
            return CalcStatus::Ok;
        }
        scale = c_fmax(scale, c_fabs(augmented[row][5]));
        for column in 0..5usize {
            augmented[row][column] = power;
            power *= NODES[row];
        }
    }
    for column in 0..5usize {
        let mut pivot = column;
        let mut best = c_fabs(augmented[column][column]);
        for row in column + 1..5usize {
            if c_fabs(augmented[row][column]) > best {
                best = c_fabs(augmented[row][column]);
                pivot = row;
            }
        }
        if best < CALC_EPSILON {
            return CalcStatus::ErrorSingular;
        }
        if pivot != column {
            for index in column..6usize {
                augmented.swap_indices(column, index, pivot, index);
            }
        }
        for row in column + 1..5usize {
            let factor = augmented[row][column] / augmented[column][column];
            for index in column..6usize {
                augmented[row][index] -= factor * augmented[column][index];
            }
        }
    }
    for row in (0..5usize).rev() {
        let mut value = augmented[row][5];
        for column in row + 1..5usize {
            value -= augmented[row][column] * coefficients[column];
        }
        coefficients[row] = value / augmented[row][row];
    }
    for row in 0..5usize {
        let expected = evaluate_power_polynomial(coefficients, CHECKS[row]);
        let mut actual = 0.0;
        let status = evaluate_equation(engine, equation, CHECKS[row], &mut actual);
        if status != CalcStatus::Ok
            || c_fabs(actual - expected) > 2.0e-8 * (1.0 + scale + c_fabs(actual))
        {
            return CalcStatus::Ok;
        }
    }
    let mut scale = 0.0;
    for row in 0..5usize {
        scale = c_fmax(scale, c_fabs(coefficients[row]));
    }
    *degree = 4;
    while *degree > 0 && c_fabs(coefficients[*degree as usize]) <= 2.0e-9 * (1.0 + scale) {
        coefficients[*degree as usize] = 0.0;
        *degree -= 1;
    }
    *is_polynomial = true;
    CalcStatus::Ok
}
trait SwapCells {
    fn swap_indices(&mut self, r1: usize, c1: usize, r2: usize, c2: usize);
}
impl SwapCells for [[f64; 6]; 5] {
    fn swap_indices(&mut self, r1: usize, c1: usize, r2: usize, c2: usize) {
        let temporary = self[r1][c1];
        self[r1][c1] = self[r2][c2];
        self[r2][c2] = temporary;
    }
}

pub unsafe fn solve(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    initial: f64,
    root: *mut f64,
) -> CalcStatus {
    let mut x = initial;
    if root.is_null() {
        return CalcStatus::ErrorArgument;
    }
    for _ in 0..CALC_MAX_ITERATIONS {
        let mut fx = 0.0;
        let mut fp = 0.0;
        let mut fm = 0.0;
        let status = evaluate_equation(engine, expression, x, &mut fx);
        if status != CalcStatus::Ok {
            return status;
        }
        if c_fabs(fx) < CALC_ROOT_EPSILON {
            *root = x;
            crate::decimal::sync_engine_answer(&mut *engine, x);
            return CalcStatus::Ok;
        }
        let h = c_sqrt(DBL_EPSILON) * (c_fabs(x) + 1.0);
        let status = evaluate_equation(engine, expression, x + h, &mut fp);
        if status != CalcStatus::Ok {
            return status;
        }
        let status = evaluate_equation(engine, expression, x - h, &mut fm);
        if status != CalcStatus::Ok {
            return status;
        }
        let derivative = (fp - fm) / (2.0 * h);
        if c_fabs(derivative) <= 1.0e-14 {
            return CalcStatus::ErrorNotConverged;
        }
        let next = x - fx / derivative;
        if !finite_number(next) {
            return CalcStatus::ErrorNotConverged;
        }
        if c_fabs(next - x) <= CALC_ROOT_EPSILON * (1.0 + c_fabs(next)) {
            *root = next;
            crate::decimal::sync_engine_answer(&mut *engine, next);
            return CalcStatus::Ok;
        }
        x = next;
    }
    CalcStatus::ErrorNotConverged
}
unsafe fn evaluate_solve_expression(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    names: *const c_char,
    values: *const f64,
    value: *mut f64,
    cw_range: bool,
) -> CalcStatus {
    if cw_range && c_strchr(expression, b'=').is_null() {
        crate::parser::evaluate_with_variables_cw(engine, expression, names,
                                                  values, 1, value)
    } else if cw_range {
        evaluate_equation_with_variables_policy(engine, expression, names,
                                                 values, 1, value, true)
    } else if c_strchr(expression, b'=').is_null() {
        evaluate_with_variables(engine, expression, names, values, 1, value)
    } else {
        evaluate_equation_with_variables(engine, expression, names, values, 1, value)
    }
}
pub const CALC_NUMERIC_JOB_ABI_VERSION: u32 = 2;
pub const CALC_DERIVATIVE_DECIMAL_JOB_ABI_VERSION: u32 = 1;
pub const CALC_INTEGRATE_DECIMAL_JOB_ABI_VERSION: u32 = 1;
pub const CALC_SOLVE_DECIMAL_JOB_ABI_VERSION: u32 = 1;
pub const CW_SOLVE_JOB_IDLE: u8 = 0;
pub const CW_SOLVE_JOB_RUNNING: u8 = 1;
pub const CW_SOLVE_JOB_COMPLETE: u8 = 2;
pub const CW_SOLVE_JOB_FAILED: u8 = 3;
pub const CW_SOLVE_JOB_CANCELLED: u8 = 4;

#[repr(C)]
pub struct CwSolveJob {
    abi_version: u32,
    state: u8,
    variable: u8,
    iterations: u16,
    status: CalcStatus,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    current: f64,
    residual: f64,
    current_decimal: crate::decimal::Decimal,
    residual_decimal: crate::decimal::Decimal,
    current_decimal_valid: bool,
    cw_range: bool,
}
fn solve_job_variable_valid(variable: u8) -> bool {
    variable == b'x'
        || variable == b'y'
        || variable == b'z'
        || (variable >= b'A' && variable <= b'F')
}
fn solve_job_store_result(job: &mut CwSolveJob) {
    unsafe {
        if job.cw_range {
            crate::decimal::sync_engine_answer_decimal(&mut *job.engine,
                                                       job.current_decimal);
            let _ = crate::decimal::sync_engine_variable_decimal(
                &mut *job.engine, job.variable, job.current_decimal);
        } else {
            crate::decimal::sync_engine_answer(&mut *job.engine, job.current);
            if job.variable >= b'A' && job.variable <= b'F' {
                let index = (job.variable - b'A') as usize;
                (*job.engine).variable[index] = job.current;
                crate::decimal::sync_engine_variable(&mut *job.engine,
                                                    job.variable, job.current);
            } else {
                let index = match job.variable {
                    b'x' => 0usize,
                    b'y' => 1usize,
                    _ => 2usize,
                };
                (*job.engine).extra_variable[index] = job.current;
                crate::decimal::sync_engine_variable(&mut *job.engine,
                                                    job.variable, job.current);
            }
        }
    }
    job.state = CW_SOLVE_JOB_COMPLETE;
    job.status = CalcStatus::Ok;
}
unsafe fn solve_job_evaluate(job: &CwSolveJob, at: f64, result: *mut f64) -> CalcStatus {
    if result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let names = [job.variable as c_char, 0];
    let values = [at];
    evaluate_solve_expression(
        job.engine,
        job.expression,
        names.as_ptr(),
        values.as_ptr(),
        result,
        false,
    )
}

unsafe fn solve_job_evaluate_decimal(
    job: &CwSolveJob, at: crate::decimal::Decimal,
) -> Result<crate::decimal::Decimal, CalcStatus> {
    use crate::decimal::SimpleEvaluation;
    if !at.is_within_cw_range() {
        return Err(CalcStatus::ErrorOverflow);
    }
    let expression_length = c_strlen(job.expression);
    let source = core::slice::from_raw_parts(job.expression as *const u8, expression_length);
    let mut normalized = [0u8; 197];
    let mut equals = None;
    for (index, byte) in source.iter().enumerate() {
        if *byte != b'=' { continue; }
        if (index > 0 && matches!(source[index - 1], b'<' | b'>' | b'!')) ||
            source.get(index + 1) == Some(&b'=') || equals.is_some() {
            return Err(CalcStatus::ErrorSyntax);
        }
        equals = Some(index);
    }
    let input = if let Some(equal) = equals {
        let right = &source[equal + 1..];
        if right.contains(&b'=') || equal + right.len() + 4 > normalized.len() {
            return Err(CalcStatus::ErrorSyntax);
        }
        normalized[0] = b'(';
        normalized[1..equal + 1].copy_from_slice(&source[..equal]);
        normalized[equal + 1..equal + 4].copy_from_slice(b")-(");
        normalized[equal + 4..equal + 4 + right.len()].copy_from_slice(right);
        normalized[equal + 4 + right.len()] = b')';
        &normalized[..equal + right.len() + 5]
    } else {
        source
    };
    match crate::decimal::evaluate_simple_cw_variable(input, &*job.engine,
                                                       job.variable, at) {
        SimpleEvaluation::Value(value) => Ok(value),
        SimpleEvaluation::Error(status) => Err(status),
        SimpleEvaluation::Unsupported => Err(CalcStatus::ErrorUnsupported),
    }
}

unsafe fn solve_job_advance_cw_decimal(job: &mut CwSolveJob) -> CalcStatus {
    use crate::decimal::Decimal;
    let Some(tolerance) = Decimal::parse(b"1e-10") else {
        return CalcStatus::ErrorArgument;
    };
    let Some(one) = Decimal::from_i64(1).add(job.current_decimal.absolute()) else {
        return CalcStatus::ErrorOverflow;
    };
    let Some(step_scale) = Decimal::from_f64(c_sqrt(DBL_EPSILON)) else {
        return CalcStatus::ErrorArgument;
    };
    let Some(h) = step_scale.multiply(one) else {
        return CalcStatus::ErrorOverflow;
    };
    let Some(two_h) = h.multiply(Decimal::from_i64(2)) else {
        return CalcStatus::ErrorOverflow;
    };
    let fx = match solve_job_evaluate_decimal(job, job.current_decimal) {
        Ok(value) => value,
        Err(status) => return status,
    };
    job.residual_decimal = fx;
    job.current = job.current_decimal.to_f64();
    job.residual = fx.to_f64();
    if fx.absolute().compare_magnitude(tolerance) != core::cmp::Ordering::Greater {
        solve_job_store_result(job);
        return CalcStatus::Ok;
    }
    let Some(plus) = job.current_decimal.add(h) else { return CalcStatus::ErrorOverflow; };
    let Some(minus) = job.current_decimal.subtract(h) else { return CalcStatus::ErrorOverflow; };
    let fp = match solve_job_evaluate_decimal(job, plus) {
        Ok(value) => value,
        Err(status) => return status,
    };
    let fm = match solve_job_evaluate_decimal(job, minus) {
        Ok(value) => value,
        Err(status) => return status,
    };
    let Some(numerator) = fp.subtract(fm) else { return CalcStatus::ErrorOverflow; };
    let Some(mut derivative) = numerator.divide(two_h) else {
        return CalcStatus::ErrorNotConverged;
    };
    if derivative.round_precision(crate::decimal::DECIMAL_CW_DIGITS).is_none() {
        return CalcStatus::ErrorOverflow;
    }
    let Some(derivative_floor) = Decimal::parse(b"1e-14") else {
        return CalcStatus::ErrorArgument;
    };
    if derivative.absolute().compare_magnitude(derivative_floor) !=
        core::cmp::Ordering::Greater {
        return CalcStatus::ErrorNotConverged;
    }
    let Some(mut delta) = fx.divide(derivative) else {
        return CalcStatus::ErrorNotConverged;
    };
    if delta.round_precision(crate::decimal::DECIMAL_CW_DIGITS).is_none() {
        return CalcStatus::ErrorOverflow;
    }
    let Some(mut next) = job.current_decimal.subtract(delta) else {
        return CalcStatus::ErrorOverflow;
    };
    if next.round_precision(crate::decimal::DECIMAL_CW_DIGITS).is_none() ||
        !next.is_within_cw_range() {
        return CalcStatus::ErrorOverflow;
    }
    job.iterations = job.iterations.saturating_add(1);
    let Some(movement) = next.subtract(job.current_decimal) else {
        return CalcStatus::ErrorOverflow;
    };
    job.current_decimal = next;
    job.current_decimal_valid = true;
    job.current = next.to_f64();
    let next_residual = match solve_job_evaluate_decimal(job, next) {
        Ok(value) => value,
        Err(status) => return status,
    };
    job.residual_decimal = next_residual;
    job.residual = next_residual.to_f64();
    if next_residual.absolute().compare_magnitude(tolerance) !=
        core::cmp::Ordering::Greater {
        solve_job_store_result(job);
        return CalcStatus::Ok;
    }
    let Some(movement_scale) = Decimal::from_i64(1).add(next.absolute()) else {
        return CalcStatus::ErrorOverflow;
    };
    let Some(movement_limit) = tolerance.multiply(movement_scale) else {
        return CalcStatus::ErrorOverflow;
    };
    if movement.absolute().compare_magnitude(movement_limit) !=
        core::cmp::Ordering::Greater {
        return CalcStatus::ErrorNotConverged;
    }
    CalcStatus::Ok
}
unsafe fn solve_job_advance_one(job: &mut CwSolveJob) -> CalcStatus {
    if job.cw_range {
        if !job.current_decimal_valid {
            return CalcStatus::ErrorOverflow;
        }
        return solve_job_advance_cw_decimal(job);
    }
    let mut fx = 0.0;
    let status = solve_job_evaluate(job, job.current, &mut fx);
    if status != CalcStatus::Ok {
        return status;
    }
    job.residual = fx;
    if c_fabs(fx) < CALC_ROOT_EPSILON {
        solve_job_store_result(job);
        return CalcStatus::Ok;
    }
    let h = c_sqrt(DBL_EPSILON) * (c_fabs(job.current) + 1.0);
    let mut fp = 0.0;
    let mut fm = 0.0;
    let status = solve_job_evaluate(job, job.current + h, &mut fp);
    if status != CalcStatus::Ok {
        return status;
    }
    let status = solve_job_evaluate(job, job.current - h, &mut fm);
    if status != CalcStatus::Ok {
        return status;
    }
    let derivative = (fp - fm) / (2.0 * h);
    if c_fabs(derivative) <= 1.0e-14 {
        return CalcStatus::ErrorNotConverged;
    }
    let next = job.current - fx / derivative;
    if !finite_number(next) {
        return CalcStatus::ErrorNotConverged;
    }
    job.iterations = job.iterations.saturating_add(1);
    let moved = c_fabs(next - job.current);
    job.current = next;
    let mut next_residual = 0.0;
    let status = solve_job_evaluate(job, next, &mut next_residual);
    if status != CalcStatus::Ok {
        return status;
    }
    job.residual = next_residual;
    if c_fabs(job.residual) < CALC_ROOT_EPSILON {
        solve_job_store_result(job);
        return CalcStatus::Ok;
    }
    if moved <= CALC_ROOT_EPSILON * (1.0 + c_fabs(next)) {
        return CalcStatus::ErrorNotConverged;
    }
    CalcStatus::Ok
}
fn solve_job_finish(job: &mut CwSolveJob, status: CalcStatus) -> CalcStatus {
    if status == CalcStatus::Ok {
        job.state = CW_SOLVE_JOB_COMPLETE;
        job.status = CalcStatus::Ok;
    } else {
        job.state = CW_SOLVE_JOB_FAILED;
        job.status = status;
    }
    status
}
pub unsafe fn solve_job_init(
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    variable: u8,
    initial: f64,
) -> CalcStatus {
    solve_job_init_policy(context, context_size, abi_version, engine,
                          expression, variable, initial, false)
}

pub unsafe fn solve_job_init_cw(
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    variable: u8,
    initial: f64,
) -> CalcStatus {
    solve_job_init_policy(context, context_size, abi_version, engine,
                          expression, variable, initial, true)
}

pub unsafe fn solve_job_init_cw_decimal_v1(
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    variable: u8,
    initial: crate::decimal::Decimal,
) -> CalcStatus {
    if abi_version != CALC_SOLVE_DECIMAL_JOB_ABI_VERSION ||
        !initial.is_valid() || !initial.is_within_cw_range() {
        return CalcStatus::ErrorArgument;
    }
    let initial_f64 = initial.to_f64();
    if !initial_f64.is_finite() {
        return CalcStatus::ErrorOverflow;
    }
    let status = solve_job_init_policy(context, context_size,
        CALC_NUMERIC_JOB_ABI_VERSION, engine, expression, variable,
        initial_f64, true);
    if status != CalcStatus::Ok { return status; }
    let job = match solve_job_from_context(context) {
        Ok(job) => job,
        Err(error) => return error,
    };
    job.current = initial_f64;
    job.current_decimal = initial;
    job.current_decimal_valid = true;
    CalcStatus::Ok
}

unsafe fn solve_job_init_policy(
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    variable: u8,
    initial: f64,
    cw_range: bool,
) -> CalcStatus {
    let required_size = core::mem::size_of::<CwSolveJob>();
    let required_alignment = core::mem::align_of::<CwSolveJob>();
    if context.is_null()
        || context_size < required_size
        || (context as usize) % required_alignment != 0
        || abi_version != CALC_NUMERIC_JOB_ABI_VERSION
        || engine.is_null()
        || expression.is_null()
        || *expression == 0
        || !initial.is_finite()
        || !solve_job_variable_valid(variable)
    {
        return CalcStatus::ErrorArgument;
    }
    let length = c_strlen(expression);
    if length >= 192 {
        return CalcStatus::ErrorCapacity;
    }
    let initial_decimal = crate::decimal::Decimal::from_f64(initial);
    let job = CwSolveJob {
        abi_version: CALC_NUMERIC_JOB_ABI_VERSION,
        state: CW_SOLVE_JOB_RUNNING,
        variable,
        iterations: 0,
        status: CalcStatus::Ok,
        engine,
        expression,
        current: initial,
        residual: 0.0,
        current_decimal: initial_decimal.unwrap_or(crate::decimal::Decimal::ZERO),
        residual_decimal: crate::decimal::Decimal::ZERO,
        current_decimal_valid: initial_decimal.is_some(),
        cw_range,
    };
    ptr::write(context as *mut CwSolveJob, job);
    CalcStatus::Ok
}
unsafe fn solve_job_from_context<'a>(
    context: *mut c_void,
) -> Result<&'a mut CwSolveJob, CalcStatus> {
    if context.is_null() || (context as usize) % core::mem::align_of::<CwSolveJob>() != 0 {
        return Err(CalcStatus::ErrorArgument);
    }
    let job = &mut *(context as *mut CwSolveJob);
    if job.abi_version != CALC_NUMERIC_JOB_ABI_VERSION
        || job.engine.is_null()
        || job.expression.is_null()
        || *job.expression == 0
    {
        return Err(CalcStatus::ErrorArgument);
    }
    Ok(job)
}
pub unsafe fn solve_job_step(
    context: *mut c_void,
    iteration_budget: u16,
    state_out: *mut u8,
) -> CalcStatus {
    if iteration_budget == 0 || state_out.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let job = match solve_job_from_context(context) {
        Ok(job) => job,
        Err(status) => return status,
    };
    if job.state == CW_SOLVE_JOB_CANCELLED {
        *state_out = job.state;
        return CalcStatus::ErrorCancelled;
    }
    if job.state == CW_SOLVE_JOB_FAILED {
        *state_out = job.state;
        return job.status;
    }
    if job.state == CW_SOLVE_JOB_COMPLETE {
        *state_out = job.state;
        return CalcStatus::Ok;
    }
    for _ in 0..iteration_budget {
        if job.iterations as u32 >= CALC_MAX_ITERATIONS {
            solve_job_finish(job, CalcStatus::ErrorNotConverged);
            break;
        }
        let status = solve_job_advance_one(job);
        if status != CalcStatus::Ok {
            solve_job_finish(job, status);
            break;
        }
        if job.state == CW_SOLVE_JOB_COMPLETE {
            break;
        }
    }
    if job.state == CW_SOLVE_JOB_RUNNING && job.iterations as u32 >= CALC_MAX_ITERATIONS {
        solve_job_finish(job, CalcStatus::ErrorNotConverged);
    }
    *state_out = job.state;
    if job.state == CW_SOLVE_JOB_FAILED {
        job.status
    } else {
        CalcStatus::Ok
    }
}
pub unsafe fn solve_job_cancel(context: *mut c_void) -> CalcStatus {
    let job = match solve_job_from_context(context) {
        Ok(job) => job,
        Err(status) => return status,
    };
    if job.state == CW_SOLVE_JOB_RUNNING {
        job.state = CW_SOLVE_JOB_CANCELLED;
        job.status = CalcStatus::ErrorCancelled;
    }
    CalcStatus::Ok
}
pub unsafe fn solve_job_result(
    context: *mut c_void,
    state_out: *mut u8,
    iterations_out: *mut u16,
    status_out: *mut CalcStatus,
    root_out: *mut f64,
    residual_out: *mut f64,
) -> CalcStatus {
    if state_out.is_null()
        || iterations_out.is_null()
        || status_out.is_null()
        || root_out.is_null()
        || residual_out.is_null()
    {
        return CalcStatus::ErrorArgument;
    }
    let job = match solve_job_from_context(context) {
        Ok(job) => job,
        Err(status) => return status,
    };
    *state_out = job.state;
    *iterations_out = job.iterations;
    *status_out = job.status;
    *root_out = job.current;
    *residual_out = job.residual;
    CalcStatus::Ok
}

pub unsafe fn solve_job_decimal_result(
    context: *mut c_void,
    root_out: *mut crate::decimal::Decimal,
    residual_out: *mut crate::decimal::Decimal,
) -> CalcStatus {
    if root_out.is_null() || residual_out.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let job = match solve_job_from_context(context) {
        Ok(job) => job,
        Err(status) => return status,
    };
    if !job.cw_range {
        return CalcStatus::ErrorUnsupported;
    }
    if job.state != CW_SOLVE_JOB_COMPLETE {
        return match job.state {
            CW_SOLVE_JOB_CANCELLED => CalcStatus::ErrorCancelled,
            CW_SOLVE_JOB_FAILED => job.status,
            _ => CalcStatus::ErrorArgument,
        };
    }
    *root_out = job.current_decimal;
    *residual_out = job.residual_decimal;
    CalcStatus::Ok
}

pub unsafe fn solve_job_decimal_snapshot(
    context: *mut c_void,
    root_out: *mut crate::decimal::Decimal,
    residual_out: *mut crate::decimal::Decimal,
) -> CalcStatus {
    if root_out.is_null() || residual_out.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let job = match solve_job_from_context(context) {
        Ok(job) => job,
        Err(status) => return status,
    };
    if !job.cw_range {
        return CalcStatus::ErrorUnsupported;
    }
    if job.state == CW_SOLVE_JOB_CANCELLED {
        return CalcStatus::ErrorCancelled;
    }
    if !job.current_decimal_valid || !job.current_decimal.is_valid() ||
        !job.residual_decimal.is_valid() {
        return CalcStatus::ErrorArgument;
    }
    *root_out = job.current_decimal;
    *residual_out = job.residual_decimal;
    CalcStatus::Ok
}

pub unsafe fn solve_variable(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    variable: u8,
    initial: f64,
    root: *mut f64,
    residual: *mut f64,
) -> CalcStatus {
    solve_variable_policy(engine, expression, variable, initial, root, residual, false)
}

pub unsafe fn solve_variable_cw(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    variable: u8,
    initial: f64,
    root: *mut f64,
    residual: *mut f64,
) -> CalcStatus {
    solve_variable_policy(engine, expression, variable, initial, root, residual, true)
}

unsafe fn solve_variable_policy(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    variable: u8,
    initial: f64,
    root: *mut f64,
    residual: *mut f64,
    cw_range: bool,
) -> CalcStatus {
    if root.is_null() || residual.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let mut job = CwSolveJob {
        abi_version: 0,
        state: CW_SOLVE_JOB_IDLE,
        variable: 0,
        iterations: 0,
        status: CalcStatus::ErrorArgument,
        engine: ptr::null_mut(),
        expression: ptr::null(),
        current: 0.0,
        residual: 0.0,
        current_decimal: crate::decimal::Decimal::ZERO,
        residual_decimal: crate::decimal::Decimal::ZERO,
        current_decimal_valid: false,
        cw_range: false,
    };
    let context = &mut job as *mut CwSolveJob as *mut c_void;
    let status = solve_job_init_policy(
        context, core::mem::size_of::<CwSolveJob>(),
        CALC_NUMERIC_JOB_ABI_VERSION, engine, expression, variable, initial,
        cw_range);
    if status != CalcStatus::Ok {
        return status;
    }
    let mut state = CW_SOLVE_JOB_IDLE;
    let status = solve_job_step(context, CALC_MAX_ITERATIONS as u16, &mut state);
    if status == CalcStatus::Ok || status == CalcStatus::ErrorNotConverged {
        *root = job.current;
        *residual = job.residual;
    }
    status
}

pub unsafe fn solve_equation(
    engine: *mut CalculatorEngine,
    equation: *const c_char,
    initial: f64,
    solution: *mut CalcEquationSolution,
) -> CalcStatus {
    let mut ascending = [0.0f64; 5];
    let mut descending = [0.0f64; 5];
    let mut degree: u8 = 0;
    let mut polynomial = false;
    if engine.is_null() || equation.is_null() || solution.is_null() || *equation == 0 {
        return CalcStatus::ErrorArgument;
    }
    ptr::write_bytes(
        solution as *mut u8,
        0,
        core::mem::size_of::<CalcEquationSolution>(),
    );
    let status = extract_polynomial(
        engine,
        equation,
        &mut ascending,
        &mut degree,
        &mut polynomial,
    );
    if status != CalcStatus::Ok {
        return status;
    }
    let solution = &mut *solution;
    if polynomial {
        solution.polynomial = true;
        solution.degree = degree;
        if degree == 0 {
            if c_fabs(ascending[0]) <= CALC_ROOT_EPSILON {
                solution.solution_type = CalcEquationSolutionType::AllReal;
                return CalcStatus::Ok;
            }
            solution.solution_type = CalcEquationSolutionType::NoSolution;
            return CalcStatus::Ok;
        }
        for index in 0..=degree as usize {
            descending[index] = ascending[degree as usize - index];
        }
        let status = polynomial_roots(degree, &descending, &mut solution.roots);
        if status != CalcStatus::Ok {
            return status;
        }
        solution.solution_type = CalcEquationSolutionType::Roots;
        solution.root_count = degree;
        (*engine).complex_ans = solution.roots[0];
        crate::decimal::sync_engine_answer(&mut *engine, solution.roots[0].real);
        return CalcStatus::Ok;
    }
    let mut root = 0.0;
    let status = solve(engine, equation, initial, &mut root);
    if status != CalcStatus::Ok {
        return status;
    }
    solution.solution_type = CalcEquationSolutionType::Roots;
    solution.root_count = 1;
    solution.roots[0].real = root;
    solution.roots[0].imag = 0.0;
    CalcStatus::Ok
}

unsafe fn evaluate_calculus_sample(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    x: f64,
    result: *mut f64,
    cw_range: bool,
) -> CalcStatus {
    if cw_range {
        if engine.is_null() || expression.is_null() || result.is_null() {
            return CalcStatus::ErrorArgument;
        }
        let length = c_strlen(expression);
        let input = core::slice::from_raw_parts(expression as *const u8, length);
        match crate::decimal::evaluate_simple_cw(input, &*engine, true, x) {
            crate::decimal::SimpleEvaluation::Value(value) => {
                let binary = value.to_f64();
                if !binary.is_finite() {
                    CalcStatus::ErrorOverflow
                } else {
                    *result = binary;
                    CalcStatus::Ok
                }
            }
            crate::decimal::SimpleEvaluation::Error(status) => status,
            crate::decimal::SimpleEvaluation::Unsupported => CalcStatus::ErrorUnsupported,
        }
    } else {
        crate::parser::eval_real(engine, expression, true, x, result)
    }
}

fn within_cw_real_range(value: f64) -> bool {
    if value == 0.0 {
        return true;
    }
    crate::decimal::Decimal::from_f64(value)
        .map(crate::decimal::Decimal::is_within_cw_range)
        .unwrap_or(false)
}

unsafe fn gauss_kronrod_15(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    lower: f64,
    upper: f64,
    cw_range: bool,
) -> Result<(f64, f64), CalcStatus> {
    const X: [f64; 8] = [
        0.9914553711208126,
        0.9491079123427585,
        0.8648644233597691,
        0.7415311855993945,
        0.5860872354676911,
        0.4058451513773972,
        0.2077849550078985,
        0.0,
    ];
    const WK: [f64; 8] = [
        0.02293532201052922,
        0.06309209262997855,
        0.1047900103222502,
        0.1406532597155259,
        0.1690047266392679,
        0.1903505780647854,
        0.2044329400752989,
        0.2094821410847278,
    ];
    const WG: [f64; 4] = [
        0.1294849661688697,
        0.2797053914892766,
        0.3818300505051189,
        0.4179591836734694,
    ];
    let center = 0.5 * (lower + upper);
    let half = 0.5 * (upper - lower);
    let mut fc = 0.0;
    let status = evaluate_calculus_sample(engine, expression, center, &mut fc,
                                          cw_range);
    if status != CalcStatus::Ok {
        return Err(status);
    }
    let mut kronrod = WK[7] * fc;
    let mut gauss = WG[3] * fc;
    for i in 0..7 {
        let offset = half * X[i];
        let mut left = 0.0;
        let mut right = 0.0;
        let status = evaluate_calculus_sample(engine, expression,
            center - offset, &mut left, cw_range);
        if status != CalcStatus::Ok {
            return Err(status);
        }
        let status = evaluate_calculus_sample(engine, expression,
            center + offset, &mut right, cw_range);
        if status != CalcStatus::Ok {
            return Err(status);
        }
        let pair = left + right;
        kronrod += WK[i] * pair;
        match i {
            1 => gauss += WG[0] * pair,
            3 => gauss += WG[1] * pair,
            5 => gauss += WG[2] * pair,
            _ => {}
        }
    }
    let value = kronrod * half;
    let error = c_fabs((kronrod - gauss) * half);
    if !value.is_finite() || !error.is_finite() {
        return Err(CalcStatus::ErrorDomain);
    }
    Ok((value, error))
}

unsafe fn evaluate_calculus_sample_decimal(
    engine: *mut CalculatorEngine, expression: *const c_char,
    x: crate::decimal::Decimal,
) -> Result<crate::decimal::Decimal, CalcStatus> {
    if engine.is_null() || expression.is_null() {
        return Err(CalcStatus::ErrorArgument);
    }
    let input = core::slice::from_raw_parts(expression as *const u8,
                                             c_strlen(expression));
    match crate::decimal::evaluate_simple_cw_variable(input, &*engine, b'x', x) {
        crate::decimal::SimpleEvaluation::Value(value) => Ok(value),
        crate::decimal::SimpleEvaluation::Error(status) => Err(status),
        crate::decimal::SimpleEvaluation::Unsupported => Err(CalcStatus::ErrorUnsupported),
    }
}

unsafe fn gauss_kronrod_15_cw_decimal(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    lower: crate::decimal::Decimal,
    upper: crate::decimal::Decimal,
) -> Result<(crate::decimal::Decimal, crate::decimal::Decimal), CalcStatus> {
    use crate::decimal::Decimal;
    const X_TEXT: [&[u8]; 8] = [
        b"0.991455371120812639206854697526329",
        b"0.949107912342758524526189684047851",
        b"0.864864423359769072789712788640926",
        b"0.741531185599394439863864773280788",
        b"0.586087235467691130294144838258730",
        b"0.405845151377397166906606412076961",
        b"0.207784955007898467600689403773245",
        b"0",
    ];
    const WK_TEXT: [&[u8]; 8] = [
        b"0.022935322010529224963732008058970",
        b"0.063092092629978553290700663189204",
        b"0.104790010322250183839876322541518",
        b"0.140653259715525918745189590510238",
        b"0.169004726639267902826583426598550",
        b"0.190350578064785409913256402421014",
        b"0.204432940075298892414161999234649",
        b"0.209482141084727828012999174891714",
    ];
    const WG_TEXT: [&[u8]; 4] = [
        b"0.129484966168869693270611432679082",
        b"0.279705391489276667901467771423780",
        b"0.381830050505118944950369775488975",
        b"0.417959183673469387755102040816327",
    ];
    let two = Decimal::from_i64(2);
    let lower_half = lower.divide(two).ok_or(CalcStatus::ErrorOverflow)?;
    let upper_half = upper.divide(two).ok_or(CalcStatus::ErrorOverflow)?;
    let center_decimal = lower_half.add(upper_half).ok_or(CalcStatus::ErrorOverflow)?;
    let half_decimal = upper_half.subtract(lower_half)
        .ok_or(CalcStatus::ErrorOverflow)?;
    let fc = evaluate_calculus_sample_decimal(engine, expression, center_decimal)?;
    let center_weight = Decimal::parse(WK_TEXT[7])
        .ok_or(CalcStatus::ErrorArgument)?;
    let gauss_center_weight = Decimal::parse(WG_TEXT[3])
        .ok_or(CalcStatus::ErrorArgument)?;
    let mut kronrod = center_weight.multiply(fc)
        .ok_or(CalcStatus::ErrorOverflow)?;
    let mut gauss = gauss_center_weight.multiply(fc)
        .ok_or(CalcStatus::ErrorOverflow)?;
    for index in 0..7 {
        let node = Decimal::parse(X_TEXT[index])
            .ok_or(CalcStatus::ErrorArgument)?;
        let kronrod_weight = Decimal::parse(WK_TEXT[index])
            .ok_or(CalcStatus::ErrorArgument)?;
        let offset = half_decimal.multiply(node)
            .ok_or(CalcStatus::ErrorOverflow)?;
        let left_x = center_decimal.subtract(offset)
            .ok_or(CalcStatus::ErrorOverflow)?;
        let right_x = center_decimal.add(offset)
            .ok_or(CalcStatus::ErrorOverflow)?;
        let left = evaluate_calculus_sample_decimal(engine, expression, left_x)?;
        let right = evaluate_calculus_sample_decimal(engine, expression, right_x)?;
        let pair = left.add(right).ok_or(CalcStatus::ErrorOverflow)?;
        let weighted = kronrod_weight.multiply(pair)
            .ok_or(CalcStatus::ErrorOverflow)?;
        kronrod = kronrod.add(weighted).ok_or(CalcStatus::ErrorOverflow)?;
        match index {
            1 | 3 | 5 => {
                let gauss_index = (index - 1) / 2;
                let gauss_weight = Decimal::parse(WG_TEXT[gauss_index])
                    .ok_or(CalcStatus::ErrorArgument)?;
                gauss = gauss.add(gauss_weight.multiply(pair)
                    .ok_or(CalcStatus::ErrorOverflow)?)
                    .ok_or(CalcStatus::ErrorOverflow)?;
            }
            _ => {}
        }
    }
    let mut value = kronrod.multiply(half_decimal).ok_or(CalcStatus::ErrorOverflow)?;
    if value.round_precision(crate::decimal::DECIMAL_CW_DIGITS).is_none() ||
        !value.is_within_cw_range() {
        return Err(CalcStatus::ErrorOverflow);
    }
    let error_decimal = kronrod.subtract(gauss)
        .and_then(|difference| difference.absolute().multiply(half_decimal))
        .ok_or(CalcStatus::ErrorOverflow)?;
    Ok((value, error_decimal))
}
pub unsafe fn integrate(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    lower: f64,
    upper: f64,
    result: *mut f64,
) -> CalcStatus {
    integrate_with_tolerance(engine, expression, lower, upper, 1.0e-10, result)
}

pub unsafe fn integrate_with_tolerance(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    lower: f64,
    upper: f64,
    tolerance: f64,
    result: *mut f64,
) -> CalcStatus {
    if engine.is_null() || expression.is_null() || result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let mut context = core::mem::MaybeUninit::<CwIntegrateJob>::uninit();
    let context_ptr = context.as_mut_ptr() as *mut c_void;
    let status = integrate_job_init(
        context_ptr,
        core::mem::size_of::<CwIntegrateJob>(),
        CALC_NUMERIC_JOB_ABI_VERSION,
        engine,
        expression,
        lower,
        upper,
        tolerance,
    );
    if status != CalcStatus::Ok {
        return status;
    }
    let mut state = CW_SOLVE_JOB_IDLE;
    let status = integrate_job_step(context_ptr, 4096, &mut state);
    if status != CalcStatus::Ok {
        return status;
    }
    if state != CW_SOLVE_JOB_COMPLETE {
        return CalcStatus::ErrorNotConverged;
    }
    let mut panels = 0u16;
    let mut job_status = CalcStatus::Ok;
    integrate_job_result(
        context_ptr,
        &mut state,
        &mut panels,
        &mut job_status,
        result,
    )
}
const CW_INTEGRATE_JOB_STACK: usize = 21;
#[repr(C)]
#[derive(Clone, Copy)]
struct CwIntegralInterval {
    lower: f64,
    upper: f64,
    lower_decimal: crate::decimal::Decimal,
    upper_decimal: crate::decimal::Decimal,
    tolerance: f64,
    depth: u8,
}

#[repr(C)]
pub struct CwIntegrateJob {
    abi_version: u32,
    state: u8,
    stack_len: u8,
    panels: u16,
    status: CalcStatus,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    sign: f64,
    total: f64,
    total_decimal: crate::decimal::Decimal,
    cw_range: bool,
    stack: [CwIntegralInterval; CW_INTEGRATE_JOB_STACK],
}
pub unsafe fn integrate_job_init(
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    lower: f64,
    upper: f64,
    tolerance: f64,
) -> CalcStatus {
    integrate_job_init_policy(context, context_size, abi_version, engine,
        expression, lower, upper, tolerance, false)
}

pub unsafe fn integrate_job_init_cw(
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    lower: f64,
    upper: f64,
    tolerance: f64,
) -> CalcStatus {
    integrate_job_init_policy(context, context_size, abi_version, engine,
        expression, lower, upper, tolerance, true)
}

pub unsafe fn integrate_job_init_cw_decimal(
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    lower: crate::decimal::Decimal,
    upper: crate::decimal::Decimal,
    tolerance: f64,
) -> CalcStatus {
    integrate_job_init_decimal_policy(context, context_size, abi_version,
        engine, expression, lower.to_f64(), upper.to_f64(), lower, upper,
        tolerance, true)
}

unsafe fn integrate_job_init_policy(
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    lower: f64,
    upper: f64,
    tolerance: f64,
    cw_range: bool,
) -> CalcStatus {
    let lower_decimal = match crate::decimal::Decimal::from_f64(lower) {
        Some(value) if !cw_range || value.is_within_cw_range() => value,
        Some(_) | None if cw_range => return CalcStatus::ErrorOverflow,
        _ => crate::decimal::Decimal::ZERO,
    };
    let upper_decimal = match crate::decimal::Decimal::from_f64(upper) {
        Some(value) if !cw_range || value.is_within_cw_range() => value,
        Some(_) | None if cw_range => return CalcStatus::ErrorOverflow,
        _ => crate::decimal::Decimal::ZERO,
    };
    integrate_job_init_decimal_policy(context, context_size, abi_version,
        engine, expression, lower, upper, lower_decimal, upper_decimal,
        tolerance, cw_range)
}

unsafe fn integrate_job_init_decimal_policy(
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    lower: f64,
    upper: f64,
    lower_decimal: crate::decimal::Decimal,
    upper_decimal: crate::decimal::Decimal,
    tolerance: f64,
    cw_range: bool,
) -> CalcStatus {
    let align = core::mem::align_of::<CwIntegrateJob>();
    if context.is_null()
        || context_size < core::mem::size_of::<CwIntegrateJob>()
        || (context as usize) % align != 0
        || abi_version != CALC_NUMERIC_JOB_ABI_VERSION
        || engine.is_null()
        || expression.is_null()
        || *expression == 0
        || !lower.is_finite()
        || !upper.is_finite()
        || !tolerance.is_finite()
        || tolerance < 1.0e-22
        || c_strlen(expression) >= 192
    {
        return CalcStatus::ErrorArgument;
    }
    if cw_range && (!lower_decimal.is_valid() || !upper_decimal.is_valid()) {
        return CalcStatus::ErrorArgument;
    }
    if cw_range && (!lower_decimal.is_within_cw_range() ||
                    !upper_decimal.is_within_cw_range()) {
        return CalcStatus::ErrorOverflow;
    }
    let mut job = CwIntegrateJob {
        abi_version,
        state: CW_SOLVE_JOB_RUNNING,
        stack_len: 0,
        panels: 0,
        status: CalcStatus::Ok,
        engine,
        expression,
        sign: 1.0,
        total: 0.0,
        total_decimal: crate::decimal::Decimal::ZERO,
        cw_range,
        stack: [CwIntegralInterval {
            lower: 0.0,
            upper: 0.0,
            lower_decimal: crate::decimal::Decimal::ZERO,
            upper_decimal: crate::decimal::Decimal::ZERO,
            tolerance: 0.0,
            depth: 0,
        }; CW_INTEGRATE_JOB_STACK],
    };
    let ordering = decimal_ordering(lower_decimal, upper_decimal);
    if ordering == core::cmp::Ordering::Equal {
        job.state = CW_SOLVE_JOB_COMPLETE;
    } else {
        let (a, b, a_decimal, b_decimal) = if ordering == core::cmp::Ordering::Less {
            (lower, upper, lower_decimal, upper_decimal)
        } else {
            job.sign = -1.0;
            (upper, lower, upper_decimal, lower_decimal)
        };
        job.stack[0] = CwIntegralInterval {
            lower: a,
            upper: b,
            lower_decimal: a_decimal,
            upper_decimal: b_decimal,
            tolerance,
            depth: 20,
        };
        job.stack_len = 1;
    }
    ptr::write(context as *mut CwIntegrateJob, job);
    CalcStatus::Ok
}

fn decimal_ordering(
    left: crate::decimal::Decimal,
    right: crate::decimal::Decimal,
) -> core::cmp::Ordering {
    use core::cmp::Ordering;
    match (left.sign, right.sign) {
        (0, 0) => Ordering::Equal,
        (0, 2) => Ordering::Greater,
        (2, 0) => Ordering::Less,
        (0, _) => Ordering::Less,
        (_, 0) => Ordering::Greater,
        (1, 2) => Ordering::Greater,
        (2, 1) => Ordering::Less,
        (1, 1) => left.compare_magnitude(right),
        (2, 2) => left.compare_magnitude(right).reverse(),
        _ => Ordering::Equal,
    }
}
unsafe fn integrate_job_from_context(
    context: *mut c_void,
) -> Result<&'static mut CwIntegrateJob, CalcStatus> {
    if context.is_null() || (context as usize) % core::mem::align_of::<CwIntegrateJob>() != 0 {
        return Err(CalcStatus::ErrorArgument);
    }
    let job = &mut *(context as *mut CwIntegrateJob);
    if job.abi_version != CALC_NUMERIC_JOB_ABI_VERSION
        || job.engine.is_null()
        || job.expression.is_null()
        || *job.expression == 0
    {
        return Err(CalcStatus::ErrorArgument);
    }
    Ok(job)
}
pub unsafe fn integrate_job_step(
    context: *mut c_void,
    panel_budget: u16,
    state_out: *mut u8,
) -> CalcStatus {
    if panel_budget == 0 || state_out.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let job = match integrate_job_from_context(context) {
        Ok(v) => v,
        Err(e) => return e,
    };
    if job.state == CW_SOLVE_JOB_CANCELLED {
        *state_out = job.state;
        return CalcStatus::ErrorCancelled;
    }
    if job.state == CW_SOLVE_JOB_FAILED {
        *state_out = job.state;
        return job.status;
    }
    if job.state == CW_SOLVE_JOB_COMPLETE {
        *state_out = job.state;
        return CalcStatus::Ok;
    }
    for _ in 0..panel_budget {
        if job.stack_len == 0 {
            break;
        }
        if job.panels >= 4096 {
            job.state = CW_SOLVE_JOB_FAILED;
            job.status = CalcStatus::ErrorNotConverged;
            break;
        }
        job.stack_len -= 1;
        let interval = job.stack[job.stack_len as usize];
        job.panels += 1;
        let (estimate, error, decimal_estimate, decimal_error) = if job.cw_range {
            match gauss_kronrod_15_cw_decimal(job.engine, job.expression,
                                              interval.lower_decimal,
                                              interval.upper_decimal) {
                Ok((value, error)) =>
                    (value.to_f64(), error.to_f64(), Some(value), Some(error)),
                Err(error) => {
                    job.state = CW_SOLVE_JOB_FAILED;
                    job.status = error;
                    break;
                }
            }
        } else {
            match gauss_kronrod_15(job.engine, job.expression, interval.lower,
                                   interval.upper, false) {
                Ok((value, error)) => (value, error, None, None),
                Err(error) => {
                    job.state = CW_SOLVE_JOB_FAILED;
                    job.status = error;
                    break;
                }
            }
        };
        let accepted = if let Some(error_decimal) = decimal_error {
            match crate::decimal::Decimal::from_f64(interval.tolerance) {
                Some(tolerance_decimal) => decimal_ordering(error_decimal,
                    tolerance_decimal) != core::cmp::Ordering::Greater,
                None => error <= interval.tolerance,
            }
        } else {
            error <= interval.tolerance
        };
        if accepted {
            if let Some(decimal_estimate) = decimal_estimate {
                let Some(mut total) = job.total_decimal.add(decimal_estimate) else {
                    job.state = CW_SOLVE_JOB_FAILED;
                    job.status = CalcStatus::ErrorOverflow;
                    break;
                };
                if total.round_precision(crate::decimal::DECIMAL_CW_DIGITS).is_none() ||
                    !total.is_within_cw_range() {
                    job.state = CW_SOLVE_JOB_FAILED;
                    job.status = CalcStatus::ErrorOverflow;
                    break;
                }
                job.total_decimal = total;
                job.total = total.to_f64();
            } else {
                job.total += estimate;
            }
            continue;
        }
        if interval.depth == 0 || job.stack_len as usize + 2 > CW_INTEGRATE_JOB_STACK {
            job.state = CW_SOLVE_JOB_FAILED;
            job.status = CalcStatus::ErrorNotConverged;
            break;
        }
        let middle = 0.5 * (interval.lower + interval.upper);
        let middle_decimal = if job.cw_range {
            let two = crate::decimal::Decimal::from_i64(2);
            let lower_half = interval.lower_decimal.divide(two);
            let upper_half = interval.upper_decimal.divide(two);
            let Some(middle) = lower_half.and_then(|lower| upper_half.and_then(
                |upper| lower.add(upper))) else {
                job.state = CW_SOLVE_JOB_FAILED;
                job.status = CalcStatus::ErrorOverflow;
                break;
            };
            middle
        } else {
            crate::decimal::Decimal::from_f64(middle)
                .unwrap_or(crate::decimal::Decimal::ZERO)
        };
        if job.cw_range && (middle_decimal == interval.lower_decimal ||
                            middle_decimal == interval.upper_decimal) {
            job.state = CW_SOLVE_JOB_FAILED;
            job.status = CalcStatus::ErrorNotConverged;
            break;
        }
        let middle = if job.cw_range { middle_decimal.to_f64() } else { middle };
        let child_tol = interval.tolerance * 0.5;
        let depth = interval.depth - 1;
        let n = job.stack_len as usize;
        job.stack[n] = CwIntegralInterval {
            lower: middle,
            upper: interval.upper,
            lower_decimal: middle_decimal,
            upper_decimal: interval.upper_decimal,
            tolerance: child_tol,
            depth,
        };
        job.stack[n + 1] = CwIntegralInterval {
            lower: interval.lower,
            upper: middle,
            lower_decimal: interval.lower_decimal,
            upper_decimal: middle_decimal,
            tolerance: child_tol,
            depth,
        };
        job.stack_len += 2;
    }
    if job.state == CW_SOLVE_JOB_RUNNING && job.stack_len == 0 {
        if job.cw_range {
            if job.sign < 0.0 { job.total_decimal = job.total_decimal.negate(); }
            job.total = job.total_decimal.to_f64();
            crate::decimal::sync_engine_answer_decimal(&mut *job.engine,
                                                       job.total_decimal);
        } else {
            job.total *= job.sign;
            crate::decimal::sync_engine_answer(&mut *job.engine, job.total);
        }
        job.state = CW_SOLVE_JOB_COMPLETE;
    }
    *state_out = job.state;
    if job.state == CW_SOLVE_JOB_FAILED {
        job.status
    } else {
        CalcStatus::Ok
    }
}
pub unsafe fn integrate_job_cancel(context: *mut c_void) -> CalcStatus {
    let job = match integrate_job_from_context(context) {
        Ok(v) => v,
        Err(e) => return e,
    };
    if job.state == CW_SOLVE_JOB_RUNNING {
        job.state = CW_SOLVE_JOB_CANCELLED;
        job.status = CalcStatus::ErrorCancelled;
    }
    CalcStatus::Ok
}
pub unsafe fn integrate_job_result(
    context: *mut c_void,
    state_out: *mut u8,
    panels_out: *mut u16,
    status_out: *mut CalcStatus,
    value_out: *mut f64,
) -> CalcStatus {
    if state_out.is_null() || panels_out.is_null() || status_out.is_null() || value_out.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let job = match integrate_job_from_context(context) {
        Ok(v) => v,
        Err(e) => return e,
    };
    *state_out = job.state;
    *panels_out = job.panels;
    *status_out = job.status;
    *value_out = if job.state == CW_SOLVE_JOB_COMPLETE {
        job.total
    } else {
        job.total * job.sign
    };
    CalcStatus::Ok
}

pub unsafe fn integrate_job_decimal_result(
    context: *mut c_void,
    value_out: *mut crate::decimal::Decimal,
) -> CalcStatus {
    if value_out.is_null() { return CalcStatus::ErrorArgument; }
    let job = match integrate_job_from_context(context) {
        Ok(job) => job,
        Err(status) => return status,
    };
    if !job.cw_range { return CalcStatus::ErrorUnsupported; }
    if job.state != CW_SOLVE_JOB_COMPLETE {
        return match job.state {
            CW_SOLVE_JOB_CANCELLED => CalcStatus::ErrorCancelled,
            CW_SOLVE_JOB_FAILED => job.status,
            _ => CalcStatus::ErrorArgument,
        };
    }
    *value_out = job.total_decimal;
    CalcStatus::Ok
}

#[repr(C)]
#[derive(Clone, Copy)]
struct CwIntegralDecimalIntervalV1 {
    lower: crate::decimal::Decimal,
    upper: crate::decimal::Decimal,
    tolerance: crate::decimal::Decimal,
    depth: u8,
    reserved: [u8; 3],
}

#[repr(C)]
pub struct CwIntegrateDecimalJobV1 {
    abi_version: u32,
    state: u8,
    stack_len: u8,
    panels: u16,
    status: CalcStatus,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    negative: bool,
    total: crate::decimal::Decimal,
    stack: [CwIntegralDecimalIntervalV1; CW_INTEGRATE_JOB_STACK],
}

pub unsafe fn integrate_job_init_cw_decimal_v1(
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    lower: crate::decimal::Decimal,
    upper: crate::decimal::Decimal,
    tolerance: crate::decimal::Decimal,
) -> CalcStatus {
    use crate::decimal::Decimal;
    if context.is_null()
        || context_size < core::mem::size_of::<CwIntegrateDecimalJobV1>()
        || (context as usize) % core::mem::align_of::<CwIntegrateDecimalJobV1>() != 0
        || abi_version != CALC_INTEGRATE_DECIMAL_JOB_ABI_VERSION
        || engine.is_null()
        || expression.is_null()
        || *expression == 0
        || c_strlen(expression) >= 192
        || !lower.is_valid()
        || !upper.is_valid()
        || !tolerance.is_valid()
        || !lower.is_within_cw_range()
        || !upper.is_within_cw_range()
        || !tolerance.is_within_cw_range()
        || tolerance.sign != 1
    {
        return CalcStatus::ErrorArgument;
    }
    let minimum = match Decimal::parse(b"1e-22") {
        Some(value) => value,
        None => return CalcStatus::ErrorArgument,
    };
    if decimal_ordering(tolerance, minimum) == core::cmp::Ordering::Less {
        return CalcStatus::ErrorArgument;
    }
    let mut job = CwIntegrateDecimalJobV1 {
        abi_version,
        state: CW_SOLVE_JOB_RUNNING,
        stack_len: 0,
        panels: 0,
        status: CalcStatus::Ok,
        engine,
        expression,
        negative: false,
        total: Decimal::ZERO,
        stack: [CwIntegralDecimalIntervalV1 {
            lower: Decimal::ZERO,
            upper: Decimal::ZERO,
            tolerance: Decimal::ZERO,
            depth: 0,
            reserved: [0; 3],
        }; CW_INTEGRATE_JOB_STACK],
    };
    match decimal_ordering(lower, upper) {
        core::cmp::Ordering::Equal => {}
        core::cmp::Ordering::Less => {
            job.stack[0] = CwIntegralDecimalIntervalV1 {
                lower,
                upper,
                tolerance,
                depth: 20,
                reserved: [0; 3],
            };
            job.stack_len = 1;
        }
        core::cmp::Ordering::Greater => {
            job.negative = true;
            job.stack[0] = CwIntegralDecimalIntervalV1 {
                lower: upper,
                upper: lower,
                tolerance,
                depth: 20,
                reserved: [0; 3],
            };
            job.stack_len = 1;
        }
    }
    ptr::write(context as *mut CwIntegrateDecimalJobV1, job);
    CalcStatus::Ok
}

unsafe fn integrate_decimal_job_from_context_v1(
    context: *mut c_void,
) -> Result<&'static mut CwIntegrateDecimalJobV1, CalcStatus> {
    if context.is_null()
        || (context as usize) % core::mem::align_of::<CwIntegrateDecimalJobV1>() != 0
    {
        return Err(CalcStatus::ErrorArgument);
    }
    let job = &mut *(context as *mut CwIntegrateDecimalJobV1);
    if job.abi_version != CALC_INTEGRATE_DECIMAL_JOB_ABI_VERSION
        || job.engine.is_null()
        || job.expression.is_null()
        || *job.expression == 0
    {
        return Err(CalcStatus::ErrorArgument);
    }
    Ok(job)
}

pub unsafe fn integrate_job_step_cw_decimal_v1(
    context: *mut c_void,
    panel_budget: u16,
    state_out: *mut u8,
) -> CalcStatus {
    use crate::decimal::Decimal;
    if panel_budget == 0 || state_out.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let job = match integrate_decimal_job_from_context_v1(context) {
        Ok(job) => job,
        Err(error) => return error,
    };
    match job.state {
        CW_SOLVE_JOB_CANCELLED => {
            *state_out = job.state;
            return CalcStatus::ErrorCancelled;
        }
        CW_SOLVE_JOB_FAILED => {
            *state_out = job.state;
            return job.status;
        }
        CW_SOLVE_JOB_COMPLETE => {
            *state_out = job.state;
            return CalcStatus::Ok;
        }
        _ => {}
    }
    let two = Decimal::from_i64(2);
    for _ in 0..panel_budget {
        if job.stack_len == 0 {
            job.state = CW_SOLVE_JOB_COMPLETE;
            break;
        }
        if job.panels >= 4096 {
            job.state = CW_SOLVE_JOB_FAILED;
            job.status = CalcStatus::ErrorNotConverged;
            break;
        }
        job.stack_len -= 1;
        let interval = job.stack[job.stack_len as usize];
        job.panels += 1;
        let (estimate, error) = match gauss_kronrod_15_cw_decimal(
            job.engine, job.expression, interval.lower, interval.upper)
        {
            Ok(result) => result,
            Err(status) => {
                job.state = CW_SOLVE_JOB_FAILED;
                job.status = status;
                break;
            }
        };
        if decimal_ordering(error, interval.tolerance) != core::cmp::Ordering::Greater {
            let Some(mut total) = job.total.add(estimate) else {
                job.state = CW_SOLVE_JOB_FAILED;
                job.status = CalcStatus::ErrorOverflow;
                break;
            };
            if total.round_precision(crate::decimal::DECIMAL_CW_DIGITS).is_none()
                || !total.is_within_cw_range()
            {
                job.state = CW_SOLVE_JOB_FAILED;
                job.status = CalcStatus::ErrorOverflow;
                break;
            }
            job.total = total;
            continue;
        }
        if interval.depth == 0 || job.stack_len as usize + 2 > CW_INTEGRATE_JOB_STACK {
            job.state = CW_SOLVE_JOB_FAILED;
            job.status = CalcStatus::ErrorNotConverged;
            break;
        }
        let (Some(lower_half), Some(upper_half)) =
            (interval.lower.divide(two), interval.upper.divide(two)) else {
                job.state = CW_SOLVE_JOB_FAILED;
                job.status = CalcStatus::ErrorOverflow;
                break;
            };
        let Some(middle) = lower_half.add(upper_half) else {
            job.state = CW_SOLVE_JOB_FAILED;
            job.status = CalcStatus::ErrorOverflow;
            break;
        };
        if middle == interval.lower || middle == interval.upper {
            job.state = CW_SOLVE_JOB_FAILED;
            job.status = CalcStatus::ErrorNotConverged;
            break;
        }
        let Some(child_tolerance) = interval.tolerance.divide(two) else {
            job.state = CW_SOLVE_JOB_FAILED;
            job.status = CalcStatus::ErrorOverflow;
            break;
        };
        let depth = interval.depth - 1;
        let index = job.stack_len as usize;
        job.stack[index] = CwIntegralDecimalIntervalV1 {
            lower: middle,
            upper: interval.upper,
            tolerance: child_tolerance,
            depth,
            reserved: [0; 3],
        };
        job.stack[index + 1] = CwIntegralDecimalIntervalV1 {
            lower: interval.lower,
            upper: middle,
            tolerance: child_tolerance,
            depth,
            reserved: [0; 3],
        };
        job.stack_len += 2;
    }
    if job.state == CW_SOLVE_JOB_RUNNING && job.stack_len == 0 {
        job.state = CW_SOLVE_JOB_COMPLETE;
    }
    if job.state == CW_SOLVE_JOB_COMPLETE {
        let result = if job.negative { job.total.negate() } else { job.total };
        crate::decimal::sync_engine_answer_decimal(&mut *job.engine, result);
    }
    *state_out = job.state;
    if job.state == CW_SOLVE_JOB_FAILED { job.status } else { CalcStatus::Ok }
}

pub unsafe fn integrate_job_cancel_cw_decimal_v1(context: *mut c_void) -> CalcStatus {
    let job = match integrate_decimal_job_from_context_v1(context) {
        Ok(job) => job,
        Err(error) => return error,
    };
    if job.state == CW_SOLVE_JOB_RUNNING {
        job.state = CW_SOLVE_JOB_CANCELLED;
        job.status = CalcStatus::ErrorCancelled;
    }
    CalcStatus::Ok
}

pub unsafe fn integrate_job_result_cw_decimal_v1(
    context: *mut c_void,
    state_out: *mut u8,
    panels_out: *mut u16,
    status_out: *mut CalcStatus,
    value_out: *mut f64,
) -> CalcStatus {
    if state_out.is_null() || panels_out.is_null() || status_out.is_null() ||
        value_out.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let job = match integrate_decimal_job_from_context_v1(context) {
        Ok(job) => job,
        Err(error) => return error,
    };
    *state_out = job.state;
    *panels_out = job.panels;
    *status_out = job.status;
    *value_out = if job.negative { job.total.negate().to_f64() }
        else { job.total.to_f64() };
    CalcStatus::Ok
}

pub unsafe fn integrate_job_decimal_result_cw_v1(
    context: *mut c_void,
    value_out: *mut crate::decimal::Decimal,
) -> CalcStatus {
    if value_out.is_null() { return CalcStatus::ErrorArgument; }
    let job = match integrate_decimal_job_from_context_v1(context) {
        Ok(job) => job,
        Err(error) => return error,
    };
    if job.state != CW_SOLVE_JOB_COMPLETE || job.status != CalcStatus::Ok {
        return match job.state {
            CW_SOLVE_JOB_CANCELLED => CalcStatus::ErrorCancelled,
            CW_SOLVE_JOB_FAILED => job.status,
            _ => CalcStatus::ErrorArgument,
        };
    }
    *value_out = if job.negative { job.total.negate() } else { job.total };
    CalcStatus::Ok
}

pub unsafe fn derivative(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    x: f64,
    result: *mut f64,
) -> CalcStatus {
    derivative_with_tolerance(engine, expression, x, 1.0e-16, result)
}
pub unsafe fn derivative_with_tolerance(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    x: f64,
    tolerance: f64,
    result: *mut f64,
) -> CalcStatus {
    if result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let mut job = CwDerivativeJob::empty();
    let context = &mut job as *mut CwDerivativeJob as *mut c_void;
    let status = derivative_job_init(
        context,
        core::mem::size_of::<CwDerivativeJob>(),
        CALC_NUMERIC_JOB_ABI_VERSION,
        engine,
        expression,
        x,
        tolerance,
    );
    if status != CalcStatus::Ok {
        return status;
    }
    let mut state = CW_SOLVE_JOB_IDLE;
    let status = derivative_job_step(context, 14, &mut state);
    if status != CalcStatus::Ok {
        return status;
    }
    let mut refinements = 0u8;
    let mut job_status = CalcStatus::Ok;
    derivative_job_result(
        context,
        &mut state,
        &mut refinements,
        &mut job_status,
        result,
    )
}

#[repr(C)]
pub struct CwDerivativeJob {
    abi_version: u32,
    state: u8,
    refinements: u8,
    have_previous: u8,
    status: CalcStatus,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    x: f64,
    tolerance: f64,
    h: f64,
    previous: f64,
    best: f64,
    best_error: f64,
    cw_range: bool,
}

impl CwDerivativeJob {
    fn empty() -> Self {
        Self {
            abi_version: 0,
            state: CW_SOLVE_JOB_IDLE,
            refinements: 0,
            have_previous: 0,
            status: CalcStatus::ErrorArgument,
            engine: ptr::null_mut(),
            expression: ptr::null(),
            x: 0.0,
            tolerance: 0.0,
            h: 0.0,
            previous: 0.0,
            best: 0.0,
            best_error: f64::INFINITY,
            cw_range: false,
        }
    }
}

pub unsafe fn derivative_job_init(
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    x: f64,
    tolerance: f64,
) -> CalcStatus {
    derivative_job_init_policy(context, context_size, abi_version, engine,
                               expression, x, tolerance, false)
}

pub unsafe fn derivative_job_init_cw(
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    x: f64,
    tolerance: f64,
) -> CalcStatus {
    derivative_job_init_policy(context, context_size, abi_version, engine,
                               expression, x, tolerance, true)
}

unsafe fn derivative_job_init_policy(
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    x: f64,
    tolerance: f64,
    cw_range: bool,
) -> CalcStatus {
    if context.is_null()
        || context_size < core::mem::size_of::<CwDerivativeJob>()
        || (context as usize) % core::mem::align_of::<CwDerivativeJob>() != 0
        || abi_version != CALC_NUMERIC_JOB_ABI_VERSION
        || engine.is_null()
        || expression.is_null()
        || *expression == 0
        || c_strlen(expression) >= 192
        || !x.is_finite()
        || !tolerance.is_finite()
        || tolerance < 1.0e-22
    {
        return CalcStatus::ErrorArgument;
    }
    let mut job = CwDerivativeJob::empty();
    job.abi_version = abi_version;
    job.state = CW_SOLVE_JOB_RUNNING;
    job.status = CalcStatus::Ok;
    job.engine = engine;
    job.expression = expression;
    job.x = x;
    job.tolerance = tolerance;
    job.h = 1.0e-2 * (c_fabs(x) + 1.0);
    job.cw_range = cw_range;
    ptr::write(context as *mut CwDerivativeJob, job);
    CalcStatus::Ok
}

unsafe fn derivative_job_from_context(
    context: *mut c_void,
) -> Result<&'static mut CwDerivativeJob, CalcStatus> {
    if context.is_null() || (context as usize) % core::mem::align_of::<CwDerivativeJob>() != 0 {
        return Err(CalcStatus::ErrorArgument);
    }
    let job = &mut *(context as *mut CwDerivativeJob);
    if job.abi_version != CALC_NUMERIC_JOB_ABI_VERSION
        || job.engine.is_null()
        || job.expression.is_null()
        || *job.expression == 0
    {
        return Err(CalcStatus::ErrorArgument);
    }
    Ok(job)
}

pub unsafe fn derivative_job_step(
    context: *mut c_void,
    refinement_budget: u8,
    state_out: *mut u8,
) -> CalcStatus {
    if refinement_budget == 0 || state_out.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let job = match derivative_job_from_context(context) {
        Ok(v) => v,
        Err(e) => return e,
    };
    if job.state == CW_SOLVE_JOB_CANCELLED {
        *state_out = job.state;
        return CalcStatus::ErrorCancelled;
    }
    if job.state == CW_SOLVE_JOB_FAILED {
        *state_out = job.state;
        return job.status;
    }
    if job.state == CW_SOLVE_JOB_COMPLETE {
        *state_out = job.state;
        return CalcStatus::Ok;
    }
    for _ in 0..refinement_budget {
        let mut p2 = 0.0;
        let mut p1 = 0.0;
        let mut m1 = 0.0;
        let mut m2 = 0.0;
        for (offset, value) in [
            (2.0 * job.h, &mut p2),
            (job.h, &mut p1),
            (-job.h, &mut m1),
            (-2.0 * job.h, &mut m2),
        ] {
            let sample_x = job.x + offset;
            if !sample_x.is_finite() {
                job.status = CalcStatus::ErrorDomain;
                break;
            }
            let status = evaluate_calculus_sample(job.engine, job.expression,
                sample_x, value, job.cw_range);
            if status != CalcStatus::Ok {
                job.status = status;
                break;
            }
        }
        if job.status != CalcStatus::Ok {
            job.state = CW_SOLVE_JOB_FAILED;
            break;
        }
        let estimate = (-p2 + 8.0 * p1 - 8.0 * m1 + m2) / (12.0 * job.h);
        if !estimate.is_finite() {
            job.state = CW_SOLVE_JOB_FAILED;
            job.status = CalcStatus::ErrorDomain;
            break;
        }
        if job.cw_range && !within_cw_real_range(estimate) {
            job.state = CW_SOLVE_JOB_FAILED;
            job.status = CalcStatus::ErrorOverflow;
            break;
        }
        job.refinements = job.refinements.saturating_add(1);
        if job.have_previous != 0 {
            let observed_error = c_fabs(estimate - job.previous) / 15.0;
            if observed_error < job.best_error {
                job.best = estimate;
                job.best_error = observed_error;
            } else {
                job.state = CW_SOLVE_JOB_COMPLETE;
                break;
            }
            let sample_scale = c_fabs(p2)
                .max(c_fabs(p1))
                .max(c_fabs(m1))
                .max(c_fabs(m2))
                .max(1.0);
            let roundoff_floor = 64.0 * DBL_EPSILON * sample_scale / job.h;
            if job.best_error <= job.tolerance.max(roundoff_floor) {
                job.state = CW_SOLVE_JOB_COMPLETE;
                break;
            }
        } else {
            job.best = estimate;
            job.have_previous = 1;
        }
        job.previous = estimate;
        job.h *= 0.5;
        if job.h == 0.0 || job.refinements >= 14 {
            job.state = CW_SOLVE_JOB_COMPLETE;
            break;
        }
    }
    if job.state == CW_SOLVE_JOB_COMPLETE {
        crate::decimal::sync_engine_answer(&mut *job.engine, job.best);
    }
    *state_out = job.state;
    if job.state == CW_SOLVE_JOB_FAILED {
        job.status
    } else {
        CalcStatus::Ok
    }
}

pub unsafe fn derivative_job_cancel(context: *mut c_void) -> CalcStatus {
    let job = match derivative_job_from_context(context) {
        Ok(v) => v,
        Err(e) => return e,
    };
    if job.state == CW_SOLVE_JOB_RUNNING {
        job.state = CW_SOLVE_JOB_CANCELLED;
        job.status = CalcStatus::ErrorCancelled;
    }
    CalcStatus::Ok
}

pub unsafe fn derivative_job_result(
    context: *mut c_void,
    state_out: *mut u8,
    refinements_out: *mut u8,
    status_out: *mut CalcStatus,
    value_out: *mut f64,
) -> CalcStatus {
    if state_out.is_null()
        || refinements_out.is_null()
        || status_out.is_null()
        || value_out.is_null()
    {
        return CalcStatus::ErrorArgument;
    }
    let job = match derivative_job_from_context(context) {
        Ok(v) => v,
        Err(e) => return e,
    };
    *state_out = job.state;
    *refinements_out = job.refinements;
    *status_out = job.status;
    *value_out = job.best;
    CalcStatus::Ok
}

/// Versioned CW derivative job retaining decimal sample coordinates, estimates
/// and its final result. The original binary64 job ABI remains unchanged.
#[repr(C)]
pub struct CwDerivativeDecimalJobV1 {
    abi_version: u32,
    state: u8,
    refinements: u8,
    have_previous: u8,
    have_error: u8,
    status: CalcStatus,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    x: crate::decimal::Decimal,
    tolerance: crate::decimal::Decimal,
    h: crate::decimal::Decimal,
    previous: crate::decimal::Decimal,
    best: crate::decimal::Decimal,
    best_error: crate::decimal::Decimal,
}

pub unsafe fn derivative_decimal_job_init_v1(
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    x: crate::decimal::Decimal,
    tolerance: crate::decimal::Decimal,
) -> CalcStatus {
    use crate::decimal::Decimal;
    let Some(minimum_tolerance) = Decimal::parse(b"1e-22") else {
        return CalcStatus::ErrorArgument;
    };
    if context.is_null()
        || context_size < core::mem::size_of::<CwDerivativeDecimalJobV1>()
        || (context as usize) % core::mem::align_of::<CwDerivativeDecimalJobV1>() != 0
        || abi_version != CALC_DERIVATIVE_DECIMAL_JOB_ABI_VERSION
        || engine.is_null()
        || expression.is_null()
        || *expression == 0
        || c_strlen(expression) >= 192
        || !x.is_valid()
        || !x.is_within_cw_range()
        || !tolerance.is_valid()
        || tolerance.sign != 1
        || !tolerance.is_within_cw_range()
        || decimal_ordering(tolerance, minimum_tolerance) == core::cmp::Ordering::Less
    {
        return CalcStatus::ErrorArgument;
    }
    let one = Decimal::from_i64(1);
    let Some(step) = Decimal::parse(b"0.01") else {
        return CalcStatus::ErrorArgument;
    };
    let Some(h) = x.absolute().add(one).and_then(|scale| scale.multiply(step)) else {
        return CalcStatus::ErrorOverflow;
    };
    if h.is_zero() {
        return CalcStatus::ErrorDomain;
    }
    ptr::write(context as *mut CwDerivativeDecimalJobV1,
        CwDerivativeDecimalJobV1 {
            abi_version,
            state: CW_SOLVE_JOB_RUNNING,
            refinements: 0,
            have_previous: 0,
            have_error: 0,
            status: CalcStatus::Ok,
            engine,
            expression,
            x,
            tolerance,
            h,
            previous: Decimal::ZERO,
            best: Decimal::ZERO,
            best_error: Decimal::ZERO,
        });
    CalcStatus::Ok
}

unsafe fn derivative_decimal_job_from_context_v1(
    context: *mut c_void,
) -> Result<&'static mut CwDerivativeDecimalJobV1, CalcStatus> {
    if context.is_null() ||
        (context as usize) % core::mem::align_of::<CwDerivativeDecimalJobV1>() != 0 {
        return Err(CalcStatus::ErrorArgument);
    }
    let job = &mut *(context as *mut CwDerivativeDecimalJobV1);
    if job.abi_version != CALC_DERIVATIVE_DECIMAL_JOB_ABI_VERSION
        || job.engine.is_null()
        || job.expression.is_null()
        || *job.expression == 0
    {
        return Err(CalcStatus::ErrorArgument);
    }
    Ok(job)
}

pub unsafe fn derivative_decimal_job_step_v1(
    context: *mut c_void,
    refinement_budget: u8,
    state_out: *mut u8,
) -> CalcStatus {
    use crate::decimal::Decimal;
    if refinement_budget == 0 || state_out.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let job = match derivative_decimal_job_from_context_v1(context) {
        Ok(job) => job,
        Err(error) => return error,
    };
    if job.state != CW_SOLVE_JOB_RUNNING {
        *state_out = job.state;
        return match job.state {
            CW_SOLVE_JOB_FAILED => job.status,
            CW_SOLVE_JOB_CANCELLED => CalcStatus::ErrorCancelled,
            _ => CalcStatus::Ok,
        };
    }
    let two = Decimal::from_i64(2);
    let eight = Decimal::from_i64(8);
    let twelve = Decimal::from_i64(12);
    let fifteen = Decimal::from_i64(15);
    let Some(roundoff_factor) = Decimal::parse(b"6.4e-21") else {
        return CalcStatus::ErrorArgument;
    };
    for _ in 0..refinement_budget {
        let Some(twice_h) = job.h.multiply(two) else {
            job.status = CalcStatus::ErrorOverflow;
            job.state = CW_SOLVE_JOB_FAILED;
            break;
        };
        let Some(x_p2) = job.x.add(twice_h) else {
            job.status = CalcStatus::ErrorOverflow;
            job.state = CW_SOLVE_JOB_FAILED;
            break;
        };
        let Some(x_p1) = job.x.add(job.h) else {
            job.status = CalcStatus::ErrorOverflow;
            job.state = CW_SOLVE_JOB_FAILED;
            break;
        };
        let Some(x_m1) = job.x.subtract(job.h) else {
            job.status = CalcStatus::ErrorOverflow;
            job.state = CW_SOLVE_JOB_FAILED;
            break;
        };
        let Some(x_m2) = job.x.subtract(twice_h) else {
            job.status = CalcStatus::ErrorOverflow;
            job.state = CW_SOLVE_JOB_FAILED;
            break;
        };
        let p2 = match evaluate_calculus_sample_decimal(job.engine,
            job.expression, x_p2) {
            Ok(value) => value,
            Err(error) => {
                job.status = error;
                job.state = CW_SOLVE_JOB_FAILED;
                break;
            }
        };
        let p1 = match evaluate_calculus_sample_decimal(job.engine,
            job.expression, x_p1) {
            Ok(value) => value,
            Err(error) => {
                job.status = error;
                job.state = CW_SOLVE_JOB_FAILED;
                break;
            }
        };
        let m1 = match evaluate_calculus_sample_decimal(job.engine,
            job.expression, x_m1) {
            Ok(value) => value,
            Err(error) => {
                job.status = error;
                job.state = CW_SOLVE_JOB_FAILED;
                break;
            }
        };
        let m2 = match evaluate_calculus_sample_decimal(job.engine,
            job.expression, x_m2) {
            Ok(value) => value,
            Err(error) => {
                job.status = error;
                job.state = CW_SOLVE_JOB_FAILED;
                break;
            }
        };
        let Some(eight_p1) = p1.multiply(eight) else {
            job.status = CalcStatus::ErrorOverflow;
            job.state = CW_SOLVE_JOB_FAILED;
            break;
        };
        let Some(eight_m1) = m1.multiply(eight) else {
            job.status = CalcStatus::ErrorOverflow;
            job.state = CW_SOLVE_JOB_FAILED;
            break;
        };
        let Some(numerator) = p2.negate().add(eight_p1)
            .and_then(|sum| sum.subtract(eight_m1))
            .and_then(|sum| sum.add(m2)) else {
            job.status = CalcStatus::ErrorOverflow;
            job.state = CW_SOLVE_JOB_FAILED;
            break;
        };
        let Some(denominator) = job.h.multiply(twelve) else {
            job.status = CalcStatus::ErrorOverflow;
            job.state = CW_SOLVE_JOB_FAILED;
            break;
        };
        let Some(mut estimate) = numerator.divide(denominator) else {
            job.status = CalcStatus::ErrorDomain;
            job.state = CW_SOLVE_JOB_FAILED;
            break;
        };
        if estimate.round_precision(crate::decimal::DECIMAL_CW_DIGITS).is_none()
            || !estimate.is_within_cw_range()
        {
            job.status = CalcStatus::ErrorOverflow;
            job.state = CW_SOLVE_JOB_FAILED;
            break;
        }
        job.refinements = job.refinements.saturating_add(1);
        if job.have_previous != 0 {
            let Some(observed_error_decimal) = estimate.subtract(job.previous)
                .map(Decimal::absolute)
                .and_then(|difference| difference.divide(fifteen)) else {
                job.status = CalcStatus::ErrorOverflow;
                job.state = CW_SOLVE_JOB_FAILED;
                break;
            };
            if job.have_error == 0 || decimal_ordering(observed_error_decimal,
                    job.best_error) == core::cmp::Ordering::Less {
                job.best = estimate;
                job.best_error = observed_error_decimal;
                job.have_error = 1;
            } else {
                job.state = CW_SOLVE_JOB_COMPLETE;
                break;
            }
            let mut sample_scale = p2.absolute();
            for sample in [p1.absolute(), m1.absolute(), m2.absolute(), Decimal::from_i64(1)] {
                if decimal_ordering(sample, sample_scale) == core::cmp::Ordering::Greater {
                    sample_scale = sample;
                }
            }
            let Some(roundoff_floor) = sample_scale.multiply(roundoff_factor)
                .and_then(|floor| floor.divide(job.h)) else {
                job.status = CalcStatus::ErrorOverflow;
                job.state = CW_SOLVE_JOB_FAILED;
                break;
            };
            let stop_tolerance = if decimal_ordering(job.tolerance, roundoff_floor)
                == core::cmp::Ordering::Greater { job.tolerance } else { roundoff_floor };
            if decimal_ordering(job.best_error, stop_tolerance) != core::cmp::Ordering::Greater {
                job.state = CW_SOLVE_JOB_COMPLETE;
                break;
            }
        } else {
            job.best = estimate;
            job.have_previous = 1;
        }
        job.previous = estimate;
        let Some(next_h) = job.h.divide(two) else {
            job.status = CalcStatus::ErrorOverflow;
            job.state = CW_SOLVE_JOB_FAILED;
            break;
        };
        job.h = next_h;
        if job.h.is_zero() || job.refinements >= 14 {
            job.state = CW_SOLVE_JOB_COMPLETE;
            break;
        }
    }
    if job.state == CW_SOLVE_JOB_COMPLETE {
        crate::decimal::sync_engine_answer_decimal(&mut *job.engine, job.best);
    }
    *state_out = job.state;
    if job.state == CW_SOLVE_JOB_FAILED { job.status } else { CalcStatus::Ok }
}

pub unsafe fn derivative_decimal_job_cancel_v1(context: *mut c_void) -> CalcStatus {
    let job = match derivative_decimal_job_from_context_v1(context) {
        Ok(job) => job,
        Err(error) => return error,
    };
    if job.state == CW_SOLVE_JOB_RUNNING {
        job.state = CW_SOLVE_JOB_CANCELLED;
        job.status = CalcStatus::ErrorCancelled;
    }
    CalcStatus::Ok
}

pub unsafe fn derivative_decimal_job_result_v1(
    context: *mut c_void,
    state_out: *mut u8,
    refinements_out: *mut u8,
    status_out: *mut CalcStatus,
    value_out: *mut f64,
) -> CalcStatus {
    if state_out.is_null() || refinements_out.is_null() || status_out.is_null() ||
        value_out.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let job = match derivative_decimal_job_from_context_v1(context) {
        Ok(job) => job,
        Err(error) => return error,
    };
    *state_out = job.state;
    *refinements_out = job.refinements;
    *status_out = job.status;
    *value_out = job.best.to_f64();
    CalcStatus::Ok
}

pub unsafe fn derivative_decimal_job_decimal_result_v1(
    context: *mut c_void,
    value_out: *mut crate::decimal::Decimal,
) -> CalcStatus {
    if value_out.is_null() { return CalcStatus::ErrorArgument; }
    let job = match derivative_decimal_job_from_context_v1(context) {
        Ok(job) => job,
        Err(error) => return error,
    };
    if job.state != CW_SOLVE_JOB_COMPLETE || job.status != CalcStatus::Ok {
        return CalcStatus::ErrorArgument;
    }
    *value_out = job.best;
    CalcStatus::Ok
}

#[repr(C)]
pub struct CwSumProductJob {
    abi_version: u32,
    state: u8,
    product: u8,
    cw_range: bool,
    reserved: u8,
    iterations: u64,
    status: CalcStatus,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    lower: i64,
    upper: i64,
    current: i64,
    value: f64,
    decimal_value: crate::decimal::Decimal,
}

impl CwSumProductJob {
    fn empty() -> Self {
        Self {
            abi_version: 0,
            state: CW_SOLVE_JOB_IDLE,
            product: 0,
            cw_range: false,
            reserved: 0,
            iterations: 0,
            status: CalcStatus::ErrorArgument,
            engine: ptr::null_mut(),
            expression: ptr::null(),
            lower: 0,
            upper: 0,
            current: 0,
            value: 0.0,
            decimal_value: crate::decimal::Decimal::ZERO,
        }
    }
}

pub unsafe fn sum_product_job_init_cw(
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    lower: f64,
    upper: f64,
    product: bool,
) -> CalcStatus {
    if context.is_null()
        || context_size < core::mem::size_of::<CwSumProductJob>()
        || (context as usize) % core::mem::align_of::<CwSumProductJob>() != 0
        || abi_version != CALC_NUMERIC_JOB_ABI_VERSION
        || engine.is_null()
        || expression.is_null()
        || *expression == 0
        || c_strlen(expression) >= 192
        || !lower.is_finite()
        || !upper.is_finite()
        || lower != c_floor(lower)
        || upper != c_floor(upper)
        || upper < lower
        || lower <= -1.0e10
        || upper >= 1.0e10
    {
        return CalcStatus::ErrorArgument;
    }
    let mut job = CwSumProductJob::empty();
    job.abi_version = abi_version;
    job.state = CW_SOLVE_JOB_RUNNING;
    job.product = product as u8;
    job.cw_range = true;
    job.status = CalcStatus::Ok;
    job.engine = engine;
    job.expression = expression;
    job.lower = lower as i64;
    job.upper = upper as i64;
    job.current = job.lower;
    job.value = if product { 1.0 } else { 0.0 };
    job.decimal_value = crate::decimal::Decimal::from_i64(if product { 1 } else { 0 });
    ptr::write(context as *mut CwSumProductJob, job);
    CalcStatus::Ok
}

unsafe fn sum_product_job_from_context(
    context: *mut c_void,
) -> Result<&'static mut CwSumProductJob, CalcStatus> {
    if context.is_null() ||
        (context as usize) % core::mem::align_of::<CwSumProductJob>() != 0 {
        return Err(CalcStatus::ErrorArgument);
    }
    let job = &mut *(context as *mut CwSumProductJob);
    if job.abi_version != CALC_NUMERIC_JOB_ABI_VERSION
        || job.engine.is_null()
        || job.expression.is_null()
        || *job.expression == 0
    {
        return Err(CalcStatus::ErrorArgument);
    }
    Ok(job)
}

pub unsafe fn sum_product_job_step(
    context: *mut c_void,
    term_budget: u16,
    state_out: *mut u8,
) -> CalcStatus {
    if term_budget == 0 || state_out.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let job = match sum_product_job_from_context(context) {
        Ok(value) => value,
        Err(error) => return error,
    };
    if job.state != CW_SOLVE_JOB_RUNNING {
        *state_out = job.state;
        return match job.state {
            CW_SOLVE_JOB_CANCELLED => CalcStatus::ErrorCancelled,
            CW_SOLVE_JOB_FAILED => job.status,
            _ => CalcStatus::Ok,
        };
    }
    for _ in 0..term_budget {
        let expression_length = c_strlen(job.expression);
        let expression_bytes = core::slice::from_raw_parts(
            job.expression as *const u8, expression_length);
        let term_decimal = match crate::decimal::evaluate_simple_cw(
            expression_bytes, &*job.engine, true, job.current as f64) {
            crate::decimal::SimpleEvaluation::Value(value) => value,
            crate::decimal::SimpleEvaluation::Error(error) => {
                job.status = error;
                job.state = CW_SOLVE_JOB_FAILED;
                break;
            }
            crate::decimal::SimpleEvaluation::Unsupported => {
                // This is a CW compatibility job: converting an unsupported
                // term through binary64 would silently change both its value
                // and the precision contract of the decimal accumulator.
                // Keep the operation atomic and leave Ans untouched instead.
                job.status = CalcStatus::ErrorUnsupported;
                job.state = CW_SOLVE_JOB_FAILED;
                break;
            }
        };
        let combined = if job.product != 0 {
            job.decimal_value.multiply(term_decimal)
        } else {
            job.decimal_value.add(term_decimal)
        };
        let Some(mut decimal_value) = combined else {
            job.status = CalcStatus::ErrorOverflow;
            job.state = CW_SOLVE_JOB_FAILED;
            break;
        };
        if decimal_value.round_precision(crate::decimal::DECIMAL_CW_DIGITS).is_none() ||
            (job.cw_range && !decimal_value.is_within_cw_range()) {
            job.status = CalcStatus::ErrorOverflow;
            job.state = CW_SOLVE_JOB_FAILED;
            break;
        }
        job.decimal_value = decimal_value;
        job.value = decimal_value.to_f64();
        job.iterations = job.iterations.saturating_add(1);
        if job.current == job.upper {
            job.state = CW_SOLVE_JOB_COMPLETE;
            break;
        }
        job.current += 1;
    }
    if job.state == CW_SOLVE_JOB_COMPLETE {
        (*job.engine).ans = job.value;
        (*job.engine).complex_ans = CalcComplex::new(job.value, 0.0);
        (*job.engine).decimal_ans = job.decimal_value;
        (*job.engine).decimal_valid_mask |= crate::decimal::DECIMAL_ANS_VALID;
    }
    *state_out = job.state;
    match job.state {
        CW_SOLVE_JOB_CANCELLED => CalcStatus::ErrorCancelled,
        CW_SOLVE_JOB_FAILED => job.status,
        _ => CalcStatus::Ok,
    }
}

pub unsafe fn sum_product_job_cancel(context: *mut c_void) -> CalcStatus {
    let job = match sum_product_job_from_context(context) {
        Ok(value) => value,
        Err(error) => return error,
    };
    if job.state == CW_SOLVE_JOB_RUNNING {
        job.state = CW_SOLVE_JOB_CANCELLED;
        job.status = CalcStatus::ErrorCancelled;
    }
    CalcStatus::Ok
}

pub unsafe fn sum_product_job_result(
    context: *mut c_void,
    state_out: *mut u8,
    iterations_out: *mut u64,
    status_out: *mut CalcStatus,
    value_out: *mut f64,
) -> CalcStatus {
    if state_out.is_null() || iterations_out.is_null() ||
        status_out.is_null() || value_out.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let job = match sum_product_job_from_context(context) {
        Ok(value) => value,
        Err(error) => return error,
    };
    *state_out = job.state;
    *iterations_out = job.iterations;
    *status_out = job.status;
    *value_out = job.value;
    CalcStatus::Ok
}

pub unsafe fn sum_product_job_decimal_result(
    context: *mut c_void,
    value_out: *mut crate::decimal::Decimal,
) -> CalcStatus {
    if value_out.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let job = match sum_product_job_from_context(context) {
        Ok(value) => value,
        Err(error) => return error,
    };
    if job.state != CW_SOLVE_JOB_COMPLETE {
        return if job.state == CW_SOLVE_JOB_FAILED ||
            job.state == CW_SOLVE_JOB_CANCELLED { job.status }
            else { CalcStatus::ErrorArgument };
    }
    *value_out = job.decimal_value;
    CalcStatus::Ok
}
pub fn solve_linear(
    dimension: u8,
    coefficients: &[[f64; 4]; 4],
    constants: &[f64; 4],
    solution: &mut [f64; 4],
) -> CalcStatus {
    let mut a = [[0.0f64; 5]; 4];
    if dimension < 2 || dimension > 4 {
        return CalcStatus::ErrorArgument;
    }
    for row in 0..dimension as usize {
        for column in 0..dimension as usize {
            a[row][column] = coefficients[row][column];
        }
        a[row][dimension as usize] = constants[row];
    }
    let dimension = dimension as usize;
    for column in 0..dimension {
        let mut best = c_fabs(a[column][column]);
        let mut pivot = column;
        for row in column + 1..dimension {
            if c_fabs(a[row][column]) > best {
                best = c_fabs(a[row][column]);
                pivot = row;
            }
        }
        if best < CALC_EPSILON {
            return CalcStatus::ErrorSingular;
        }
        if pivot != column {
            for row in column..=dimension {
                a.swap_indices(column, row, pivot, row);
            }
        }
        for row in column + 1..dimension {
            let factor = a[row][column] / a[column][column];
            for k in column..=dimension {
                a[row][k] -= factor * a[column][k];
            }
        }
    }
    for row in (0..dimension).rev() {
        let mut sum = a[row][dimension];
        for column in row + 1..dimension {
            sum -= a[row][column] * solution[column];
        }
        solution[row] = sum / a[row][row];
    }
    CalcStatus::Ok
}
impl SwapCells4 for [[f64; 5]; 4] {
    fn swap_indices(&mut self, r1: usize, c1: usize, r2: usize, c2: usize) {
        let temporary = self[r1][c1];
        self[r1][c1] = self[r2][c2];
        self[r2][c2] = temporary;
    }
}
trait SwapCells4 {
    fn swap_indices(&mut self, r1: usize, c1: usize, r2: usize, c2: usize);
}
pub unsafe fn solve_linear_system(
    engine: *mut CalculatorEngine,
    equations: &[*const c_char; 4],
    variables: &[c_char; 4],
    dimension: u8,
    solution: &mut [f64; 4],
) -> CalcStatus {
    let mut coefficients = [[0.0f64; 4]; 4];
    let mut constants = [0.0f64; 4];
    let zero = [0.0f64; 4];
    if engine.is_null() || dimension < 2 || dimension > 4 {
        return CalcStatus::ErrorArgument;
    }
    for equation_index in 0..dimension as usize {
        if equations[equation_index].is_null() {
            return CalcStatus::ErrorArgument;
        }
        let mut at_zero = 0.0;
        let status = evaluate_equation_with_variables(
            engine,
            equations[equation_index],
            variables.as_ptr(),
            zero.as_ptr(),
            dimension,
            &mut at_zero,
        );
        if status != CalcStatus::Ok {
            return status;
        }
        constants[equation_index] = -at_zero;
        for variable_index in 0..dimension as usize {
            let mut basis = [0.0f64; 4];
            let mut value = 0.0;
            basis[variable_index] = 1.0;
            let status = evaluate_equation_with_variables(
                engine,
                equations[equation_index],
                variables.as_ptr(),
                basis.as_ptr(),
                dimension,
                &mut value,
            );
            if status != CalcStatus::Ok {
                return status;
            }
            coefficients[equation_index][variable_index] = value - at_zero;
        }
        {
            let check = [0.25, -0.5, 0.75, -1.25];
            let mut actual = 0.0;
            let mut expected = -constants[equation_index];
            let status = evaluate_equation_with_variables(
                engine,
                equations[equation_index],
                variables.as_ptr(),
                check.as_ptr(),
                dimension,
                &mut actual,
            );
            if status != CalcStatus::Ok {
                return status;
            }
            for variable_index in 0..dimension as usize {
                expected += coefficients[equation_index][variable_index] * check[variable_index];
            }
            if c_fabs(actual - expected) > 1.0e-9 * (1.0 + c_fabs(actual)) {
                return CalcStatus::ErrorDomain;
            }
        }
    }
    solve_linear(dimension, &coefficients, &constants, solution)
}
fn polynomial_value(degree: u8, coefficients: &[f64; 5], x: CalcComplex) -> CalcComplex {
    let mut value = CalcComplex::new(coefficients[0], 0.0);
    for i in 1..=degree as usize {
        value = complex_add(
            complex_mul(value, x),
            CalcComplex::new(coefficients[i], 0.0),
        );
    }
    value
}
pub fn polynomial_roots(
    degree: u8,
    coefficients: &[f64; 5],
    roots: &mut [CalcComplex; CALC_ENGINE_MAX_ROOTS],
) -> CalcStatus {
    let mut normalized = [0.0f64; 5];
    let mut radius = 1.0;
    if degree < 1 || degree > 4 || c_fabs(coefficients[0]) < CALC_EPSILON {
        return CalcStatus::ErrorArgument;
    }
    for i in 0..=degree as usize {
        normalized[i] = coefficients[i] / coefficients[0];
    }
    for i in 1..=degree as usize {
        radius = c_fmax(radius, 1.0 + c_fabs(normalized[i]));
    }
    for i in 0..degree as usize {
        let angle = 2.0 * M_PI * i as f64 / degree as f64 + 0.173;
        roots[i] = CalcComplex::new(radius * c_cos(angle), radius * c_sin(angle));
    }
    let mut iteration = 0u32;
    while iteration < 4096 {
        let mut movement = 0.0;
        for i in 0..degree as usize {
            let mut denominator = CalcComplex::new(1.0, 0.0);
            let mut status = CalcStatus::Ok;
            for j in 0..degree as usize {
                if i != j {
                    denominator = complex_mul(denominator, complex_sub(roots[i], roots[j]));
                }
            }
            let delta = complex_div(
                polynomial_value(degree, &normalized, roots[i]),
                denominator,
                &mut status,
            );
            if status != CalcStatus::Ok {
                roots[i].real += 1e-7 * (i + 1) as f64;
                roots[i].imag += 1e-7 * (degree as usize - i) as f64;
                continue;
            }
            roots[i] = complex_sub(roots[i], delta);
            movement = c_fmax(movement, complex_abs_value(delta));
        }
        if movement < CALC_ROOT_EPSILON {
            break;
        }
        iteration += 1;
    }
    if iteration == 4096 {
        let mut maximum_residual = 0.0;
        for i in 0..degree as usize {
            maximum_residual = c_fmax(
                maximum_residual,
                complex_abs_value(polynomial_value(degree, &normalized, roots[i])),
            );
        }
        if maximum_residual > 1e-7 {
            return CalcStatus::ErrorNotConverged;
        }
    }
    for i in 0..degree as usize {
        for _ in 0..32u32 {
            let value = polynomial_value(degree, &normalized, roots[i]);
            let mut derivative = CalcComplex::new(degree as f64 * normalized[0], 0.0);
            let mut status = CalcStatus::Ok;
            for k in 1..degree as usize {
                derivative = complex_add(
                    complex_mul(derivative, roots[i]),
                    CalcComplex::new((degree as usize - k) as f64 * normalized[k], 0.0),
                );
            }
            if complex_abs_value(derivative) < 1e-14 {
                break;
            }
            let correction = complex_div(value, derivative, &mut status);
            if status != CalcStatus::Ok {
                break;
            }
            roots[i] = complex_sub(roots[i], correction);
            if complex_abs_value(correction) < 1e-10 {
                break;
            }
        }
    }
    for i in 0..degree as usize {
        if c_fabs(roots[i].imag) < 1.0e-9 {
            roots[i].imag = 0.0;
        }
    }
    for i in 0..degree as usize {
        for j in i + 1..degree as usize {
            if roots[j].real < roots[i].real
                || (roots[j].real == roots[i].real && roots[j].imag < roots[i].imag)
            {
                roots.swap(i, j);
            }
        }
    }
    CalcStatus::Ok
}
fn inequality_poly_value(degree: usize, coefficients: &[f64; 5], x: f64) -> f64 {
    let mut value = coefficients[0];
    for coefficient in coefficients.iter().take(degree + 1).skip(1) {
        value = value * x + *coefficient;
    }
    value
}

fn inequality_poly_error_bound(degree: usize, coefficients: &[f64; 5], x: f64) -> f64 {
    let magnitude = c_fabs(x);
    let mut bound = c_fabs(coefficients[0]);
    for coefficient in coefficients.iter().take(degree + 1).skip(1) {
        bound = bound * magnitude + c_fabs(*coefficient);
    }
    bound * (64.0 * f64::EPSILON)
}

fn inequality_value_is_zero(degree: usize, coefficients: &[f64; 5], x: f64) -> bool {
    c_fabs(inequality_poly_value(degree, coefficients, x)) <=
        inequality_poly_error_bound(degree, coefficients, x)
}

fn inequality_quadratic_discriminant(a: f64, b: f64, c: f64) -> f64 {
    let square = b * b;
    let square_error = c_fma(b, b, -square);
    let four_a = 4.0 * a;
    let product = four_a * c;
    let product_error = c_fma(four_a, c, -product);
    let difference = square - product;
    let correction = ((square - difference) - product) +
                     square_error - product_error;
    difference + correction
}

fn inequality_push_root(roots: &mut [f64; 4], count: &mut usize, root: f64) {
    let mut position = 0usize;
    while position < *count && roots[position] < root {
        position += 1;
    }
    let tolerance = 16.0 * f64::EPSILON * c_fmax(1.0, c_fabs(root));
    if (position < *count && c_fabs(roots[position] - root) <= tolerance) ||
        (position > 0 && c_fabs(roots[position - 1] - root) <= tolerance) ||
        *count >= roots.len() {
        return;
    }
    for index in (position..*count).rev() {
        roots[index + 1] = roots[index];
    }
    roots[position] = root;
    *count += 1;
}

fn inequality_bisect_root(
    degree: usize,
    coefficients: &[f64; 5],
    mut lower: f64,
    mut upper: f64,
    mut lower_value: f64,
) -> f64 {
    for _ in 0..128 {
        let middle = lower + (upper - lower) * 0.5;
        if middle == lower || middle == upper {
            break;
        }
        let middle_value = inequality_poly_value(degree, coefficients, middle);
        if middle_value == 0.0 {
            return middle;
        }
        if (middle_value < 0.0) == (lower_value < 0.0) {
            lower = middle;
            lower_value = middle_value;
        } else {
            upper = middle;
        }
    }
    lower + (upper - lower) * 0.5
}

/* Derivative-based isolation returns each distinct real root once. Repeated
   roots are detected at critical points using a floating-point evaluation
   bound; nearby distinct roots are not merged by a fixed absolute tolerance. */
fn inequality_real_roots(
    degree: usize,
    coefficients: &[f64; 5],
    roots: &mut [f64; 4],
) -> usize {
    let mut count = 0usize;
    if degree == 0 {
        return 0;
    }
    if degree == 1 {
        if coefficients[0] == 0.0 {
            return 0;
        }
        let root = -coefficients[1] / coefficients[0];
        if finite_number(root) {
            roots[0] = root;
            return 1;
        }
        return 0;
    }
    if degree == 2 {
        let a = coefficients[0];
        let b = coefficients[1];
        let c = coefficients[2];
        let discriminant = inequality_quadratic_discriminant(a, b, c);
        if discriminant < 0.0 {
            return 0;
        }
        if discriminant == 0.0 {
            roots[0] = -b / (2.0 * a);
            return if finite_number(roots[0]) { 1 } else { 0 };
        }
        let sqrt_discriminant = c_sqrt(discriminant);
        let q = -0.5 * (b + if b >= 0.0 { sqrt_discriminant } else { -sqrt_discriminant });
        let (first, second) = if q == 0.0 {
            let root = -b / (2.0 * a);
            (root, root)
        } else {
            (q / a, c / q)
        };
        roots[0] = c_fmin(first, second);
        roots[1] = c_fmax(first, second);
        return if finite_number(roots[0]) && finite_number(roots[1]) { 2 } else { 0 };
    }

    let mut derivative = [0.0f64; 5];
    for index in 0..degree {
        derivative[index] = coefficients[index] * (degree - index) as f64;
    }
    let mut critical = [0.0f64; 4];
    let critical_count = inequality_real_roots(degree - 1, &derivative, &mut critical);
    for point in critical.iter().take(critical_count) {
        if inequality_value_is_zero(degree, coefficients, *point) {
            inequality_push_root(roots, &mut count, *point);
        }
    }

    let mut bound = 1.0f64;
    for coefficient in coefficients.iter().take(degree + 1).skip(1) {
        let ratio = c_fabs(*coefficient / coefficients[0]);
        if !finite_number(ratio) {
            return count;
        }
        bound = c_fmax(bound, 1.0 + ratio);
    }
    let mut lower = -bound;
    let mut lower_value = inequality_poly_value(degree, coefficients, lower);
    for segment in 0..=critical_count {
        let upper = if segment == critical_count { bound } else { critical[segment] };
        let upper_value = inequality_poly_value(degree, coefficients, upper);
        if finite_number(lower_value) && finite_number(upper_value) &&
            !inequality_value_is_zero(degree, coefficients, lower) &&
            !inequality_value_is_zero(degree, coefficients, upper) &&
            ((lower_value < 0.0) != (upper_value < 0.0)) {
            let root = inequality_bisect_root(degree, coefficients, lower,
                                               upper, lower_value);
            inequality_push_root(roots, &mut count, root);
        }
        lower = upper;
        lower_value = upper_value;
    }
    count
}

fn inequality_root_multiplicity(
    degree: usize,
    coefficients: &[f64; 5],
    root: f64,
) -> usize {
    let mut current = *coefficients;
    let mut current_degree = degree;
    let mut multiplicity = 1usize;
    while current_degree > 1 {
        let mut derivative = [0.0f64; 5];
        for index in 0..current_degree {
            derivative[index] = current[index] *
                                (current_degree - index) as f64;
        }
        current_degree -= 1;
        if inequality_value_is_zero(current_degree, &derivative, root) {
            multiplicity += 1;
            current = derivative;
        } else {
            break;
        }
    }
    multiplicity
}

pub fn solve_inequality(
    degree: u8,
    coefficients: &[f64; 5],
    relation: CalcRelation,
    solution: &mut CalcInequalitySolution,
) -> CalcStatus {
    let mut effective_degree = degree as usize;
    let mut scaled = [0.0f64; 5];
    let mut real_roots = [0.0f64; 4];
    let mut root_count = 0usize;
    if degree < 1 || degree > 4 {
        return CalcStatus::ErrorArgument;
    }
    for coefficient in coefficients.iter().take(degree as usize + 1) {
        if !finite_number(*coefficient) {
            return CalcStatus::ErrorOverflow;
        }
    }
    while effective_degree > 0 && coefficients[degree as usize - effective_degree] == 0.0 {
        effective_degree -= 1;
    }
    *solution = unsafe { core::mem::zeroed() };
    if effective_degree == 0 {
        let constant = coefficients[degree as usize];
        let accepted = match relation {
            CalcRelation::Less => constant < 0.0,
            CalcRelation::LessEqual => constant <= 0.0,
            CalcRelation::Greater => constant > 0.0,
            CalcRelation::GreaterEqual => constant >= 0.0,
        };
        solution.all_real = accepted;
        solution.empty = !accepted;
        return CalcStatus::Ok;
    }

    let start = degree as usize - effective_degree;
    let leading = coefficients[start];
    if !finite_number(leading) || leading == 0.0 {
        return CalcStatus::ErrorArgument;
    }
    let mut max_ratio = 0.0f64;
    for index in 0..=effective_degree {
        let coefficient = coefficients[start + index];
        if !finite_number(coefficient) {
            return CalcStatus::ErrorOverflow;
        }
        max_ratio = c_fmax(max_ratio, c_fabs(coefficient / leading));
    }
    if !finite_number(max_ratio) {
        return CalcStatus::ErrorOverflow;
    }
    let variable_scale = 1.0 + max_ratio;
    if !finite_number(variable_scale) {
        return CalcStatus::ErrorOverflow;
    }
    let log_scale = c_log10(variable_scale);
    let mut max_log = -f64::INFINITY;
    for index in 0..=effective_degree {
        let coefficient = coefficients[start + index];
        if coefficient != 0.0 {
            let log_value = c_log10(c_fabs(coefficient)) +
                (effective_degree - index) as f64 * log_scale;
            max_log = c_fmax(max_log, log_value);
        }
    }
    for index in 0..=effective_degree {
        let coefficient = coefficients[start + index];
        if coefficient != 0.0 {
            let log_value = c_log10(c_fabs(coefficient)) +
                (effective_degree - index) as f64 * log_scale;
            let magnitude = c_pow(10.0, log_value - max_log);
            scaled[index] = if coefficient < 0.0 { -magnitude } else { magnitude };
        }
    }

    if effective_degree == 2 {
        let coefficient_scale = c_fmax(c_fabs(coefficients[start]),
            c_fmax(c_fabs(coefficients[start + 1]), c_fabs(coefficients[start + 2])));
        let a = coefficients[start] / coefficient_scale;
        let b = coefficients[start + 1] / coefficient_scale;
        let c = coefficients[start + 2] / coefficient_scale;
        let discriminant = inequality_quadratic_discriminant(a, b, c);
        if discriminant > 0.0 {
            let square_root = c_sqrt(discriminant);
            let q = -0.5 * (b + if b >= 0.0 { square_root } else { -square_root });
            let first = q / a;
            let second = if q == 0.0 { -b / (2.0 * a) } else { c / q };
            real_roots[0] = c_fmin(first, second) / variable_scale;
            real_roots[1] = c_fmax(first, second) / variable_scale;
            root_count = 2;
        } else if discriminant == 0.0 {
            real_roots[0] = (-b / (2.0 * a)) / variable_scale;
            root_count = 1;
        }
    } else {
        root_count = inequality_real_roots(effective_degree, &scaled, &mut real_roots);
    }
    for root in real_roots.iter_mut().take(root_count) {
        *root *= variable_scale;
        if !finite_number(*root) {
            return CalcStatus::ErrorOverflow;
        }
    }
    let less = relation == CalcRelation::Less || relation == CalcRelation::LessEqual;
    let mut negative = (scaled[0] < 0.0) ^ (effective_degree % 2 != 0);
    for i in 0..=root_count {
        let accepted = if less { negative } else { !negative };
        if accepted {
            let n = solution.count;
            solution.count += 1;
            solution.interval[n].lower_infinite = i == 0;
            solution.interval[n].upper_infinite = i == root_count;
            solution.interval[n].lower = if i == 0 { 0.0 } else { real_roots[i - 1] };
            solution.interval[n].upper = if i == root_count { 0.0 } else { real_roots[i] };
            solution.interval[n].lower_closed = i != 0
                && (relation == CalcRelation::LessEqual || relation == CalcRelation::GreaterEqual);
            solution.interval[n].upper_closed = i != root_count
                && (relation == CalcRelation::LessEqual || relation == CalcRelation::GreaterEqual);
        }
        if i < root_count &&
            inequality_root_multiplicity(effective_degree, &scaled,
                real_roots[i] / variable_scale) % 2 == 1 {
            negative = !negative;
        }
    }
    let inclusive = relation == CalcRelation::LessEqual ||
                     relation == CalcRelation::GreaterEqual;
    if inclusive && solution.count > 1 {
        let mut merged = 0usize;
        for index in 0..solution.count {
            let current = solution.interval[index];
            if merged != 0 {
                let previous = &mut solution.interval[merged - 1];
                if !previous.upper_infinite && !current.lower_infinite &&
                    previous.upper == current.lower && previous.upper_closed &&
                    current.lower_closed {
                    previous.upper = current.upper;
                    previous.upper_infinite = current.upper_infinite;
                    previous.upper_closed = current.upper_closed;
                    continue;
                }
            }
            solution.interval[merged] = current;
            merged += 1;
        }
        solution.count = merged;
    }
    if inclusive && root_count != 0 {
        for root in real_roots.iter().take(root_count) {
            let mut covered = false;
            for interval in solution.interval.iter().take(solution.count) {
                let above_lower = interval.lower_infinite || *root > interval.lower ||
                    (*root == interval.lower && interval.lower_closed);
                let below_upper = interval.upper_infinite || *root < interval.upper ||
                    (*root == interval.upper && interval.upper_closed);
                if above_lower && below_upper {
                    covered = true;
                    break;
                }
            }
            if !covered && solution.count < solution.interval.len() {
                solution.interval[solution.count] = CalcInterval {
                    lower: *root,
                    upper: *root,
                    lower_infinite: false,
                    upper_infinite: false,
                    lower_closed: true,
                    upper_closed: true,
                };
                solution.count += 1;
            }
        }
        for left in 0..solution.count {
            for right in left + 1..solution.count {
                if (!solution.interval[left].lower_infinite &&
                    !solution.interval[right].lower_infinite &&
                    solution.interval[right].lower < solution.interval[left].lower) ||
                    (solution.interval[right].lower_infinite &&
                     !solution.interval[left].lower_infinite) {
                    solution.interval.swap(left, right);
                }
            }
        }
    }
    if root_count == 0 {
        solution.all_real = solution.count == 1;
        solution.empty = solution.count == 0;
    } else {
        solution.empty = solution.count == 0;
    }
    CalcStatus::Ok
}
pub fn ratio_solve_decimal_cw_v1(
    form: u8, a: crate::decimal::Decimal, b: crate::decimal::Decimal,
    known: crate::decimal::Decimal,
) -> Result<crate::decimal::Decimal, CalcStatus> {
    if form > 1 { return Err(CalcStatus::ErrorArgument); }
    for value in [a, b, known] {
        if !value.is_valid() || !value.is_within_cw_range() || value.is_zero() {
            return Err(CalcStatus::ErrorDomain);
        }
    }
    let (mut numerator, mut denominator, mut known) =
        if form == 0 { (a, b, known) } else { (b, a, known) };
    let exponent = numerator.exponent as i32 + known.exponent as i32 - denominator.exponent as i32;
    numerator.exponent = 0;
    denominator.exponent = 0;
    known.exponent = 0;
    let mut value = numerator.multiply(known).and_then(|v| v.divide(denominator))
        .ok_or(CalcStatus::ErrorOverflow)?;
    let exponent = exponent + value.exponent as i32;
    if !(-99..=99).contains(&exponent) { return Err(CalcStatus::ErrorOverflow); }
    value.exponent = exponent as i16;
    if value.round_precision(crate::decimal::DECIMAL_CW_DIGITS).is_none() ||
        !value.is_within_cw_range() { return Err(CalcStatus::ErrorOverflow); }
    Ok(value)
}

#[cfg(test)]
mod ratio_decimal_tests {
    use super::*;
    use crate::decimal::Decimal;

    #[test]
    fn cw_ratio_keeps_decimal_digits_and_balances_exponents() {
        let one = Decimal::from_i64(1);
        let precise = Decimal::parse(b"100000000000000000001").unwrap();
        assert_eq!(ratio_solve_decimal_cw_v1(0, precise, one, one), Ok(precise));
        assert_eq!(ratio_solve_decimal_cw_v1(1, one, precise, one), Ok(precise));
        let large = Decimal::parse(b"1e70").unwrap();
        assert_eq!(ratio_solve_decimal_cw_v1(0, large, large, large), Ok(large));
        let small = Decimal::parse(b"1e-70").unwrap();
        assert_eq!(ratio_solve_decimal_cw_v1(1, small, small, small), Ok(small));
        assert_eq!(ratio_solve_decimal_cw_v1(0, large, small, large), Err(CalcStatus::ErrorOverflow));
    }

    #[test]
    fn every_zero_coefficient_is_rejected_only_in_cw_api_and_output_is_atomic() {
        let one = Decimal::from_i64(1);
        let zero = Decimal::ZERO;
        for form in 0..2 {
            for (a, b, known) in [(zero, one, one), (one, zero, one), (one, one, zero)] {
                let mut result = Decimal::from_i64(37);
                unsafe {
                    assert_eq!(crate::api::calculator_ratio_solve_decimal_cw_v1(
                        form, &a, &b, &known, &mut result), CalcStatus::ErrorDomain);
                }
                assert_eq!(result, Decimal::from_i64(37));
            }
        }
    }
}

pub fn ratio_solve_x_over_d(a: f64, b: f64, d: f64, x: &mut f64) -> CalcStatus {
    if !finite_number(a) || !finite_number(b) || !finite_number(d) {
        return CalcStatus::ErrorArgument;
    }
    if b == 0.0 {
        return CalcStatus::ErrorDivideByZero;
    }
    *x = a * d / b;
    if finite_number(*x) {
        CalcStatus::Ok
    } else {
        CalcStatus::ErrorOverflow
    }
}
pub fn ratio_solve_c_over_x(a: f64, b: f64, c: f64, x: &mut f64) -> CalcStatus {
    if !finite_number(a) || !finite_number(b) || !finite_number(c) {
        return CalcStatus::ErrorArgument;
    }
    if a == 0.0 {
        return CalcStatus::ErrorDivideByZero;
    }
    *x = b * c / a;
    if finite_number(*x) {
        CalcStatus::Ok
    } else {
        CalcStatus::ErrorOverflow
    }
}
fn base_valid(base: u32) -> bool {
    matches!(base, 2 | 8 | 10 | 16)
}
pub unsafe fn base_parse(text: *const c_char, base: u32, value: *mut i32) -> CalcStatus {
    let mut parsed: u32 = 0;
    let mut negative = false;
    let mut any = false;
    if text.is_null() || value.is_null() || !base_valid(base) {
        return CalcStatus::ErrorArgument;
    }
    let mut cursor = text;
    while is_space(*cursor as u8) {
        cursor = cursor.add(1);
    }
    if *cursor as u8 == b'+' || *cursor as u8 == b'-' {
        if base != 10 {
            return CalcStatus::ErrorSyntax;
        }
        negative = *cursor as u8 == b'-';
        cursor = cursor.add(1);
    }
    while *cursor != 0 && !is_space(*cursor as u8) {
        let c = *cursor as u8;
        let digit: u32 = if c.is_ascii_digit() {
            (c - b'0') as u32
        } else if (b'A'..=b'F').contains(&c) {
            (c - b'A') as u32 + 10
        } else if (b'a'..=b'f').contains(&c) {
            (c - b'a') as u32 + 10
        } else {
            return CalcStatus::ErrorSyntax;
        };
        if digit >= base || parsed > (u32::MAX - digit) / base {
            return CalcStatus::ErrorOverflow;
        }
        parsed = parsed.wrapping_mul(base).wrapping_add(digit);
        any = true;
        cursor = cursor.add(1);
    }
    while is_space(*cursor as u8) {
        cursor = cursor.add(1);
    }
    if !any || *cursor != 0 {
        return CalcStatus::ErrorSyntax;
    }
    if negative {
        if parsed > 0x80000000 {
            return CalcStatus::ErrorOverflow;
        }
        *value = if parsed == 0x80000000 {
            i32::MIN
        } else {
            -(parsed as i32)
        };
    } else if base == 10 {
        if parsed > i32::MAX as u32 {
            return CalcStatus::ErrorOverflow;
        }
        *value = parsed as i32;
    } else {
        /* CW Base-N uses a single 32-bit two's-complement representation in         * binary, octal, and hexadecimal. Decimal remains signed magnitude. */
        *value = parsed as i32;
    }
    CalcStatus::Ok
}
pub unsafe fn base_format(value: i32, base: u32, text: *mut c_char, capacity: usize) -> CalcStatus {
    const DIGITS: &[u8; 16] = b"0123456789ABCDEF";
    let mut reverse = [0u8; 34];
    if text.is_null() || capacity == 0 || !base_valid(base) {
        return CalcStatus::ErrorArgument;
    }
    if base == 10 {
        let mut decimal = [0u8; 12];
        let mut decimal_length = 0usize;
        let negative = value < 0;
        let magnitude = if negative {
            (-(value as i64)) as u32
        } else {
            value as u32
        };
        let mut magnitude = magnitude;
        loop {
            decimal[decimal_length] = b'0' + (magnitude % 10) as u8;
            decimal_length += 1;
            magnitude /= 10;
            if magnitude == 0 {
                break;
            }
        }
        if decimal_length + if negative { 2 } else { 1 } > capacity {
            return CalcStatus::ErrorCapacity;
        }
        let mut length = 0usize;
        if negative {
            *text = b'-' as c_char;
            length += 1;
        }
        while decimal_length != 0 {
            decimal_length -= 1;
            *text.add(length) = decimal[decimal_length] as c_char;
            length += 1;
        }
        *text.add(length) = 0;
        return CalcStatus::Ok;
    }
    let mut bits = value as u32;
    let mut length = 0usize;
    loop {
        reverse[length] = DIGITS[(bits % base) as usize];
        length += 1;
        bits /= base;
        if bits == 0 {
            break;
        }
    }
    if length + 1 > capacity {
        return CalcStatus::ErrorCapacity;
    }
    for i in 0..length {
        *text.add(i) = reverse[length - i - 1] as c_char;
    }
    *text.add(length) = 0;
    CalcStatus::Ok
}
pub fn base_calculate(
    left: i32,
    operation: CalcBaseOperation,
    right: i32,
    result: &mut i32,
) -> CalcStatus {
    let wide: i64 = match operation {
        CalcBaseOperation::Add => left as i64 + right as i64,
        CalcBaseOperation::Subtract => left as i64 - right as i64,
        CalcBaseOperation::Multiply => left as i64 * right as i64,
        CalcBaseOperation::Divide => {
            if right == 0 {
                return CalcStatus::ErrorDivideByZero;
            }
            if left == i32::MIN && right == -1 {
                return CalcStatus::ErrorOverflow;
            }
            left as i64 / right as i64
        }
        CalcBaseOperation::And => (left & right) as i64,
        CalcBaseOperation::Or => (left | right) as i64,
        CalcBaseOperation::Xor => (left ^ right) as i64,
        CalcBaseOperation::Xnor => !(left ^ right) as i64,
    };
    if !(i32::MIN as i64..=i32::MAX as i64).contains(&wide) {
        return CalcStatus::ErrorOverflow;
    }
    *result = wide as i32;
    CalcStatus::Ok
}
#[inline]
pub fn base_not(value: i32) -> i32 {
    !value
}
#[inline]
pub fn base_neg(value: i32) -> i32 {
    (!(value as u32)).wrapping_add(1) as i32
}
struct BaseParser {
    cursor: *const c_char,
    base: u32,
    status: CalcStatus,
}
#[inline]
fn to_lower(c: u8) -> u8 {
    c.to_ascii_lowercase()
}
impl BaseParser {
    unsafe fn skip_spaces(&mut self) {
        while is_space(*self.cursor as u8) {
            self.cursor = self.cursor.add(1);
        }
    }
    unsafe fn match_word(&mut self, word: &[u8]) -> bool {
        let mut cursor = self.cursor;
        let mut index = 0usize;
        while index < word.len() {
            if to_lower(*cursor as u8) != to_lower(word[index]) {
                return false;
            }
            cursor = cursor.add(1);
            index += 1;
        }
        let next = *cursor as u8;
        let next_is_prefix =
            matches!(next, b'd' | b'h' | b'b' | b'o') && is_alnum(*cursor.add(1) as u8);
        if is_alpha(next) && !next_is_prefix {
            return false;
        }
        self.cursor = cursor;
        true
    }
    unsafe fn operator_at(cursor: *const c_char) -> bool {
        for word in [
            b"and".as_slice(),
            b"or".as_slice(),
            b"xor".as_slice(),
            b"xnor".as_slice(),
        ] {
            let mut probe = cursor;
            let mut matched = true;
            for expected in word {
                if to_lower(*probe as u8) != *expected {
                    matched = false;
                    break;
                }
                probe = probe.add(1);
            }
            let next = *probe as u8;
            let next_is_prefix =
                matches!(next, b'd' | b'h' | b'b' | b'o') && is_alnum(*probe.add(1) as u8);
            if matched && (!is_alpha(next) || next_is_prefix) {
                return true;
            }
        }
        false
    }
    unsafe fn parse_primary(&mut self) -> i32 {
        let mut value: i32 = 0;
        let mut value_base = self.base;
        self.skip_spaces();
        if *self.cursor as u8 == b'(' {
            self.cursor = self.cursor.add(1);
            value = self.parse_or();
            self.skip_spaces();
            if *self.cursor as u8 != b')' {
                self.status = CalcStatus::ErrorSyntax;
            } else {
                self.cursor = self.cursor.add(1);
            }
            return value;
        }
        if self.match_word(b"Not") {
            return base_not(self.parse_primary());
        }
        if self.match_word(b"Neg") {
            return base_neg(self.parse_primary());
        }
        /* A lower-case d/h/b/o directly attached to a numeral is the CW         * per-literal radix prefix. Upper-case A-F remain unambiguous hex         * digits (for example, D10 in HEX mode). */
        let prefix = *self.cursor as u8;
        let next = *self.cursor.add(1) as u8;
        if is_alnum(next) {
            value_base = match prefix {
                b'd' => 10,
                b'h' => 16,
                b'b' => 2,
                b'o' => 8,
                _ => value_base,
            };
            if matches!(prefix, b'd' | b'h' | b'b' | b'o') {
                self.cursor = self.cursor.add(1);
            }
        }
        let start = self.cursor;
        if value_base == 10 && (*self.cursor as u8 == b'+' || *self.cursor as u8 == b'-') {
            self.cursor = self.cursor.add(1);
        }
        while is_alnum(*self.cursor as u8) {
            if self.cursor != start && Self::operator_at(self.cursor) {
                break;
            }
            self.cursor = self.cursor.add(1);
        }
        let length = self.cursor as usize - start as usize;
        let mut token = [0u8; 36];
        if length == 0 || length >= token.len() {
            self.status = CalcStatus::ErrorSyntax;
            return 0;
        }
        ptr::copy_nonoverlapping(start as *const u8, token.as_mut_ptr(), length);
        token[length] = 0;
        self.status = base_parse(token.as_ptr() as *const c_char, value_base, &mut value);
        value
    }
    unsafe fn parse_product(&mut self) -> i32 {
        let mut value = self.parse_primary();
        while self.status == CalcStatus::Ok {
            self.skip_spaces();
            let operation = match *self.cursor as u8 {
                b'*' => CalcBaseOperation::Multiply,
                b'/' => CalcBaseOperation::Divide,
                _ => break,
            };
            self.cursor = self.cursor.add(1);
            let right = self.parse_primary();
            if self.status == CalcStatus::Ok {
                self.status = base_calculate(value, operation, right, &mut value);
            }
        }
        value
    }
    unsafe fn parse_sum(&mut self) -> i32 {
        let mut value = self.parse_product();
        while self.status == CalcStatus::Ok {
            self.skip_spaces();
            let operation = match *self.cursor as u8 {
                b'+' => CalcBaseOperation::Add,
                b'-' => CalcBaseOperation::Subtract,
                _ => break,
            };
            self.cursor = self.cursor.add(1);
            let right = self.parse_product();
            if self.status == CalcStatus::Ok {
                self.status = base_calculate(value, operation, right, &mut value);
            }
        }
        value
    }
    unsafe fn parse_and(&mut self) -> i32 {
        let mut value = self.parse_sum();
        while self.status == CalcStatus::Ok {
            self.skip_spaces();
            if !self.match_word(b"and") {
                break;
            }
            let right = self.parse_sum();
            if self.status == CalcStatus::Ok {
                self.status = base_calculate(value, CalcBaseOperation::And, right, &mut value);
            }
        }
        value
    }
    unsafe fn parse_xor(&mut self) -> i32 {
        let mut value = self.parse_and();
        while self.status == CalcStatus::Ok {
            self.skip_spaces();
            let operation = if self.match_word(b"xnor") {
                CalcBaseOperation::Xnor
            } else if self.match_word(b"xor") {
                CalcBaseOperation::Xor
            } else {
                break;
            };
            let right = self.parse_and();
            if self.status == CalcStatus::Ok {
                self.status = base_calculate(value, operation, right, &mut value);
            }
        }
        value
    }
    unsafe fn parse_or(&mut self) -> i32 {
        let mut value = self.parse_xor();
        while self.status == CalcStatus::Ok {
            self.skip_spaces();
            if !self.match_word(b"or") {
                break;
            }
            let right = self.parse_xor();
            if self.status == CalcStatus::Ok {
                self.status = base_calculate(value, CalcBaseOperation::Or, right, &mut value);
            }
        }
        value
    }
}

pub unsafe fn base_evaluate(expression: *const c_char, base: u32, value: *mut i32) -> CalcStatus {
    if expression.is_null() || value.is_null() || !base_valid(base) {
        return CalcStatus::ErrorArgument;
    }
    let mut parser = BaseParser {
        cursor: expression,
        base,
        status: CalcStatus::Ok,
    };
    *value = parser.parse_or();
    parser.skip_spaces();
    if parser.status == CalcStatus::Ok && *parser.cursor != 0 {
        parser.status = CalcStatus::ErrorSyntax;
    }
    parser.status
}

use crate::parser::{is_alnum, is_alpha, is_space};
