//! calculator_engine.h 的 C ABI 导出层:符号名与签名逐一对应 C 实现。
#![allow(dead_code)]

use crate::algebra as alg;
use crate::cmath::*;
use crate::format as fmt;
use crate::linalg as la;
use crate::parser;
use crate::types::*;

use core::ffi::c_char;
use core::ptr;

/// `calculator_engine_init`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_init(engine: *mut CalculatorEngine) {
    if engine.is_null() {
        return;
    }
    ptr::write_bytes(engine as *mut u8, 0, core::mem::size_of::<CalculatorEngine>());
    (*engine).angle = CalcAngle::Deg;
    (*engine).random_state = 0x6D2B79F5;
}

#[inline]
fn extra_variable_index(name: u8) -> i32 {
    match name {
        b'X' => 0,
        b'Y' => 1,
        b'M' => 2,
        _ => -1,
    }
}

/// `calculator_engine_set_variable`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_set_variable(
    engine: *mut CalculatorEngine,
    name: c_char,
    value: f64,
) -> CalcStatus {
    if engine.is_null() || !finite_number(value) {
        return CalcStatus::ErrorArgument;
    }
    let name = name as u8;
    let extra = extra_variable_index(name);
    if extra >= 0 {
        (*engine).extra_variable[extra as usize] = value;
        return CalcStatus::Ok;
    }
    if name < b'A' || name > b'F' {
        return CalcStatus::ErrorArgument;
    }
    (*engine).variable[(name - b'A') as usize] = value;
    CalcStatus::Ok
}

/// `calculator_engine_get_variable`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_get_variable(
    engine: *const CalculatorEngine,
    name: c_char,
    value: *mut f64,
) -> CalcStatus {
    if engine.is_null() || value.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let name = name as u8;
    let extra = extra_variable_index(name);
    if extra >= 0 {
        *value = (*engine).extra_variable[extra as usize];
        return CalcStatus::Ok;
    }
    if name < b'A' || name > b'F' {
        return CalcStatus::ErrorArgument;
    }
    *value = (*engine).variable[(name - b'A') as usize];
    CalcStatus::Ok
}

/// `calculator_engine_status_text`
#[no_mangle]
pub extern "C" fn calculator_engine_status_text(status: CalcStatus) -> *const c_char {
    const TEXT: [&[u8]; 11] = [
        "OK\0".as_bytes(),
        "\u{53c2}\u{6570}\u{9519}\u{8bef}\u{0}".as_bytes(),
        "\u{8bed}\u{6cd5}\u{9519}\u{8bef}\u{0}".as_bytes(),
        "\u{6570}\u{5b66}\u{9519}\u{8bef}\u{0}".as_bytes(),
        "\u{9664}\u{6570}\u{4e3a}\u{96f6}\u{0}".as_bytes(),
        "\u{6570}\u{503c}\u{6ea2}\u{51fa}\u{0}".as_bytes(),
        "\u{77e9}\u{9635}\u{5947}\u{5f02}\u{0}".as_bytes(),
        "\u{65e0}\u{89e3}\u{0}".as_bytes(),
        "\u{672a}\u{6536}\u{655b}\u{0}".as_bytes(),
        "\u{5bb9}\u{91cf}\u{4e0d}\u{8db3}\u{0}".as_bytes(),
        "\u{7ef4}\u{6570}\u{9519}\u{8bef}\u{0}".as_bytes(),
    ];
    let index = status as u32 as usize;
    if index < TEXT.len() {
        TEXT[index].as_ptr() as *const c_char
    } else {
        "\u{672a}\u{77e5}\u{9519}\u{8bef}\u{0}".as_ptr() as *const c_char
    }
}

/// `calculator_engine_format_real`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_format_real(
    value: f64,
    text: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    fmt::format_real(value, text, capacity)
}

/// `calculator_engine_format_real_fixed`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_format_real_fixed(
    value: f64,
    precision: u32,
    text: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    fmt::format_real_fixed(value, precision, text, capacity)
}

/// `calculator_engine_format_real_sci`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_format_real_sci(
    value: f64,
    digits: u32,
    text: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    fmt::format_real_sci(value, digits, text, capacity)
}

/// `calculator_engine_format_fraction`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_format_fraction(
    value: f64,
    text: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    fmt::format_fraction(value, text, capacity)
}

/// `calculator_engine_format_complex`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_format_complex(
    value: CalcComplex,
    angle: CalcAngle,
    polar: bool,
    text: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    fmt::format_complex(value, angle, polar, text, capacity)
}

/// `calculator_engine_eval_real`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_eval_real(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    has_x: bool,
    x: f64,
    result: *mut f64,
) -> CalcStatus {
    parser::eval_real(engine, expression, has_x, x, result)
}

/// `calculator_engine_eval_complex`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_eval_complex(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    result: *mut CalcComplex,
) -> CalcStatus {
    parser::eval_complex_detailed(engine, expression, result, ptr::null_mut())
}

/// `calculator_engine_eval_real_detailed`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_eval_real_detailed(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    has_x: bool,
    x: f64,
    result: *mut f64,
    error: *mut CalcErrorInfo,
) -> CalcStatus {
    parser::eval_real_detailed(engine, expression, has_x, x, result, error)
}

/// `calculator_engine_eval_complex_detailed`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_eval_complex_detailed(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    result: *mut CalcComplex,
    error: *mut CalcErrorInfo,
) -> CalcStatus {
    parser::eval_complex_detailed(engine, expression, result, error)
}

/// `calculator_engine_solve`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_solve(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    initial: f64,
    root: *mut f64,
) -> CalcStatus {
    alg::solve(engine, expression, initial, root)
}

/// `calculator_engine_solve_equation`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_solve_equation(
    engine: *mut CalculatorEngine,
    equation: *const c_char,
    initial: f64,
    solution: *mut CalcEquationSolution,
) -> CalcStatus {
    alg::solve_equation(engine, equation, initial, solution)
}

/// `calculator_engine_format_equation_solution`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_format_equation_solution(
    solution: *const CalcEquationSolution,
    angle: CalcAngle,
    text: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    if solution.is_null() {
        return CalcStatus::ErrorArgument;
    }
    fmt::format_equation_solution(&*solution, angle, text, capacity)
}

/// `calculator_engine_integrate`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_integrate(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    lower: f64,
    upper: f64,
    result: *mut f64,
) -> CalcStatus {
    alg::integrate(engine, expression, lower, upper, result)
}

/// `calculator_engine_derivative`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_derivative(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    x: f64,
    result: *mut f64,
) -> CalcStatus {
    alg::derivative(engine, expression, x, result)
}

/// `calculator_engine_random`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_random(engine: *mut CalculatorEngine) -> f64 {
    if engine.is_null() {
        return 0.0;
    }
    alg::random(&mut *engine)
}

/// `calculator_engine_random_integer`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_random_integer(
    engine: *mut CalculatorEngine,
    lower: i32,
    upper: i32,
    result: *mut i32,
) -> CalcStatus {
    if engine.is_null() || result.is_null() || lower > upper {
        return CalcStatus::ErrorArgument;
    }
    let mut value = 0;
    let status = alg::random_integer(&mut *engine, lower, upper, &mut value);
    *result = value;
    status
}

/// `calculator_engine_permutation`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_permutation(
    n: u32,
    r: u32,
    result: *mut f64,
) -> CalcStatus {
    if result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let mut value = 0.0;
    let status = alg::permutation(n, r, &mut value);
    *result = value;
    status
}

/// `calculator_engine_combination`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_combination(
    n: u32,
    r: u32,
    result: *mut f64,
) -> CalcStatus {
    if result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let mut value = 0.0;
    let status = alg::combination(n, r, &mut value);
    *result = value;
    status
}

pub use alg::rect_to_polar;

/// `calculator_engine_rect_to_polar`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_rect_to_polar(
    value: CalcComplex,
    angle: CalcAngle,
    radius: *mut f64,
    theta: *mut f64,
) {
    alg::rect_to_polar(value, angle, radius, theta)
}

/// `calculator_engine_polar_to_rect`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_polar_to_rect(
    radius: f64,
    theta: f64,
    angle: CalcAngle,
) -> CalcComplex {
    alg::polar_to_rect(radius, theta, angle)
}

/// `calculator_statistics_clear`
#[no_mangle]
pub unsafe extern "C" fn calculator_statistics_clear(
    statistics: *mut CalcStatistics,
    paired: bool,
) {
    if !statistics.is_null() {
        la::statistics_clear(&mut *statistics, paired);
    }
}

/// `calculator_statistics_add`
#[no_mangle]
pub unsafe extern "C" fn calculator_statistics_add(
    statistics: *mut CalcStatistics,
    x: f64,
    y: f64,
) -> CalcStatus {
    if statistics.is_null() {
        return CalcStatus::ErrorCapacity;
    }
    la::statistics_add(statistics, x, y)
}

/// `calculator_statistics_set`
#[no_mangle]
pub unsafe extern "C" fn calculator_statistics_set(
    statistics: *mut CalcStatistics,
    index: usize,
    x: f64,
    y: f64,
) -> CalcStatus {
    if statistics.is_null() {
        return CalcStatus::ErrorArgument;
    }
    la::statistics_set(statistics, index, x, y)
}

/// `calculator_statistics_remove`
#[no_mangle]
pub unsafe extern "C" fn calculator_statistics_remove(
    statistics: *mut CalcStatistics,
    index: usize,
) -> CalcStatus {
    if statistics.is_null() {
        return CalcStatus::ErrorArgument;
    }
    la::statistics_remove(statistics, index)
}

/// `calculator_statistics_summarize`
#[no_mangle]
pub unsafe extern "C" fn calculator_statistics_summarize(
    statistics: *const CalcStatistics,
    summary: *mut CalcStatisticsSummary,
) -> CalcStatus {
    if statistics.is_null() || summary.is_null() {
        return CalcStatus::ErrorArgument;
    }
    la::statistics_summarize(statistics, summary)
}

/// `calculator_statistics_regression`
#[no_mangle]
pub unsafe extern "C" fn calculator_statistics_regression(
    statistics: *const CalcStatistics,
    regression_type: CalcRegressionType,
    result: *mut CalcRegression,
) -> CalcStatus {
    if statistics.is_null() || result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    la::statistics_regression(statistics, regression_type, result)
}

/// `calculator_statistics_predict_y`
#[no_mangle]
pub unsafe extern "C" fn calculator_statistics_predict_y(
    regression: *const CalcRegression,
    regression_type: CalcRegressionType,
    x: f64,
    y: *mut f64,
) -> CalcStatus {
    if regression.is_null() || y.is_null() {
        return CalcStatus::ErrorArgument;
    }
    la::statistics_predict_y(regression, regression_type, x, y)
}

/// `calculator_base_parse`
#[no_mangle]
pub unsafe extern "C" fn calculator_base_parse(
    text: *const c_char,
    base: u32,
    value: *mut i32,
) -> CalcStatus {
    alg::base_parse(text, base, value)
}

/// `calculator_base_format`
#[no_mangle]
pub unsafe extern "C" fn calculator_base_format(
    value: i32,
    base: u32,
    text: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    alg::base_format(value, base, text, capacity)
}

/// `calculator_base_evaluate`
#[no_mangle]
pub unsafe extern "C" fn calculator_base_evaluate(
    expression: *const c_char,
    base: u32,
    value: *mut i32,
) -> CalcStatus {
    alg::base_evaluate(expression, base, value)
}

/// `calculator_base_calculate`
#[no_mangle]
pub unsafe extern "C" fn calculator_base_calculate(
    left: i32,
    operation: CalcBaseOperation,
    right: i32,
    result: *mut i32,
) -> CalcStatus {
    if result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let mut value = 0;
    let status = alg::base_calculate(left, operation, right, &mut value);
    *result = value;
    status
}

/// `calculator_base_not`
#[no_mangle]
pub unsafe extern "C" fn calculator_base_not(value: i32) -> i32 {
    alg::base_not(value)
}

/// `calculator_base_neg`
#[no_mangle]
pub unsafe extern "C" fn calculator_base_neg(value: i32) -> i32 {
    alg::base_neg(value)
}

/// `calculator_solve_linear`
#[no_mangle]
pub unsafe extern "C" fn calculator_solve_linear(
    dimension: u8,
    coefficients: *const [f64; 4],
    constants: *const f64,
    solution: *mut f64,
) -> CalcStatus {
    if coefficients.is_null() || constants.is_null() || solution.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let coefficients = &*(coefficients as *const [[f64; 4]; 4]);
    let constants = &*(constants as *const [f64; 4]);
    let solution = &mut *(solution as *mut [f64; 4]);
    alg::solve_linear(dimension, coefficients, constants, solution)
}

/// `calculator_engine_solve_linear_system`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_solve_linear_system(
    engine: *mut CalculatorEngine,
    equations: *const *const c_char,
    variables: *const c_char,
    dimension: u8,
    solution: *mut f64,
) -> CalcStatus {
    if engine.is_null() || equations.is_null() || variables.is_null() || solution.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let mut equation_refs: [*const c_char; 4] = [ptr::null(); 4];
    for index in 0..4usize {
        equation_refs[index] = *equations.add(index);
    }
    let variables = &*(variables as *const [c_char; 4]);
    let solution = &mut *(solution as *mut [f64; 4]);
    alg::solve_linear_system(engine, &equation_refs, variables, dimension, solution)
}

/// `calculator_polynomial_roots`
#[no_mangle]
pub unsafe extern "C" fn calculator_polynomial_roots(
    degree: u8,
    coefficients: *const f64,
    roots: *mut CalcComplex,
) -> CalcStatus {
    if coefficients.is_null() || roots.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let coefficients = &*(coefficients as *const [f64; 5]);
    let roots = &mut *(roots as *mut [CalcComplex; CALC_ENGINE_MAX_ROOTS]);
    alg::polynomial_roots(degree, coefficients, roots)
}

macro_rules! matrix_ffi {
    ($name:ident, $inner:path) => {
        #[no_mangle]
        pub unsafe extern "C" fn $name(
            a: *const CalcMatrix,
            b: *const CalcMatrix,
            r: *mut CalcMatrix,
        ) -> CalcStatus {
            $inner(a, b, r)
        }
    };
}

matrix_ffi!(calculator_matrix_add, la::matrix_add);
matrix_ffi!(calculator_matrix_subtract, la::matrix_subtract);
matrix_ffi!(calculator_matrix_multiply, la::matrix_multiply);

/// `calculator_matrix_set`
#[no_mangle]
pub unsafe extern "C" fn calculator_matrix_set(
    matrix: *mut CalcMatrix,
    rows: u8,
    columns: u8,
    row_major_values: *const f64,
) -> CalcStatus {
    la::matrix_set(matrix, rows, columns, row_major_values)
}

/// `calculator_matrix_scale`
#[no_mangle]
pub unsafe extern "C" fn calculator_matrix_scale(
    matrix: *const CalcMatrix,
    scalar: f64,
    result: *mut CalcMatrix,
) -> CalcStatus {
    la::matrix_scale(matrix, scalar, result)
}

/// `calculator_matrix_transpose`
#[no_mangle]
pub unsafe extern "C" fn calculator_matrix_transpose(
    matrix: *const CalcMatrix,
    result: *mut CalcMatrix,
) -> CalcStatus {
    la::matrix_transpose(matrix, result)
}

/// `calculator_matrix_determinant`
#[no_mangle]
pub unsafe extern "C" fn calculator_matrix_determinant(
    matrix: *const CalcMatrix,
    determinant: *mut f64,
) -> CalcStatus {
    la::matrix_determinant(matrix, determinant)
}

/// `calculator_matrix_inverse`
#[no_mangle]
pub unsafe extern "C" fn calculator_matrix_inverse(
    matrix: *const CalcMatrix,
    result: *mut CalcMatrix,
) -> CalcStatus {
    la::matrix_inverse(matrix, result)
}

/// `calculator_matrix_identity`
#[no_mangle]
pub unsafe extern "C" fn calculator_matrix_identity(n: u8, result: *mut CalcMatrix) -> CalcStatus {
    la::matrix_identity(n, result)
}

/// `calculator_table_generate`
#[no_mangle]
pub unsafe extern "C" fn calculator_table_generate(
    engine: *mut CalculatorEngine,
    f_expression: *const c_char,
    g_expression: *const c_char,
    start: f64,
    end: f64,
    step: f64,
    rows: *mut CalcTableRow,
    capacity: usize,
    count: *mut usize,
) -> CalcStatus {
    la::table_generate(
        engine,
        f_expression,
        g_expression,
        start,
        end,
        step,
        rows,
        capacity,
        count,
    )
}

/// `calculator_vector_set`
#[no_mangle]
pub unsafe extern "C" fn calculator_vector_set(
    vector: *mut CalcVector,
    dimension: u8,
    values: *const f64,
) -> CalcStatus {
    la::vector_set(vector, dimension, values)
}

/// `calculator_vector_add`
#[no_mangle]
pub unsafe extern "C" fn calculator_vector_add(
    left: *const CalcVector,
    right: *const CalcVector,
    result: *mut CalcVector,
) -> CalcStatus {
    la::vector_add(left, right, result)
}

/// `calculator_vector_subtract`
#[no_mangle]
pub unsafe extern "C" fn calculator_vector_subtract(
    left: *const CalcVector,
    right: *const CalcVector,
    result: *mut CalcVector,
) -> CalcStatus {
    la::vector_subtract(left, right, result)
}

/// `calculator_vector_scale`
#[no_mangle]
pub unsafe extern "C" fn calculator_vector_scale(
    vector: *const CalcVector,
    scalar: f64,
    result: *mut CalcVector,
) -> CalcStatus {
    la::vector_scale(vector, scalar, result)
}

/// `calculator_vector_dot`
#[no_mangle]
pub unsafe extern "C" fn calculator_vector_dot(
    left: *const CalcVector,
    right: *const CalcVector,
    result: *mut f64,
) -> CalcStatus {
    la::vector_dot(left, right, result)
}

/// `calculator_vector_cross`
#[no_mangle]
pub unsafe extern "C" fn calculator_vector_cross(
    left: *const CalcVector,
    right: *const CalcVector,
    result: *mut CalcVector,
) -> CalcStatus {
    la::vector_cross(left, right, result)
}

/// `calculator_vector_magnitude`
#[no_mangle]
pub unsafe extern "C" fn calculator_vector_magnitude(
    vector: *const CalcVector,
    result: *mut f64,
) -> CalcStatus {
    la::vector_magnitude(vector, result)
}

/// `calculator_vector_normalize`
#[no_mangle]
pub unsafe extern "C" fn calculator_vector_normalize(
    vector: *const CalcVector,
    result: *mut CalcVector,
) -> CalcStatus {
    la::vector_normalize(vector, result)
}

/// `calculator_vector_angle`
#[no_mangle]
pub unsafe extern "C" fn calculator_vector_angle(
    left: *const CalcVector,
    right: *const CalcVector,
    angle: CalcAngle,
    result: *mut f64,
) -> CalcStatus {
    la::vector_angle(left, right, angle, result)
}

/// `calculator_solve_inequality`
#[no_mangle]
pub unsafe extern "C" fn calculator_solve_inequality(
    degree: u8,
    coefficients: *const f64,
    relation: CalcRelation,
    solution: *mut CalcInequalitySolution,
) -> CalcStatus {
    if solution.is_null() {
        return CalcStatus::ErrorArgument;
    }
    if coefficients.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let coefficients = &*(coefficients as *const [f64; 5]);
    let solution = &mut *solution;
    alg::solve_inequality(degree, coefficients, relation, solution)
}

/// `calculator_ratio_solve_x_over_d`
#[no_mangle]
pub unsafe extern "C" fn calculator_ratio_solve_x_over_d(
    a: f64,
    b: f64,
    d: f64,
    x: *mut f64,
) -> CalcStatus {
    if x.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let mut value = 0.0;
    let status = alg::ratio_solve_x_over_d(a, b, d, &mut value);
    *x = value;
    status
}

/// `calculator_ratio_solve_c_over_x`
#[no_mangle]
pub unsafe extern "C" fn calculator_ratio_solve_c_over_x(
    a: f64,
    b: f64,
    c: f64,
    x: *mut f64,
) -> CalcStatus {
    if x.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let mut value = 0.0;
    let status = alg::ratio_solve_c_over_x(a, b, c, &mut value);
    *x = value;
    status
}
