//! 矩阵、向量、统计与表格生成(calculator_engine.c 直译)。
#![allow(dead_code)]

use crate::algebra::solve_linear;
use crate::cmath::*;
use crate::parser::eval_real;
use crate::types::*;

use core::ffi::c_char;
use core::ptr;

// ---------------------------------------------------------------------------
// 统计
// ---------------------------------------------------------------------------

pub fn statistics_clear(statistics: &mut CalcStatistics, paired: bool) {
    *statistics = unsafe { core::mem::zeroed() };
    statistics.paired = paired;
}

pub unsafe fn statistics_add(
    statistics: *mut CalcStatistics,
    x: f64,
    y: f64,
) -> CalcStatus {
    let statistics = &mut *statistics;
    if statistics.count >= CALC_ENGINE_STAT_CAPACITY || !finite_number(x) || !finite_number(y) {
        return CalcStatus::ErrorCapacity;
    }
    statistics.x[statistics.count] = x;
    statistics.y[statistics.count] = y;
    statistics.count += 1;
    CalcStatus::Ok
}

pub unsafe fn statistics_set(
    statistics: *mut CalcStatistics,
    index: usize,
    x: f64,
    y: f64,
) -> CalcStatus {
    let statistics = &mut *statistics;
    if index >= statistics.count {
        return CalcStatus::ErrorArgument;
    }
    statistics.x[index] = x;
    statistics.y[index] = y;
    CalcStatus::Ok
}

pub unsafe fn statistics_remove(
    statistics: *mut CalcStatistics,
    index: usize,
) -> CalcStatus {
    let statistics = &mut *statistics;
    if index >= statistics.count {
        return CalcStatus::ErrorArgument;
    }
    if index + 1 < statistics.count {
        let remaining = statistics.count - index - 1;
        statistics.x.copy_within(index + 1..index + 1 + remaining, index);
        statistics.y.copy_within(index + 1..index + 1 + remaining, index);
    }
    statistics.count -= 1;
    CalcStatus::Ok
}

pub unsafe fn statistics_summarize(
    statistics: *const CalcStatistics,
    summary: *mut CalcStatisticsSummary,
) -> CalcStatus {
    let statistics = &*statistics;
    let summary = &mut *summary;
    let mut vx = 0.0;
    let mut vy = 0.0;
    /* count comes from C memory; never trust it past the fixed arrays. */
    let count = statistics.count.min(CALC_ENGINE_STAT_CAPACITY);
    if count == 0 {
        return CalcStatus::ErrorArgument;
    }
    *summary = unsafe { core::mem::zeroed() };
    summary.n = count;
    for i in 0..count {
        summary.sum_x += statistics.x[i];
        summary.sum_x2 += statistics.x[i] * statistics.x[i];
        if statistics.paired {
            summary.sum_y += statistics.y[i];
            summary.sum_y2 += statistics.y[i] * statistics.y[i];
            summary.sum_xy += statistics.x[i] * statistics.y[i];
        }
    }
    summary.mean_x = summary.sum_x / summary.n as f64;
    summary.mean_y = summary.sum_y / summary.n as f64;
    for i in 0..count {
        let dx = statistics.x[i] - summary.mean_x;
        vx += dx * dx;
        if statistics.paired {
            let dy = statistics.y[i] - summary.mean_y;
            vy += dy * dy;
        }
    }
    summary.population_variance_x = vx / summary.n as f64;
    summary.population_stddev_x = c_sqrt(summary.population_variance_x);
    summary.population_variance_y = vy / summary.n as f64;
    summary.population_stddev_y = c_sqrt(summary.population_variance_y);
    if summary.n > 1 {
        summary.sample_variance_x = vx / (summary.n - 1) as f64;
        summary.sample_stddev_x = c_sqrt(summary.sample_variance_x);
        summary.sample_variance_y = vy / (summary.n - 1) as f64;
        summary.sample_stddev_y = c_sqrt(summary.sample_variance_y);
    }
    CalcStatus::Ok
}

fn linear_fit(
    x: &[f64],
    y: &[f64],
    n: usize,
    a: &mut f64,
    b: &mut f64,
    correlation: &mut f64,
) -> CalcStatus {
    let mut sx = 0.0;
    let mut sy = 0.0;
    let mut sxx = 0.0;
    let mut syy = 0.0;
    let mut sxy = 0.0;
    if n < 2 {
        return CalcStatus::ErrorArgument;
    }
    for i in 0..n {
        sx += x[i];
        sy += y[i];
        sxx += x[i] * x[i];
        syy += y[i] * y[i];
        sxy += x[i] * y[i];
    }
    let mut denominator = n as f64 * sxx - sx * sx;
    if c_fabs(denominator) < CALC_EPSILON {
        return CalcStatus::ErrorSingular;
    }
    *b = (n as f64 * sxy - sx * sy) / denominator;
    *a = (sy - *b * sx) / n as f64;
    denominator = c_sqrt((n as f64 * sxx - sx * sx) * (n as f64 * syy - sy * sy));
    *correlation = if denominator > CALC_EPSILON {
        (n as f64 * sxy - sx * sy) / denominator
    } else {
        0.0
    };
    CalcStatus::Ok
}

pub unsafe fn statistics_regression(
    statistics: *const CalcStatistics,
    regression_type: CalcRegressionType,
    result: *mut CalcRegression,
) -> CalcStatus {
    let statistics = &*statistics;
    let result = &mut *result;
    let mut tx = [0.0f64; CALC_ENGINE_STAT_CAPACITY];
    let mut ty = [0.0f64; CALC_ENGINE_STAT_CAPACITY];
    /* count comes from C memory; never trust it past the fixed arrays. */
    let count = statistics.count.min(CALC_ENGINE_STAT_CAPACITY);
    if !statistics.paired || count < 2 {
        return CalcStatus::ErrorArgument;
    }
    *result = unsafe { core::mem::zeroed() };
    if regression_type == CalcRegressionType::Quadratic {
        let mut coefficients = [[0.0f64; 4]; 4];
        let mut constants = [0.0f64; 4];
        let mut solution = [0.0f64; 4];
        for i in 0..count {
            let x = statistics.x[i];
            let y = statistics.y[i];
            let x2 = x * x;
            coefficients[0][0] += 1.0;
            coefficients[0][1] += x;
            coefficients[0][2] += x2;
            coefficients[1][0] += x;
            coefficients[1][1] += x2;
            coefficients[1][2] += x2 * x;
            coefficients[2][0] += x2;
            coefficients[2][1] += x2 * x;
            coefficients[2][2] += x2 * x2;
            constants[0] += y;
            constants[1] += x * y;
            constants[2] += x2 * y;
        }
        let status = solve_linear(3, &coefficients, &constants, &mut solution);
        if status != CalcStatus::Ok {
            return status;
        }
        result.a = solution[0];
        result.b = solution[1];
        result.c = solution[2];
        return CalcStatus::Ok;
    }
    for i in 0..statistics.count {
        let x = statistics.x[i];
        let y = statistics.y[i];
        tx[i] = x;
        ty[i] = y;
        match regression_type {
            CalcRegressionType::Logarithmic => {
                if x <= 0.0 {
                    return CalcStatus::ErrorDomain;
                }
                tx[i] = c_log(x);
            }
            CalcRegressionType::Exponential => {
                if y <= 0.0 {
                    return CalcStatus::ErrorDomain;
                }
                ty[i] = c_log(y);
            }
            CalcRegressionType::Power => {
                if x <= 0.0 || y <= 0.0 {
                    return CalcStatus::ErrorDomain;
                }
                tx[i] = c_log(x);
                ty[i] = c_log(y);
            }
            CalcRegressionType::Inverse => {
                if x == 0.0 {
                    return CalcStatus::ErrorDomain;
                }
                tx[i] = 1.0 / x;
            }
            _ => {}
        }
    }
    let status = linear_fit(
        &tx,
        &ty,
        count,
        &mut result.a,
        &mut result.b,
        &mut result.correlation,
    );
    if status == CalcStatus::Ok
        && (regression_type == CalcRegressionType::Exponential
            || regression_type == CalcRegressionType::Power)
    {
        result.a = c_exp(result.a);
    }
    status
}

pub unsafe fn statistics_predict_y(
    regression: *const CalcRegression,
    regression_type: CalcRegressionType,
    x: f64,
    y: *mut f64,
) -> CalcStatus {
    let r = &*regression;
    if y.is_null() {
        return CalcStatus::ErrorArgument;
    }
    match regression_type {
        CalcRegressionType::Linear => *y = r.a + r.b * x,
        CalcRegressionType::Logarithmic => {
            if x <= 0.0 {
                return CalcStatus::ErrorDomain;
            }
            *y = r.a + r.b * c_log(x);
        }
        CalcRegressionType::Exponential => *y = r.a * c_exp(r.b * x),
        CalcRegressionType::Power => {
            if x <= 0.0 {
                return CalcStatus::ErrorDomain;
            }
            *y = r.a * c_pow(x, r.b);
        }
        CalcRegressionType::Inverse => {
            if x == 0.0 {
                return CalcStatus::ErrorDomain;
            }
            *y = r.a + r.b / x;
        }
        CalcRegressionType::Quadratic => *y = r.a + r.b * x + r.c * x * x,
    }
    if finite_number(*y) {
        CalcStatus::Ok
    } else {
        CalcStatus::ErrorOverflow
    }
}

// ---------------------------------------------------------------------------
// 矩阵
// ---------------------------------------------------------------------------

fn matrix_valid(m: &CalcMatrix) -> bool {
    m.rows >= 1
        && m.rows as usize <= CALC_ENGINE_MAX_MATRIX_SIZE
        && m.columns >= 1
        && m.columns as usize <= CALC_ENGINE_MAX_MATRIX_SIZE
}

pub unsafe fn matrix_set(
    m: *mut CalcMatrix,
    rows: u8,
    columns: u8,
    values: *const f64,
) -> CalcStatus {
    if m.is_null()
        || values.is_null()
        || rows < 1
        || rows as usize > CALC_ENGINE_MAX_MATRIX_SIZE
        || columns < 1
        || columns as usize > CALC_ENGINE_MAX_MATRIX_SIZE
    {
        return CalcStatus::ErrorArgument;
    }
    let m = &mut *m;
    *m = unsafe { core::mem::zeroed() };
    m.rows = rows;
    m.columns = columns;
    for r in 0..rows as usize {
        for c in 0..columns as usize {
            m.value[r][c] = *values.add(r * columns as usize + c);
        }
    }
    CalcStatus::Ok
}

macro_rules! matrix_binary_op {
    ($name:ident, $op:expr) => {
        pub unsafe fn $name(
            a: *const CalcMatrix,
            b: *const CalcMatrix,
            r: *mut CalcMatrix,
        ) -> CalcStatus {
            if a.is_null() || b.is_null() || r.is_null() {
                return CalcStatus::ErrorDimension;
            }
            let (a, b) = (&*a, &*b);
            if !matrix_valid(a) || !matrix_valid(b) || a.rows != b.rows || a.columns != b.columns {
                return CalcStatus::ErrorDimension;
            }
            let r = &mut *r;
            *r = *a;
            for i in 0..a.rows as usize {
                for j in 0..a.columns as usize {
                    let op: fn(f64, f64) -> f64 = $op;
                    r.value[i][j] = op(r.value[i][j], b.value[i][j]);
                }
            }
            CalcStatus::Ok
        }
    };
}

matrix_binary_op!(matrix_add, |l, r| l + r);
matrix_binary_op!(matrix_subtract, |l, r| l - r);

pub unsafe fn matrix_multiply(
    a: *const CalcMatrix,
    b: *const CalcMatrix,
    r: *mut CalcMatrix,
) -> CalcStatus {
    if a.is_null() || b.is_null() || r.is_null() {
        return CalcStatus::ErrorDimension;
    }
    let (a, b) = (&*a, &*b);
    if !matrix_valid(a) || !matrix_valid(b) || a.columns != b.rows {
        return CalcStatus::ErrorDimension;
    }
    let mut out: CalcMatrix = unsafe { core::mem::zeroed() };
    out.rows = a.rows;
    out.columns = b.columns;
    for i in 0..out.rows as usize {
        for j in 0..out.columns as usize {
            for k in 0..a.columns as usize {
                out.value[i][j] += a.value[i][k] * b.value[k][j];
            }
        }
    }
    *r = out;
    CalcStatus::Ok
}

pub unsafe fn matrix_scale(
    m: *const CalcMatrix,
    scalar: f64,
    r: *mut CalcMatrix,
) -> CalcStatus {
    if m.is_null() || r.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let m = &*m;
    if !matrix_valid(m) {
        return CalcStatus::ErrorArgument;
    }
    let r = &mut *r;
    *r = *m;
    for i in 0..m.rows as usize {
        for j in 0..m.columns as usize {
            r.value[i][j] *= scalar;
        }
    }
    CalcStatus::Ok
}

pub unsafe fn matrix_transpose(
    m: *const CalcMatrix,
    r: *mut CalcMatrix,
) -> CalcStatus {
    if m.is_null() || r.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let m = &*m;
    if !matrix_valid(m) {
        return CalcStatus::ErrorArgument;
    }
    let mut out: CalcMatrix = unsafe { core::mem::zeroed() };
    out.rows = m.columns;
    out.columns = m.rows;
    for i in 0..m.rows as usize {
        for j in 0..m.columns as usize {
            out.value[j][i] = m.value[i][j];
        }
    }
    *r = out;
    CalcStatus::Ok
}

pub unsafe fn matrix_determinant(
    m: *const CalcMatrix,
    determinant: *mut f64,
) -> CalcStatus {
    if m.is_null() || determinant.is_null() {
        return CalcStatus::ErrorDimension;
    }
    let m = &*m;
    if !matrix_valid(m) || m.rows != m.columns {
        return CalcStatus::ErrorDimension;
    }
    let n = m.rows as usize;
    let mut a = m.value;
    let mut value = 1.0;
    for i in 0..n {
        let mut best = c_fabs(a[i][i]);
        let mut p = i;
        for j in i + 1..n {
            if c_fabs(a[j][i]) > best {
                best = c_fabs(a[j][i]);
                p = j;
            }
        }
        if best < CALC_EPSILON {
            *determinant = 0.0;
            return CalcStatus::Ok;
        }
        if p != i {
            for k in 0..n {
                a.swap_indices(i, k, p, k);
            }
            value = -value;
        }
        value *= a[i][i];
        for j in i + 1..n {
            let f = a[j][i] / a[i][i];
            for k in i + 1..n {
                a[j][k] -= f * a[i][k];
            }
        }
    }
    *determinant = value;
    CalcStatus::Ok
}

trait MatrixSwap {
    fn swap_indices(&mut self, r1: usize, c1: usize, r2: usize, c2: usize);
}

impl MatrixSwap for [[f64; 10]; 10] {
    fn swap_indices(&mut self, r1: usize, c1: usize, r2: usize, c2: usize) {
        let temporary = self[r1][c1];
        self[r1][c1] = self[r2][c2];
        self[r2][c2] = temporary;
    }
}

pub unsafe fn matrix_inverse(m: *const CalcMatrix, r: *mut CalcMatrix) -> CalcStatus {
    if m.is_null() || r.is_null() {
        return CalcStatus::ErrorDimension;
    }
    let m = &*m;
    if !matrix_valid(m) || m.rows != m.columns {
        return CalcStatus::ErrorDimension;
    }
    let n = m.rows as usize;
    let mut a = [[0.0f64; 20]; 10];
    for i in 0..n {
        for j in 0..n {
            a[i][j] = m.value[i][j];
            a[i][j + n] = if i == j { 1.0 } else { 0.0 };
        }
    }
    for i in 0..n {
        let mut best = c_fabs(a[i][i]);
        let mut p = i;
        for j in i + 1..n {
            if c_fabs(a[j][i]) > best {
                best = c_fabs(a[j][i]);
                p = j;
            }
        }
        if best < CALC_EPSILON {
            return CalcStatus::ErrorSingular;
        }
        if p != i {
            for k in 0..2 * n {
                a.swap_indices(i, k, p, k);
            }
        }
        let divisor = a[i][i];
        for k in 0..2 * n {
            a[i][k] /= divisor;
        }
        for j in 0..n {
            if j != i {
                let f = a[j][i];
                for k in 0..2 * n {
                    a[j][k] -= f * a[i][k];
                }
            }
        }
    }
    let r = &mut *r;
    *r = unsafe { core::mem::zeroed() };
    r.rows = m.rows;
    r.columns = m.columns;
    for i in 0..n {
        for j in 0..n {
            r.value[i][j] = a[i][j + n];
        }
    }
    CalcStatus::Ok
}

impl MatrixSwap for [[f64; 20]; 10] {
    fn swap_indices(&mut self, r1: usize, c1: usize, r2: usize, c2: usize) {
        let temporary = self[r1][c1];
        self[r1][c1] = self[r2][c2];
        self[r2][c2] = temporary;
    }
}

pub unsafe fn matrix_identity(n: u8, r: *mut CalcMatrix) -> CalcStatus {
    if r.is_null() || n < 1 || n as usize > CALC_ENGINE_MAX_MATRIX_SIZE {
        return CalcStatus::ErrorArgument;
    }
    let r = &mut *r;
    *r = unsafe { core::mem::zeroed() };
    r.rows = n;
    r.columns = n;
    for i in 0..n as usize {
        r.value[i][i] = 1.0;
    }
    CalcStatus::Ok
}

// ---------------------------------------------------------------------------
// 表格
// ---------------------------------------------------------------------------

pub unsafe fn table_generate(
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
    let mut n = 0usize;
    if engine.is_null()
        || f_expression.is_null()
        || rows.is_null()
        || count.is_null()
        || step == 0.0
    {
        return CalcStatus::ErrorArgument;
    }
    let ascending = step > 0.0;
    if (ascending && start > end) || (!ascending && start < end) {
        return CalcStatus::ErrorArgument;
    }
    let mut x = start;
    while if ascending {
        x <= end + c_fabs(step) * 1e-12
    } else {
        x >= end - c_fabs(step) * 1e-12
    } {
        if n >= capacity {
            return CalcStatus::ErrorCapacity;
        }
        (*rows.add(n)).x = x;
        let status = eval_real(engine, f_expression, true, x, &mut (*rows.add(n)).f);
        if status != CalcStatus::Ok {
            return status;
        }
        (*rows.add(n)).has_g = !g_expression.is_null() && *g_expression != 0;
        if (*rows.add(n)).has_g {
            let status = eval_real(engine, g_expression, true, x, &mut (*rows.add(n)).g);
            if status != CalcStatus::Ok {
                return status;
            }
        } else {
            (*rows.add(n)).g = 0.0;
        }
        n += 1;
        x += step;
    }
    *count = n;
    CalcStatus::Ok
}

// ---------------------------------------------------------------------------
// 向量
// ---------------------------------------------------------------------------

fn vector_valid(v: &CalcVector) -> bool {
    v.dimension == 2 || v.dimension == 3
}

pub unsafe fn vector_set(v: *mut CalcVector, n: u8, values: *const f64) -> CalcStatus {
    if v.is_null() || values.is_null() || (n != 2 && n != 3) {
        return CalcStatus::ErrorArgument;
    }
    let v = &mut *v;
    *v = unsafe { core::mem::zeroed() };
    v.dimension = n;
    ptr::copy_nonoverlapping(values, v.value.as_mut_ptr(), n as usize);
    CalcStatus::Ok
}

macro_rules! vector_binary_op {
    ($name:ident, $ok_status:expr, $op:expr) => {
        pub unsafe fn $name(
            a: *const CalcVector,
            b: *const CalcVector,
            r: *mut CalcVector,
        ) -> CalcStatus {
            if a.is_null() || b.is_null() || r.is_null() {
                return $ok_status;
            }
            let (a, b) = (&*a, &*b);
            if !vector_valid(a) || !vector_valid(b) || a.dimension != b.dimension {
                return $ok_status;
            }
            let r = &mut *r;
            *r = *a;
            let op: fn(f64, f64) -> f64 = $op;
            for i in 0..a.dimension as usize {
                r.value[i] = op(r.value[i], b.value[i]);
            }
            CalcStatus::Ok
        }
    };
}

vector_binary_op!(vector_add, CalcStatus::ErrorDimension, |l, r| l + r);
vector_binary_op!(vector_subtract, CalcStatus::ErrorDimension, |l, r| l - r);

pub unsafe fn vector_scale(v: *const CalcVector, s: f64, r: *mut CalcVector) -> CalcStatus {
    if v.is_null() || r.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let v = &*v;
    if !vector_valid(v) {
        return CalcStatus::ErrorArgument;
    }
    let r = &mut *r;
    *r = *v;
    for i in 0..v.dimension as usize {
        r.value[i] *= s;
    }
    CalcStatus::Ok
}

pub unsafe fn vector_dot(a: *const CalcVector, b: *const CalcVector, r: *mut f64) -> CalcStatus {
    if a.is_null() || b.is_null() || r.is_null() {
        return CalcStatus::ErrorDimension;
    }
    let (a, b) = (&*a, &*b);
    if !vector_valid(a) || !vector_valid(b) || a.dimension != b.dimension {
        return CalcStatus::ErrorDimension;
    }
    *r = 0.0;
    for i in 0..a.dimension as usize {
        *r += a.value[i] * b.value[i];
    }
    CalcStatus::Ok
}

pub unsafe fn vector_cross(
    a: *const CalcVector,
    b: *const CalcVector,
    r: *mut CalcVector,
) -> CalcStatus {
    if a.is_null() || b.is_null() || r.is_null() {
        return CalcStatus::ErrorDimension;
    }
    let (a, b) = (&*a, &*b);
    if !vector_valid(a) || !vector_valid(b) || a.dimension != 3 || b.dimension != 3 {
        return CalcStatus::ErrorDimension;
    }
    let r = &mut *r;
    r.dimension = 3;
    r.value[0] = a.value[1] * b.value[2] - a.value[2] * b.value[1];
    r.value[1] = a.value[2] * b.value[0] - a.value[0] * b.value[2];
    r.value[2] = a.value[0] * b.value[1] - a.value[1] * b.value[0];
    CalcStatus::Ok
}

pub unsafe fn vector_magnitude(v: *const CalcVector, r: *mut f64) -> CalcStatus {
    if v.is_null() || r.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let v = &*v;
    if !vector_valid(v) {
        return CalcStatus::ErrorArgument;
    }
    *r = 0.0;
    for i in 0..v.dimension as usize {
        *r += v.value[i] * v.value[i];
    }
    *r = c_sqrt(*r);
    CalcStatus::Ok
}

pub unsafe fn vector_normalize(v: *const CalcVector, r: *mut CalcVector) -> CalcStatus {
    let mut m = 0.0;
    let status = vector_magnitude(v, &mut m);
    if status != CalcStatus::Ok {
        return status;
    }
    if m < CALC_EPSILON {
        return CalcStatus::ErrorDomain;
    }
    vector_scale(v, 1.0 / m, r)
}

pub unsafe fn vector_angle(
    a: *const CalcVector,
    b: *const CalcVector,
    angle: CalcAngle,
    r: *mut f64,
) -> CalcStatus {
    let mut dot = 0.0;
    let mut ma = 0.0;
    let mut mb = 0.0;
    let status = vector_dot(a, b, &mut dot);
    if status != CalcStatus::Ok {
        return status;
    }
    let status = vector_magnitude(a, &mut ma);
    if status != CalcStatus::Ok {
        return status;
    }
    let status = vector_magnitude(b, &mut mb);
    if status != CalcStatus::Ok {
        return status;
    }
    if ma < CALC_EPSILON || mb < CALC_EPSILON {
        return CalcStatus::ErrorDomain;
    }
    let ratio = c_fmax(-1.0, c_fmin(1.0, dot / (ma * mb)));
    *r = radians_to_angle(c_acos(ratio), angle);
    CalcStatus::Ok
}
