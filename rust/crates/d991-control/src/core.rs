//! 共享数值核心:复数运算、多项式助手、二分与秩(直译 control_lib 的
//! internal.h + core.c),以及 %.6g 格式化助手的公开 ABI。

use crate::cmath::*;
use crate::types::*;

use core::ffi::c_char;
use core::ffi::c_int;

pub(crate) const CLIB_ROUTH_EPSILON: f64 = 1e-10;
pub(crate) const CLIB_BISECT_STEPS: u32 = 200;

/// 极点/零点指针转切片(count == 0 时空切片,不解引用空指针)。
pub(crate) unsafe fn cplx_slice(p: *const ClbCplx, count: usize) -> &'static [ClbCplx] {
    if count == 0 {
        &[]
    } else {
        core::slice::from_raw_parts(p, count)
    }
}

/* --- 复数助手 --- */
#[inline]
pub(crate) fn cabs(z: ClbCplx) -> f64 {
    c_hypot(z.re, z.im)
}

#[inline]
pub(crate) fn cadd(a: ClbCplx, b: ClbCplx) -> ClbCplx {
    ClbCplx::new(a.re + b.re, a.im + b.im)
}

#[inline]
pub(crate) fn csub(a: ClbCplx, b: ClbCplx) -> ClbCplx {
    ClbCplx::new(a.re - b.re, a.im - b.im)
}

#[inline]
pub(crate) fn cmul(a: ClbCplx, b: ClbCplx) -> ClbCplx {
    ClbCplx::new(
        a.re * b.re - a.im * b.im,
        a.re * b.im + a.im * b.re,
    )
}

#[inline]
pub(crate) fn cdiv(a: ClbCplx, b: ClbCplx) -> ClbCplx {
    let den = b.re * b.re + b.im * b.im;
    let real = a.re * b.re + a.im * b.im;
    let imag = a.im * b.re - a.re * b.im;
    if den.is_normal() && real.is_finite() && imag.is_finite() {
        return ClbCplx::new(real / den, imag / den);
    }
    // Squaring very large or small components can overflow or underflow
    // even though the original quotient is representable.
    let scale = b.re.abs().max(b.im.abs());
    let a = ClbCplx::new(a.re / scale, a.im / scale);
    let b = ClbCplx::new(b.re / scale, b.im / scale);
    let den = b.re * b.re + b.im * b.im;
    ClbCplx::new(
        (a.re * b.re + a.im * b.im) / den,
        (a.im * b.re - a.re * b.im) / den,
    )
}

#[allow(dead_code)]
#[inline]
pub(crate) fn cconj(a: ClbCplx) -> ClbCplx {
    ClbCplx::new(a.re, -a.im)
}

/// Π(s - roots),复数 Horner 前的连乘。
pub(crate) fn prod_minus(roots: &[ClbCplx], s: ClbCplx) -> ClbCplx {
    let mut r = ClbCplx::new(1.0, 0.0);
    for &root in roots.iter() {
        r = cmul(r, csub(s, root));
    }
    r
}

/// 升幂多项式求值 coeff[0] + coeff[1] s + ...
#[allow(dead_code)]
pub(crate) fn poly_eval_asc(coeff: &[f64], s: ClbCplx) -> ClbCplx {
    let mut r = ClbCplx::new(0.0, 0.0);
    for &c in coeff.iter().rev() {
        r = cadd(cmul(r, s), ClbCplx::new(c, 0.0));
    }
    r
}

/// 升幂多项式乘法;调用方保证 out 容量(a.len() + b.len() - 1)。
/// 返回 out 的有效长度(dout + 1)。
pub fn poly_mul_asc(a: &[f64], b: &[f64], out: &mut [f64]) -> usize {
    let dout = a.len() + b.len() - 2;
    for v in out[..=dout].iter_mut() {
        *v = 0.0;
    }
    for (i, &ai) in a.iter().enumerate() {
        for (j, &bj) in b.iter().enumerate() {
            out[i + j] += ai * bj;
        }
    }
    dout + 1
}

/// 升幂多项式加法;返回 out 的有效长度。
pub(crate) fn poly_add_asc(a: &[f64], b: &[f64], out: &mut [f64]) -> usize {
    let dout = if a.len() > b.len() { a.len() } else { b.len() } - 1;
    for i in 0..=dout {
        let av = if i < a.len() { a[i] } else { 0.0 };
        let bv = if i < b.len() { b[i] } else { 0.0 };
        out[i] = av + bv;
    }
    dout + 1
}

/// 首个非零系数下标(升幂,容差 1e-12);全零多项式返回 len。
pub(crate) fn first_nonzero_asc(coeff: &[f64]) -> usize {
    for (i, &c) in coeff.iter().enumerate() {
        if c_fabs(c) > 1e-12 {
            return i;
        }
    }
    coeff.len()
}

/// 变号二分:保留基线的 200 步上限与浮点运算顺序。
/// 对确定性数值函数，mid 舍入到端点后，后续迭代不能再改变返回值。
/// 在此停止重复求值，不引入新的容差或降低精度。
pub(crate) fn bisect<F: FnMut(f64) -> f64>(mut f: F, lo: f64, hi: f64) -> f64 {
    let mut lo = lo;
    let mut hi = hi;
    let mut flo = f(lo);
    for _ in 0..CLIB_BISECT_STEPS {
        let mid = 0.5 * (lo + hi);
        if mid == lo || mid == hi {
            return mid;
        }
        let fm = f(mid);
        if flo * fm <= 0.0 {
            hi = mid;
        } else {
            lo = mid;
            flo = fm;
        }
    }
    0.5 * (lo + hi)
}

/// 行主序矩阵的秩:列主元高斯消元(相对容差)。
pub(crate) fn rank(matrix: &mut [f64], rows: usize, cols: usize) -> usize {
    let mut scale = 0.0f64;
    for &m in matrix[..rows * cols].iter() {
        let m = c_fabs(m);
        if m > scale {
            scale = m;
        }
    }
    if scale == 0.0 {
        return 0;
    }
    let mut rank = 0usize;
    let mut col = 0usize;
    while col < cols && rank < rows {
        let mut pivot: isize = -1;
        let mut best = 1e-9 * scale;
        for row in rank..rows {
            let m = c_fabs(matrix[row * cols + col]);
            if m > best {
                best = m;
                pivot = row as isize;
            }
        }
        if pivot < 0 {
            col += 1;
            continue;
        }
        let pivot = pivot as usize;
        for i in 0..cols {
            matrix.swap(rank * cols + i, pivot * cols + i);
        }
        for row in rank + 1..rows {
            let f = matrix[row * cols + col] / matrix[rank * cols + col];
            if f != 0.0 {
                for i in col..cols {
                    matrix[row * cols + i] -= f * matrix[rank * cols + i];
                }
            }
        }
        rank += 1;
        col += 1;
    }
    rank
}

/* ------------------------------------------------------------------ */
/* 格式化助手:无 <stdio.h> 的极简 %.6g 渲染器                          */
/* (6 位有效数字,%g 指数规则(指数 < -4 或 >= 6),去尾零)。             */
/* ------------------------------------------------------------------ */

const CLIB_FMT_SIG: usize = 6;

fn fmt_append(buf: &mut [u8], pos: usize, c: u8) -> usize {
    if pos + 1 < buf.len() {
        buf[pos] = c;
    }
    pos + 1
}

fn fmt_u64(buf: &mut [u8], pos: usize, mut value: u64) -> usize {
    let mut tmp = [0u8; 24];
    let mut n = 0usize;
    loop {
        tmp[n] = b'0' + (value % 10) as u8;
        n += 1;
        value /= 10;
        if !(value != 0 && n < 24) {
            break;
        }
    }
    let mut pos = pos;
    while n > 0 {
        n -= 1;
        pos = fmt_append(buf, pos, tmp[n]);
    }
    pos
}

/// 把 `digits` 输出为恰好 `ndigits` 个字符。
fn fmt_digits(buf: &mut [u8], pos: usize, mut digits: u64, ndigits: usize) -> usize {
    let mut tmp = [0u8; 24];
    let mut n = 0usize;
    while n < 24 && (digits != 0 || n < ndigits) {
        tmp[n] = b'0' + (digits % 10) as u8;
        n += 1;
        digits /= 10;
    }
    while n < ndigits {
        tmp[n] = b'0';
        n += 1;
    }
    let mut pos = pos;
    while n > 0 {
        n -= 1;
        pos = fmt_append(buf, pos, tmp[n]);
    }
    pos
}

fn pw10(n: usize) -> u64 {
    let mut r: u64 = 1;
    for _ in 0..n {
        r = r.wrapping_mul(10);
    }
    r
}

fn fmt_number(buf: &mut [u8], pos: usize, value: f64) -> usize {
    let mut pos = pos;
    let mut value = value;
    let mut exp10: i32;

    if value.is_nan() {
        pos = fmt_append(buf, pos, b'n');
        pos = fmt_append(buf, pos, b'a');
        pos = fmt_append(buf, pos, b'n');
        return pos;
    }
    if value.is_infinite() {
        if value < 0.0 {
            pos = fmt_append(buf, pos, b'-');
        }
        pos = fmt_append(buf, pos, b'i');
        pos = fmt_append(buf, pos, b'n');
        pos = fmt_append(buf, pos, b'f');
        return pos;
    }
    if value < 0.0 {
        pos = fmt_append(buf, pos, b'-');
        value = -value;
    }
    if value == 0.0 {
        return fmt_append(buf, pos, b'0');
    }
    exp10 = c_floor(c_log10(value)) as i32;
    let scaled = value / c_pow(10.0, (exp10 as i64 - (CLIB_FMT_SIG as i64 - 1)) as f64);
    let mut digits = (scaled + 0.5) as u64;
    if digits >= pw10(CLIB_FMT_SIG) {
        digits /= 10;
        exp10 += 1;
    }
    /* 去除尾随零。 */
    {
        let mut keep = CLIB_FMT_SIG;
        let mut d = digits;
        while keep > 1 && d % 10 == 0 {
            d /= 10;
            keep -= 1;
        }
        digits = d;
    }
    let use_exp = exp10 < -4 || exp10 >= CLIB_FMT_SIG as i32;
    {
        let mut total = 0usize;
        let mut t = digits;
        while t != 0 {
            total += 1;
            t /= 10;
        }
        if total == 0 {
            total = 1;
        }
        let point = exp10 + 1; // 小数点前位数
        if !use_exp {
            if point <= 0 {
                pos = fmt_append(buf, pos, b'0');
                pos = fmt_append(buf, pos, b'.');
                for _ in 0..-point {
                    pos = fmt_append(buf, pos, b'0');
                }
                return fmt_u64(buf, pos, digits);
            }
            if point as usize >= total {
                pos = fmt_digits(buf, pos, digits, total);
                for _ in total..point as usize {
                    pos = fmt_append(buf, pos, b'0');
                }
                return pos;
            }
            let point = point as usize;
            pos = fmt_digits(buf, pos, digits / pw10(total - point), point);
            pos = fmt_append(buf, pos, b'.');
            return fmt_digits(buf, pos, digits % pw10(total - point), total - point);
        }
        /* 指数形式 d.ddde±XX */
        pos = fmt_digits(buf, pos, digits / pw10(total - 1), 1);
        digits %= pw10(total - 1);
        if digits != 0 {
            pos = fmt_append(buf, pos, b'.');
            pos = fmt_digits(buf, pos, digits, total - 1);
        }
    }
    pos = fmt_append(buf, pos, b'e');
    pos = fmt_append(buf, pos, if exp10 < 0 { b'-' } else { b'+' });
    if exp10 < 0 {
        exp10 = -exp10;
    }
    if exp10 < 10 {
        pos = fmt_append(buf, pos, b'0');
    }
    fmt_u64(buf, pos, exp10 as u64)
}

/// 渲染 value 为 %.6g,NUL 结尾;返回 buf。
#[no_mangle]
pub unsafe extern "C" fn clib_fmt_double(
    buf: *mut c_char,
    cap: usize,
    value: f64,
) -> *mut c_char {
    if cap == 0 {
        return buf;
    }
    let bytes = core::slice::from_raw_parts_mut(buf as *mut u8, cap);
    let pos = fmt_number(bytes, 0, value);
    bytes[if pos < cap { pos } else { cap - 1 }] = 0;
    buf
}

fn fmt_str(buf: &mut [u8], pos: usize, s: &[u8]) -> usize {
    let mut pos = pos;
    for &c in s.iter() {
        if c == 0 {
            break;
        }
        pos = fmt_append(buf, pos, c);
    }
    pos
}

/// 渲染 "re±imi"(虚部符号自动选择)。
#[no_mangle]
pub unsafe extern "C" fn clib_fmt_complex(
    buf: *mut c_char,
    cap: usize,
    re: f64,
    im: f64,
) -> *mut c_char {
    if cap == 0 {
        return buf;
    }
    let bytes = core::slice::from_raw_parts_mut(buf as *mut u8, cap);
    let mut pos = fmt_number(bytes, 0, re);
    pos = fmt_append(bytes, pos, if im < 0.0 { b'-' } else { b'+' });
    pos = fmt_number(bytes, pos, c_fabs(im));
    pos = fmt_append(bytes, pos, b'i');
    bytes[if pos < cap { pos } else { cap - 1 }] = 0;
    buf
}

/// 渲染多项式的单个非零项。
fn fmt_poly_term(
    buf: &mut [u8],
    pos: usize,
    coeff: f64,
    power: usize,
    first: &mut bool,
) -> usize {
    let mut pos = pos;
    let mut coeff = coeff;
    if c_fabs(coeff) < 1e-12 {
        return pos;
    }
    if !*first {
        pos = fmt_append(buf, pos, if coeff < 0.0 { b'-' } else { b'+' });
        coeff = c_fabs(coeff);
    } else if coeff < 0.0 {
        pos = fmt_append(buf, pos, b'-');
        coeff = -coeff;
    }
    let mut num = [0u8; 40];
    unsafe {
        clib_fmt_double(num.as_mut_ptr() as *mut c_char, num.len(), coeff);
    }
    /* 非常数项的 "1" 系数省略。 */
    if !(num[0] == b'1' && num[1] == 0 && power >= 1) {
        pos = fmt_str(buf, pos, &num);
    }
    *first = false;
    if power == 1 {
        pos = fmt_append(buf, pos, b's');
    } else if power >= 2 {
        pos = fmt_append(buf, pos, b's');
        pos = fmt_append(buf, pos, b'^');
        pos = fmt_u64(buf, pos, power as u64);
    }
    pos
}

/// 渲染升幂多项式,如 "1+2s+s^2"(coeff[0] 为常数项;零多项式输出 "0")。
#[no_mangle]
pub unsafe extern "C" fn clib_fmt_poly_asc(
    buf: *mut c_char,
    cap: usize,
    coeff: *const f64,
    degree: c_int,
) -> *mut c_char {
    if cap == 0 || coeff.is_null() || degree < 0 {
        if cap == 0 {
            return buf;
        }
        let bytes = core::slice::from_raw_parts_mut(buf as *mut u8, cap);
        bytes[0] = b'0';
        bytes[1] = 0;
        return buf;
    }
    let coeff = core::slice::from_raw_parts(coeff, degree as usize + 1);
    let bytes = core::slice::from_raw_parts_mut(buf as *mut u8, cap);
    let mut first = true;
    let mut pos = 0usize;
    for (power, &c) in coeff.iter().enumerate() {
        pos = fmt_poly_term(bytes, pos, c, power, &mut first);
    }
    if first {
        pos = fmt_append(bytes, pos, b'0');
    }
    bytes[if pos < cap { pos } else { cap - 1 }] = 0;
    buf
}

/// 渲染降幂多项式,如 "s^2+2s+1"。
#[no_mangle]
pub unsafe extern "C" fn clib_fmt_poly_desc(
    buf: *mut c_char,
    cap: usize,
    coeff: *const f64,
    degree: c_int,
) -> *mut c_char {
    if cap == 0 || coeff.is_null() || degree < 0 {
        if cap == 0 {
            return buf;
        }
        let bytes = core::slice::from_raw_parts_mut(buf as *mut u8, cap);
        bytes[0] = b'0';
        bytes[1] = 0;
        return buf;
    }
    let degree = degree as usize;
    let coeff = core::slice::from_raw_parts(coeff, degree + 1);
    let bytes = core::slice::from_raw_parts_mut(buf as *mut u8, cap);
    let mut first = true;
    let mut pos = 0usize;
    for power in (0..=degree).rev() {
        pos = fmt_poly_term(bytes, pos, coeff[degree - power], power, &mut first);
    }
    if first {
        pos = fmt_append(bytes, pos, b'0');
    }
    bytes[if pos < cap { pos } else { cap - 1 }] = 0;
    buf
}
