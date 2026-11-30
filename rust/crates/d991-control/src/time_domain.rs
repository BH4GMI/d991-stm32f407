//! 二阶系统时域指标(直译 control_lib 的 time_domain.c)。

use crate::cmath::*;
use crate::types::*;

use core::ffi::c_int;

fn metrics_from_zeta_wn(zeta: f64, wn: f64, out: &mut ClbTimeMetrics) -> c_int {
    if !zeta.is_finite() || !wn.is_finite() || zeta < 0.0 || wn <= 0.0 {
        return CLIB_STATUS_INVALID;
    }
    let (mp_percent, tp) = if zeta < 1.0 {
        let root = c_sqrt(1.0 - zeta * zeta);
        (100.0 * c_exp(-zeta * M_PI / root), M_PI / (wn * root))
    } else {
        (0.0, 0.0)
    };
    let decay = zeta * wn;
    let ts = if decay.is_infinite() { (4.0 / zeta) / wn } else { 4.0 / decay };
    if !tp.is_finite() || (zeta > 0.0 && !ts.is_finite()) {
        return CLIB_STATUS_OVERFLOW;
    }
    *out = ClbTimeMetrics { zeta, wn, underdamped: c_int::from(zeta < 1.0), mp_percent, tp, ts };
    CLIB_STATUS_OK
}

/// (zeta, wn) -> Mp%、ts。要求 0 <= zeta < 1、wn > 0。
#[no_mangle]
pub unsafe extern "C" fn clib_time_from_zeta_wn(
    zeta: f64,
    wn: f64,
    out: *mut ClbTimeMetrics,
) -> c_int {
    if out.is_null() || zeta < 0.0 || zeta >= 1.0 || !(wn > 0.0) {
        return CLIB_STATUS_INVALID;
    }
    metrics_from_zeta_wn(zeta, wn, &mut *out)
}

/// 超调量百分比 -> 最小阻尼比。要求 0 < mp < 100。
#[no_mangle]
pub unsafe extern "C" fn clib_time_zeta_from_mp(mp_percent: f64, zeta: *mut f64) -> c_int {
    if zeta.is_null() || !(mp_percent > 0.0) || !(mp_percent < 100.0) {
        return CLIB_STATUS_INVALID;
    }
    let ratio = mp_percent / 100.0;
    let ln = if ratio.is_normal() { c_log(ratio) } else { c_log(mp_percent) - c_log(100.0) };
    *zeta = -ln / c_sqrt(M_PI * M_PI + ln * ln);
    CLIB_STATUS_OK
}

/// 典型被控对象 s^2 + (a + K tau) s + K:(K, a, zeta) -> (tau, wn)。
#[no_mangle]
pub unsafe extern "C" fn clib_time_canonical(
    gain: f64,
    a: f64,
    zeta: f64,
    tau: *mut f64,
    wn: *mut f64,
) -> c_int {
    if tau.is_null() || wn.is_null() || !gain.is_finite() || !a.is_finite()
        || !zeta.is_finite() || !(gain > 0.0) || zeta < 0.0 {
        return CLIB_STATUS_INVALID;
    }
    let w = c_sqrt(gain);
    let value = (2.0 * zeta * w - a) / gain;
    if !value.is_finite() {
        return CLIB_STATUS_OVERFLOW;
    }
    *wn = w;
    *tau = value;
    CLIB_STATUS_OK
}

/// 主导极点 -sigma ± jw -> (zeta, wn)。
#[no_mangle]
pub unsafe extern "C" fn clib_time_from_pole(
    pole_re: f64,
    pole_im: f64,
    zeta: *mut f64,
    wn: *mut f64,
) -> c_int {
    if zeta.is_null() || wn.is_null() || !pole_re.is_finite()
        || !pole_im.is_finite() || pole_re > 0.0 {
        return CLIB_STATUS_INVALID;
    }
    let w = c_hypot(pole_re, pole_im);
    if !w.is_finite() {
        return CLIB_STATUS_OVERFLOW;
    }
    if !(w > 0.0) {
        return CLIB_STATUS_INVALID;
    }
    *wn = w;
    *zeta = -pole_re / w;
    CLIB_STATUS_OK
}

/// 特征式 s^2 + a2 s + wn^2(a1 仅随显示携带)-> 全套指标,zeta = a2/(2 wn)。
#[no_mangle]
pub unsafe extern "C" fn clib_time_full(
    a1: f64,
    a2: f64,
    wn2: f64,
    out: *mut ClbTimeMetrics,
) -> c_int {
    let _ = a1; // 仅随显示携带(VM 输入槽 1536)
    if out.is_null() || !(wn2 > 0.0) {
        return CLIB_STATUS_INVALID;
    }
    let wn = c_sqrt(wn2);
    metrics_from_zeta_wn(a2 / (2.0 * wn), wn, &mut *out)
}
