//! CW scientific constants (CODATA 2018, SI) and forty unit conversions.
//! IDs are one based and match driver/calculator_catalog.h.
use crate::cmath::*;
use crate::types::CalcStatus;

pub const CONSTANTS: [f64; 47] = [
    6.62607015e-34,
    1.0545718176461565e-34,
    299792458.0,
    8.8541878128e-12,
    1.25663706212e-6,
    376.730313668,
    6.67430e-11,
    1.616255e-35,
    5.391247e-44,
    5.0507837461e-27,
    9.2740100783e-24,
    1.602176634e-19,
    2.0678338484619295e-15,
    7.74809172986365e-5,
    483597.8484169836e9,
    25812.807459304513,
    1.67262192369e-27,
    1.67492749804e-27,
    9.1093837015e-31,
    1.883531627e-28,
    5.29177210903e-11,
    7.2973525693e-3,
    2.8179403262e-15,
    2.42631023867e-12,
    2.6752218744e8,
    1.32140985539e-15,
    1.31959090581e-15,
    10973731.568160,
    1.41060679736e-26,
    -9.2847647043e-24,
    -9.6623651e-27,
    -4.49044830e-26,
    3.16754e-27,
    1.66053906660e-27,
    96485.33212331002,
    6.02214076e23,
    1.380649e-23,
    0.022710954641485575,
    8.31446261815324,
    3.7417718521927573e-16,
    0.014387768775039337,
    5.6703744191844294e-8,
    9.80665,
    101325.0,
    25812.807,
    483597.9e9,
    273.15,
];

const CONSTANT_DECIMAL_TEXT: [&[u8]; 47] = [
    b"6.62607015e-34",
    b"1.0545718176461565e-34",
    b"299792458",
    b"8.8541878128e-12",
    b"1.25663706212e-6",
    b"376.730313668",
    b"6.67430e-11",
    b"1.616255e-35",
    b"5.391247e-44",
    b"5.0507837461e-27",
    b"9.2740100783e-24",
    b"1.602176634e-19",
    b"2.0678338484619295e-15",
    b"7.74809172986365e-5",
    b"483597.8484169836e9",
    b"25812.807459304513",
    b"1.67262192369e-27",
    b"1.67492749804e-27",
    b"9.1093837015e-31",
    b"1.883531627e-28",
    b"5.29177210903e-11",
    b"7.2973525693e-3",
    b"2.8179403262e-15",
    b"2.42631023867e-12",
    b"2.6752218744e8",
    b"1.32140985539e-15",
    b"1.31959090581e-15",
    b"10973731.568160",
    b"1.41060679736e-26",
    b"-9.2847647043e-24",
    b"-9.6623651e-27",
    b"-4.49044830e-26",
    b"3.16754e-27",
    b"1.66053906660e-27",
    b"96485.33212331002",
    b"6.02214076e23",
    b"1.380649e-23",
    b"0.022710954641485575",
    b"8.31446261815324",
    b"3.7417718521927573e-16",
    b"0.014387768775039337",
    b"5.6703744191844294e-8",
    b"9.80665",
    b"101325",
    b"25812.807",
    b"483597.9e9",
    b"273.15",
];

const CONVERSION_FACTORS: [f64; 19] = [
    2.54,
    0.3048,
    0.9144,
    1.609344,
    1852.0,
    3.0856775814913673e13,
    4046.8564224,
    3.785411784,
    4.54609,
    28.349523125,
    0.45359237,
    1.0 / 3.6,
    101325.0,
    133.322387415,
    98066.5,
    6.894757293168361,
    9.80665,
    1.0 / 4.18580,
    0.7456998715822702,
];

const CONVERSION_FACTOR_DECIMALS: [&[u8]; 19] = [
    b"2.54",
    b"0.3048",
    b"0.9144",
    b"1.609344",
    b"1852",
    b"3.0856775814913673e13",
    b"4046.8564224",
    b"3.785411784",
    b"4.54609",
    b"28.349523125",
    b"0.45359237",
    b"0.27777777777777777777777777777778",
    b"101325",
    b"133.322387415",
    b"98066.5",
    b"6.894757293168361",
    b"9.80665",
    b"0.2389029576186153184576425056142195040375",
    b"0.7456998715822702",
];

fn index(value: f64, count: usize) -> Result<usize, CalcStatus> {
    if !finite_number(value) || value < 1.0 || value > count as f64 || c_floor(value) != value {
        Err(CalcStatus::ErrorArgument)
    } else {
        Ok(value as usize - 1)
    }
}

pub fn constant(id: f64) -> Result<f64, CalcStatus> {
    Ok(CONSTANTS[index(id, CONSTANTS.len())?])
}

pub fn constant_decimal(id: crate::decimal::Decimal) -> Result<crate::decimal::Decimal, CalcStatus> {
    let id = id.integer_value().ok_or(CalcStatus::ErrorArgument)?;
    let index = index(id as f64, CONSTANT_DECIMAL_TEXT.len())?;
    crate::decimal::Decimal::parse(CONSTANT_DECIMAL_TEXT[index])
        .ok_or(CalcStatus::ErrorOverflow)
}

pub fn divide_remainder(a: f64, b: f64) -> Result<(f64, f64, bool), CalcStatus> {
    if !finite_number(a) || !finite_number(b) {
        return Err(CalcStatus::ErrorArgument);
    }
    if b == 0.0 {
        return Err(CalcStatus::ErrorDivideByZero);
    }
    let q = c_trunc(a / b);
    let r = a - q * b;
    if c_fabs(a) >= 1e10 || c_fabs(b) >= 1e10 || q < 0.0 || r < 0.0 {
        let value = a / b;
        return if finite_number(value) {
            Ok((value, 0.0, false))
        } else {
            Err(CalcStatus::ErrorOverflow)
        };
    }
    Ok((q, r, true))
}

pub fn convert(value: f64, id: f64) -> Result<f64, CalcStatus> {
    let command = index(id, 40)?;
    let result = if command == 38 {
        (value - 32.0) / 1.8
    } else if command == 39 {
        value * 1.8 + 32.0
    } else if command % 2 == 0 {
        value * CONVERSION_FACTORS[command / 2]
    } else {
        value / CONVERSION_FACTORS[command / 2]
    };
    if finite_number(result) {
        Ok(result)
    } else {
        Err(CalcStatus::ErrorOverflow)
    }
}

pub fn convert_decimal(
    value: crate::decimal::Decimal,
    id: crate::decimal::Decimal,
) -> Result<crate::decimal::Decimal, CalcStatus> {
    use crate::decimal::{Decimal, DECIMAL_CW_DIGITS};

    let command = id.integer_value().ok_or(CalcStatus::ErrorArgument)?;
    if !(1..=40).contains(&command) {
        return Err(CalcStatus::ErrorArgument);
    }
    let command = command as usize - 1;
    let result = if command == 38 {
        value.subtract(Decimal::from_i64(32))
            .and_then(|converted| converted.multiply(Decimal::from_i64(10)))
            .and_then(|converted| converted.divide(Decimal::from_i64(18)))
    } else if command == 39 {
        value.multiply(Decimal::from_i64(18))
            .and_then(|converted| converted.divide(Decimal::from_i64(10)))
            .and_then(|converted| converted.add(Decimal::from_i64(32)))
    } else if command == 22 {
        value.multiply(Decimal::from_i64(5))
            .and_then(|converted| converted.divide(Decimal::from_i64(18)))
    } else if command == 23 {
        value.multiply(Decimal::from_i64(18))
            .and_then(|converted| converted.divide(Decimal::from_i64(5)))
    } else if command == 34 {
        value.multiply(Decimal::from_i64(100_000))
            .and_then(|converted| converted.divide(Decimal::from_i64(418_580)))
    } else if command == 35 {
        value.multiply(Decimal::from_i64(418_580))
            .and_then(|converted| converted.divide(Decimal::from_i64(100_000)))
    } else {
        let factor = Decimal::parse(CONVERSION_FACTOR_DECIMALS[command / 2])
            .ok_or(CalcStatus::ErrorOverflow)?;
        if command % 2 == 0 {
            value.multiply(factor)
        } else {
            value.divide(factor)
        }
    }.ok_or(CalcStatus::ErrorOverflow)?;
    let mut result = result;
    result.round_precision(DECIMAL_CW_DIGITS).ok_or(CalcStatus::ErrorOverflow)?;
    Ok(result)
}

fn last_function_call(source: &[u8]) -> Option<usize> {
    (0..source.len().saturating_sub(1)).rev().find(|&i| {
        matches!(source[i], b'f' | b'g') && source[i + 1] == b'('
            && (i == 0 || !source[i - 1].is_ascii_alphabetic())
    })
}

pub unsafe fn expand_functions(
    expression: *const core::ffi::c_char,
    f: *const core::ffi::c_char,
    g: *const core::ffi::c_char,
    destination: *mut core::ffi::c_char,
    capacity: usize,
) -> CalcStatus {
    if expression.is_null() || destination.is_null() || capacity == 0 {
        return CalcStatus::ErrorArgument;
    }
    let length = crate::format::c_strlen(expression);
    if length >= 192 {
        return CalcStatus::ErrorCapacity;
    }
    let source = core::slice::from_raw_parts(expression.cast::<u8>(), length);
    let first_call = last_function_call(source);
    if first_call.is_none() {
        return copy_unchanged(expression, destination, length, capacity);
    }
    expand_function_calls(expression, length, first_call, f, g, destination, capacity)
}

unsafe fn copy_unchanged(
    source: *const core::ffi::c_char,
    destination: *mut core::ffi::c_char,
    length: usize,
    capacity: usize,
) -> CalcStatus {
    if length + 1 > capacity {
        return CalcStatus::ErrorCapacity;
    }
    if !core::ptr::eq(source, destination) {
        core::ptr::copy(source, destination, length + 1);
    }
    CalcStatus::Ok
}

#[inline(never)]
unsafe fn expand_function_calls(
    source: *const core::ffi::c_char,
    mut length: usize,
    mut call: Option<usize>,
    f: *const core::ffi::c_char,
    g: *const core::ffi::c_char,
    destination: *mut core::ffi::c_char,
    capacity: usize,
) -> CalcStatus {
    let mut current = [0u8; 192];
    let mut next = [0u8; 192];
    core::ptr::copy_nonoverlapping(source.cast::<u8>(), current.as_mut_ptr(), length);
    for attempt in 0..16 {
        let Some(start) = call else {
            if length + 1 > capacity {
                return CalcStatus::ErrorCapacity;
            }
            core::ptr::copy_nonoverlapping(current.as_ptr(), destination as *mut u8, length);
            *destination.add(length) = 0;
            return CalcStatus::Ok;
        };
        let definition = if current[start] == b'f' { f } else { g };
        if definition.is_null() || *definition == 0 {
            return CalcStatus::ErrorArgument;
        }
        let definition_length = crate::format::c_strlen(definition);
        let body = core::slice::from_raw_parts(definition as *const u8, definition_length);
        let mut depth = 1;
        let mut end = start + 2;
        while end < length && depth > 0 {
            if current[end] == b'(' {
                depth += 1;
            }
            if current[end] == b')' {
                depth -= 1;
            }
            if depth > 0 {
                end += 1;
            }
        }
        if depth != 0 || end == start + 2 {
            return CalcStatus::ErrorSyntax;
        }
        let mut used = 0usize;
        let mut push = |bytes: &[u8]| -> bool {
            if used + bytes.len() >= next.len() {
                return false;
            }
            next[used..used + bytes.len()].copy_from_slice(bytes);
            used += bytes.len();
            true
        };
        if !push(&current[..start]) || !push(b"(") {
            return CalcStatus::ErrorCapacity;
        }
        for i in 0..body.len() {
            if (body[i] == b'x' || body[i] == b'X')
                && (i == 0 || !body[i - 1].is_ascii_alphabetic())
                && (i + 1 == body.len() || !body[i + 1].is_ascii_alphanumeric())
            {
                if !push(b"(") || !push(&current[start + 2..end]) || !push(b")") {
                    return CalcStatus::ErrorCapacity;
                }
            } else if !push(&body[i..i + 1]) {
                return CalcStatus::ErrorCapacity;
            }
        }
        if !push(b")") || !push(&current[end + 1..length]) {
            return CalcStatus::ErrorCapacity;
        }
        length = used;
        current[..length].copy_from_slice(&next[..length]);
        if attempt != 15 {
            call = last_function_call(&current[..length]);
        }
    }
    CalcStatus::ErrorArgument // recursive definitions or expansion limit
}

pub unsafe fn apply_rounding(
    expression: *const core::ffi::c_char,
    mode: u8,
    destination: *mut core::ffi::c_char,
    capacity: usize,
) -> CalcStatus {
    if expression.is_null() || destination.is_null() || capacity == 0 {
        return CalcStatus::ErrorArgument;
    }
    let length = crate::format::c_strlen(expression);
    if length >= 192 {
        return CalcStatus::ErrorCapacity;
    }
    let source = core::slice::from_raw_parts(expression.cast::<u8>(), length);
    if !(1..=20).contains(&mode) || !source.windows(4).any(|token| token == b"Rnd(") {
        return copy_unchanged(expression, destination, length, capacity);
    }
    insert_rounding_mode(expression, length, mode, destination, capacity)
}

#[inline(never)]
unsafe fn insert_rounding_mode(
    source: *const core::ffi::c_char,
    mut length: usize,
    mode: u8,
    destination: *mut core::ffi::c_char,
    capacity: usize,
) -> CalcStatus {
    let mut buffer = [0u8; 192];
    core::ptr::copy_nonoverlapping(source.cast::<u8>(), buffer.as_mut_ptr(), length);
    let mut argument = [0u8; 4];
    let mut count = 0usize;
    argument[count] = b',';
    count += 1;
    if mode >= 10 && mode <= 18 {
        argument[count] = b'-';
        argument[count + 1] = b'0' + mode - 9;
        count += 2;
    } else if mode == 20 {
        argument[count] = b'-';
        argument[count + 1] = b'1';
        argument[count + 2] = b'0';
        count += 3;
    } else {
        argument[count] = b'0' + if mode == 19 { 0 } else { mode.min(9) };
        count += 1;
    }
    if (1..=20).contains(&mode) {
        for start in (0..length.saturating_sub(3)).rev() {
            if &buffer[start..start + 4] != b"Rnd(" {
                continue;
            }
            let mut depth = 1;
            let mut end = start + 4;
            let mut comma = false;
            while end < length && depth > 0 {
                if buffer[end] == b'(' {
                    depth += 1;
                }
                if buffer[end] == b')' {
                    depth -= 1;
                }
                if buffer[end] == b',' && depth == 1 {
                    comma = true;
                }
                if depth > 0 {
                    end += 1;
                }
            }
            if depth != 0 {
                return CalcStatus::ErrorSyntax;
            }
            if comma {
                continue;
            }
            if length + count >= buffer.len() {
                return CalcStatus::ErrorCapacity;
            }
            buffer.copy_within(end..length, end + count);
            buffer[end..end + count].copy_from_slice(&argument[..count]);
            length += count;
        }
    }
    if length + 1 > capacity {
        return CalcStatus::ErrorCapacity;
    }
    core::ptr::copy_nonoverlapping(buffer.as_ptr(), destination as *mut u8, length);
    *destination.add(length) = 0;
    CalcStatus::Ok
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::decimal::Decimal;

    #[test]
    fn every_constant_and_conversion_id_is_validated() {
        for id in 1..=47 {
            let decimal = constant_decimal(Decimal::from_i64(id)).unwrap();
            assert!(decimal.is_valid() && !decimal.is_zero(), "constant {id}");
            assert_eq!(decimal.to_f64(), constant(id as f64).unwrap(),
                "constant source mismatch {id}");
        }
        for invalid in [0, 48] {
            assert_eq!(constant_decimal(Decimal::from_i64(invalid)),
                Err(CalcStatus::ErrorArgument));
        }
        for id in 1..=40 {
            let value = Decimal::parse(b"123.4567890123456789").unwrap();
            let converted = convert_decimal(value, Decimal::from_i64(id)).unwrap();
            let restored = convert_decimal(converted,
                Decimal::from_i64(if id % 2 == 0 { id - 1 } else { id + 1 })).unwrap();
            assert!((restored.to_f64() - value.to_f64()).abs() < 1.0e-12,
                "conversion {id}: {} -> {}", value.to_f64(), restored.to_f64());
        }
        for invalid in [0, 41] {
            assert_eq!(convert_decimal(Decimal::from_i64(1),
                    Decimal::from_i64(invalid)), Err(CalcStatus::ErrorArgument));
        }
    }
}
