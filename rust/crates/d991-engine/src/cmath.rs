//! libm/snprintf 的 extern "C" 绑定与复数运算。
//!
//! 浮点函数全部经 extern "C" 调用与 C 实现相同的平台 libc/libm
//! (主机 mingw / 固件 newlib-nano),保证与 C 基线逐位一致。
#![allow(dead_code)]

use crate::types::*;

use core::ffi::{c_char, c_int};

pub const CALC_EPSILON: f64 = 1.0e-12;
pub const CALC_ROOT_EPSILON: f64 = 1.0e-10;
pub const CALC_MAX_ITERATIONS: u32 = 128;
pub const M_PI: f64 = 3.14159265358979323846_264338327950288;
/// C `DBL_MIN`(最小正规数)。
pub const DBL_MIN: f64 = 2.2250738585072014e-308;
/// C `DBL_EPSILON`。
pub const DBL_EPSILON: f64 = f64::EPSILON;

extern "C" {
    pub(crate) fn snprintf(s: *mut c_char, n: usize, format: *const c_char, ...) -> c_int;
    pub(crate) fn strtod(text: *const c_char, end: *mut *mut c_char) -> f64;
}

/// 声明 extern "C" 数学函数并提供同名安全包装(c_ 前缀)。
macro_rules! extern_math {
    ($($alias:ident = $name:ident($($arg:ident: $ty:ty),*) -> $ret:ty;)*) => {
        extern "C" {
            $(fn $name($($arg: $ty),*) -> $ret;)*
        }
        $(
            #[inline]
            pub fn $alias($($arg: $ty),*) -> $ret {
                unsafe { $name($($arg),*) }
            }
        )*
    };
}

extern_math! {
    c_sin = sin(x: f64) -> f64;
    c_cos = cos(x: f64) -> f64;
    c_tan = tan(x: f64) -> f64;
    c_sinh = sinh(x: f64) -> f64;
    c_cosh = cosh(x: f64) -> f64;
    c_tanh = tanh(x: f64) -> f64;
    c_asin = asin(x: f64) -> f64;
    c_acos = acos(x: f64) -> f64;
    c_atan = atan(x: f64) -> f64;
    c_atan2 = atan2(y: f64, x: f64) -> f64;
    c_asinh = asinh(x: f64) -> f64;
    c_acosh = acosh(x: f64) -> f64;
    c_atanh = atanh(x: f64) -> f64;
    c_sqrt = sqrt(x: f64) -> f64;
    c_cbrt = cbrt(x: f64) -> f64;
    c_exp = exp(x: f64) -> f64;
    c_log = log(x: f64) -> f64;
    c_log10 = log10(x: f64) -> f64;
    c_pow = pow(x: f64, y: f64) -> f64;
    c_hypot = hypot(x: f64, y: f64) -> f64;
    c_floor = floor(x: f64) -> f64;
    c_ceil = ceil(x: f64) -> f64;
    c_trunc = trunc(x: f64) -> f64;
    c_round = round(x: f64) -> f64;
    c_fmod = fmod(x: f64, y: f64) -> f64;
    c_fabs = fabs(x: f64) -> f64;
    c_fmax = fmax(x: f64, y: f64) -> f64;
    c_fmin = fmin(x: f64, y: f64) -> f64;
    c_copysign = copysign(x: f64, y: f64) -> f64;
    c_fma = fma(x: f64, y: f64, z: f64) -> f64;
}

/// snprintf 直通(变参)。
#[inline]
pub unsafe fn c_snprintf(
    s: *mut c_char,
    n: usize,
    format: *const c_char,
    precision: i32,
    value: f64,
) -> i32 {
    snprintf(s, n, format, precision, value)
}

#[inline]
pub unsafe fn c_strtod(text: *const c_char) -> f64 {
    let mut end = core::ptr::null_mut();
    strtod(text, &mut end)
}

#[inline]
pub fn finite_number(value: f64) -> bool {
    value.is_finite()
}

#[inline]
pub fn angle_to_radians(value: f64, angle: CalcAngle) -> f64 {
    if angle == CalcAngle::Deg {
        value * M_PI / 180.0
    } else if angle == CalcAngle::Gra {
        value * M_PI / 200.0
    } else {
        value
    }
}

#[inline]
pub fn radians_to_angle(value: f64, angle: CalcAngle) -> f64 {
    if angle == CalcAngle::Deg {
        value * 180.0 / M_PI
    } else if angle == CalcAngle::Gra {
        value * 200.0 / M_PI
    } else {
        value
    }
}

#[inline]
pub fn complex_add(a: CalcComplex, b: CalcComplex) -> CalcComplex {
    CalcComplex::new(a.real + b.real, a.imag + b.imag)
}

#[inline]
pub fn complex_sub(a: CalcComplex, b: CalcComplex) -> CalcComplex {
    CalcComplex::new(a.real - b.real, a.imag - b.imag)
}

#[inline]
pub fn complex_mul(a: CalcComplex, b: CalcComplex) -> CalcComplex {
    CalcComplex::new(
        a.real * b.real - a.imag * b.imag,
        a.real * b.imag + a.imag * b.real,
    )
}

#[inline]
pub fn complex_abs_value(value: CalcComplex) -> f64 {
    c_hypot(value.real, value.imag)
}

/// ClassWiz principal argument range: -π < arg(z) <= π.
#[inline]
pub fn complex_argument_radians(value: CalcComplex) -> f64 {
    let angle = c_atan2(value.imag, value.real);
    if angle <= -M_PI {
        M_PI
    } else {
        angle
    }
}

pub fn complex_div(a: CalcComplex, b: CalcComplex, status: &mut CalcStatus) -> CalcComplex {
    let scale = b.real * b.real + b.imag * b.imag;
    if scale <= DBL_MIN {
        *status = CalcStatus::ErrorDivideByZero;
        return CalcComplex::new(0.0, 0.0);
    }
    CalcComplex::new(
        (a.real * b.real + a.imag * b.imag) / scale,
        (a.imag * b.real - a.real * b.imag) / scale,
    )
}

pub fn complex_exp_value(z: CalcComplex) -> CalcComplex {
    let magnitude = c_exp(z.real);
    CalcComplex::new(magnitude * c_cos(z.imag), magnitude * c_sin(z.imag))
}

pub fn complex_log_value(z: CalcComplex, status: &mut CalcStatus) -> CalcComplex {
    let magnitude = complex_abs_value(z);
    if magnitude <= DBL_MIN {
        *status = CalcStatus::ErrorDomain;
        return CalcComplex::new(0.0, 0.0);
    }
    CalcComplex::new(c_log(magnitude), complex_argument_radians(z))
}

pub fn complex_sqrt_value(z: CalcComplex) -> CalcComplex {
    let magnitude = complex_abs_value(z);
    let real = c_sqrt(c_fmax(0.0, (magnitude + z.real) * 0.5));
    let imag = c_copysign(c_sqrt(c_fmax(0.0, (magnitude - z.real) * 0.5)), z.imag);
    CalcComplex::new(real, imag)
}

pub fn complex_pow_value(
    base: CalcComplex,
    exponent: CalcComplex,
    status: &mut CalcStatus,
) -> CalcComplex {
    if complex_abs_value(base) <= DBL_MIN {
        if c_fabs(exponent.imag) < CALC_EPSILON && exponent.real > 0.0 {
            return CalcComplex::new(0.0, 0.0);
        }
        *status = CalcStatus::ErrorDomain;
        return CalcComplex::new(0.0, 0.0);
    }
    let logarithm = complex_log_value(base, status);
    complex_exp_value(complex_mul(exponent, logarithm))
}

pub fn complex_sin_value(z: CalcComplex) -> CalcComplex {
    CalcComplex::new(
        c_sin(z.real) * c_cosh(z.imag),
        c_cos(z.real) * c_sinh(z.imag),
    )
}

pub fn complex_cos_value(z: CalcComplex) -> CalcComplex {
    CalcComplex::new(
        c_cos(z.real) * c_cosh(z.imag),
        -c_sin(z.real) * c_sinh(z.imag),
    )
}

pub fn complex_tan_value(z: CalcComplex, status: &mut CalcStatus) -> CalcComplex {
    complex_div(complex_sin_value(z), complex_cos_value(z), status)
}

pub fn complex_sinh_value(z: CalcComplex) -> CalcComplex {
    CalcComplex::new(
        c_sinh(z.real) * c_cos(z.imag),
        c_cosh(z.real) * c_sin(z.imag),
    )
}

pub fn complex_cosh_value(z: CalcComplex) -> CalcComplex {
    CalcComplex::new(
        c_cosh(z.real) * c_cos(z.imag),
        c_sinh(z.real) * c_sin(z.imag),
    )
}

pub fn complex_tanh_value(z: CalcComplex, status: &mut CalcStatus) -> CalcComplex {
    complex_div(complex_sinh_value(z), complex_cosh_value(z), status)
}
