//! FX-991 风格的数值格式化(calculator_engine.c 的 format_* 直译)。
#![allow(dead_code)]

use crate::cmath::*;
use crate::types::*;

use core::ffi::c_char;
use core::ptr;

/// C strlen(仅用于本模块写入过的 NUL 结尾缓冲区)。
pub unsafe fn c_strlen(text: *const c_char) -> usize {
    let mut length = 0usize;
    while *text.add(length) != 0 {
        length += 1;
    }
    length
}

/// `calculator_engine_format_real`:12 位有效数字,±5e-12 进位,科学计数
/// 阈值 exponent >= 12 或 <= -5。
pub fn format_real(mut value: f64, text: *mut c_char, capacity: usize) -> CalcStatus {
    let mut digits = [0u8; 13];
    let mut output = [0u8; 40];
    let mut length = 0usize;
    let mut digit_count = 12usize;
    if text.is_null() || capacity == 0 || !finite_number(value) {
        return CalcStatus::ErrorArgument;
    }
    if c_fabs(value) < 5.0e-15 {
        value = 0.0;
    }
    if value == 0.0 {
        if capacity < 2 {
            return CalcStatus::ErrorCapacity;
        }
        unsafe {
            *text = b'0' as c_char;
            *text.add(1) = 0;
        }
        return CalcStatus::Ok;
    }
    if value < 0.0 {
        output[length] = b'-';
        length += 1;
        value = -value;
    }
    let mut exponent = unsafe { c_floor(c_log10(value)) } as i32;
    let mut normalized = value / c_pow(10.0, exponent as f64);
    normalized += 5.0e-12;
    if normalized >= 10.0 {
        normalized /= 10.0;
        exponent += 1;
    }
    for index in 0..12usize {
        let digit = c_floor(normalized) as i32;
        digits[index] = b'0' + digit as u8;
        normalized = (normalized - digit as f64) * 10.0;
    }
    while digit_count > 1 && digits[digit_count - 1] == b'0' {
        digit_count -= 1;
    }
    let scientific = exponent >= 12 || exponent <= -5;
    if scientific {
        output[length] = digits[0];
        length += 1;
        if digit_count > 1 {
            output[length] = b'.';
            length += 1;
            for index in 1..digit_count {
                output[length] = digits[index];
                length += 1;
            }
        }
        output[length] = b'e';
        length += 1;
        if exponent < 0 {
            output[length] = b'-';
            length += 1;
            exponent = -exponent;
        } else {
            output[length] = b'+';
            length += 1;
        }
        if exponent >= 100 {
            output[length] = b'0' + (exponent / 100) as u8;
            length += 1;
        }
        if exponent >= 10 {
            output[length] = b'0' + ((exponent / 10) % 10) as u8;
            length += 1;
        }
        output[length] = b'0' + (exponent % 10) as u8;
        length += 1;
    } else if exponent >= 0 {
        let exponent = exponent as usize;
        for index in 0..=exponent {
            output[length] = if index < digit_count {
                digits[index]
            } else {
                b'0'
            };
            length += 1;
        }
        if digit_count > exponent + 1 {
            output[length] = b'.';
            length += 1;
            for index in exponent + 1..digit_count {
                output[length] = digits[index];
                length += 1;
            }
        }
    } else {
        output[length] = b'0';
        length += 1;
        output[length] = b'.';
        length += 1;
        for _ in 0..((-exponent - 1) as usize) {
            output[length] = b'0';
            length += 1;
        }
        for index in 0..digit_count {
            output[length] = digits[index];
            length += 1;
        }
    }
    if length + 1 > capacity {
        return CalcStatus::ErrorCapacity;
    }
    unsafe {
        ptr::copy_nonoverlapping(output.as_ptr(), text as *mut u8, length);
        *text.add(length) = 0;
    }
    CalcStatus::Ok
}

/// `calculator_engine_format_real_fixed`:`%.*f` 直通 snprintf。
pub fn format_real_fixed(
    value: f64,
    mut precision: u32,
    text: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    if text.is_null() || capacity == 0 || !finite_number(value) {
        return CalcStatus::ErrorArgument;
    }
    if precision > 12 {
        precision = 12;
    }
    let written = unsafe {
        c_snprintf(
            text,
            capacity,
            b"%.*f\0".as_ptr() as *const c_char,
            precision as i32,
            value,
        )
    };
    if written < 0 || written as usize >= capacity {
        return CalcStatus::ErrorCapacity;
    }
    CalcStatus::Ok
}

/// 扩展程序结果的统一格式(产品约定):整数值保持整数输出(如 `2`),
/// 非整数四舍五入固定 3 位小数(如 `2.667`)。
pub fn format_real_result(value: f64, text: *mut c_char, capacity: usize) -> CalcStatus {
    if text.is_null() || capacity == 0 || !finite_number(value) {
        return CalcStatus::ErrorArgument;
    }
    /* 判据作用在四舍五入后的值上:2.9999 打印 "3" 而不是 "3.000",
     * -1e-12 归零后打印 "0" 而不是 "-0"。 */
    let rounded = c_round(value * 1000.0) / 1000.0 + 0.0;
    let decimals = if rounded == c_trunc(rounded) { 0 } else { 3 };
    format_real_fixed(rounded, decimals, text, capacity)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn rendered(value: f64) -> String {
        let mut buffer = [0 as c_char; 64];
        let status = format_real_result(value, buffer.as_mut_ptr(), buffer.len());
        assert_eq!(status, CalcStatus::Ok);
        let bytes: Vec<u8> = buffer
            .iter()
            .take_while(|&&c| c != 0)
            .map(|&c| c as u8)
            .collect();
        String::from_utf8(bytes).expect("ascii")
    }

    #[test]
    fn integers_stay_integers() {
        assert_eq!(rendered(2.0), "2");
        assert_eq!(rendered(-17.0), "-17");
        assert_eq!(rendered(0.0), "0");
        assert_eq!(rendered(-0.0), "0");
        assert_eq!(rendered(-1e-12), "0");
        assert_eq!(rendered(2.000_000_000_4), "2");
        assert_eq!(rendered(2.999_999_999_6), "3");
    }

    #[test]
    fn non_integers_get_three_decimals() {
        assert_eq!(rendered(8.0 / 3.0), "2.667");
        assert_eq!(rendered(-4.25), "-4.250");
        assert_eq!(rendered(2.499_6), "2.500");
        assert_eq!(rendered(0.0005), "0.001");
    }
}

/// `calculator_engine_format_real_sci`:`%.*e` 后把指数规格化为 e±nn。
pub fn format_real_sci(
    value: f64,
    digits: u32,
    text: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    let mut body = [0u8; 48];
    let mut length;
    let mut precision = digits;
    if text.is_null() || capacity == 0 || !finite_number(value) {
        return CalcStatus::ErrorArgument;
    }
    if precision > 9 {
        precision = 9;
    }
    let written = unsafe {
        c_snprintf(
            body.as_mut_ptr() as *mut c_char,
            body.len(),
            b"%.*e\0".as_ptr() as *const c_char,
            precision as i32,
            value,
        )
    };
    if written < 0 || written as usize >= body.len() {
        return CalcStatus::ErrorCapacity;
    }
    let Some(exponent_pos) = body.iter().position(|&b| b == b'e') else {
        return CalcStatus::ErrorCapacity;
    };
    length = exponent_pos;
    body[length] = b'e';
    length += 1;
    {
        let mut sign = 1i32;
        let mut magnitude = 0i32;
        let mut p = exponent_pos + 1;
        if body[p] == b'+' {
            p += 1;
        } else if body[p] == b'-' {
            sign = -1;
            p += 1;
        }
        while p < body.len() && body[p] != 0 {
            magnitude = magnitude.wrapping_mul(10).wrapping_add((body[p] - b'0') as i32);
            p += 1;
        }
        body[length] = if sign < 0 { b'-' } else { b'+' };
        length += 1;
        if magnitude >= 100 {
            body[length] = b'0' + (magnitude / 100) as u8;
            length += 1;
        }
        if magnitude >= 10 {
            body[length] = b'0' + ((magnitude / 10) % 10) as u8;
            length += 1;
        }
        body[length] = b'0' + (magnitude % 10) as u8;
        length += 1;
    }
    if length + 1 > capacity {
        return CalcStatus::ErrorCapacity;
    }
    unsafe {
        ptr::copy_nonoverlapping(body.as_ptr(), text as *mut u8, length);
        *text.add(length) = 0;
    }
    CalcStatus::Ok
}

fn append_unsigned(
    text: *mut c_char,
    capacity: usize,
    length: &mut usize,
    mut value: u64,
) -> bool {
    let mut digits = [0u8; 24];
    let mut count = 0usize;
    if text.is_null() {
        return false;
    }
    loop {
        digits[count] = b'0' + (value % 10) as u8;
        count += 1;
        value /= 10;
        if value == 0 || count == digits.len() {
            break;
        }
    }
    if count == digits.len() || *length + count + 1 > capacity {
        return false;
    }
    unsafe {
        while count != 0 {
            count -= 1;
            *text.add(*length) = digits[count] as c_char;
            *length += 1;
        }
        *text.add(*length) = 0;
    }
    true
}

/// `calculator_engine_format_fraction`:分母 ≤ 10000 的连分数近似。
pub fn format_fraction(mut value: f64, text: *mut c_char, capacity: usize) -> CalcStatus {
    const MAX_DENOMINATOR: u64 = 10000;
    const TOLERANCE: f64 = 5.0e-10;

    if text.is_null() || capacity == 0 || !finite_number(value) {
        return CalcStatus::ErrorArgument;
    }
    if c_fabs(value) < 5.0e-15 {
        value = 0.0;
    }
    if value == 0.0 {
        if capacity < 2 {
            return CalcStatus::ErrorCapacity;
        }
        unsafe {
            *text = b'0' as c_char;
            *text.add(1) = 0;
        }
        return CalcStatus::Ok;
    }
    let negative = value < 0.0;
    let magnitude = if negative { -value } else { value };
    if magnitude > 9.0e15 {
        return CalcStatus::ErrorDomain;
    }
    let mut reciprocal = magnitude;
    let mut p0: u64 = 0;
    let mut p1: u64 = 1;
    let mut q0: u64 = 1;
    let mut q1: u64 = 0;
    for _ in 0..32u32 {
        let integral = c_floor(reciprocal);
        if integral > 18446744073709551615.0 {
            return CalcStatus::ErrorDomain;
        }
        let term = integral as u64;
        if p1 != 0 && term > (u64::MAX - p0) / p1 {
            return CalcStatus::ErrorDomain;
        }
        if q1 != 0 && term > (u64::MAX - q0) / q1 {
            return CalcStatus::ErrorDomain;
        }
        let p2 = term * p1 + p0;
        let q2 = term * q1 + q0;
        if q2 > MAX_DENOMINATOR {
            let k = if q1 == 0 { 0 } else { (MAX_DENOMINATOR - q0) / q1 };
            if k != 0 && k <= (u64::MAX - p0) / p1 {
                let candidate_p = k * p1 + p0;
                let candidate_q = k * q1 + q0;
                if candidate_q != 0
                    && c_fabs(magnitude - candidate_p as f64 / candidate_q as f64)
                        < c_fabs(magnitude - p1 as f64 / q1 as f64)
                {
                    p1 = candidate_p;
                    q1 = candidate_q;
                }
            }
            break;
        }
        p0 = p1;
        p1 = p2;
        q0 = q1;
        q1 = q2;
        reciprocal -= integral;
        if reciprocal < 1.0e-12 {
            break;
        }
        reciprocal = 1.0 / reciprocal;
    }
    let numerator = p1;
    let denominator = q1;
    if denominator == 0
        || c_fabs(magnitude - numerator as f64 / denominator as f64) > TOLERANCE
    {
        return CalcStatus::ErrorDomain;
    }
    let mut length = 0usize;
    if negative && length + 1 >= capacity {
        return CalcStatus::ErrorCapacity;
    }
    unsafe {
        if negative {
            *text.add(length) = b'-' as c_char;
            length += 1;
        }
    }
    if !append_unsigned(text, capacity, &mut length, numerator) {
        return CalcStatus::ErrorCapacity;
    }
    if denominator != 1 {
        if length + 2 > capacity {
            return CalcStatus::ErrorCapacity;
        }
        unsafe {
            *text.add(length) = b'/' as c_char;
            length += 1;
        }
        if !append_unsigned(text, capacity, &mut length, denominator) {
            return CalcStatus::ErrorCapacity;
        }
    }
    CalcStatus::Ok
}

/// `calculator_engine_format_complex`。
pub fn format_complex(
    value: CalcComplex,
    angle: CalcAngle,
    polar: bool,
    text: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    let mut first = [0u8; 40];
    let mut second = [0u8; 40];
    if text.is_null()
        || capacity == 0
        || !finite_number(value.real)
        || !finite_number(value.imag)
    {
        return CalcStatus::ErrorArgument;
    }
    let first_ptr = first.as_mut_ptr() as *mut c_char;
    let second_ptr = second.as_mut_ptr() as *mut c_char;
    if polar {
        let mut radius = 0.0;
        let mut theta = 0.0;
        crate::api::rect_to_polar(value, angle, &mut radius, &mut theta);
        let status = format_real(radius, first_ptr, first.len());
        if status != CalcStatus::Ok {
            return status;
        }
        let status = format_real(theta, second_ptr, second.len());
        if status != CalcStatus::Ok {
            return status;
        }
        unsafe {
            let first_length = c_strlen(first_ptr);
            let second_length = c_strlen(second_ptr);
            if first_length + second_length + 2 > capacity {
                return CalcStatus::ErrorCapacity;
            }
            ptr::copy_nonoverlapping(first.as_ptr(), text as *mut u8, first_length);
            *text.add(first_length) = b'<' as c_char;
            ptr::copy_nonoverlapping(
                second.as_ptr(),
                text.add(first_length + 1) as *mut u8,
                second_length + 1,
            );
        }
        return CalcStatus::Ok;
    }
    if c_fabs(value.imag) < CALC_ROOT_EPSILON {
        return format_real(value.real, text, capacity);
    }
    let status = format_real(value.real, first_ptr, first.len());
    if status != CalcStatus::Ok {
        return status;
    }
    let status = format_real(value.imag, second_ptr, second.len());
    if status != CalcStatus::Ok {
        return status;
    }
    unsafe {
        let mut first_length = c_strlen(first_ptr);
        let second_length = c_strlen(second_ptr);
        let sign_extra = if value.imag >= 0.0 { 3 } else { 2 };
        if first_length + second_length + sign_extra > capacity {
            return CalcStatus::ErrorCapacity;
        }
        ptr::copy_nonoverlapping(first.as_ptr(), text as *mut u8, first_length);
        if value.imag >= 0.0 {
            *text.add(first_length) = b'+' as c_char;
            first_length += 1;
        }
        ptr::copy_nonoverlapping(
            second.as_ptr(),
            text.add(first_length) as *mut u8,
            second_length,
        );
        first_length += second_length;
        *text.add(first_length) = b'i' as c_char;
        *text.add(first_length + 1) = 0;
    }
    CalcStatus::Ok
}

fn append_equation_text(
    text: *mut c_char,
    capacity: usize,
    length: &mut usize,
    addition: &[u8],
) -> CalcStatus {
    let addition_length = addition.len();
    if *length + addition_length + 1 > capacity {
        return CalcStatus::ErrorCapacity;
    }
    unsafe {
        ptr::copy_nonoverlapping(
            addition.as_ptr(),
            text.add(*length) as *mut u8,
            addition_length,
        );
    }
    *length += addition_length;
    unsafe {
        *text.add(*length) = 0;
    }
    CalcStatus::Ok
}

/// `format_equation_root`:实根固定 8 位小数,复根 a±bi。
pub fn format_equation_root(
    root: CalcComplex,
    angle: CalcAngle,
    text: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    let _ = angle;
    let mut real = [0u8; 48];
    let mut imaginary = [0u8; 48];
    if c_fabs(root.imag) < CALC_ROOT_EPSILON {
        let magnitude = c_fabs(root.real);
        let mut length = 0usize;
        let mut digits = 0usize;
        if magnitude >= 10000000000.0 {
            return format_real(root.real, text, capacity);
        }
        let mut integer = c_floor(magnitude) as u64;
        let mut fraction = c_floor((magnitude - integer as f64) * 100000000.0 + 0.5) as u32;
        if fraction == 100000000 {
            fraction = 0;
            integer += 1;
        }
        let mut reversed = [0u8; 24];
        if root.real < 0.0 {
            if length + 1 >= capacity {
                return CalcStatus::ErrorCapacity;
            }
            unsafe {
                *text.add(length) = b'-' as c_char;
            }
            length += 1;
        }
        loop {
            reversed[digits] = b'0' + (integer % 10) as u8;
            digits += 1;
            integer /= 10;
            if integer == 0 {
                break;
            }
        }
        if length + digits + 10 > capacity {
            return CalcStatus::ErrorCapacity;
        }
        unsafe {
            while digits != 0 {
                digits -= 1;
                *text.add(length) = reversed[digits] as c_char;
                length += 1;
            }
            *text.add(length) = b'.' as c_char;
            length += 1;
            let mut divisor = 10000000u32;
            while divisor != 0 {
                *text.add(length) = (b'0' + ((fraction / divisor) % 10) as u8) as c_char;
                length += 1;
                divisor /= 10;
            }
            *text.add(length) = 0;
        }
        return CalcStatus::Ok;
    }
    let real_ptr = real.as_mut_ptr() as *mut c_char;
    let imaginary_ptr = imaginary.as_mut_ptr() as *mut c_char;
    if format_real(root.real, real_ptr, real.len()) != CalcStatus::Ok
        || format_real(root.imag, imaginary_ptr, imaginary.len()) != CalcStatus::Ok
    {
        return CalcStatus::ErrorArgument;
    }
    unsafe {
        let mut real_length = c_strlen(real_ptr);
        let imaginary_length = c_strlen(imaginary_ptr);
        let sign_length = if root.imag >= 0.0 { 1 } else { 0 };
        if real_length + sign_length + imaginary_length + 2 > capacity {
            return CalcStatus::ErrorCapacity;
        }
        ptr::copy_nonoverlapping(real.as_ptr(), text as *mut u8, real_length);
        if sign_length != 0 {
            *text.add(real_length) = b'+' as c_char;
            real_length += 1;
        }
        ptr::copy_nonoverlapping(
            imaginary.as_ptr(),
            text.add(real_length) as *mut u8,
            imaginary_length,
        );
        real_length += imaginary_length;
        *text.add(real_length) = b'i' as c_char;
        *text.add(real_length + 1) = 0;
    }
    CalcStatus::Ok
}

/// `calculator_engine_format_equation_solution`。
pub fn format_equation_solution(
    solution: &CalcEquationSolution,
    angle: CalcAngle,
    text: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    let mut length = 0usize;
    if text.is_null() || capacity == 0 {
        return CalcStatus::ErrorArgument;
    }
    unsafe {
        *text = 0;
    }
    if solution.solution_type == CalcEquationSolutionType::AllReal {
        return append_equation_text(text, capacity, &mut length, "所有实数".as_bytes());
    }
    if solution.solution_type == CalcEquationSolutionType::NoSolution {
        return append_equation_text(text, capacity, &mut length, "无解".as_bytes());
    }
    /* root_count comes from C memory; never trust it past the array. */
    let root_count = solution.root_count.min(4) as usize;
    for index in 0..root_count {
        let mut number = [0u8; 48];
        let label = [b'x', b'1' + index as u8, b'='];
        if index != 0 {
            let status = append_equation_text(text, capacity, &mut length, b"\n");
            if status != CalcStatus::Ok {
                return status;
            }
        }
        let status = append_equation_text(text, capacity, &mut length, &label);
        if status != CalcStatus::Ok {
            return status;
        }
        let status = format_equation_root(
            solution.roots[index],
            angle,
            number.as_mut_ptr() as *mut c_char,
            number.len(),
        );
        if status != CalcStatus::Ok {
            return status;
        }
        let number_length = unsafe { c_strlen(number.as_ptr() as *const c_char) };
        let status = append_equation_text(
            text,
            capacity,
            &mut length,
            unsafe { core::slice::from_raw_parts(number.as_ptr(), number_length) },
        );
        if status != CalcStatus::Ok {
            return status;
        }
    }
    CalcStatus::Ok
}
