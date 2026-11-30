//! 劳斯稳定判据、参量 K 扫描与临界增益二分
//! (直译 control_core.asm 的 routh_numeric_start..routh_bisect_k_boundary)。

use crate::core::*;
use crate::cmath::c_sqrt;
use crate::types::*;

use core::ffi::c_int;

/// 构建降幂系数 a_n..a_0 的劳斯表:epsilon 主元规则(|主元| < 1e-10 ->
/// 1e-10 并记入表)与全零行 -> 辅助多项式求导规则。
fn routh_build(
    coeff_desc: &[f64],
    order: usize,
    out: &mut ClbRouthResult,
    check_only: bool,
    stable_flag: &mut c_int,
) -> c_int {
    let columns = (order + 2) / 2;
    let rows = order + 1;

    out.table = [[0.0; CLIB_MAX_TABLE_COLS]; CLIB_MAX_TABLE_ROWS];
    out.order = order as c_int;
    out.row_count = rows as c_int;
    out.col_count = columns as c_int;
    out.zero_row = 0;
    out.zero_row_index = -1;
    out.epsilon_substituted = 0;
    out.epsilon_row = -1;
    /* 种子行:row0 = a_n, a_n-2, ...;row1 = a_n-1, a_n-3, ... */
    for col in 0..columns {
        let even = if order >= 2 * col {
            coeff_desc[2 * col]
        } else {
            0.0
        };
        let odd = if order >= 2 * col + 1 {
            coeff_desc[2 * col + 1]
        } else {
            0.0
        };
        out.table[0][col] = even;
        out.table[1][col] = odd;
    }
    if out.table[1][..columns]
        .iter()
        .all(|v| v.abs() < CLIB_ROUTH_EPSILON)
    {
        out.zero_row = 1;
        out.zero_row_index = 1;
        for col in 0..columns {
            let power = order as isize - 2 * col as isize;
            out.table[1][col] = if power > 0 {
                power as f64 * out.table[0][col]
            } else {
                0.0
            };
        }
    }

    for row in 2..rows {
        let mut b = out.table[row - 1][0];
        let mut row_is_zero = true;
        if b.abs() < CLIB_ROUTH_EPSILON {
            b = CLIB_ROUTH_EPSILON;
            out.table[row - 1][0] = b;
            out.epsilon_substituted = 1;
            out.epsilon_row = (row - 1) as c_int;
        }
        for col in 0..columns {
            /* 超出表宽的读取按零处理(VM 清零整个填充表);
             * CLIB_MAX_TABLE_COLS 保证下标不越界。 */
            let upper_next = if col + 1 < CLIB_MAX_TABLE_COLS {
                out.table[row - 2][col + 1]
            } else {
                0.0
            };
            let lower_next = if col + 1 < CLIB_MAX_TABLE_COLS {
                out.table[row - 1][col + 1]
            } else {
                0.0
            };
            let value = (b * upper_next - out.table[row - 2][0] * lower_next) / b;
            out.table[row][col] = value;
            if value.abs() >= CLIB_ROUTH_EPSILON {
                row_is_zero = false;
            }
        }
        if row_is_zero {
            if out.zero_row == 0 {
                out.zero_row = 1;
                out.zero_row_index = row as c_int;
            }
            /* 全零行替换为辅助多项式(上一行)的导数:
             * value_j = (n - 2j + 1) * row_{row-1}[j]。 */
            for col in 0..columns {
                let power = order as i64 - row as i64 + 1 - 2 * col as i64;
                out.table[row][col] = power as f64 * out.table[row - 1][col];
            }
        }
    }

    /* 首列符号分析。 */
    {
        let mut changes = 0;
        let mut prev = 0;
        for row in 0..rows {
            out.first_column[row] = out.table[row][0];
            if out.table[row][0].abs() < CLIB_ROUTH_EPSILON {
                continue;
            }
            if out.table[row][0] < 0.0 {
                if prev == 1 {
                    changes += 1;
                }
                prev = -1;
            } else {
                if prev == -1 {
                    changes += 1;
                }
                prev = 1;
            }
        }
        out.sign_changes = changes;
        out.stable = c_int::from(
            changes == 0 && out.zero_row == 0 && coeff_desc[0].abs() >= CLIB_ROUTH_EPSILON,
        );
    }
    if check_only {
        *stable_flag = out.stable;
    }
    CLIB_STATUS_OK
}

/// coeff_i(K) = offset_i + slope_i * K 的稳定标志。
fn routh_eval_k(offset_desc: &[f64], slope_desc: &[f64], order: usize, k: f64) -> bool {
    let mut coeff = [0.0f64; CLIB_MAX_ORDER + 1];
    let mut tmp = zero_routh_result();
    let mut stable: c_int = 0;
    for i in 0..=order {
        coeff[i] = offset_desc[i] + slope_desc[i] * k;
    }
    routh_build(&coeff[..order + 1], order, &mut tmp, true, &mut stable);
    stable != 0
}

fn zero_routh_result() -> ClbRouthResult {
    ClbRouthResult {
        order: 0,
        row_count: 0,
        col_count: 0,
        table: [[0.0; CLIB_MAX_TABLE_COLS]; CLIB_MAX_TABLE_ROWS],
        first_column: [0.0; CLIB_MAX_TABLE_ROWS],
        sign_changes: 0,
        stable: 0,
        zero_row: 0,
        zero_row_index: 0,
        epsilon_substituted: 0,
        epsilon_row: 0,
    }
}

fn routh_bisect_k(
    offset_desc: &[f64],
    slope_desc: &[f64],
    order: usize,
    lo: f64,
    hi: f64,
    stable_low: bool,
) -> f64 {
    let mut lo = lo;
    let mut hi = hi;
    for _ in 0..64 {
        let mid = 0.5 * (lo + hi);
        if routh_eval_k(offset_desc, slope_desc, order, mid) == stable_low {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    0.5 * (lo + hi)
}

#[no_mangle]
pub unsafe extern "C" fn clib_routh_table(
    coeff_desc: *const f64,
    order: c_int,
    out: *mut ClbRouthResult,
) -> c_int {
    if out.is_null() || coeff_desc.is_null() {
        return CLIB_STATUS_INVALID;
    }
    if !(1..=CLIB_MAX_ORDER as c_int).contains(&order) {
        return CLIB_STATUS_INVALID;
    }
    let coeff = core::slice::from_raw_parts(coeff_desc, order as usize + 1);
    if coeff.iter().any(|v| !v.is_finite()) || coeff[0] == 0.0 {
        return CLIB_STATUS_INVALID;
    }
    let scale = coeff.iter().fold(0.0f64, |v, a| v.max(a.abs()));
    let mut normalized = [0.0; CLIB_MAX_ORDER + 1];
    let rescale = scale < 1e-8 || scale > 1e8;
    if rescale {
        for i in 0..coeff.len() {
            normalized[i] = coeff[i] / scale;
        }
    }
    let status = routh_build(
        if rescale {
            &normalized[..coeff.len()]
        } else {
            coeff
        },
        order as usize,
        &mut *out,
        false,
        &mut 0,
    );
    if coeff[order as usize] == 0.0 {
        (*out).stable = 0;
    }
    if rescale {
        for r in 0..(*out).row_count as usize {
            (*out).first_column[r] *= scale;
            for c in 0..(*out).col_count as usize {
                (*out).table[r][c] *= scale;
            }
        }
    }
    if (*out).table.iter().flatten().any(|v| !v.is_finite()) {
        return CLIB_STATUS_OVERFLOW;
    }
    status
}

#[no_mangle]
pub unsafe extern "C" fn clib_routh_parameter_sweep(
    offset_desc: *const f64,
    slope_desc: *const f64,
    order: c_int,
    k_lo: f64,
    k_hi: f64,
    steps: c_int,
    out: *mut ClbRouthIntervals,
) -> c_int {
    if out.is_null() || offset_desc.is_null() || slope_desc.is_null() {
        return CLIB_STATUS_INVALID;
    }
    if !(1..=CLIB_MAX_ORDER as c_int).contains(&order) {
        return CLIB_STATUS_INVALID;
    }
    if !(k_lo < k_hi) || steps < 16 || steps > 4096 {
        return CLIB_STATUS_INVALID;
    }
    let order = order as usize;
    let steps = steps as usize;
    let offset = core::slice::from_raw_parts(offset_desc, order + 1);
    let slope = core::slice::from_raw_parts(slope_desc, order + 1);
    let out = &mut *out;
    out.interval_count = 0;
    out.sample_count = steps as c_int;

    let mut prev_k = k_lo;
    let mut prev_stable = routh_eval_k(offset, slope, order, k_lo);
    if prev_stable {
        /* 在定义域起点打开首个区间;下方在结束转换处或 k_hi 处闭合。 */
        if (out.interval_count as usize) < CLIB_MAX_INTERVALS {
            out.lo[out.interval_count as usize] = k_lo;
        } else {
            return CLIB_STATUS_OVERFLOW;
        }
    }
    for i in 1..=steps {
        let k = k_lo + (k_hi - k_lo) * i as f64 / steps as f64;
        let stable = routh_eval_k(offset, slope, order, k);
        if stable != prev_stable {
            let boundary = routh_bisect_k(offset, slope, order, prev_k, k, prev_stable);
            if prev_stable {
                if out.interval_count as usize >= CLIB_MAX_INTERVALS {
                    return CLIB_STATUS_OVERFLOW;
                }
                out.hi[out.interval_count as usize] = boundary;
                out.interval_count += 1;
            } else {
                if out.interval_count as usize >= CLIB_MAX_INTERVALS {
                    return CLIB_STATUS_OVERFLOW;
                }
                out.lo[out.interval_count as usize] = boundary;
            }
            prev_stable = stable;
        }
        prev_k = k;
    }
    if prev_stable {
        out.hi[out.interval_count as usize] = k_hi;
        out.interval_count += 1;
    }
    CLIB_STATUS_OK
}

#[no_mangle]
pub unsafe extern "C" fn clib_routh_critical(
    offset_desc: *const f64,
    slope_desc: *const f64,
    order: c_int,
    k_lo: f64,
    k_hi: f64,
    w_lo: f64,
    w_hi: f64,
    out: *mut ClbRouthCritical,
) -> c_int {
    if out.is_null() || offset_desc.is_null() || slope_desc.is_null() {
        return CLIB_STATUS_INVALID;
    }
    if !(1..=CLIB_MAX_ORDER as c_int).contains(&order) {
        return CLIB_STATUS_INVALID;
    }
    if !(k_lo < k_hi) || !(w_lo > 0.0) || !(w_lo < w_hi) {
        return CLIB_STATUS_INVALID;
    }
    let order = order as usize;
    let offset = core::slice::from_raw_parts(offset_desc, order + 1);
    let slope = core::slice::from_raw_parts(slope_desc, order + 1);
    let out = &mut *out;

    let stable_low = routh_eval_k(offset, slope, order, k_lo);
    if routh_eval_k(offset, slope, order, k_hi) == stable_low {
        return CLIB_STATUS_INVALID;
    }
    // 固定前三项的三阶式可直接解实虚部，避免 epsilon 判稳阈值偏移边界。
    let analytical =
        order == 3 && slope[..3].iter().all(|&a| a == 0.0) && slope[3] != 0.0 && offset[0] != 0.0;
    if analytical {
        let w2 = offset[2] / offset[0];
        out.k_critical = (offset[1] * w2 - offset[3]) / slope[3];
        out.omega = c_sqrt(w2);
        out.omega_component = 0;
        if !out.k_critical.is_finite()
            || out.k_critical < k_lo
            || out.k_critical > k_hi
            || !out.omega.is_finite()
            || out.omega < w_lo
            || out.omega > w_hi
        {
            return CLIB_STATUS_INVALID;
        }
    } else {
        out.k_critical = routh_bisect_k(offset, slope, order, k_lo, k_hi, stable_low);
    }

    let mut coeff = [0.0f64; CLIB_MAX_ORDER + 1];
    for i in 0..=order {
        coeff[i] = offset[i] + slope[i] * out.k_critical;
    }
    let coeff = &coeff[..order + 1];
    if coeff[0].abs() < 1e-10 || coeff.iter().any(|v| !v.is_finite()) {
        return CLIB_STATUS_DIVERGED;
    }
    /* p(jw):降幂系数的复数 Horner;先试虚部,同号再退到实部。 */
    let char_comp = |use_real: bool, omega: f64| -> f64 {
        let s = ClbCplx::new(0.0, omega);
        let mut r = ClbCplx::new(coeff[0], 0.0);
        for i in 1..=order {
            r = crate::core::cadd(crate::core::cmul(r, s), ClbCplx::new(coeff[i], 0.0));
        }
        if use_real {
            r.re
        } else {
            r.im
        }
    };
    let mut use_real = false;
    if !analytical {
        let mut lo_val = char_comp(use_real, w_lo);
        let mut hi_val = char_comp(use_real, w_hi);
        if lo_val * hi_val > 0.0 {
            use_real = true;
            lo_val = char_comp(use_real, w_lo);
            hi_val = char_comp(use_real, w_hi);
            if lo_val * hi_val > 0.0 {
                return CLIB_STATUS_INVALID;
            }
        }
        out.omega_component = c_int::from(use_real);
        let omega_fn = |w: f64| char_comp(use_real, w);
        out.omega = bisect(omega_fn, w_lo, w_hi);
    }
    let s = crate::types::ClbCplx::new(0.0, out.omega);
    let mut r = crate::types::ClbCplx::new(coeff[0], 0.0);
    let mut scale = coeff[0].abs();
    for &a in &coeff[1..] {
        r = cadd(cmul(r, s), crate::types::ClbCplx::new(a, 0.0));
        scale = scale * out.omega.abs() + a.abs();
    }
    if !out.omega.is_finite() || out.omega <= 0.0 || cabs(r) > 1e-7 * scale.max(1e-300) {
        return CLIB_STATUS_DIVERGED;
    }
    CLIB_STATUS_OK
}

#[no_mangle]
pub unsafe extern "C" fn clib_routh_cubic_parameter(a: f64, b: f64, product: *mut f64) -> c_int {
    if product.is_null()
        || !a.is_finite()
        || !b.is_finite()
        || a <= 0.0
        || b <= 0.0
        || !(a * b).is_finite()
    {
        return CLIB_STATUS_INVALID;
    }
    *product = a * b;
    CLIB_STATUS_OK
}
