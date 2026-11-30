//! 矩阵、向量、统计与表格生成(calculator_engine.c 直译)。
#![allow(dead_code)]

use crate::algebra::solve_linear;
use crate::cmath::*;
use crate::decimal::Decimal;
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

fn statistics_validate(statistics: &CalcStatistics) -> CalcStatus {
    if statistics.count > CALC_ENGINE_STAT_CAPACITY { return CalcStatus::ErrorCapacity; }
    for index in 0..statistics.count {
        if statistics.frequency[index] == 0 { continue; }
        if !finite_number(statistics.x[index]) ||
            (statistics.paired && !finite_number(statistics.y[index])) {
            return CalcStatus::ErrorDomain;
        }
    }
    CalcStatus::Ok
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
    statistics.frequency[statistics.count] = 1;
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
    if statistics.count > CALC_ENGINE_STAT_CAPACITY { return CalcStatus::ErrorCapacity; }
    if index >= statistics.count {
        return CalcStatus::ErrorArgument;
    }
    if !finite_number(x) || !finite_number(y) { return CalcStatus::ErrorArgument; }
    statistics.x[index] = x;
    statistics.y[index] = y;
    CalcStatus::Ok
}

pub unsafe fn statistics_remove(
    statistics: *mut CalcStatistics,
    index: usize,
) -> CalcStatus {
    let statistics = &mut *statistics;
    if statistics.count > CALC_ENGINE_STAT_CAPACITY { return CalcStatus::ErrorCapacity; }
    if index >= statistics.count {
        return CalcStatus::ErrorArgument;
    }
    if index + 1 < statistics.count {
        let remaining = statistics.count - index - 1;
        statistics.x.copy_within(index + 1..index + 1 + remaining, index);
        statistics.y.copy_within(index + 1..index + 1 + remaining, index);
        statistics.frequency.copy_within(index + 1..index + 1 + remaining, index);
    }
    statistics.count -= 1;
    CalcStatus::Ok
}

pub unsafe fn statistics_summarize(
    statistics: *const CalcStatistics,
    summary: *mut CalcStatisticsSummary,
) -> CalcStatus {
    let statistics = &*statistics;
    let status = statistics_validate(statistics);
    if status != CalcStatus::Ok { return status; }
    let summary = &mut *summary;
    let mut vx = 0.0;
    let mut vy = 0.0;
    let mut total: usize = 0;
    /* count comes from C memory; never trust it past the fixed arrays. */
    let count = statistics.count.min(CALC_ENGINE_STAT_CAPACITY);
    if count == 0 {
        return CalcStatus::ErrorArgument;
    }
    *summary = unsafe { core::mem::zeroed() };
    for i in 0..count {
        let weight = statistics.frequency[i] as usize;
        if weight == 0 { continue; }
        total = total.saturating_add(weight);
        let w = weight as f64;
        summary.sum_x += w * statistics.x[i];
        summary.sum_x2 += w * statistics.x[i] * statistics.x[i];
        if statistics.paired {
            summary.sum_y += w * statistics.y[i];
            summary.sum_y2 += w * statistics.y[i] * statistics.y[i];
            summary.sum_xy += w * statistics.x[i] * statistics.y[i];
        }
    }
    if total == 0 { return CalcStatus::ErrorArgument; }
    summary.n = total;
    summary.mean_x = summary.sum_x / summary.n as f64;
    summary.mean_y = summary.sum_y / summary.n as f64;
    for i in 0..count {
        let weight = statistics.frequency[i] as f64;
        if weight == 0.0 { continue; }
        let dx = statistics.x[i] - summary.mean_x;
        vx += weight * dx * dx;
        if statistics.paired {
            let dy = statistics.y[i] - summary.mean_y;
            vy += weight * dy * dy;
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

fn weighted_linear_fit(
    x: &[f64], y: &[f64], weights: &[u16], n: usize,
    a: &mut f64, b: &mut f64, correlation: &mut f64,
) -> CalcStatus {
    let mut sw = 0.0;
    let mut sx = 0.0;
    let mut sy = 0.0;
    let mut sxx = 0.0;
    let mut syy = 0.0;
    let mut sxy = 0.0;
    for i in 0..n {
        let w = weights[i] as f64;
        if w == 0.0 { continue; }
        sw += w;
        sx += w * x[i];
        sy += w * y[i];
        sxx += w * x[i] * x[i];
        syy += w * y[i] * y[i];
        sxy += w * x[i] * y[i];
    }
    if sw < 2.0 { return CalcStatus::ErrorArgument; }
    let mut denominator = sw * sxx - sx * sx;
    if c_fabs(denominator) < CALC_EPSILON { return CalcStatus::ErrorSingular; }
    *b = (sw * sxy - sx * sy) / denominator;
    *a = (sy - *b * sx) / sw;
    denominator = c_sqrt((sw * sxx - sx * sx) * (sw * syy - sy * sy));
    *correlation = if denominator > CALC_EPSILON { (sw * sxy - sx * sy) / denominator } else { 0.0 };
    CalcStatus::Ok
}

pub unsafe fn statistics_regression(
    statistics: *const CalcStatistics,
    regression_type: CalcRegressionType,
    result: *mut CalcRegression,
) -> CalcStatus {
    let statistics = &*statistics;
    let status = statistics_validate(statistics);
    if status != CalcStatus::Ok { return status; }
    let result = &mut *result;
    let mut tx = [0.0f64; CALC_ENGINE_STAT_CAPACITY];
    let mut ty = [0.0f64; CALC_ENGINE_STAT_CAPACITY];
    let mut weights = [0u16; CALC_ENGINE_STAT_CAPACITY];
    /* count comes from C memory; never trust it past the fixed arrays. */
    let count = statistics.count.min(CALC_ENGINE_STAT_CAPACITY);
    let total_weight: usize = (0..count).map(|i| statistics.frequency[i] as usize).sum();
    if !statistics.paired || total_weight < 2 {
        return CalcStatus::ErrorArgument;
    }
    *result = unsafe { core::mem::zeroed() };
    if regression_type == CalcRegressionType::Quadratic {
        let mut coefficients = [[0.0f64; 4]; 4];
        let mut constants = [0.0f64; 4];
        let mut solution = [0.0f64; 4];
        for i in 0..count {
            let w = statistics.frequency[i] as f64;
            if w == 0.0 { continue; }
            let x = statistics.x[i];
            let y = statistics.y[i];
            let x2 = x * x;
            coefficients[0][0] += w;
            coefficients[0][1] += w * x;
            coefficients[0][2] += w * x2;
            coefficients[1][0] += w * x;
            coefficients[1][1] += w * x2;
            coefficients[1][2] += w * x2 * x;
            coefficients[2][0] += w * x2;
            coefficients[2][1] += w * x2 * x;
            coefficients[2][2] += w * x2 * x2;
            constants[0] += w * y;
            constants[1] += w * x * y;
            constants[2] += w * x2 * y;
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
    for i in 0..count {
        let x = statistics.x[i];
        let y = statistics.y[i];
        weights[i] = statistics.frequency[i];
        if weights[i] == 0 { continue; }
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
            CalcRegressionType::ExponentialBase => {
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
    let status = weighted_linear_fit(
        &tx,
        &ty,
        &weights,
        count,
        &mut result.a,
        &mut result.b,
        &mut result.correlation,
    );
    if status == CalcStatus::Ok
        && (regression_type == CalcRegressionType::Exponential
            || regression_type == CalcRegressionType::ExponentialBase
            || regression_type == CalcRegressionType::Power)
    {
        result.a = c_exp(result.a);
        if regression_type == CalcRegressionType::ExponentialBase {
            result.b = c_exp(result.b);
        }
    }
    status
}

pub unsafe fn statistics_quantile(statistics: *const CalcStatistics, probability: f64, y_axis: bool, result: *mut f64) -> CalcStatus {
    if statistics.is_null() || result.is_null() || !(0.0..=1.0).contains(&probability) { return CalcStatus::ErrorArgument; }
    let s = &*statistics;
    let status = statistics_validate(s);
    if status != CalcStatus::Ok { return status; }
    if s.count == 0 || s.count > CALC_ENGINE_STAT_CAPACITY || (y_axis && !s.paired) { return CalcStatus::ErrorArgument; }
    let mut sorted = [0.0; CALC_ENGINE_STAT_CAPACITY];
    let mut weights = [0u16; CALC_ENGINE_STAT_CAPACITY];
    let mut total: usize = 0;
    let mut used: usize = 0;
    for i in 0..s.count {
        let weight = s.frequency[i];
        if weight == 0 { continue; }
        let value = if y_axis { s.y[i] } else { s.x[i] };
        let mut j = used;
        while j > 0 && sorted[j-1] > value {
            sorted[j] = sorted[j-1];
            weights[j] = weights[j-1];
            j -= 1;
        }
        sorted[j] = value;
        weights[j] = weight;
        used += 1;
        total += weight as usize;
    }
    if total == 0 { return CalcStatus::ErrorArgument; }
    let rank_value = |rank: usize| -> f64 {
        let mut offset = 0usize;
        for i in 0..used {
            if weights[i] == 0 { continue; }
            let end = offset + weights[i] as usize;
            if rank < end { return sorted[i]; }
            offset = end;
        }
        sorted[used - 1]
    };
    // CW quartiles: median of each half, excluding the overall median.
    let median = |start: usize, length: usize| -> f64 {
        if length == 0 { return rank_value(start.min(total - 1)); }
        let middle = start + length / 2;
        if length % 2 == 0 {
            let left = rank_value(middle - 1);
            let right = rank_value(middle);
            if (left > 0.0) == (right > 0.0) &&
                (c_fabs(left) > f64::MAX * 0.5 || c_fabs(right) > f64::MAX * 0.5) {
                left * 0.5 + right * 0.5
            } else { (left + right) * 0.5 }
        } else { rank_value(middle) }
    };
    *result = if probability == 0.0 { rank_value(0) }
        else if probability == 1.0 { rank_value(total-1) }
        else if probability == 0.5 { median(0,total) }
        else if probability == 0.25 { median(0,total/2) }
        else if probability == 0.75 { median((total+1)/2,total/2) }
        else { return CalcStatus::ErrorArgument; };
    CalcStatus::Ok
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
        CalcRegressionType::ExponentialBase => {
            if r.b <= 0.0 { return CalcStatus::ErrorDomain; }
            *y = r.a * c_pow(r.b, x);
        }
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

pub unsafe fn statistics_predict_x(r: *const CalcRegression, kind: CalcRegressionType, y: f64, roots: *mut f64, count: *mut usize) -> CalcStatus {
    if r.is_null() || roots.is_null() || count.is_null() || !finite_number(y) { return CalcStatus::ErrorArgument; }
    let r = &*r;
    *count = 1;
    let x = match kind {
        CalcRegressionType::Linear => {
            if r.b == 0.0 { return CalcStatus::ErrorSingular; } (y-r.a)/r.b
        }
        CalcRegressionType::Logarithmic => {
            if r.b == 0.0 { return CalcStatus::ErrorSingular; } c_exp((y-r.a)/r.b)
        }
        CalcRegressionType::Exponential => {
            if r.b == 0.0 || r.a == 0.0 || y/r.a <= 0.0 { return CalcStatus::ErrorDomain; } c_log(y/r.a)/r.b
        }
        CalcRegressionType::ExponentialBase => {
            if r.b <= 0.0 || r.b == 1.0 || r.a == 0.0 || y/r.a <= 0.0 {
                return CalcStatus::ErrorDomain;
            }
            c_log(y/r.a)/c_log(r.b)
        }
        CalcRegressionType::Power => {
            if r.b == 0.0 || r.a == 0.0 || y/r.a <= 0.0 { return CalcStatus::ErrorDomain; } c_pow(y/r.a,1.0/r.b)
        }
        CalcRegressionType::Inverse => {
            if y == r.a || r.b == 0.0 { return CalcStatus::ErrorDomain; } r.b/(y-r.a)
        }
        CalcRegressionType::Quadratic => {
            if r.c == 0.0 {
                if r.b == 0.0 { return CalcStatus::ErrorSingular; } (y-r.a)/r.b
            } else {
                let d = r.b*r.b - 4.0*r.c*(r.a-y);
                if d < 0.0 { return CalcStatus::ErrorDomain; }
                if d > 0.0 { *roots.add(1) = (-r.b-c_sqrt(d))/(2.0*r.c); *count = 2; }
                (-r.b+c_sqrt(d))/(2.0*r.c)
            }
        }
    };
    if !finite_number(x) { return CalcStatus::ErrorOverflow; }
    *roots = x; CalcStatus::Ok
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

/// CW-sized decimal determinant path. The public engine matrix ABI is generic,
/// but the calculator's own Matrix app is limited to 4x4; keeping this scratch
/// array at that limit avoids a multi-kilobyte temporary on the Legacy stack.
pub unsafe fn matrix_determinant_decimal_cw_v1(
    m: *const CalcMatrix,
    workspace: *mut Decimal,
    workspace_count: usize,
    determinant: *mut Decimal,
) -> CalcStatus {
    const WORKSPACE_CELLS: usize = 16;
    if m.is_null() || workspace.is_null() || determinant.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let m = &*m;
    if !matrix_valid(m) || m.rows != m.columns || m.rows > 4 {
        return CalcStatus::ErrorDimension;
    }
    if workspace_count < WORKSPACE_CELLS {
        return CalcStatus::ErrorCapacity;
    }
    let n = m.rows as usize;
    let values = core::slice::from_raw_parts_mut(workspace, WORKSPACE_CELLS);
    values.fill(Decimal::ZERO);
    for row in 0..n {
        for column in 0..n {
            let Some(value) = Decimal::from_f64(m.value[row][column]) else {
                return CalcStatus::ErrorDomain;
            };
            if !value.is_within_cw_range() {
                return CalcStatus::ErrorDomain;
            }
            values[row * 4 + column] = value;
        }
    }

    crate::decimal_matrix::determinant_in_workspace(values.as_mut_ptr(), n, determinant)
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

#[cfg(test)]
mod decimal_matrix_tests {
    use super::*;

    #[test]
    fn vector_decimal_copy_validates_legacy_mirror_and_commits_atomically() {
        let mut engine: CalculatorEngine = unsafe { core::mem::zeroed() };
        unsafe { crate::api::calculator_engine_init(&mut engine) };
        let value = Decimal::from_i64(1).divide(Decimal::from_i64(3)).unwrap();
        let source = [value, Decimal::from_i64(2), Decimal::ZERO];
        assert_eq!(unsafe {
            crate::api::calculator_engine_sync_vector_decimal_cw_v1(
                &mut engine, 0, 2, source.as_ptr())
        }, CalcStatus::Ok);

        engine.vector[1].dimension = 2;
        engine.vector[1].value = [7.0, 8.0, 0.0];
        let destination_before = engine.vector[1];
        engine.vector[0].value[0] = 0.5;
        assert_eq!(unsafe {
            crate::api::calculator_engine_copy_vector_decimal_cw_v1(
                &mut engine, 1, 0)
        }, CalcStatus::ErrorDomain);
        assert_eq!(engine.vector[1].dimension, destination_before.dimension);
        assert_eq!(engine.vector[1].value, destination_before.value);

        engine.vector[0].value[0] = value.to_f64();
        assert_eq!(unsafe {
            crate::api::calculator_engine_copy_vector_decimal_cw_v1(
                &mut engine, 1, 0)
        }, CalcStatus::Ok);
        let mut copied = Decimal::ZERO;
        assert_eq!(unsafe {
            crate::api::calculator_engine_get_vector_component_decimal_cw_v1(
                &engine, 1, 0, &mut copied)
        }, CalcStatus::Ok);
        assert_eq!(copied, value);
    }

    #[test]
    fn cw_decimal_determinant_keeps_small_nonzero_result() {
        let mut matrix: CalcMatrix = unsafe { core::mem::zeroed() };
        matrix.rows = 2;
        matrix.columns = 2;
        matrix.value[0][0] = 1.0;
        matrix.value[0][1] = 1.0;
        matrix.value[1][0] = 1.0;
        matrix.value[1][1] = 1.0 + 1.0e-13;
        let mut workspace = [Decimal::ZERO; 16];
        let mut determinant = Decimal::ZERO;

        assert_eq!(unsafe {
            matrix_determinant_decimal_cw_v1(
                &matrix, workspace.as_mut_ptr(), workspace.len() - 1, &mut determinant)
        }, CalcStatus::ErrorCapacity);
        assert_eq!(unsafe {
            matrix_determinant_decimal_cw_v1(
                &matrix, workspace.as_mut_ptr(), workspace.len(), &mut determinant)
        }, CalcStatus::Ok);
        assert!((determinant.to_f64() - 9.99e-14).abs() < 1.0e-28);

        let mut legacy = 0.0;
        assert_eq!(unsafe { matrix_determinant(&matrix, &mut legacy) },
                   CalcStatus::Ok);
        assert_eq!(legacy, 0.0);
    }

    #[test]
    fn cw_decimal_determinant_handles_row_swaps_and_dimension_limits() {
        let mut matrix: CalcMatrix = unsafe { core::mem::zeroed() };
        matrix.rows = 3;
        matrix.columns = 3;
        matrix.value[0][0] = 0.0;
        matrix.value[0][1] = 2.0;
        matrix.value[0][2] = 1.0;
        matrix.value[1][0] = 1.0;
        matrix.value[1][1] = 0.0;
        matrix.value[1][2] = 3.0;
        matrix.value[2][0] = 4.0;
        matrix.value[2][1] = 1.0;
        matrix.value[2][2] = 8.0;
        let mut workspace = [Decimal::ZERO; 16];
        let mut determinant = Decimal::ZERO;
        assert_eq!(unsafe {
            matrix_determinant_decimal_cw_v1(
                &matrix, workspace.as_mut_ptr(), workspace.len(), &mut determinant)
        }, CalcStatus::Ok);
        assert_eq!(determinant.to_f64(), 9.0);

        matrix.rows = 5;
        matrix.columns = 5;
        assert_eq!(unsafe {
            matrix_determinant_decimal_cw_v1(
                &matrix, workspace.as_mut_ptr(), workspace.len(), &mut determinant)
        }, CalcStatus::ErrorDimension);
    }

    #[test]
    fn cw_decimal_vector_dot_uses_caller_workspace_and_keeps_small_sum() {
        let mut left: CalcVector = unsafe { core::mem::zeroed() };
        let mut right: CalcVector = unsafe { core::mem::zeroed() };
        left.dimension = 2;
        right.dimension = 2;
        left.value[0] = 1.0;
        left.value[1] = 1.0;
        right.value[0] = 1.0;
        right.value[1] = -1.0 + 1.0e-13;
        let mut workspace = [Decimal::ZERO; 6];
        let mut result = Decimal::ZERO;

        assert_eq!(unsafe {
            vector_dot_decimal_cw_v1(
                &left, &right, ptr::null(), ptr::null(),
                workspace.as_mut_ptr(), 5, &mut result)
        }, CalcStatus::ErrorCapacity);
        assert_eq!(unsafe {
            vector_dot_decimal_cw_v1(
                &left, &right, ptr::null(), ptr::null(),
                workspace.as_mut_ptr(), workspace.len(), &mut result)
        }, CalcStatus::Ok);
        assert!(result.to_f64() > 9.9e-14 && result.to_f64() < 1.01e-13);
    }

    #[test]
    fn cw_decimal_vector_add_subtract_and_scale_are_transactional() {
        let mut left: CalcVector = unsafe { core::mem::zeroed() };
        let mut right: CalcVector = unsafe { core::mem::zeroed() };
        left.dimension = 2;
        right.dimension = 2;
        left.value[0] = 1.0e16;
        left.value[1] = 1.0;
        right.value[0] = -1.0e16;
        right.value[1] = 2.0;
        let left_decimal = [Decimal::parse(b"1e16").unwrap(),
                            Decimal::from_i64(1), Decimal::ZERO];
        let right_decimal = [Decimal::parse(b"-1e16").unwrap(),
                             Decimal::from_i64(2), Decimal::ZERO];
        let mut workspace = [Decimal::ZERO; 6];
        let mut result = [Decimal::from_i64(77); 3];

        assert_eq!(unsafe {
            vector_add_subtract_decimal_cw_v1(
                &left, &right, left_decimal.as_ptr(), right_decimal.as_ptr(),
                0, workspace.as_mut_ptr(), workspace.len() - 1, result.as_mut_ptr())
        }, CalcStatus::ErrorCapacity);
        assert_eq!(result, [Decimal::from_i64(77); 3]);
        assert_eq!(unsafe {
            vector_add_subtract_decimal_cw_v1(
                &left, &right, left_decimal.as_ptr(), right_decimal.as_ptr(),
                0, workspace.as_mut_ptr(), workspace.len(), result.as_mut_ptr())
        }, CalcStatus::Ok);
        assert_eq!(result, [Decimal::ZERO, Decimal::from_i64(3), Decimal::ZERO]);
        assert_eq!(unsafe {
            vector_add_subtract_decimal_cw_v1(
                &left, &right, left_decimal.as_ptr(), right_decimal.as_ptr(),
                1, workspace.as_mut_ptr(), workspace.len(), result.as_mut_ptr())
        }, CalcStatus::Ok);
        assert_eq!(result[0], Decimal::parse(b"2e16").unwrap());
        assert_eq!(result[1], Decimal::from_i64(-1));

        left.value[0] = 3.0;
        left.value[1] = 6.0;
        let left_decimal = [Decimal::from_i64(3), Decimal::from_i64(6), Decimal::ZERO];
        let scalar = Decimal::from_i64(1).divide(Decimal::from_i64(3)).unwrap();
        result = [Decimal::from_i64(77); 3];
        assert_eq!(unsafe {
            vector_scale_decimal_cw_v1(
                &left, left_decimal.as_ptr(), &scalar, workspace.as_mut_ptr(),
                workspace.len(), result.as_mut_ptr())
        }, CalcStatus::Ok);
        assert_eq!(result, [Decimal::from_i64(1), Decimal::from_i64(2), Decimal::ZERO]);

        let too_large = Decimal::parse(b"9e99").unwrap();
        result = [Decimal::from_i64(77); 3];
        assert_eq!(unsafe {
            vector_scale_decimal_cw_v1(
                &left, left_decimal.as_ptr(), &too_large, workspace.as_mut_ptr(),
                workspace.len(), result.as_mut_ptr())
        }, CalcStatus::ErrorOverflow);
        assert_eq!(result, [Decimal::from_i64(77); 3]);
    }

    #[test]
    fn cw_decimal_vector_magnitude_uses_decimal_squares_and_root() {
        let mut vector: CalcVector = unsafe { core::mem::zeroed() };
        vector.dimension = 2;
        vector.value[0] = 3.0;
        vector.value[1] = 4.0;
        let mut workspace = [Decimal::ZERO; 6];
        let mut magnitude = Decimal::ZERO;
        assert_eq!(unsafe {
            vector_magnitude_decimal_cw_v1(
                &vector, ptr::null(), workspace.as_mut_ptr(),
                workspace.len(), &mut magnitude)
        }, CalcStatus::Ok);
        assert_eq!(magnitude, Decimal::from_i64(5));
    }

    #[test]
    fn cw_decimal_vector_angle_preserves_small_angles_lost_by_binary64() {
        let mut left: CalcVector = unsafe { core::mem::zeroed() };
        let mut right: CalcVector = unsafe { core::mem::zeroed() };
        left.dimension = 2;
        right.dimension = 2;
        left.value[0] = 1.0;
        right.value[0] = 1.0;
        right.value[1] = 1.0e-13;
        let left_decimal = [Decimal::from_i64(1), Decimal::ZERO, Decimal::ZERO];
        let mut right_decimal = [Decimal::from_i64(1),
            Decimal::parse(b"1e-13").unwrap(), Decimal::ZERO];
        let mut workspace = [Decimal::ZERO; 6];
        let mut angle = Decimal::from_i64(99);

        assert_eq!(unsafe {
            vector_angle_decimal_cw_v1(
                &left, &right, left_decimal.as_ptr(), right_decimal.as_ptr(),
                CalcAngle::Deg,
                workspace.as_mut_ptr(), workspace.len() - 1, &mut angle)
        }, CalcStatus::ErrorCapacity);
        assert_eq!(angle, Decimal::from_i64(99));
        assert_eq!(unsafe {
            vector_angle_decimal_cw_v1(
                &left, &right, left_decimal.as_ptr(), right_decimal.as_ptr(),
                CalcAngle::Deg,
                workspace.as_mut_ptr(), workspace.len(), &mut angle)
        }, CalcStatus::Ok);
        assert!(angle.to_f64() > 5.7e-12 && angle.to_f64() < 5.8e-12,
            "unexpected small angle: {}", angle.to_f64());

        let mut legacy = 1.0;
        assert_eq!(unsafe { vector_angle(&left, &right, CalcAngle::Deg, &mut legacy) },
                   CalcStatus::Ok);
        assert_eq!(legacy, 0.0);

        right_decimal[0] = Decimal::ZERO;
        right_decimal[1] = Decimal::from_i64(1);
        assert_eq!(unsafe {
            vector_angle_decimal_cw_v1(
                &left, &right, left_decimal.as_ptr(), right_decimal.as_ptr(),
                CalcAngle::Deg, workspace.as_mut_ptr(), workspace.len(), &mut angle)
        }, CalcStatus::Ok);
        assert!((angle.to_f64() - 90.0).abs() < 1.0e-20);
        assert_eq!(unsafe {
            vector_angle_decimal_cw_v1(
                &left, &right, left_decimal.as_ptr(), right_decimal.as_ptr(),
                CalcAngle::Gra, workspace.as_mut_ptr(), workspace.len(), &mut angle)
        }, CalcStatus::Ok);
        assert!((angle.to_f64() - 100.0).abs() < 1.0e-20);
        assert_eq!(unsafe {
            vector_angle_decimal_cw_v1(
                &left, &right, left_decimal.as_ptr(), right_decimal.as_ptr(),
                CalcAngle::Rad, workspace.as_mut_ptr(), workspace.len(), &mut angle)
        }, CalcStatus::Ok);
        assert!((angle.to_f64() - crate::cmath::M_PI / 2.0).abs() < 1.0e-20);

        right_decimal[0] = Decimal::from_i64(-1);
        right_decimal[1] = Decimal::ZERO;
        assert_eq!(unsafe {
            vector_angle_decimal_cw_v1(
                &left, &right, left_decimal.as_ptr(), right_decimal.as_ptr(),
                CalcAngle::Deg, workspace.as_mut_ptr(), workspace.len(), &mut angle)
        }, CalcStatus::Ok);
        assert_eq!(angle, Decimal::from_i64(180));

        right_decimal[0] = Decimal::ZERO;
        right_decimal[1] = Decimal::ZERO;
        right.value[0] = 0.0;
        right.value[1] = 0.0;
        let preserved_angle = angle;
        assert_eq!(unsafe {
            vector_angle_decimal_cw_v1(
                &left, &right, left_decimal.as_ptr(), right_decimal.as_ptr(),
                CalcAngle::Deg,
                workspace.as_mut_ptr(), workspace.len(), &mut angle)
        }, CalcStatus::ErrorDomain);
        assert_eq!(angle, preserved_angle);
    }

    #[test]
    fn cw_decimal_cross_and_unit_vectors_return_typed_components() {
        let mut left: CalcVector = unsafe { core::mem::zeroed() };
        let mut right: CalcVector = unsafe { core::mem::zeroed() };
        left.dimension = 3;
        right.dimension = 3;
        left.value[0] = 1.0;
        right.value[1] = 1.0;
        let mut workspace = [Decimal::ZERO; 6];
        let mut output = [Decimal::ZERO; 3];
        assert_eq!(unsafe {
            vector_cross_decimal_cw_v1(
                &left, &right, ptr::null(), ptr::null(),
                workspace.as_mut_ptr(), workspace.len(), output.as_mut_ptr())
        }, CalcStatus::Ok);
        assert_eq!(output[0], Decimal::ZERO);
        assert_eq!(output[1], Decimal::ZERO);
        assert_eq!(output[2], Decimal::from_i64(1));

        left.dimension = 2;
        left.value[0] = 3.0;
        left.value[1] = 4.0;
        assert_eq!(unsafe {
            vector_normalize_decimal_cw_v1(
                &left, ptr::null(), workspace.as_mut_ptr(),
                workspace.len(), output.as_mut_ptr())
        }, CalcStatus::Ok);
        assert!((output[0].to_f64() - 0.6).abs() < 1e-31);
        assert!((output[1].to_f64() - 0.8).abs() < 1e-31);
        assert_eq!(output[2], Decimal::ZERO);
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

/// CW Decimal dot product; caller supplies six cells so 2D and 3D vectors use
/// one fixed workspace size and do not create Decimal arrays on the task stack.
unsafe fn vector_decimal_component(
    vector: &CalcVector,
    shadow: *const Decimal,
    index: usize,
) -> Option<Decimal> {
    let value = if shadow.is_null() {
        Decimal::from_f64(vector.value[index])?
    } else {
        *shadow.add(index)
    };
    if value.is_valid() && value.is_within_cw_range() {
        Some(value)
    } else {
        None
    }
}

/// Decimal vector addition/subtraction for the CW calculation path.
/// `operation` is 0 for addition and 1 for subtraction.
pub unsafe fn vector_add_subtract_decimal_cw_v1(
    a: *const CalcVector,
    b: *const CalcVector,
    a_decimal: *const Decimal,
    b_decimal: *const Decimal,
    operation: u8,
    workspace: *mut Decimal,
    workspace_count: usize,
    result: *mut Decimal,
) -> CalcStatus {
    const WORKSPACE_CELLS: usize = 6;
    if a.is_null() || b.is_null() || workspace.is_null() || result.is_null() ||
        operation > 1 {
        return CalcStatus::ErrorArgument;
    }
    let (a_value, b_value) = (&*a, &*b);
    if !vector_valid(a_value) || !vector_valid(b_value) ||
        a_value.dimension != b_value.dimension {
        return CalcStatus::ErrorDimension;
    }
    if workspace_count < WORKSPACE_CELLS {
        return CalcStatus::ErrorCapacity;
    }
    let dimension = a_value.dimension as usize;
    let workspace = core::slice::from_raw_parts_mut(workspace, WORKSPACE_CELLS);
    for index in 0..dimension {
        let Some(left) = vector_decimal_component(a_value, a_decimal, index) else {
            return CalcStatus::ErrorDomain;
        };
        let Some(right) = vector_decimal_component(b_value, b_decimal, index) else {
            return CalcStatus::ErrorDomain;
        };
        workspace[index] = left;
        workspace[3 + index] = right;
    }
    let mut values = [Decimal::ZERO; 3];
    for index in 0..dimension {
        let value = if operation == 0 {
            workspace[index].add(workspace[3 + index])
        } else {
            workspace[index].subtract(workspace[3 + index])
        };
        let Some(mut value) = value else { return CalcStatus::ErrorOverflow; };
        if value.round_precision(crate::decimal::DECIMAL_CW_DIGITS).is_none() {
            return CalcStatus::ErrorOverflow;
        }
        values[index] = value;
    }
    core::ptr::copy_nonoverlapping(values.as_ptr(), result, values.len());
    CalcStatus::Ok
}

/// Decimal scalar multiplication for a CW vector; output is untouched on
/// range or workspace errors so the VctAns transaction can commit atomically.
pub unsafe fn vector_scale_decimal_cw_v1(
    vector: *const CalcVector,
    vector_decimal: *const Decimal,
    scalar: *const Decimal,
    workspace: *mut Decimal,
    workspace_count: usize,
    result: *mut Decimal,
) -> CalcStatus {
    const WORKSPACE_CELLS: usize = 6;
    if vector.is_null() || scalar.is_null() || workspace.is_null() || result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let vector = &*vector;
    let scalar = *scalar;
    if !vector_valid(vector) { return CalcStatus::ErrorDimension; }
    if !scalar.is_valid() || !scalar.is_within_cw_range() {
        return CalcStatus::ErrorDomain;
    }
    if workspace_count < WORKSPACE_CELLS {
        return CalcStatus::ErrorCapacity;
    }
    let dimension = vector.dimension as usize;
    let workspace = core::slice::from_raw_parts_mut(workspace, WORKSPACE_CELLS);
    for index in 0..dimension {
        let Some(value) = vector_decimal_component(vector, vector_decimal, index) else {
            return CalcStatus::ErrorDomain;
        };
        workspace[index] = value;
    }
    let mut values = [Decimal::ZERO; 3];
    for index in 0..dimension {
        let Some(mut value) = workspace[index].multiply(scalar) else {
            return CalcStatus::ErrorOverflow;
        };
        if value.round_precision(crate::decimal::DECIMAL_CW_DIGITS).is_none() {
            return CalcStatus::ErrorOverflow;
        }
        values[index] = value;
    }
    core::ptr::copy_nonoverlapping(values.as_ptr(), result, values.len());
    CalcStatus::Ok
}

pub unsafe fn vector_dot_decimal_cw_v1(
    a: *const CalcVector,
    b: *const CalcVector,
    a_decimal: *const Decimal,
    b_decimal: *const Decimal,
    workspace: *mut Decimal,
    workspace_count: usize,
    result: *mut Decimal,
) -> CalcStatus {
    const WORKSPACE_CELLS: usize = 6;
    if a.is_null() || b.is_null() || workspace.is_null() || result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let (a, b) = (&*a, &*b);
    if !vector_valid(a) || !vector_valid(b) || a.dimension != b.dimension {
        return CalcStatus::ErrorDimension;
    }
    if workspace_count < WORKSPACE_CELLS {
        return CalcStatus::ErrorCapacity;
    }
    let dimension = a.dimension as usize;
    let workspace = core::slice::from_raw_parts_mut(workspace, WORKSPACE_CELLS);
    workspace.fill(Decimal::ZERO);
    for index in 0..dimension {
        let Some(left) = vector_decimal_component(a, a_decimal, index) else {
            return CalcStatus::ErrorDomain;
        };
        let Some(right) = vector_decimal_component(b, b_decimal, index) else {
            return CalcStatus::ErrorDomain;
        };
        workspace[index] = left;
        workspace[dimension + index] = right;
    }
    let mut sum = Decimal::ZERO;
    for index in 0..dimension {
        let Some(product) = workspace[index].multiply(workspace[dimension + index]) else {
            return CalcStatus::ErrorDomain;
        };
        let Some(next) = sum.add(product) else {
            return CalcStatus::ErrorDomain;
        };
        sum = next;
    }
    if sum.round_precision(crate::decimal::DECIMAL_CW_DIGITS).is_none() {
        return CalcStatus::ErrorOverflow;
    }
    *result = sum;
    CalcStatus::Ok
}

pub unsafe fn vector_magnitude_decimal_cw_v1(
    vector: *const CalcVector,
    vector_decimal: *const Decimal,
    workspace: *mut Decimal,
    workspace_count: usize,
    result: *mut Decimal,
) -> CalcStatus {
    const WORKSPACE_CELLS: usize = 6;
    if vector.is_null() || workspace.is_null() || result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let vector = &*vector;
    if !vector_valid(vector) {
        return CalcStatus::ErrorDimension;
    }
    if workspace_count < WORKSPACE_CELLS {
        return CalcStatus::ErrorCapacity;
    }
    let dimension = vector.dimension as usize;
    let workspace = core::slice::from_raw_parts_mut(workspace, WORKSPACE_CELLS);
    workspace.fill(Decimal::ZERO);
    let mut sum = Decimal::ZERO;
    for index in 0..dimension {
        let Some(value) = vector_decimal_component(vector, vector_decimal, index) else {
            return CalcStatus::ErrorDomain;
        };
        workspace[index] = value;
        let Some(square) = workspace[index].multiply(workspace[index]) else {
            return CalcStatus::ErrorDomain;
        };
        let Some(next) = sum.add(square) else {
            return CalcStatus::ErrorDomain;
        };
        sum = next;
    }
    let Some(mut magnitude) = sum.square_root() else {
        return CalcStatus::ErrorDomain;
    };
    if magnitude.round_precision(crate::decimal::DECIMAL_CW_DIGITS).is_none() {
        return CalcStatus::ErrorOverflow;
    }
    *result = magnitude;
    CalcStatus::Ok
}

/// CW AngleV using Decimal dot products, magnitudes, ratio, and inverse
/// cosine. Caller owns a six-cell workspace so the controller does not put
/// Decimal arrays on the Legacy task stack.
pub unsafe fn vector_angle_decimal_cw_v1(
    a: *const CalcVector,
    b: *const CalcVector,
    a_decimal: *const Decimal,
    b_decimal: *const Decimal,
    angle: CalcAngle,
    workspace: *mut Decimal,
    workspace_count: usize,
    result: *mut Decimal,
) -> CalcStatus {
    const WORKSPACE_CELLS: usize = 6;
    if a.is_null() || b.is_null() || workspace.is_null() || result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    if workspace_count < WORKSPACE_CELLS {
        return CalcStatus::ErrorCapacity;
    }
    let (a_value, b_value) = (&*a, &*b);
    if !vector_valid(a_value) || !vector_valid(b_value) ||
        a_value.dimension != b_value.dimension {
        return CalcStatus::ErrorDimension;
    }
    let dimension = a_value.dimension as usize;
    let workspace = core::slice::from_raw_parts_mut(workspace, WORKSPACE_CELLS);
    let mut dot = Decimal::ZERO;
    let mut square_a = Decimal::ZERO;
    let mut square_b = Decimal::ZERO;
    for index in 0..dimension {
        let Some(left) = vector_decimal_component(a_value, a_decimal, index) else {
            return CalcStatus::ErrorDomain;
        };
        let Some(right) = vector_decimal_component(b_value, b_decimal, index) else {
            return CalcStatus::ErrorDomain;
        };
        workspace[index] = left;
        workspace[3 + index] = right;
        let Some(dot_term) = left.multiply(right) else {
            return CalcStatus::ErrorOverflow;
        };
        let Some(next_dot) = dot.add(dot_term) else {
            return CalcStatus::ErrorOverflow;
        };
        dot = next_dot;
        let Some(a_term) = left.multiply(left) else {
            return CalcStatus::ErrorOverflow;
        };
        let Some(next_a) = square_a.add(a_term) else {
            return CalcStatus::ErrorOverflow;
        };
        square_a = next_a;
        let Some(b_term) = right.multiply(right) else {
            return CalcStatus::ErrorOverflow;
        };
        let Some(next_b) = square_b.add(b_term) else {
            return CalcStatus::ErrorOverflow;
        };
        square_b = next_b;
    }
    let Some(magnitude_a) = square_a.square_root() else {
        return CalcStatus::ErrorDomain;
    };
    let Some(magnitude_b) = square_b.square_root() else {
        return CalcStatus::ErrorDomain;
    };
    if magnitude_a.is_zero() || magnitude_b.is_zero() {
        return CalcStatus::ErrorDomain;
    }
    let Some(denominator) = magnitude_a.multiply(magnitude_b) else {
        return CalcStatus::ErrorOverflow;
    };
    let Some(mut cosine) = dot.divide(denominator) else {
        return CalcStatus::ErrorOverflow;
    };
    let one = Decimal::from_i64(1);
    if cosine.compare_magnitude(one) == core::cmp::Ordering::Greater {
        cosine = if cosine.sign == 2 { one.negate() } else { one };
    }
    let Some(value) = cosine.inverse_cosine(angle) else {
        return CalcStatus::ErrorDomain;
    };
    let mut value = value;
    if value.round_precision(crate::decimal::DECIMAL_CW_DIGITS).is_none() {
        return CalcStatus::ErrorOverflow;
    }
    *result = value;
    CalcStatus::Ok
}

pub unsafe fn vector_cross_decimal_cw_v1(
    a: *const CalcVector,
    b: *const CalcVector,
    a_decimal: *const Decimal,
    b_decimal: *const Decimal,
    workspace: *mut Decimal,
    workspace_count: usize,
    result: *mut Decimal,
) -> CalcStatus {
    const WORKSPACE_CELLS: usize = 6;
    if a.is_null() || b.is_null() || workspace.is_null() || result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let (a, b) = (&*a, &*b);
    if !vector_valid(a) || !vector_valid(b) || a.dimension != 3 || b.dimension != 3 {
        return CalcStatus::ErrorDimension;
    }
    if workspace_count < WORKSPACE_CELLS {
        return CalcStatus::ErrorCapacity;
    }
    let workspace = core::slice::from_raw_parts_mut(workspace, WORKSPACE_CELLS);
    for index in 0..3 {
        let Some(left) = vector_decimal_component(a, a_decimal, index) else {
            return CalcStatus::ErrorDomain;
        };
        let Some(right) = vector_decimal_component(b, b_decimal, index) else {
            return CalcStatus::ErrorDomain;
        };
        workspace[index] = left;
        workspace[3 + index] = right;
    }
    let result = core::slice::from_raw_parts_mut(result, 3);
    for (index, (a0, b0, a1, b1)) in [
        (1usize, 2usize, 2usize, 1usize),
        (2usize, 0usize, 0usize, 2usize),
        (0usize, 1usize, 1usize, 0usize),
    ].into_iter().enumerate() {
        let Some(first) = workspace[a0].multiply(workspace[3 + b0]) else {
            return CalcStatus::ErrorDomain;
        };
        let Some(second) = workspace[a1].multiply(workspace[3 + b1]) else {
            return CalcStatus::ErrorDomain;
        };
        let Some(mut value) = first.subtract(second) else {
            return CalcStatus::ErrorDomain;
        };
        if value.round_precision(crate::decimal::DECIMAL_CW_DIGITS).is_none() {
            return CalcStatus::ErrorOverflow;
        }
        result[index] = value;
    }
    CalcStatus::Ok
}

pub unsafe fn vector_normalize_decimal_cw_v1(
    vector: *const CalcVector,
    vector_decimal: *const Decimal,
    workspace: *mut Decimal,
    workspace_count: usize,
    result: *mut Decimal,
) -> CalcStatus {
    const WORKSPACE_CELLS: usize = 6;
    if vector.is_null() || workspace.is_null() || result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let vector = &*vector;
    if !vector_valid(vector) {
        return CalcStatus::ErrorDimension;
    }
    if workspace_count < WORKSPACE_CELLS {
        return CalcStatus::ErrorCapacity;
    }
    let dimension = vector.dimension as usize;
    let workspace = core::slice::from_raw_parts_mut(workspace, WORKSPACE_CELLS);
    let result = core::slice::from_raw_parts_mut(result, 3);
    let mut sum = Decimal::ZERO;
    for index in 0..dimension {
        let Some(value) = vector_decimal_component(vector, vector_decimal, index) else {
            return CalcStatus::ErrorDomain;
        };
        workspace[index] = value;
        let Some(square) = value.multiply(value) else {
            return CalcStatus::ErrorDomain;
        };
        let Some(next) = sum.add(square) else {
            return CalcStatus::ErrorDomain;
        };
        sum = next;
    }
    let Some(magnitude) = sum.square_root() else {
        return CalcStatus::ErrorDomain;
    };
    if magnitude.is_zero() {
        return CalcStatus::ErrorDomain;
    }
    for index in 0..dimension {
        let Some(mut value) = workspace[index].divide(magnitude) else {
            return CalcStatus::ErrorDomain;
        };
        if value.round_precision(crate::decimal::DECIMAL_CW_DIGITS).is_none() {
            return CalcStatus::ErrorOverflow;
        }
        result[index] = value;
    }
    for index in dimension..3 {
        result[index] = Decimal::ZERO;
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
