//! 根轨迹作图规则(直译 control_lib 的 root_locus.c)。

use crate::cmath::*;
use crate::core::*;
use crate::types::*;

use core::ffi::c_int;

fn pz_valid(p: *const ClbCplx, count: c_int, max: usize) -> bool {
    if count < 0 || count as usize > max {
        return false;
    }
    (count == 0 || !p.is_null())
        && (count == 0
            || unsafe {
                core::slice::from_raw_parts(p, count as usize)
                    .iter()
                    .all(|z| z.re.is_finite() && z.im.is_finite())
            })
}

#[no_mangle]
pub unsafe extern "C" fn clib_root_asymptotes(
    poles: *const ClbCplx,
    pole_count: c_int,
    zeros: *const ClbCplx,
    zero_count: c_int,
    out: *mut ClbRootAsymptotes,
) -> c_int {
    if out.is_null()
        || !pz_valid(poles, pole_count, CLIB_MAX_PZ)
        || !pz_valid(zeros, zero_count, CLIB_MAX_PZ)
        || pole_count == 0
    {
        return CLIB_STATUS_INVALID;
    }
    let poles = cplx_slice(poles, pole_count as usize);
    let zeros = cplx_slice(zeros, zero_count as usize);
    let out = &mut *out;

    out.pole_count = pole_count;
    out.zero_count = zero_count;
    out.asymptote_count = pole_count - zero_count;
    if out.asymptote_count <= 0 || out.asymptote_count as usize > CLIB_MAX_ASYMPTOTES {
        return CLIB_STATUS_INVALID;
    }
    out.pole_sum_re = 0.0;
    out.zero_sum_re = 0.0;
    for &p in poles.iter() {
        out.pole_sum_re += p.re;
    }
    for &z in zeros.iter() {
        out.zero_sum_re += z.re;
    }
    out.centroid = (out.pole_sum_re - out.zero_sum_re) / out.asymptote_count as f64;
    for k in 0..out.asymptote_count as usize {
        out.angles_deg[k] = (2.0 * k as f64 + 1.0) * 180.0 / out.asymptote_count as f64;
    }

    /* 实轴根轨迹段:试验点右侧实数极点+零点总数为奇数。 */
    {
        let mut real_pts = [0.0f64; CLIB_MAX_PZ * 2];
        let mut nreal = 0usize;
        for &p in poles.iter() {
            if p.im.abs() < 1e-12 {
                real_pts[nreal] = p.re;
                nreal += 1;
            }
        }
        for &z in zeros.iter() {
            if z.im.abs() < 1e-12 {
                real_pts[nreal] = z.re;
                nreal += 1;
            }
        }
        /* 插入排序。 */
        for i in 1..nreal {
            let key = real_pts[i];
            let mut j = i as isize - 1;
            while j >= 0 && real_pts[j as usize] > key {
                real_pts[j as usize + 1] = real_pts[j as usize];
                j -= 1;
            }
            real_pts[(j + 1) as usize] = key;
        }
        /* 从 -inf 起步:最右点右侧区域 0 个点 -> 不在轨迹上;
         * 每过一个点奇偶翻转。 */
        out.segment_count = 0;
        for i in (0..nreal).rev() {
            let to_the_right = nreal - i;
            let hi = real_pts[i];
            let lo = if i > 0 {
                real_pts[i - 1]
            } else {
                f64::NEG_INFINITY
            };
            if to_the_right % 2 == 1 {
                if out.segment_count as usize >= CLIB_MAX_SEGMENTS {
                    return CLIB_STATUS_OVERFLOW;
                }
                out.segment_lo[out.segment_count as usize] = lo;
                out.segment_hi[out.segment_count as usize] = hi;
                out.segment_count += 1;
            }
        }
    }
    CLIB_STATUS_OK
}

#[no_mangle]
pub unsafe extern "C" fn clib_root_breakaway(
    poles: *const ClbCplx,
    pole_count: c_int,
    zeros: *const ClbCplx,
    zero_count: c_int,
    lo: f64,
    hi: f64,
    out: *mut ClbRootBreakaway,
) -> c_int {
    if out.is_null()
        || !pz_valid(poles, pole_count, CLIB_MAX_PZ)
        || !pz_valid(zeros, zero_count, CLIB_MAX_PZ)
        || !lo.is_finite()
        || !hi.is_finite()
        || !(lo < hi)
        || pole_count == 0
    {
        return CLIB_STATUS_INVALID;
    }
    let poles = cplx_slice(poles, pole_count as usize);
    let zeros = cplx_slice(zeros, zero_count as usize);
    let out = &mut *out;

    let breakaway_fn = |s: f64| -> f64 {
        let mut total = 0.0;
        for &p in poles.iter() {
            total += (s - p.re) / ((s - p.re) * (s - p.re) + p.im * p.im);
        }
        for &z in zeros.iter() {
            total -= (s - z.re) / ((s - z.re) * (s - z.re) + z.im * z.im);
        }
        total
    };
    // Split at real poles/zeros to avoid bisecting a singularity as a root.
    // A requested interval may have several candidates; return one verified candidate.
    let mut found = false;
    let mut left = lo;
    let mut fl = breakaway_fn(left);
    for i in 1..=512 {
        let right = lo + (hi - lo) * i as f64 / 512.0;
        let fr = breakaway_fn(right);
        if fl.is_finite()
            && fr.is_finite()
            && (fl == 0.0 || fr == 0.0 || fl.is_sign_negative() != fr.is_sign_negative())
        {
            let candidate = bisect(&breakaway_fn, left, right);
            let s = ClbCplx::new(candidate, 0.0);
            let ratio = cdiv(prod_minus(poles, s), prod_minus(zeros, s));
            if candidate.is_finite()
                && breakaway_fn(candidate).abs() < 1e-7
                && ratio.re.is_finite()
                && ratio.re < 0.0
                && ratio.im.abs() < 1e-7 * ratio.re.abs().max(1.0)
            {
                out.d = candidate;
                found = true;
                break;
            }
        }
        left = right;
        fl = fr;
    }
    if !found {
        return CLIB_STATUS_DIVERGED;
    }
    let d = ClbCplx::new(out.d, 0.0);
    let n = prod_minus(poles, d);
    let dd = prod_minus(zeros, d);
    let ratio = cdiv(n, dd);
    out.k = -ratio.re;
    out.dkds = breakaway_fn(out.d);
    CLIB_STATUS_OK
}

#[no_mangle]
pub unsafe extern "C" fn clib_root_crossing(
    poles: *const ClbCplx,
    pole_count: c_int,
    zeros: *const ClbCplx,
    zero_count: c_int,
    lo: f64,
    hi: f64,
    out: *mut ClbRootCrossing,
) -> c_int {
    if out.is_null()
        || !pz_valid(poles, pole_count, CLIB_MAX_PZ)
        || !pz_valid(zeros, zero_count, CLIB_MAX_PZ)
        || !lo.is_finite()
        || !hi.is_finite()
        || lo <= 0.0
        || !(lo < hi)
        || pole_count == 0
    {
        return CLIB_STATUS_INVALID;
    }
    let poles = cplx_slice(poles, pole_count as usize);
    let zeros = cplx_slice(zeros, zero_count as usize);
    let out = &mut *out;

    let crossing_fn = |w: f64| -> f64 {
        let s = ClbCplx::new(0.0, w);
        let n = prod_minus(poles, s);
        let d = prod_minus(zeros, s);
        cdiv(n, d).im
    };
    let fl = crossing_fn(lo);
    let fh = crossing_fn(hi);
    if !fl.is_finite()
        || !fh.is_finite()
        || (fl != 0.0 && fh != 0.0 && fl.is_sign_negative() == fh.is_sign_negative())
    {
        return CLIB_STATUS_DIVERGED;
    }
    out.omega = bisect(crossing_fn, lo, hi);
    let s = ClbCplx::new(0.0, out.omega);
    let n = prod_minus(poles, s);
    let d = prod_minus(zeros, s);
    let ratio = cdiv(n, d);
    out.ratio_re = ratio.re;
    out.ratio_im = ratio.im;
    out.k = -ratio.re;
    if !out.k.is_finite() || out.k <= 0.0 || ratio.im.abs() > 1e-7 * ratio.re.abs().max(1.0) {
        return CLIB_STATUS_DIVERGED;
    }
    CLIB_STATUS_OK
}

#[no_mangle]
pub unsafe extern "C" fn clib_root_angle(
    poles: *const ClbCplx,
    pole_count: c_int,
    zeros: *const ClbCplx,
    zero_count: c_int,
    selected: c_int,
    kind: c_int,
    out: *mut ClbRootAngle,
) -> c_int {
    if out.is_null()
        || !pz_valid(poles, pole_count, CLIB_MAX_PZ)
        || !pz_valid(zeros, zero_count, CLIB_MAX_PZ)
        || !(kind == 0 || kind == 1)
        || selected < 0
    {
        return CLIB_STATUS_INVALID;
    }
    let poles = cplx_slice(poles, pole_count as usize);
    let zeros = cplx_slice(zeros, zero_count as usize);
    let out = &mut *out;
    let p = if kind == 0 {
        if selected >= pole_count {
            return CLIB_STATUS_INVALID;
        }
        poles[selected as usize]
    } else {
        if selected >= zero_count {
            return CLIB_STATUS_INVALID;
        }
        zeros[selected as usize]
    };
    out.base = 180.0;
    // This formula applies to a simple pole/zero only.
    for (i, &q) in if kind == 0 { poles } else { zeros }.iter().enumerate() {
        if i != selected as usize && cabs(csub(p, q)) < 1e-9 {
            return CLIB_STATUS_INVALID;
        }
    }
    if (if kind == 0 { zeros } else { poles })
        .iter()
        .any(|&q| cabs(csub(p, q)) < 1e-9)
    {
        return CLIB_STATUS_INVALID;
    }
    let mut ang = 180.0;
    out.zero_angle_count = 0;
    out.pole_angle_count = 0;
    if kind == 0 {
        /* 出射角:180 + Σ∠(p - z) - Σ∠(p - q),q ≠ p */
        for &z in zeros.iter() {
            let a = c_atan2(p.im - z.im, p.re - z.re) * (180.0 / M_PI);
            out.zero_angles[out.zero_angle_count as usize] = a;
            out.zero_angle_count += 1;
            ang += a;
        }
        for (i, &q) in poles.iter().enumerate() {
            if i as c_int == selected {
                continue;
            }
            let a = c_atan2(p.im - q.im, p.re - q.re) * (180.0 / M_PI);
            out.pole_angles[out.pole_angle_count as usize] = a;
            out.pole_angle_count += 1;
            ang -= a;
        }
    } else {
        /* 入射角:180 - Σ∠(z - zz) + Σ∠(z - q) */
        for (i, &zz) in zeros.iter().enumerate() {
            if i as c_int == selected {
                continue;
            }
            let a = c_atan2(p.im - zz.im, p.re - zz.re) * (180.0 / M_PI);
            out.zero_angles[out.zero_angle_count as usize] = a;
            out.zero_angle_count += 1;
            ang -= a;
        }
        for &q in poles.iter() {
            let a = c_atan2(p.im - q.im, p.re - q.re) * (180.0 / M_PI);
            out.pole_angles[out.pole_angle_count as usize] = a;
            out.pole_angle_count += 1;
            ang += a;
        }
    }
    while ang > 180.0 {
        ang -= 360.0;
    }
    while ang <= -180.0 {
        ang += 360.0;
    }
    out.angle_deg = ang;
    CLIB_STATUS_OK
}

#[no_mangle]
pub unsafe extern "C" fn clib_root_three_real(a: f64, b: f64, out: *mut ClbRootThreeReal) -> c_int {
    if out.is_null() || !a.is_finite() || !b.is_finite() || a <= 0.0 || b <= 0.0 {
        return CLIB_STATUS_INVALID;
    }
    let out = &mut *out;
    let disc = c_sqrt(a * a - a * b + b * b);
    out.d1 = (-(a + b) + disc) / 3.0;
    out.d2 = (-(a + b) - disc) / 3.0;
    out.k = -out.d1 * (out.d1 + a) * (out.d1 + b);
    CLIB_STATUS_OK
}
