//! 终值定理稳态误差(直译 control_core.asm 的 steady_start 与经过验证的
//! 精确 Fraction 基线生成器语义)。

use crate::core::*;
use crate::types::*;

use core::ffi::c_int;

/// 多项式工作区容量(升幂乘积最大 2*CLIB_MAX_DEG + 余量)。
const POLY_WORK: usize = CLIB_MAX_DEG * 2 + 8;

unsafe fn poly_slice(p: *const f64, deg: c_int) -> &'static [f64] {
    core::slice::from_raw_parts(p, deg as usize + 1)
}

fn poly_valid(p: *const f64, deg: c_int) -> bool {
    !p.is_null()
        && (0..=CLIB_MAX_DEG as c_int).contains(&deg)
        && unsafe {
            core::slice::from_raw_parts(p, deg as usize + 1)
                .iter()
                .all(|v| v.is_finite())
        }
}

/// lim s->0 of amp * num / (den * s^q),升幂多项式。
/// 返回 CLIB_STATUS_OK(有限)或 CLIB_STATUS_INFINITE。
fn fvt(num: &[f64], den: &[f64], q: usize, amp: f64, value: &mut f64) -> c_int {
    if !amp.is_finite() {
        return CLIB_STATUS_INVALID;
    }
    if amp == 0.0 {
        *value = 0.0;
        return CLIB_STATUS_OK;
    }
    let mut d = [0.0f64; POLY_WORK];
    let dd = den.len() - 1 + q;
    for (i, slot) in d[..=dd].iter_mut().enumerate() {
        *slot = if i >= q { den[i - q] } else { 0.0 };
    }
    let kn = first_nonzero_asc(num);
    let kd = first_nonzero_asc(&d[..=dd]);
    if kd > dd {
        return CLIB_STATUS_INVALID;
    }
    if kn > num.len() - 1 {
        *value = 0.0;
        return CLIB_STATUS_OK;
    }
    if kn > kd {
        *value = 0.0;
        return CLIB_STATUS_OK;
    }
    if kn < kd {
        *value = 0.0;
        return CLIB_STATUS_INFINITE;
    }
    *value = amp * num[kn] / d[kd];
    if !value.is_finite() {
        return CLIB_STATUS_OVERFLOW;
    }
    CLIB_STATUS_OK
}

/// L = Ng Dh / (Dg Dh) 的误差常数:Kp = L(0)、Kv = lim s L、
/// Ka = lim s^2 L(终值式:0 / 有限 / 无穷)。
fn error_constants(g_num: &[f64], g_den: &[f64], h_den: &[f64], out: &mut ClbErrorConstants) {
    let mut ln = [0.0f64; POLY_WORK];
    let mut ld = [0.0f64; POLY_WORK];
    let ln_len = poly_mul_asc(g_num, h_den, &mut ln);
    let ld_len = poly_mul_asc(g_den, h_den, &mut ld);

    /* 分子/分母最低阶非零系数。 */
    let mut ln_ratio = 0.0f64;
    for &v in ln[..ln_len].iter() {
        if v.abs() > 1e-12 {
            ln_ratio = v;
            break;
        }
    }
    let mut ld_ratio = 0.0f64;
    for &v in ld[..ld_len].iter() {
        if v.abs() > 1e-12 {
            ld_ratio = v;
            break;
        }
    }
    let ln0 = first_nonzero_asc(&ln[..ln_len]);
    let ld0 = first_nonzero_asc(&ld[..ld_len]);
    let loop_type = if ln0 > ln_len - 1 {
        100 /* 纯微分:每个常数都是 0 */
    } else {
        (ld0 as i64 - ln0 as i64) as c_int
    };

    let low_n = first_nonzero_asc(g_num);
    let low_d = first_nonzero_asc(g_den);
    out.system_type = if low_d <= g_den.len() - 1 {
        (low_d as i64 - low_n as i64) as c_int
    } else {
        0
    };
    if loop_type == 100 {
        out.kp = 0.0;
        out.kv = 0.0;
        out.ka = 0.0;
        out.kp_infinite = 0;
        out.kv_infinite = 0;
        out.ka_infinite = 0;
        out.k_type = 0.0;
        out.k_type_infinite = 0;
        return;
    }
    /* lim s^q L:q < 型时无穷,q > 型时零,q == 型时最低阶系数之比。 */
    for q in 0..=2i64 {
        let (target, inf_flag) = match q {
            0 => (&mut out.kp, &mut out.kp_infinite),
            1 => (&mut out.kv, &mut out.kv_infinite),
            _ => (&mut out.ka, &mut out.ka_infinite),
        };
        if q < loop_type as i64 {
            *target = 0.0;
            *inf_flag = 1;
        } else if q > loop_type as i64 {
            *target = 0.0;
            *inf_flag = 0;
        } else {
            *target = ln_ratio / ld_ratio;
            *inf_flag = 0;
        }
    }
    out.k_type = ln_ratio / ld_ratio;
    out.k_type_infinite = 0;
}

/// 闭环特征式 DgDh + NgNh(升幂),写入 out,返回有效长度。
fn closed_loop_den(
    g_num: &[f64],
    g_den: &[f64],
    h_num: &[f64],
    h_den: &[f64],
    out: &mut [f64; POLY_WORK],
) -> usize {
    let mut a = [0.0f64; POLY_WORK];
    let mut b = [0.0f64; POLY_WORK];
    let a_len = poly_mul_asc(g_den, h_den, &mut a);
    let b_len = poly_mul_asc(g_num, h_num, &mut b);
    poly_add_asc(&a[..a_len], &b[..b_len], out)
}

/// 选定的误差分子 en 与闭环特征式 dencl(均升幂)代入终值定理。
fn steady_general(
    g_num: &[f64],
    g_den: &[f64],
    h_den: &[f64],
    en: &[f64],
    dencl: &[f64],
    q: usize,
    amp: f64,
    out: &mut ClbSteadyResult,
) -> c_int {
    out.ess = 0.0;
    out.ess_step = 0.0;
    out.ess_ramp = 0.0;
    out.ess_parabola = 0.0;
    out.component_infinite = 0;
    error_constants(g_num, g_den, h_den, &mut out.constants);
    fvt(en, dencl, q, amp, &mut out.ess)
}

#[no_mangle]
pub unsafe extern "C" fn clib_steady_typical(
    num: *const f64,
    num_deg: c_int,
    den: *const f64,
    den_deg: c_int,
    q: c_int,
    amp: f64,
    out: *mut ClbSteadyResult,
) -> c_int {
    if out.is_null()
        || !poly_valid(num, num_deg)
        || !poly_valid(den, den_deg)
        || !(0..=2).contains(&q)
    {
        return CLIB_STATUS_INVALID;
    }
    let num = poly_slice(num, num_deg);
    let den = poly_slice(den, den_deg);
    let out = &mut *out;

    let mut dencl = [0.0f64; CLIB_MAX_DEG + 1];
    let dencl_len = poly_add_asc(den, num, &mut dencl);
    let dencl_s = &dencl[..dencl_len];
    if first_nonzero_asc(dencl_s) > dencl_len - 1 {
        return CLIB_STATUS_INVALID;
    }
    let mut v = 0.0;
    let status = fvt(den, dencl_s, q as usize, amp, &mut v);
    out.ess = v;
    out.ess_step = if q == 0 { v } else { 0.0 };
    out.ess_ramp = if q == 1 { v } else { 0.0 };
    out.ess_parabola = if q == 2 { v } else { 0.0 };
    out.component_infinite = c_int::from(status == CLIB_STATUS_INFINITE);
    /* 单位反馈:H = 1,即 h_den = den。 */
    error_constants(num, den, den, &mut out.constants);
    status
}

#[no_mangle]
pub unsafe extern "C" fn clib_steady_composite(
    num: *const f64,
    num_deg: c_int,
    den: *const f64,
    den_deg: c_int,
    a0: f64,
    a1: f64,
    a2: f64,
    out: *mut ClbSteadyResult,
) -> c_int {
    if out.is_null()
        || !poly_valid(num, num_deg)
        || !poly_valid(den, den_deg)
        || ![a0, a1, a2].iter().all(|v| v.is_finite())
    {
        return CLIB_STATUS_INVALID;
    }
    let num = poly_slice(num, num_deg);
    let den = poly_slice(den, den_deg);
    let out = &mut *out;

    let mut dencl = [0.0f64; CLIB_MAX_DEG + 1];
    let dencl_len = poly_add_asc(den, num, &mut dencl);
    let dencl_s = &dencl[..dencl_len];
    if first_nonzero_asc(dencl_s) > dencl_len - 1 {
        return CLIB_STATUS_INVALID;
    }
    error_constants(num, den, den, &mut out.constants);
    let mut status = CLIB_STATUS_OK;
    let mut total = 0.0;
    let amp = [a0, a1, 2.0 * a2];
    for (q, &a) in amp.iter().enumerate() {
        let mut v = 0.0;
        let slot = match q {
            0 => &mut out.ess_step,
            1 => &mut out.ess_ramp,
            _ => &mut out.ess_parabola,
        };
        if a == 0.0 {
            *slot = 0.0;
            continue;
        }
        let st = fvt(den, dencl_s, q, a, &mut v);
        *slot = v;
        if st == CLIB_STATUS_INFINITE {
            status = CLIB_STATUS_INFINITE;
        }
        total += v;
    }
    out.ess = total;
    out.component_infinite = c_int::from(status == CLIB_STATUS_INFINITE);
    status
}

#[no_mangle]
pub unsafe extern "C" fn clib_steady_reference(
    g_num: *const f64,
    g_num_deg: c_int,
    g_den: *const f64,
    g_den_deg: c_int,
    h_num: *const f64,
    h_num_deg: c_int,
    h_den: *const f64,
    h_den_deg: c_int,
    error_def: c_int,
    q: c_int,
    amp: f64,
    out: *mut ClbSteadyResult,
) -> c_int {
    if out.is_null()
        || !poly_valid(g_num, g_num_deg)
        || !poly_valid(g_den, g_den_deg)
        || !poly_valid(h_num, h_num_deg)
        || !poly_valid(h_den, h_den_deg)
        || !(0..=2).contains(&q)
        || !(error_def == 0 || error_def == 1)
    {
        return CLIB_STATUS_INVALID;
    }
    let g_num = poly_slice(g_num, g_num_deg);
    let g_den = poly_slice(g_den, g_den_deg);
    let h_num = poly_slice(h_num, h_num_deg);
    let h_den = poly_slice(h_den, h_den_deg);
    let out = &mut *out;

    let mut dg_dh = [0.0f64; POLY_WORK];
    let dg_dh_len = poly_mul_asc(g_den, h_den, &mut dg_dh);
    let mut ng_dh = [0.0f64; POLY_WORK];
    let ng_dh_len = poly_mul_asc(g_num, h_den, &mut ng_dh);
    let mut dencl = [0.0f64; POLY_WORK];
    let dencl_len = closed_loop_den(g_num, g_den, h_num, h_den, &mut dencl);
    let dencl_s = &dencl[..dencl_len];
    if first_nonzero_asc(dencl_s) > dencl_len - 1 {
        return CLIB_STATUS_INVALID;
    }
    if error_def == 1 {
        /* 输入定义误差 E = R - H':分子 DgDh。 */
        return steady_general(
            g_num,
            g_den,
            h_den,
            &dg_dh[..dg_dh_len],
            dencl_s,
            q as usize,
            amp,
            out,
        );
    }
    /* error_def 0:作用误差 E = R - B,分子 dencl - NgDh。 */
    let mut en = [0.0f64; POLY_WORK];
    for i in 0..dencl_len {
        let t = if i < ng_dh_len { ng_dh[i] } else { 0.0 };
        en[i] = dencl[i] - t;
    }
    steady_general(
        g_num,
        g_den,
        h_den,
        &en[..dencl_len],
        dencl_s,
        q as usize,
        amp,
        out,
    )
}

#[no_mangle]
pub unsafe extern "C" fn clib_steady_disturbance(
    g_num: *const f64,
    g_num_deg: c_int,
    g_den: *const f64,
    g_den_deg: c_int,
    h_num: *const f64,
    h_num_deg: c_int,
    h_den: *const f64,
    h_den_deg: c_int,
    error_def: c_int,
    disturb_pos: c_int,
    amp: f64,
    out: *mut ClbSteadyResult,
) -> c_int {
    if out.is_null()
        || !poly_valid(g_num, g_num_deg)
        || !poly_valid(g_den, g_den_deg)
        || !poly_valid(h_num, h_num_deg)
        || !poly_valid(h_den, h_den_deg)
        || !(error_def == 0 || error_def == 1)
        || !(disturb_pos == 0 || disturb_pos == 1)
    {
        return CLIB_STATUS_INVALID;
    }
    let g_num = poly_slice(g_num, g_num_deg);
    let g_den = poly_slice(g_den, g_den_deg);
    let h_num = poly_slice(h_num, h_num_deg);
    let h_den = poly_slice(h_den, h_den_deg);
    let out = &mut *out;

    let mut num = [0.0f64; POLY_WORK];
    let num_len = if disturb_pos == 0 {
        /* 对象输入端:-NgDh(定义 0)/ -NgNh(定义 1)。 */
        if error_def == 0 {
            poly_mul_asc(g_num, h_den, &mut num)
        } else {
            poly_mul_asc(g_num, h_num, &mut num)
        }
    } else {
        /* 对象输出端:-DgDh(定义 0)/ -DgNh(定义 1)。 */
        if error_def == 0 {
            poly_mul_asc(g_den, h_den, &mut num)
        } else {
            poly_mul_asc(g_den, h_num, &mut num)
        }
    };
    for v in num[..num_len].iter_mut() {
        *v = -*v;
    }
    let mut dencl = [0.0f64; POLY_WORK];
    let dencl_len = closed_loop_den(g_num, g_den, h_num, h_den, &mut dencl);
    let dencl_s = &dencl[..dencl_len];
    if first_nonzero_asc(dencl_s) > dencl_len - 1 {
        return CLIB_STATUS_INVALID;
    }
    steady_general(g_num, g_den, h_den, &num[..num_len], dencl_s, 0, amp, out)
}

#[no_mangle]
pub unsafe extern "C" fn clib_steady_type_one_design(
    a: f64,
    b: f64,
    c: f64,
    e: f64,
    ess: *mut f64,
    required_input: *mut f64,
) -> c_int {
    if ess.is_null()
        || required_input.is_null()
        || ![a, b, c, e].iter().all(|v| v.is_finite())
        || a == 0.0
        || b == 0.0
        || c == 0.0
    {
        return CLIB_STATUS_INVALID;
    }
    let v = a / (b * c);
    *ess = v;
    *required_input = e / v;
    CLIB_STATUS_OK
}
