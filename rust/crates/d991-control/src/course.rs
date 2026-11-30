//! Parameterized course models and reusable analysis, C ABI in control_lib.h.
use crate::{cmath::*, core::*, routh::clib_routh_table, types::*};
use core::ffi::c_int;

#[no_mangle]
pub unsafe extern "C" fn clib_plot_log_grid(
    lo: f64, hi: f64, first: c_int, count: c_int, total: c_int, output: *mut f64,
) -> c_int {
    if output.is_null() || !lo.is_finite() || !hi.is_finite() || lo <= 0.0 || hi <= lo
        || first < 0 || count < 0 || total < 2 || first > total || count > total - first {
        return CLIB_STATUS_INVALID;
    }
    let start = c_log(lo);
    let span = c_log(hi) - start;
    for j in 0..count as usize {
        // Keep the old operation order; geometric recurrence changes rounding.
        *output.add(j) = c_exp(start + span * (first as usize + j) as f64 / (total - 1) as f64);
    }
    CLIB_STATUS_OK
}

#[no_mangle]
pub unsafe extern "C" fn clib_course_model(
    q: c_int,
    variant: c_int,
    p: *const f64,
    count: c_int,
    num: *mut f64,
    den: *mut f64,
    sizes: *mut c_int,
) -> c_int {
    if num.is_null()
        || den.is_null()
        || sizes.is_null()
        || count < 0
        || count > 16
        || (count > 0 && p.is_null())
    {
        return CLIB_STATUS_INVALID;
    }
    let args = if count == 0 {
        &[][..]
    } else {
        core::slice::from_raw_parts(p, count as usize)
    };
    if args.iter().any(|v| !v.is_finite()) {
        return CLIB_STATUS_INVALID;
    }
    let n = core::slice::from_raw_parts_mut(num, 13);
    let d = core::slice::from_raw_parts_mut(den, 13);
    n.fill(0.0);
    d.fill(0.0);
    let get = |i: usize| args.get(i).copied().unwrap_or(f64::NAN);
    match q {
        2 => {
            n[0] = 1.0;
            d[0] = get(2);
            d[1] = get(1);
            d[2] = get(0);
            if d[2] <= 0.0 || d[1] < 0.0 || d[0] <= 0.0 {
                return CLIB_STATUS_INVALID;
            }
        }
        3 => match variant {
            1 => {
                n[0] = 2.0;
                n[2] = 1.0;
                d[..4].copy_from_slice(&[500.0, 50.0, 15.0, 1.0]);
            }
            2 => {
                n[0] = 0.5;
                d[0] = 25.0;
                d[1] = 5.0;
            }
            3 => {
                n[0] = 0.5;
                d[0] = 25.0;
                d[2] = 1.0;
            }
            4 => {
                n[1] = 4.0;
                d[..4].copy_from_slice(&[4.0, 6.0, 3.0, 1.0]);
            }
            _ => return CLIB_STATUS_INVALID,
        },
        4 => {
            n[0] = get(0);
            d[1] = 200.0;
            d[2] = 4.0;
            d[3] = 1.0;
        }
        5 => {
            n[0] = get(0);
            let t = get(1);
            let a = get(2);
            d[1] = a;
            d[2] = 1.0 + t * a;
            d[3] = t;
            if t <= 0.0 || a <= 0.0 {
                return CLIB_STATUS_INVALID;
            }
        }
        6 => {
            n[0] = get(0);
            d[1] = 5.0;
            d[2] = 6.0;
            d[3] = 1.0;
        }
        7 => {
            n[0] = get(0);
            let a = get(1);
            let t = get(2);
            d[1] = a;
            d[2] = 1.0 + a * t;
            d[3] = t;
            if t <= 0.0 || a <= 0.0 {
                return CLIB_STATUS_INVALID;
            }
        }
        8 => {
            n[0] = get(0);
            let t = get(1);
            let u = get(2);
            d[1] = 1.0;
            d[2] = t + u;
            d[3] = t * u;
            if t <= 0.0 || u <= 0.0 {
                return CLIB_STATUS_INVALID;
            }
        }
        9 => {
            n[0] = 10.0;
            d[2] = 4.0;
            d[3] = 1.0;
            if variant == 1 {
                d[1] = 4.0;
                d[2] = 1.0;
                d[3] = 0.0;
            } else if variant == 2 {
                n[1] = 10.0;
            } else {
                return CLIB_STATUS_INVALID;
            }
        }
        10 => match variant {
            1 => {
                n[0] = 10.0;
                d[..4].copy_from_slice(&[2.0, 2.9, 1.0, 0.1]);
            }
            2 => {
                n[0] = 100.0;
                d[..4].copy_from_slice(&[0.0, 2.0, 0.9, 0.04]);
            }
            _ => return CLIB_STATUS_INVALID,
        },
        11 => {
            let a = get(0);
            let b = get(1);
            let c = get(2);
            if a <= 0.0 || b <= 0.0 || c <= 0.0 {
                return CLIB_STATUS_INVALID;
            }
            n[0] = 1.0;
            d[..4].copy_from_slice(&[1.0, a + b + c, a * b + a * c + b * c, a * b * c]);
        }
        12 => {
            let z = get(0);
            let a = get(1);
            let b = get(2);
            let db = get(3);
            if z <= 0.0 || a <= z || b <= a {
                return CLIB_STATUS_INVALID;
            }
            let k = z * c_pow(10.0, db / 20.0);
            n[0] = k;
            n[1] = k / z;
            d[1] = 1.0;
            d[2] = 1.0 / a + 1.0 / b;
            d[3] = 1.0 / (a * b);
        }
        13 => {
            n[0] = get(0);
            d[..5].copy_from_slice(&[0.0, 2.0, 3.0, 3.0, 1.0]);
        }
        14 => {
            n[0] = 10.0 * get(0);
            n[1] = 10.0;
            d[..4].copy_from_slice(&[0.0, 20.0, 12.0, 1.0]);
        }
        15 | 17 => {
            n[0] = get(0);
            d[1] = 1.0;
            d[2] = 1.0;
        }
        16 => {
            n[0] = get(0);
            d[1] = 1.0;
            d[2] = get(1);
            if d[2] <= 0.0 {
                return CLIB_STATUS_INVALID;
            }
        }
        _ => return CLIB_STATUS_INVALID,
    }
    if n.iter().chain(d.iter()).any(|v| !v.is_finite()) {
        return CLIB_STATUS_INVALID;
    }
    if matches!(q, 4 | 5 | 6 | 7 | 8 | 15 | 16 | 17) && n[0] <= 0.0 {
        return CLIB_STATUS_INVALID;
    }
    let nd = n.iter().rposition(|v| *v != 0.0).unwrap_or(0);
    let Some(dd) = d.iter().rposition(|v| *v != 0.0) else {
        return CLIB_STATUS_INVALID;
    };
    *sizes = nd as c_int;
    *sizes.add(1) = dd as c_int;
    CLIB_STATUS_OK
}

#[no_mangle]
pub unsafe extern "C" fn clib_course_sample(
    n: *const f64,
    nd: c_int,
    d: *const f64,
    dd: c_int,
    w: f64,
    value: *mut ClbCplx,
) -> c_int {
    if n.is_null()
        || d.is_null()
        || value.is_null()
        || !(0..=12).contains(&nd)
        || !(0..=12).contains(&dd)
        || !w.is_finite()
        || w.abs() > 1e12
    {
        return CLIB_STATUS_INVALID;
    }
    let eval = |a: *const f64, degree: c_int| {
        let mut r = ClbCplx::new(0.0, 0.0);
        for i in (0..=degree as usize).rev() {
            r = cadd(cmul(r, ClbCplx::new(0.0, w)), ClbCplx::new(*a.add(i), 0.0));
        }
        r
    };
    let den = eval(d, dd);
    if den.re == 0.0 && den.im == 0.0 {
        return CLIB_STATUS_SINGULAR;
    }
    let v = cdiv(eval(n, nd), den);
    if !v.re.is_finite() || !v.im.is_finite() {
        return CLIB_STATUS_INVALID;
    }
    *value = v;
    CLIB_STATUS_OK
}

#[no_mangle]
pub unsafe extern "C" fn clib_course_axis_limits(
    n: *const f64, nd: c_int, d: *const f64, dd: c_int, limits: *mut f64,
) {
    if limits.is_null() { return; }
    *limits = f64::NAN;
    *limits.add(1) = f64::NAN;
    if n.is_null() || d.is_null() || !(0..=12).contains(&nd) || !(0..=12).contains(&dd) {
        return;
    }
    let num = core::slice::from_raw_parts(n, nd as usize + 1);
    let den = core::slice::from_raw_parts(d, dd as usize + 1);
    let Some(d_lo) = den.iter().position(|&v| v != 0.0) else { return; };
    let Some(n_lo) = num.iter().position(|&v| v != 0.0) else {
        *limits = 0.0;
        *limits.add(1) = 0.0;
        return;
    };
    let d_hi = den.iter().rposition(|&v| v != 0.0).unwrap_or(d_lo);
    let n_hi = num.iter().rposition(|&v| v != 0.0).unwrap_or(n_lo);
    *limits = if n_lo > d_lo { 0.0 } else if n_lo == d_lo { num[n_lo]/den[d_lo] } else { f64::NAN };
    *limits.add(1) = if n_hi < d_hi { 0.0 } else if n_hi == d_hi { num[n_hi]/den[d_hi] } else { f64::NAN };
}

#[no_mangle]
pub unsafe extern "C" fn clib_course_axis_intersection(
    n: *const f64, nd: c_int, d: *const f64, dd: c_int,
    mut lo: f64, mut hi: f64, lo_im: f64, hi_im: f64, point: *mut f64,
) -> c_int {
    if point.is_null() || !(lo > 0.0 && hi > lo) || !lo_im.is_finite() || !hi_im.is_finite()
        || !((lo_im < 0.0 && hi_im >= 0.0) || (lo_im > 0.0 && hi_im <= 0.0)) {
        return CLIB_STATUS_INVALID;
    }
    let mut value = ClbCplx::new(0.0, 0.0);
    let mut omega = hi;
    if hi_im != 0.0 {
        for _ in 0..28 {
            omega = lo + (hi-lo)*0.5;
            let status = clib_course_sample(n, nd, d, dd, omega, &mut value);
            if status != CLIB_STATUS_OK { return status; }
            if value.im == 0.0 { break; }
            if value.im.is_sign_negative() == lo_im.is_sign_negative() {
                lo = omega;
            } else {
                hi = omega;
            }
        }
    } else {
        let status = clib_course_sample(n, nd, d, dd, omega, &mut value);
        if status != CLIB_STATUS_OK { return status; }
    }
    if value.im.abs() > 1e-8 * value.re.abs().max(1.0) { return CLIB_STATUS_INVALID; }
    *point = value.re;
    *point.add(1) = omega;
    CLIB_STATUS_OK
}

#[no_mangle]
pub unsafe extern "C" fn clib_course_frequency(
    n: *const f64,
    nd: c_int,
    d: *const f64,
    dd: c_int,
    w: f64,
    value: *mut ClbCplx,
    amp: *mut f64,
    phase: *mut f64,
) -> c_int {
    if value.is_null() || amp.is_null() || phase.is_null() {
        return CLIB_STATUS_INVALID;
    }
    let mut v = ClbCplx::new(0.0, 0.0);
    let status = clib_course_sample(n, nd, d, dd, w, &mut v);
    if status != CLIB_STATUS_OK {
        return status;
    }
    let magnitude = cabs(v);
    if !magnitude.is_finite() {
        return CLIB_STATUS_OVERFLOW;
    }
    *value = v;
    *amp = magnitude;
    *phase = c_atan2(v.im, v.re) * 180.0 / M_PI;
    CLIB_STATUS_OK
}

#[no_mangle]
pub unsafe extern "C" fn clib_course_stability(
    n: *const f64,
    nd: c_int,
    d: *const f64,
    dd: c_int,
    scratch: *mut ClbRouthResult,
) -> c_int {
    if n.is_null()
        || d.is_null()
        || scratch.is_null()
        || !(0..=12).contains(&nd)
        || !(0..=12).contains(&dd)
    {
        return CLIB_STATUS_INVALID;
    }
    let degree = nd.max(dd) as usize;
    let mut c = [0.0; 13];
    for i in 0..=degree {
        c[degree - i] = (if i <= nd as usize { *n.add(i) } else { 0.0 })
            + (if i <= dd as usize { *d.add(i) } else { 0.0 });
    }
    if c.iter().any(|v| !v.is_finite()) || c[0] == 0.0 {
        return CLIB_STATUS_INVALID;
    }
    if degree == 0 {
        return CLIB_STATUS_OK;
    }
    let status = clib_routh_table(c.as_ptr(), degree as c_int, scratch);
    if status != CLIB_STATUS_OK {
        return status;
    }
    // Every coefficient of a Hurwitz polynomial has the sign of its leading
    // term. In particular, a zero constant gives a pole at the origin, even
    // if the table has no sign changes after zero pivots are skipped.
    if c[..=degree]
        .iter()
        .any(|&v| v == 0.0 || (v > 0.0) != (c[0] > 0.0))
    {
        (*scratch).stable = 0;
    }
    if (*scratch).stable == 1 {
        CLIB_STATUS_OK
    } else {
        CLIB_STATUS_DIVERGED
    }
}

#[no_mangle]
pub unsafe extern "C" fn clib_course_second_order(
    a2: f64,
    a1: f64,
    a0: f64,
    out: *mut f64,
) -> c_int {
    if out.is_null() || ![a2, a1, a0].iter().all(|v| v.is_finite() && *v > 0.0) {
        return CLIB_STATUS_INVALID;
    }
    let wn = c_sqrt(a0 / a2);
    let z = a1 / (2.0 * c_sqrt(a0 * a2));
    if !(z > 0.0 && z < 1.0) {
        return CLIB_STATUS_INVALID;
    }
    let wd = wn * c_sqrt(1.0 - z * z);
    let sigma = z * wn;
    let beta = c_atan2(c_sqrt(1.0 - z * z), z);
    let v = [
        wn,
        z,
        wd,
        100.0 * c_exp(-z * M_PI / c_sqrt(1.0 - z * z)),
        (M_PI - beta) / wd,
        M_PI / wd,
        3.0 / sigma,
        4.0 / sigma,
        3.0 * wd / (2.0 * M_PI * sigma),
        4.0 * wd / (2.0 * M_PI * sigma),
    ];
    if v.iter().any(|v| !v.is_finite()) {
        return CLIB_STATUS_INVALID;
    }
    core::ptr::copy_nonoverlapping(v.as_ptr(), out, 10);
    CLIB_STATUS_OK
}

#[no_mangle]
pub unsafe extern "C" fn clib_course_k_range(
    c: *const f64,
    degree: c_int,
    scale: f64,
    upper: *mut f64,
) -> c_int {
    if c.is_null()
        || upper.is_null()
        || !(degree == 3 || degree == 4)
        || !scale.is_finite()
        || scale <= 0.0
    {
        return CLIB_STATUS_INVALID;
    }
    let a = core::slice::from_raw_parts(c, degree as usize + 1);
    if a[..degree as usize]
        .iter()
        .any(|v| !v.is_finite() || *v <= 0.0)
        || a[degree as usize] != 0.0
    {
        return CLIB_STATUS_INVALID;
    }
    let bound = if degree == 3 {
        a[1] * a[2] / a[0]
    } else {
        (a[1] * a[2] * a[3] - a[0] * a[3] * a[3]) / (a[1] * a[1])
    };
    if !bound.is_finite() || bound <= 0.0 {
        return CLIB_STATUS_DIVERGED;
    }
    *upper = bound / scale;
    CLIB_STATUS_OK
}

#[no_mangle]
pub unsafe extern "C" fn clib_course_design(
    kind: c_int,
    a: f64,
    b: f64,
    target: f64,
    gain: *mut f64,
) -> c_int {
    if gain.is_null() || ![a, b, target].iter().all(|v| v.is_finite() && *v > 0.0) {
        return CLIB_STATUS_INVALID;
    }
    let k = match kind {
        0 => a * b / target,
        1 => b * b / (4.0 * a * target * target),
        2 => a * target * target,
        _ => return CLIB_STATUS_INVALID,
    };
    if !k.is_finite() {
        return CLIB_STATUS_INVALID;
    }
    *gain = k;
    CLIB_STATUS_OK
}
