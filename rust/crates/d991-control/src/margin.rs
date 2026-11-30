//! 环路增益二分求幅值/相角裕度(直译 control_lib 的 margin.c)。

use crate::cmath::*;
use crate::core::*;
use crate::types::*;

use core::ffi::c_int;

/// L(jw) = gain * Π(jw - z) / Π(jw - p)。
#[no_mangle]
pub unsafe extern "C" fn clib_margin_loop_gain(
    poles: *const ClbCplx,
    pole_count: c_int,
    zeros: *const ClbCplx,
    zero_count: c_int,
    omega: f64,
    gain: f64,
) -> ClbCplx {
    let poles = cplx_slice(poles, pole_count.max(0) as usize);
    let zeros = cplx_slice(zeros, zero_count.max(0) as usize);
    loop_gain_value(poles, zeros, omega, gain)
}

fn loop_gain_value(poles: &[ClbCplx], zeros: &[ClbCplx], omega: f64, gain: f64) -> ClbCplx {
    let s = ClbCplx::new(0.0, omega);
    let num = prod_minus(zeros, s);
    let den = prod_minus(poles, s);
    let mut r = cdiv(num, den);
    r.re *= gain;
    r.im *= gain;
    r
}

// Phase continuous from DC, retaining complete turns. A principal atan2 value
// alone loses 360 degrees on higher-order systems and can invent a positive PM.
fn continuous_phase(poles: &[ClbCplx], zeros: &[ClbCplx], w: f64) -> f64 {
    let mut phase = 0.0;
    let mut dc = 0.0;
    for (roots, sign) in [(zeros, 1.0), (poles, -1.0)] {
        for r in roots {
            let mut a = c_atan2(w - r.im, -r.re);
            if r.re > 0.0 && r.im > 0.0 && w >= r.im {
                a -= 2.0 * M_PI;
            }
            phase += sign * a;
            if r.re != 0.0 || r.im != 0.0 {
                dc += sign * c_atan2(-r.im, -r.re);
            }
        }
    }
    (phase - 2.0 * M_PI * c_floor((dc + M_PI) / (2.0 * M_PI))) * 180.0 / M_PI
}

fn margin_valid(
    poles: *const ClbCplx,
    pole_count: c_int,
    zeros: *const ClbCplx,
    zero_count: c_int,
    lo: f64,
    hi: f64,
) -> bool {
    if pole_count < 1
        || pole_count as usize > CLIB_MAX_PZ
        || zero_count < 0
        || zero_count as usize > CLIB_MAX_PZ
    {
        return false;
    }
    if poles.is_null() || (zero_count > 0 && zeros.is_null()) {
        return false;
    }
    lo.is_finite()
        && hi.is_finite()
        && 0.0 < lo
        && lo < hi
        && unsafe {
            cplx_slice(poles, pole_count as usize)
                .iter()
                .chain(cplx_slice(zeros, zero_count as usize))
                .all(|r| r.re.is_finite() && r.im.is_finite())
        }
}

// A finite, sign-changing bracket is required. Without it, plain bisection
// converges to an arbitrary endpoint and used to report a spurious margin.
fn bracketed<F: Fn(f64) -> f64>(f: &F, lo: f64, hi: f64) -> bool {
    let a = f(lo);
    let b = f(hi);
    a.is_finite()
        && b.is_finite()
        && (a == 0.0 || b == 0.0 || a.is_sign_negative() != b.is_sign_negative())
}

#[no_mangle]
pub unsafe extern "C" fn clib_margin_gain(
    poles: *const ClbCplx,
    pole_count: c_int,
    zeros: *const ClbCplx,
    zero_count: c_int,
    gain: f64,
    lo: f64,
    hi: f64,
    out: *mut ClbMarginGain,
) -> c_int {
    if out.is_null()
        || !margin_valid(poles, pole_count, zeros, zero_count, lo, hi)
        || !gain.is_finite()
        || gain <= 0.0
    {
        return CLIB_STATUS_INVALID;
    }
    let out = &mut *out;
    /* 对 Im L(jw, gain=1) 二分。 */
    let poles_s = cplx_slice(poles, pole_count as usize);
    let zeros_s = cplx_slice(zeros, zero_count as usize);
    let im_fn = |w: f64| -> f64 { loop_gain_value(poles_s, zeros_s, w, 1.0).im };
    if !bracketed(&im_fn, lo, hi) {
        return CLIB_STATUS_DIVERGED;
    }
    out.omega_pc = bisect(im_fn, lo, hi);
    let l = loop_gain_value(poles_s, zeros_s, out.omega_pc, gain);
    if !l.re.is_finite()
        || !l.im.is_finite()
        || l.re >= 0.0
        || l.im.abs() > 1e-7 * cabs(l).max(1e-300)
    {
        return CLIB_STATUS_DIVERGED;
    }
    out.l_re = l.re;
    out.l_im = l.im;
    out.gm_ratio = 1.0 / c_fabs(l.re);
    out.gm_db = 20.0 * c_log10(out.gm_ratio);
    CLIB_STATUS_OK
}

#[no_mangle]
pub unsafe extern "C" fn clib_margin_phase(
    poles: *const ClbCplx,
    pole_count: c_int,
    zeros: *const ClbCplx,
    zero_count: c_int,
    gain: f64,
    lo: f64,
    hi: f64,
    out: *mut ClbMarginPhase,
) -> c_int {
    if out.is_null()
        || !margin_valid(poles, pole_count, zeros, zero_count, lo, hi)
        || !gain.is_finite()
        || gain <= 0.0
    {
        return CLIB_STATUS_INVALID;
    }
    let out = &mut *out;
    /* 对 |K·L| - 1 二分。 */
    let poles_s = cplx_slice(poles, pole_count as usize);
    let zeros_s = cplx_slice(zeros, zero_count as usize);
    let mag_fn = |w: f64| -> f64 { cabs(loop_gain_value(poles_s, zeros_s, w, gain)) - 1.0 };
    if !bracketed(&mag_fn, lo, hi) {
        return CLIB_STATUS_DIVERGED;
    }
    out.omega_gc = bisect(mag_fn, lo, hi);
    let l = loop_gain_value(poles_s, zeros_s, out.omega_gc, gain);
    if !l.re.is_finite() || !l.im.is_finite() || (cabs(l) - 1.0).abs() > 1e-7 {
        return CLIB_STATUS_DIVERGED;
    }
    out.l_re = l.re;
    out.l_im = l.im;
    out.phase_deg = continuous_phase(poles_s, zeros_s, out.omega_gc);
    out.pm_deg = 180.0 + out.phase_deg;
    CLIB_STATUS_OK
}

#[no_mangle]
pub unsafe extern "C" fn clib_margin_kmax(
    poles: *const ClbCplx,
    pole_count: c_int,
    target_pm_deg: f64,
    lo: f64,
    hi: f64,
    out: *mut ClbMarginKmax,
) -> c_int {
    if out.is_null()
        || !margin_valid(poles, pole_count, core::ptr::null(), 0, lo, hi)
        || !target_pm_deg.is_finite()
        || target_pm_deg <= -180.0
        || target_pm_deg >= 180.0
    {
        return CLIB_STATUS_INVALID;
    }
    let out = &mut *out;
    let poles_s = cplx_slice(poles, pole_count as usize);
    /* 目标相角裕度:对 Im(L1 e^{j(PM-180)}) = 0 二分。 */
    let theta = target_pm_deg * (M_PI / 180.0) - M_PI;
    let ct = c_cos(theta);
    let st = c_sin(theta);
    let rot_fn = |w: f64| -> f64 {
        let l = loop_gain_value(poles_s, &[], w, 1.0);
        l.im * ct - l.re * st
    };
    if !bracketed(&rot_fn, lo, hi) {
        return CLIB_STATUS_DIVERGED;
    }
    out.target_pm_deg = target_pm_deg;
    out.omega = bisect(rot_fn, lo, hi);
    let l = loop_gain_value(poles_s, &[], out.omega, 1.0);
    let magnitude = cabs(l);
    if !magnitude.is_finite()
        || magnitude <= 0.0
        || l.re * ct + l.im * st <= 0.0
        || (l.im * ct - l.re * st).abs() > 1e-7 * magnitude
    {
        return CLIB_STATUS_DIVERGED;
    }
    out.l1_re = l.re;
    out.l1_im = l.im;
    out.k_max = 1.0 / magnitude;
    if (continuous_phase(poles_s, &[], out.omega) - (target_pm_deg - 180.0)).abs() > 1e-5 {
        return CLIB_STATUS_DIVERGED;
    }
    CLIB_STATUS_OK
}

#[no_mangle]
pub unsafe extern "C" fn clib_margin_integrator_lag(
    omega_in: f64,
    t: f64,
    out: *mut ClbMarginIntLag,
) -> c_int {
    if out.is_null() || !omega_in.is_finite() || !t.is_finite() || !(omega_in > 0.0) || !(t > 0.0) {
        return CLIB_STATUS_INVALID;
    }
    let out = &mut *out;
    let x = c_sqrt((c_sqrt(t * t * t * t + 4.0 * omega_in * omega_in) - t * t) / 2.0);
    out.x = x;
    out.phi_deg = c_atan2(x, t) * (180.0 / M_PI);
    out.phase_deg = 90.0 - out.phi_deg;
    CLIB_STATUS_OK
}

#[no_mangle]
pub unsafe extern "C" fn clib_margin_lead(alpha: f64, t: f64, out: *mut ClbMarginLead) -> c_int {
    if out.is_null() || !alpha.is_finite() || !t.is_finite() || !(alpha > 1.0) || !(t > 0.0) {
        return CLIB_STATUS_INVALID;
    }
    let out = &mut *out;
    out.omega_m = 1.0 / (t * c_sqrt(alpha));
    out.phi_m_deg = c_atan2(alpha - 1.0, 2.0 * c_sqrt(alpha)) * (180.0 / M_PI);
    CLIB_STATUS_OK
}
