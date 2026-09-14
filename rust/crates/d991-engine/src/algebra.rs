//! 数值求解、方程、Base-N 与多项式代数(calculator_engine.c 直译)。
#![allow(dead_code)]

use crate::cmath::*;
use crate::format::c_strlen;
use crate::parser::evaluate_with_variables;
use crate::types::*;

use core::ffi::c_char;
use core::ptr;

// ---------------------------------------------------------------------------
// 基础数值工具
// ---------------------------------------------------------------------------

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

/// xorshift32 随机数,与 C 逐步一致。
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
    }
    if !finite_number(value) {
        return CalcStatus::ErrorOverflow;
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
    }
    if !finite_number(value) {
        return CalcStatus::ErrorOverflow;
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
            *theta = radians_to_angle(c_atan2(value.imag, value.real), angle);
        }
    }
}

pub fn polar_to_rect(radius: f64, theta: f64, angle: CalcAngle) -> CalcComplex {
    let radians = angle_to_radians(theta, angle);
    CalcComplex::new(radius * c_cos(radians), radius * c_sin(radians))
}

// ---------------------------------------------------------------------------
// 方程求值与求解
// ---------------------------------------------------------------------------

/// 在表达式内找 '='(C strchr 语义)。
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

/// `evaluate_equation`:含 '=' 时两边分别求值取差。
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
        let status = crate::parser::eval_real(
            engine,
            left.as_ptr() as *const c_char,
            true,
            x,
            &mut a,
        );
        if status != CalcStatus::Ok {
            return status;
        }
        let status = crate::parser::eval_real(
            engine,
            right.as_ptr() as *const c_char,
            true,
            x,
            &mut b,
        );
        if status != CalcStatus::Ok {
            return status;
        }
        *value = a - b;
        return CalcStatus::Ok;
    }
    crate::parser::eval_real(engine, expression, true, x, value)
}

/// `evaluate_equation_with_variables`。
pub unsafe fn evaluate_equation_with_variables(
    engine: *mut CalculatorEngine,
    equation: *const c_char,
    names: *const c_char,
    values: *const f64,
    count: u8,
    result: *mut f64,
) -> CalcStatus {
    let equals = c_strchr(equation, b'=');
    let mut left = [0u8; 192];
    let mut right = [0u8; 192];
    if equals.is_null() || !c_strchr(equals.add(1), b'=').is_null() {
        return CalcStatus::ErrorSyntax;
    }
    let left_length = equals as usize - equation as usize;
    if left_length == 0 || *equals.add(1) == 0 || left_length >= left.len()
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
    let status = evaluate_with_variables(
        engine,
        left.as_ptr() as *const c_char,
        names,
        values,
        count,
        &mut left_value,
    );
    if status != CalcStatus::Ok {
        return status;
    }
    let status = evaluate_with_variables(
        engine,
        right.as_ptr() as *const c_char,
        names,
        values,
        count,
        &mut right_value,
    );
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

/// `extract_polynomial`:5 节点采样 + Vandermonde 高斯消元 + 校验点验证。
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
        let status = evaluate_equation(
            engine,
            equation,
            NODES[row],
            &mut augmented[row][5],
        );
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

/// `calculator_engine_solve`:中心差分牛顿迭代 + 割线法回退。
pub unsafe fn solve(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    initial: f64,
    root: *mut f64,
) -> CalcStatus {
    let mut x = initial;
    let mut previous = initial + (c_fabs(initial) + 1.0) * 0.01;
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
            (*engine).ans = x;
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
        let next;
        if c_fabs(derivative) > 1.0e-14 {
            next = x - fx / derivative;
        } else {
            let mut previous_value = 0.0;
            let status = evaluate_equation(engine, expression, previous, &mut previous_value);
            if status != CalcStatus::Ok {
                return status;
            }
            if c_fabs(fx - previous_value) < 1.0e-15 {
                return CalcStatus::ErrorNotConverged;
            }
            next = x - fx * (x - previous) / (fx - previous_value);
        }
        if !finite_number(next) {
            return CalcStatus::ErrorNotConverged;
        }
        if c_fabs(next - x) <= CALC_ROOT_EPSILON * (1.0 + c_fabs(next)) {
            *root = next;
            (*engine).ans = next;
            return CalcStatus::Ok;
        }
        previous = x;
        x = next;
    }
    CalcStatus::ErrorNotConverged
}

/// `calculator_engine_solve_equation`。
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
    let status = extract_polynomial(engine, equation, &mut ascending, &mut degree, &mut polynomial);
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
        (*engine).ans = solution.roots[0].real;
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

/// `calculator_engine_integrate`:自适应 Simpson。
pub unsafe fn integrate(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    lower: f64,
    upper: f64,
    result: *mut f64,
) -> CalcStatus {
    let mut n: u32 = 64;
    let mut previous = 0.0;
    if result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    for pass in 0..12u32 {
        let h = (upper - lower) / n as f64;
        let mut sum = 0.0;
        for i in 0..=n {
            let mut y = 0.0;
            let status = crate::parser::eval_real(
                engine,
                expression,
                true,
                lower + h * i as f64,
                &mut y,
            );
            if status != CalcStatus::Ok {
                return status;
            }
            sum += if i == 0 || i == n {
                y
            } else if i & 1 != 0 {
                4.0 * y
            } else {
                2.0 * y
            };
        }
        sum *= h / 3.0;
        if pass != 0 && c_fabs(sum - previous) <= 1.0e-11 * (1.0 + c_fabs(sum)) {
            *result = sum;
            (*engine).ans = sum;
            return CalcStatus::Ok;
        }
        previous = sum;
        n *= 2;
    }
    *result = previous;
    (*engine).ans = previous;
    CalcStatus::Ok
}

/// `calculator_engine_derivative`:五点中心差分。
pub unsafe fn derivative(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    x: f64,
    result: *mut f64,
) -> CalcStatus {
    let h = c_cbrt(DBL_EPSILON) * (c_fabs(x) + 1.0);
    let mut p2 = 0.0;
    let mut p1 = 0.0;
    let mut m1 = 0.0;
    let mut m2 = 0.0;
    if result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let status = crate::parser::eval_real(engine, expression, true, x + 2.0 * h, &mut p2);
    if status != CalcStatus::Ok {
        return status;
    }
    let status = crate::parser::eval_real(engine, expression, true, x + h, &mut p1);
    if status != CalcStatus::Ok {
        return status;
    }
    let status = crate::parser::eval_real(engine, expression, true, x - h, &mut m1);
    if status != CalcStatus::Ok {
        return status;
    }
    let status = crate::parser::eval_real(engine, expression, true, x - 2.0 * h, &mut m2);
    if status != CalcStatus::Ok {
        return status;
    }
    *result = (-p2 + 8.0 * p1 - 8.0 * m1 + m2) / (12.0 * h);
    (*engine).ans = *result;
    CalcStatus::Ok
}

// ---------------------------------------------------------------------------
// 线性方程组与多项式
// ---------------------------------------------------------------------------

/// `calculator_solve_linear`:列主元高斯消元(2-4 元)。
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

/// `calculator_engine_solve_linear_system`:基采样 + 线性性校验。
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
        value = complex_add(complex_mul(value, x), CalcComplex::new(coefficients[i], 0.0));
    }
    value
}

/// `calculator_polynomial_roots`:Durand–Kerner + Newton 抛光 + 排序。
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
            maximum_residual =
                c_fmax(maximum_residual, complex_abs_value(polynomial_value(degree, &normalized, roots[i])));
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

fn polynomial_real(degree: u8, coefficients: &[f64; 5], x: f64) -> f64 {
    let mut y = coefficients[0];
    for i in 1..=degree as usize {
        y = y * x + coefficients[i];
    }
    y
}

/// `calculator_solve_inequality`。
pub fn solve_inequality(
    degree: u8,
    coefficients: &[f64; 5],
    relation: CalcRelation,
    solution: &mut CalcInequalitySolution,
) -> CalcStatus {
    let mut roots = [CalcComplex::new(0.0, 0.0); 4];
    let mut real_roots = [0.0f64; 4];
    let mut root_count = 0usize;
    let status = polynomial_roots(degree, coefficients, &mut roots);
    if status != CalcStatus::Ok {
        return status;
    }
    for i in 0..degree as usize {
        if c_fabs(roots[i].imag) < 1e-8
            && (root_count == 0
                || c_fabs(roots[i].real - real_roots[root_count - 1]) > 1e-7)
        {
            real_roots[root_count] = roots[i].real;
            root_count += 1;
        }
    }
    *solution = unsafe { core::mem::zeroed() };
    for i in 0..=root_count {
        let sample = if i == 0 {
            if root_count == 0 {
                0.0
            } else {
                real_roots[0] - c_fmax(1.0, c_fabs(real_roots[0]))
            }
        } else if i == root_count {
            real_roots[i - 1] + c_fmax(1.0, c_fabs(real_roots[i - 1]))
        } else {
            (real_roots[i - 1] + real_roots[i]) * 0.5
        };
        let value = polynomial_real(degree, coefficients, sample);
        let accepted = if relation == CalcRelation::Less || relation == CalcRelation::LessEqual {
            value < 0.0
        } else {
            value > 0.0
        };
        if accepted {
            let n = solution.count;
            solution.count += 1;
            solution.interval[n].lower_infinite = i == 0;
            solution.interval[n].upper_infinite = i == root_count;
            solution.interval[n].lower = if i == 0 { 0.0 } else { real_roots[i - 1] };
            solution.interval[n].upper = if i == root_count { 0.0 } else { real_roots[i] };
            solution.interval[n].lower_closed =
                i != 0 && (relation == CalcRelation::LessEqual || relation == CalcRelation::GreaterEqual);
            solution.interval[n].upper_closed = i != root_count
                && (relation == CalcRelation::LessEqual || relation == CalcRelation::GreaterEqual);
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

pub fn ratio_solve_x_over_d(a: f64, b: f64, d: f64, x: &mut f64) -> CalcStatus {
    if c_fabs(b) < CALC_EPSILON {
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
    if c_fabs(a) < CALC_EPSILON {
        return CalcStatus::ErrorDivideByZero;
    }
    *x = b * c / a;
    if finite_number(*x) {
        CalcStatus::Ok
    } else {
        CalcStatus::ErrorOverflow
    }
}

// ---------------------------------------------------------------------------
// Base-N
// ---------------------------------------------------------------------------

#[inline]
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
    if base == 2 && parsed > 0x3ff {
        return CalcStatus::ErrorOverflow;
    }
    if base == 8 && parsed > 0x3fffffff {
        return CalcStatus::ErrorOverflow;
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
    } else if base == 2 && (parsed & 0x200) != 0 {
        *value = (parsed | 0xfffffc00) as i32;
    } else if base == 8 && (parsed & 0x20000000) != 0 {
        *value = (parsed | 0xc0000000) as i32;
    } else {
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
    if base == 2 {
        bits &= 0x3ff;
    } else if base == 8 {
        bits &= 0x3fffffff;
    }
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
        if is_alpha(*cursor as u8) {
            return false;
        }
        self.cursor = cursor;
        true
    }

    unsafe fn parse_primary(&mut self) -> i32 {
        let mut value: i32 = 0;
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
        let start = self.cursor;
        if self.base == 10 && (*self.cursor as u8 == b'+' || *self.cursor as u8 == b'-') {
            self.cursor = self.cursor.add(1);
        }
        while is_alnum(*self.cursor as u8) {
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
        self.status = base_parse(token.as_ptr() as *const c_char, self.base, &mut value);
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

/// `calculator_base_evaluate`。
pub unsafe fn base_evaluate(
    expression: *const c_char,
    base: u32,
    value: *mut i32,
) -> CalcStatus {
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

// 复用 parser.rs 的字符分类。
use crate::parser::{is_alnum, is_alpha, is_space};
