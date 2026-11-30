//! Fixed-capacity decimal arithmetic used by the CW compatibility path.
//!
//! A value is a signed, normalized base-10 significand with 36 stored digits
//! and an explicit power of ten. Operations round to 32 working digits and
//! reject values outside the calculator's decimal exponent range.

use crate::types::{CalcAngle, CalcDecimalCompact, CalcStatus, CalculatorEngine};

pub const DECIMAL_WORK_DIGITS: usize = 32;
pub const DECIMAL_DIGITS: usize = 36;
pub const DECIMAL_MAX_EXPONENT: i16 = 99;
pub const DECIMAL_MIN_EXPONENT: i16 = -99;
pub const DECIMAL_ANS_VALID: u16 = 1 << 0;
pub const DECIMAL_VARIABLE_VALID_BASE: u16 = 1 << 1;
pub const DECIMAL_EXTRA_VALID_BASE: u16 = 1 << 7;
pub const DECIMAL_CW_DIGITS: usize = 23;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum SimpleEvaluation {
    Unsupported,
    Value(Decimal),
    Error(CalcStatus),
}

pub fn sync_engine_answer(engine: &mut CalculatorEngine, value: f64) {
    engine.ans = value;
    if let Some(decimal) = Decimal::from_f64(value) {
        engine.decimal_ans = decimal;
        engine.decimal_valid_mask |= DECIMAL_ANS_VALID;
    } else {
        engine.decimal_valid_mask &= !DECIMAL_ANS_VALID;
    }
}

pub fn sync_engine_answer_decimal(engine: &mut CalculatorEngine, value: Decimal) {
    engine.ans = value.to_f64();
    engine.decimal_ans = value;
    engine.decimal_valid_mask |= DECIMAL_ANS_VALID;
}

pub fn sync_engine_variable(engine: &mut CalculatorEngine, name: u8, value: f64) -> bool {
    let (destination, mask) = match name {
        b'A'..=b'F' => {
            let index = (name - b'A') as usize;
            (&mut engine.decimal_variable[index], DECIMAL_VARIABLE_VALID_BASE << index)
        }
        b'X' | b'x' => (
            &mut engine.decimal_extra_variable[0],
            DECIMAL_EXTRA_VALID_BASE,
        ),
        b'Y' | b'y' => (
            &mut engine.decimal_extra_variable[1],
            DECIMAL_EXTRA_VALID_BASE << 1,
        ),
        b'M' | b'Z' | b'z' => (
            &mut engine.decimal_extra_variable[2],
            DECIMAL_EXTRA_VALID_BASE << 2,
        ),
        _ => return false,
    };
    if let Some(decimal) = Decimal::from_f64(value) {
        *destination = decimal;
        engine.decimal_valid_mask |= mask;
    } else {
        engine.decimal_valid_mask &= !mask;
    }
    true
}

pub fn sync_engine_variable_decimal(
    engine: &mut CalculatorEngine, name: u8, value: Decimal,
) -> bool {
    let (binary, destination, mask) = match name {
        b'A'..=b'F' => {
            let index = (name - b'A') as usize;
            (&mut engine.variable[index], &mut engine.decimal_variable[index],
             DECIMAL_VARIABLE_VALID_BASE << index)
        }
        b'X' | b'x' => (&mut engine.extra_variable[0], &mut engine.decimal_extra_variable[0],
                        DECIMAL_EXTRA_VALID_BASE),
        b'Y' | b'y' => (&mut engine.extra_variable[1], &mut engine.decimal_extra_variable[1],
                        DECIMAL_EXTRA_VALID_BASE << 1),
        b'M' | b'Z' | b'z' => (&mut engine.extra_variable[2],
                               &mut engine.decimal_extra_variable[2],
                               DECIMAL_EXTRA_VALID_BASE << 2),
        _ => return false,
    };
    *binary = value.to_f64();
    *destination = value;
    engine.decimal_valid_mask |= mask;
    true
}

#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Decimal {
    /// 0 = zero, 1 = positive, 2 = negative.
    pub sign: u8,
    pub reserved: u8,
    /// Power of ten of the first significand digit.
    pub exponent: i16,
    /// Big-endian decimal digits, normalized so the first digit is nonzero.
    pub digits: [u8; DECIMAL_DIGITS],
}

impl Decimal {
    pub const ZERO: Self = Self {
        sign: 0,
        reserved: 0,
        exponent: 0,
        digits: [0; DECIMAL_DIGITS],
    };

    pub fn from_i64(value: i64) -> Self {
        if value == 0 {
            return Self::ZERO;
        }
        let mut magnitude = value.unsigned_abs();
        let mut reverse = [0u8; 20];
        let mut length = 0usize;
        while magnitude != 0 {
            reverse[length] = (magnitude % 10) as u8;
            magnitude /= 10;
            length += 1;
        }
        let mut result = Self::ZERO;
        result.sign = if value < 0 { 2 } else { 1 };
        result.exponent = length as i16 - 1;
        for index in 0..length {
            result.digits[index] = reverse[length - 1 - index];
        }
        result
    }

    pub fn from_f64(value: f64) -> Option<Self> {
        if !crate::cmath::finite_number(value) {
            return None;
        }
        let mut buffer = [0 as core::ffi::c_char; 48];
        if crate::format::format_real_roundtrip(
            value,
            buffer.as_mut_ptr(),
            buffer.len(),
        ) != crate::types::CalcStatus::Ok {
            return None;
        }
        let bytes = unsafe { crate::format::c_strlen(buffer.as_ptr()) };
        Self::parse(unsafe {
            core::slice::from_raw_parts(buffer.as_ptr() as *const u8, bytes)
        })
    }

    pub fn parse(text: &[u8]) -> Option<Self> {
        if text.is_empty() {
            return None;
        }
        let mut position = 0usize;
        let mut sign = 1u8;
        if text[position] == b'+' || text[position] == b'-' {
            if text[position] == b'-' {
                sign = 2;
            }
            position += 1;
            if position == text.len() {
                return None;
            }
        }

        let mut digits = [0u8; 192];
        let mut count = 0usize;
        let mut fractional = 0i32;
        let mut after_point = false;
        let mut saw_digit = false;
        while position < text.len() {
            match text[position] {
                b'0'..=b'9' => {
                    saw_digit = true;
                    if count == digits.len() {
                        return None;
                    }
                    digits[count] = text[position] - b'0';
                    count += 1;
                    if after_point {
                        fractional = fractional.saturating_add(1);
                    }
                    position += 1;
                }
                b'.' if !after_point => {
                    after_point = true;
                    position += 1;
                }
                _ => break,
            }
        }
        if !saw_digit {
            return None;
        }

        let mut explicit_exponent = 0i32;
        if position < text.len() && (text[position] == b'e' || text[position] == b'E') {
            position += 1;
            let mut exponent_sign = 1i32;
            if position < text.len() && (text[position] == b'+' || text[position] == b'-') {
                if text[position] == b'-' {
                    exponent_sign = -1;
                }
                position += 1;
            }
            let first = position;
            while position < text.len() && text[position].is_ascii_digit() {
                explicit_exponent = explicit_exponent
                    .saturating_mul(10)
                    .saturating_add((text[position] - b'0') as i32);
                position += 1;
            }
            if position == first {
                return None;
            }
            explicit_exponent = explicit_exponent.saturating_mul(exponent_sign);
        }
        if position != text.len() {
            return None;
        }

        let first_nonzero = digits[..count].iter().position(|digit| *digit != 0);
        let Some(first_nonzero) = first_nonzero else {
            return Some(Self::ZERO);
        };
        let exponent = (count as i32 - first_nonzero as i32 - fractional - 1)
            .saturating_add(explicit_exponent);
        if exponent < DECIMAL_MIN_EXPONENT as i32 ||
           exponent > DECIMAL_MAX_EXPONENT as i32 {
            return None;
        }
        let mut result = Self::ZERO;
        result.sign = sign;
        result.exponent = exponent as i16;
        for index in 0..DECIMAL_DIGITS {
            let source = first_nonzero + index;
            if source < count {
                result.digits[index] = digits[source];
            }
        }
        result.round_working_precision()?;
        Some(result)
    }

    pub fn is_zero(self) -> bool {
        self.sign == 0
    }

    pub fn is_valid(self) -> bool {
        if self.reserved != 0 {
            return false;
        }
        if self.sign == 0 {
            return self.exponent == 0 && self.digits.iter().all(|digit| *digit == 0);
        }
        (self.sign == 1 || self.sign == 2)
            && (DECIMAL_MIN_EXPONENT..=DECIMAL_MAX_EXPONENT).contains(&self.exponent)
            && (1..=9).contains(&self.digits[0])
            && self.digits.iter().all(|digit| *digit <= 9)
    }

    pub fn to_compact(self) -> Option<CalcDecimalCompact> {
        if !self.is_valid() { return None; }
        let mut compact = CalcDecimalCompact::ZERO;
        compact.sign = self.sign;
        compact.exponent = i8::try_from(self.exponent).ok()?;
        for index in 0..18 {
            compact.digits_bcd[index] = (self.digits[index * 2] << 4) |
                                        self.digits[index * 2 + 1];
        }
        Some(compact)
    }

    pub fn from_compact(compact: CalcDecimalCompact) -> Option<Self> {
        if compact.sign == 0 {
            return (compact.exponent == 0 &&
                compact.digits_bcd.iter().all(|byte| *byte == 0))
                .then_some(Self::ZERO);
        }
        if compact.sign != 1 && compact.sign != 2 { return None; }
        let mut value = Self::ZERO;
        value.sign = compact.sign;
        value.exponent = compact.exponent as i16;
        for (index, byte) in compact.digits_bcd.iter().copied().enumerate() {
            let high = byte >> 4;
            let low = byte & 0x0f;
            if high > 9 || low > 9 { return None; }
            value.digits[index * 2] = high;
            value.digits[index * 2 + 1] = low;
        }
        value.is_valid().then_some(value)
    }

    pub fn is_within_cw_range(self) -> bool {
        if self.is_zero() {
            return true;
        }
        const MIN_DIGITS: [u8; DECIMAL_DIGITS] = {
            let mut digits = [0; DECIMAL_DIGITS];
            digits[0] = 1;
            digits
        };
        const MAX_DIGITS: [u8; DECIMAL_DIGITS] = {
            let mut digits = [0; DECIMAL_DIGITS];
            let mut i = 0;
            // 9.999999999e99 has ten significant nines.
            while i < 10 {
                digits[i] = 9;
                i += 1;
            }
            digits
        };
        match self.exponent {
            -99 => self.digits >= MIN_DIGITS,
            -98..=98 => true,
            99 => self.digits <= MAX_DIGITS,
            _ => false,
        }
    }

    pub fn negate(mut self) -> Self {
        if self.sign == 1 {
            self.sign = 2;
        } else if self.sign == 2 {
            self.sign = 1;
        }
        self
    }

    pub fn add(self, other: Self) -> Option<Self> {
        if self.is_zero() {
            return Some(other);
        }
        if other.is_zero() {
            return Some(self);
        }
        let exponent = self.exponent.max(other.exponent);
        let left_offset = (exponent - self.exponent) as usize;
        let right_offset = (exponent - other.exponent) as usize;
        if left_offset >= DECIMAL_DIGITS {
            return Some(other);
        }
        if right_offset >= DECIMAL_DIGITS {
            return Some(self);
        }
        let mut left = [0u8; DECIMAL_DIGITS];
        let mut right = [0u8; DECIMAL_DIGITS];
        for index in 0..DECIMAL_DIGITS - left_offset {
            left[index + left_offset] = self.digits[index];
        }
        for index in 0..DECIMAL_DIGITS - right_offset {
            right[index + right_offset] = other.digits[index];
        }

        let mut result = Self::ZERO;
        result.exponent = exponent;
        if self.sign == other.sign {
            result.sign = self.sign;
            let mut carry = 0u8;
            for index in (0..DECIMAL_DIGITS).rev() {
                let sum = left[index] + right[index] + carry;
                result.digits[index] = sum % 10;
                carry = sum / 10;
            }
            if carry != 0 {
                result.digits.copy_within(0..DECIMAL_DIGITS - 1, 1);
                result.digits[0] = carry;
                result.exponent += 1;
            }
        } else {
            let ordering = compare_digits(&left, &right);
            if ordering == core::cmp::Ordering::Equal {
                return Some(Self::ZERO);
            }
            let (larger, smaller, sign) = if ordering == core::cmp::Ordering::Greater {
                (&left, &right, self.sign)
            } else {
                (&right, &left, other.sign)
            };
            result.sign = sign;
            let mut borrow = 0i16;
            for index in (0..DECIMAL_DIGITS).rev() {
                let difference = larger[index] as i16 - smaller[index] as i16 - borrow;
                if difference < 0 {
                    result.digits[index] = (difference + 10) as u8;
                    borrow = 1;
                } else {
                    result.digits[index] = difference as u8;
                    borrow = 0;
                }
            }
        }
        result.normalize()?;
        result.round_working_precision()?;
        Some(result)
    }

    pub fn subtract(self, other: Self) -> Option<Self> {
        self.add(other.negate())
    }

    fn significant_digits(&self) -> usize {
        self.digits.iter().rposition(|&digit| digit != 0).map_or(0, |i| i + 1)
    }

    pub fn multiply(self, other: Self) -> Option<Self> {
        if self.is_zero() || other.is_zero() {
            return Some(Self::ZERO);
        }
        let mut product = [0u8; DECIMAL_DIGITS * 2];
        let left_len = self.significant_digits();
        let right_len = other.significant_digits();
        // Keep the same column indices and rounding, skipping zero-only
        // products to the right of each operand's final significant digit.
        for left_index in (0..left_len).rev() {
            let mut carry = 0u16;
            for right_index in (0..right_len).rev() {
                let index = left_index + right_index + 1;
                let value = product[index] as u16 +
                    self.digits[left_index] as u16 * other.digits[right_index] as u16 +
                    carry;
                product[index] = (value % 10) as u8;
                carry = value / 10;
            }
            let mut index = left_index;
            while carry != 0 {
                let value = product[index] as u16 + carry;
                product[index] = (value % 10) as u8;
                carry = value / 10;
                if index == 0 {
                    break;
                }
                index -= 1;
            }
        }
        let first = product.iter().position(|digit| *digit != 0)?;
        let exponent = self.exponent as i32 + other.exponent as i32 + 1 - first as i32;
        if !(DECIMAL_MIN_EXPONENT as i32..=DECIMAL_MAX_EXPONENT as i32).contains(&exponent) {
            return None;
        }
        let mut result = Self::ZERO;
        result.sign = if self.sign == other.sign { 1 } else { 2 };
        result.exponent = exponent as i16;
        result.digits.copy_from_slice(&product[first..first + DECIMAL_DIGITS]);
        result.round_working_precision()?;
        Some(result)
    }

    pub fn divide(self, other: Self) -> Option<Self> {
        if other.is_zero() {
            return None;
        }
        if self.is_zero() {
            return Some(Self::ZERO);
        }
        let divisor_len = other.significant_digits();
        if (1..=8).contains(&divisor_len) {
            return self.divide_short(other, divisor_len);
        }
        let mut remainder = [0u8; DECIMAL_DIGITS + 1];
        let mut divisor = [0u8; DECIMAL_DIGITS + 1];
        remainder[1..].copy_from_slice(&self.digits);
        divisor[1..].copy_from_slice(&other.digits);
        let mut exponent = self.exponent as i32 - other.exponent as i32;
        if compare_extended_digits(&remainder, &divisor) == core::cmp::Ordering::Less {
            shift_decimal_left(&mut remainder);
            exponent -= 1;
        }
        if !(DECIMAL_MIN_EXPONENT as i32..=DECIMAL_MAX_EXPONENT as i32).contains(&exponent) {
            return None;
        }
        let mut result = Self::ZERO;
        result.sign = if self.sign == other.sign { 1 } else { 2 };
        result.exponent = exponent as i16;
        for index in 0..DECIMAL_DIGITS {
            let mut quotient_digit = 0u8;
            while compare_extended_digits(&remainder, &divisor) != core::cmp::Ordering::Less {
                subtract_extended_digits(&mut remainder, &divisor);
                quotient_digit += 1;
            }
            result.digits[index] = quotient_digit;
            shift_decimal_left(&mut remainder);
        }
        result.round_working_precision()?;
        Some(result)
    }

    fn divide_short(self, other: Self, divisor_len: usize) -> Option<Self> {
        debug_assert!((1..=8).contains(&divisor_len));
        let divisor = other.digits[..divisor_len].iter()
            .fold(0u32, |n, &digit| n * 10 + u32::from(digit));
        let numerator_len = self.significant_digits();
        let mut next = divisor_len;
        let mut partial = self.digits[..next].iter()
            .fold(0u32, |n, &digit| n * 10 + u32::from(digit));
        let mut exponent = i32::from(self.exponent) - i32::from(other.exponent);
        if partial < divisor {
            partial = partial * 10 + u32::from(self.digits[next]);
            next += 1;
            exponent -= 1;
        }
        if !(i32::from(DECIMAL_MIN_EXPONENT)..=i32::from(DECIMAL_MAX_EXPONENT))
            .contains(&exponent)
        {
            return None;
        }
        let mut result = Self::ZERO;
        result.sign = if self.sign == other.sign { 1 } else { 2 };
        result.exponent = exponent as i16;
        for digit in &mut result.digits {
            // partial < 10 * divisor <= 999,999,990. One native 32-bit
            // division yields each quotient digit and the next remainder.
            let quotient = partial / divisor;
            *digit = quotient as u8;
            let remainder = partial - quotient * divisor;
            if next >= numerator_len && remainder == 0 {
                break;
            }
            partial = remainder * 10 + u32::from(self.digits.get(next).copied().unwrap_or(0));
            next += 1;
        }
        result.round_working_precision()?;
        Some(result)
    }

    fn remainder(self, other: Self) -> Option<Self> {
        if other.is_zero() { return None; }
        if self.is_zero() { return Some(Self::ZERO); }
        let mut remainder = self.absolute();
        let divisor = other.absolute();
        if remainder.compare_magnitude(divisor) != core::cmp::Ordering::Less {
            let maximum_shift = (remainder.exponent - divisor.exponent).max(0) as usize;
            for shift in (0..=maximum_shift).rev() {
                let mut scaled_divisor = divisor;
                scaled_divisor.exponent += shift as i16;
                while remainder.compare_magnitude(scaled_divisor) !=
                    core::cmp::Ordering::Less {
                    remainder = remainder.subtract(scaled_divisor)?;
                }
            }
        }
        if self.sign == 2 { remainder = remainder.negate(); }
        Some(remainder)
    }

    pub fn integer_power(self, exponent: i32) -> Option<Self> {
        if exponent == 0 {
            return Some(Self::from_i64(1));
        }
        if exponent.unsigned_abs() > 10_000 {
            return None;
        }
        let mut power = exponent.unsigned_abs();
        let mut base = self;
        let mut result = Self::from_i64(1);
        while power != 0 {
            if power & 1 != 0 {
                result = result.multiply(base)?;
            }
            power >>= 1;
            if power != 0 {
                base = base.multiply(base)?;
            }
        }
        if exponent < 0 {
            Self::from_i64(1).divide(result)
        } else {
            Some(result)
        }
    }

    pub(crate) fn real_power(self, exponent: Self) -> Option<Self> {
        if let Some(integer) = exponent.integer_value() {
            return self.integer_power(integer);
        }
        if self.is_zero() {
            return if exponent.sign == 2 { None } else { Some(Self::ZERO) };
        }
        if self.sign != 1 { return None; }
        self.natural_log()?.multiply(exponent)?.exponential()
    }

    pub fn absolute(mut self) -> Self {
        if self.sign == 2 { self.sign = 1; }
        self
    }

    pub fn square_root(self) -> Option<Self> {
        if self.sign == 2 { return None; }
        if self.is_zero() { return Some(Self::ZERO); }
        let mut estimate = Self::from_f64(crate::cmath::c_sqrt(self.to_f64()))?;
        let two = Self::from_i64(2);
        for _ in 0..7 {
            estimate = estimate.add(self.divide(estimate)?)?.divide(two)?;
        }
        estimate.round_working_precision()?;
        Some(estimate)
    }

    pub fn cube_root(self) -> Option<Self> {
        if self.is_zero() { return Some(Self::ZERO); }
        let mut estimate = Self::from_f64(crate::cmath::c_cbrt(self.to_f64()))?;
        let two = Self::from_i64(2);
        let three = Self::from_i64(3);
        for _ in 0..8 {
            let square = estimate.multiply(estimate)?;
            estimate = two.multiply(estimate)?.add(self.divide(square)?)?.divide(three)?;
        }
        estimate.round_working_precision()?;
        Some(estimate)
    }

    fn nth_root(self, index: i32) -> Result<Self, CalcStatus> {
        if index == 0 { return Err(CalcStatus::ErrorDomain); }
        if self.is_zero() {
            return if index < 0 { Err(CalcStatus::ErrorDivideByZero) }
                else { Ok(Self::ZERO) };
        }
        if index.unsigned_abs() > 99 { return Err(CalcStatus::ErrorArgument); }
        let degree = index.unsigned_abs() as i32;
        let negative_result = self.sign == 2 && degree % 2 == 1;
        if self.sign == 2 && !negative_result {
            return Err(CalcStatus::ErrorDomain);
        }
        let magnitude = self.absolute();
        if degree == 1 {
            return if index < 0 {
                Self::from_i64(1).divide(self).ok_or(CalcStatus::ErrorDivideByZero)
            } else { Ok(self) };
        }
        let mut estimate = Self::from_f64(crate::cmath::c_pow(
            magnitude.to_f64(), 1.0 / degree as f64))
            .ok_or(CalcStatus::ErrorOverflow)?;
        if estimate.is_zero() { return Err(CalcStatus::ErrorOverflow); }
        let divisor = Self::from_i64(degree as i64);
        let retained = Self::from_i64((degree - 1) as i64);
        for _ in 0..14 {
            let power = estimate.integer_power(degree - 1)
                .ok_or(CalcStatus::ErrorOverflow)?;
            let quotient = magnitude.divide(power).ok_or(CalcStatus::ErrorOverflow)?;
            estimate = retained.multiply(estimate).and_then(|value| value.add(quotient))
                .and_then(|value| value.divide(divisor))
                .ok_or(CalcStatus::ErrorOverflow)?;
        }
        if index < 0 {
            estimate = Self::from_i64(1).divide(estimate)
                .ok_or(CalcStatus::ErrorDivideByZero)?;
        }
        if negative_result { estimate = estimate.negate(); }
        estimate.round_precision(DECIMAL_CW_DIGITS).ok_or(CalcStatus::ErrorOverflow)?;
        Ok(estimate)
    }

    pub fn exponential(self) -> Option<Self> {
        if self.is_zero() { return Some(Self::from_i64(1)); }
        let input = self.to_f64();
        if input > 230.0 || input < -230.0 { return None; }
        let scale = Self::from_i64(256);
        let reduced = self.divide(scale)?;
        let mut sum = Self::from_i64(1);
        let mut term = sum;
        for index in 1..=96 {
            term = term.multiply(reduced)?.divide(Self::from_i64(index))?;
            sum = sum.add(term)?;
            if term.is_zero() || term.exponent < sum.exponent - DECIMAL_WORK_DIGITS as i16 {
                break;
            }
        }
        for _ in 0..8 { sum = sum.multiply(sum)?; }
        sum.round_working_precision()?;
        Some(sum)
    }

    pub fn natural_log(self) -> Option<Self> {
        if self.sign != 1 { return None; }
        let mut mantissa = self;
        mantissa.exponent = 0;
        for _ in 0..4 { mantissa = mantissa.square_root()?; }
        let one = Self::from_i64(1);
        let numerator = mantissa.subtract(one)?;
        let denominator = mantissa.add(one)?;
        let z = numerator.divide(denominator)?;
        let z_squared = z.multiply(z)?;
        let mut term = z;
        let mut sum = z;
        for index in 1..=96 {
            term = term.multiply(z_squared)?;
            let divisor = Self::from_i64((2 * index + 1) as i64);
            let addend = term.divide(divisor)?;
            sum = sum.add(addend)?;
            if addend.is_zero() || addend.exponent < sum.exponent - DECIMAL_WORK_DIGITS as i16 {
                break;
            }
        }
        sum = sum.multiply(Self::from_i64(32))?;
        let log_mantissa = sum;
        let ln_ten = Self::parse(b"2.3025850929940456840179914546844")?;
        let exponent_term = ln_ten.multiply(Self::from_i64(self.exponent as i64))?;
        log_mantissa.add(exponent_term)
    }

    pub fn round_precision(&mut self, precision: usize) -> Option<()> {
        if precision == 0 || precision > DECIMAL_DIGITS || self.is_zero() {
            return if precision == 0 || precision > DECIMAL_DIGITS { None } else { Some(()) };
        }
        let round_digit = if precision < DECIMAL_DIGITS {
            self.digits[precision]
        } else {
            0
        };
        if round_digit >= 5 {
            let mut index = precision - 1;
            loop {
                if self.digits[index] < 9 {
                    self.digits[index] += 1;
                    break;
                }
                self.digits[index] = 0;
                if index == 0 {
                    self.digits.copy_within(0..DECIMAL_DIGITS - 1, 1);
                    self.digits[0] = 1;
                    self.exponent += 1;
                    break;
                }
                index -= 1;
            }
        }
        self.digits[precision..].fill(0);
        if self.exponent < DECIMAL_MIN_EXPONENT || self.exponent > DECIMAL_MAX_EXPONENT {
            None
        } else {
            Some(())
        }
    }

    pub(crate) fn round_decimal_places(mut self, places: usize) -> Option<Self> {
        if self.is_zero() { return Some(Self::ZERO); }
        let retained = self.exponent as i32 + places as i32 + 1;
        if retained >= DECIMAL_DIGITS as i32 { return Some(self); }
        if retained > 0 {
            self.round_precision(retained as usize)?;
            return Some(self);
        }
        if retained == 0 && self.digits[0] >= 5 {
            let mut rounded = Self::ZERO;
            rounded.sign = self.sign;
            rounded.exponent = -(places as i16);
            rounded.digits[0] = 1;
            return Some(rounded);
        }
        Some(Self::ZERO)
    }

    pub(crate) fn integer_value(self) -> Option<i32> {
        if self.is_zero() {
            return Some(0);
        }
        if self.exponent < 0 || self.exponent > 8 {
            return None;
        }
        if self.digits[self.exponent as usize + 1..].iter().any(|digit| *digit != 0) {
            return None;
        }
        let mut value = 0i32;
        for digit in &self.digits[..=self.exponent as usize] {
            value = value.checked_mul(10)?.checked_add(*digit as i32)?;
        }
        if self.sign == 2 { value.checked_neg() } else { Some(value) }
    }

    pub(crate) fn factorial(self) -> Result<Self, CalcStatus> {
        let Some(value) = self.integer_value() else { return Err(CalcStatus::ErrorDomain); };
        if value < 0 { return Err(CalcStatus::ErrorDomain); }
        if value > 99 { return Err(CalcStatus::ErrorOverflow); }
        let mut result = Self::from_i64(1);
        for factor in 2..=value {
            result = result.multiply(Self::from_i64(factor as i64))
                .ok_or(CalcStatus::ErrorOverflow)?;
        }
        result.round_precision(DECIMAL_CW_DIGITS)
            .ok_or(CalcStatus::ErrorOverflow)?;
        Ok(result)
    }

    fn integer_i64(self) -> Option<i64> {
        if self.is_zero() { return Some(0); }
        if self.exponent < 0 || self.exponent > 18 ||
            self.digits[self.exponent as usize + 1..].iter().any(|digit| *digit != 0) {
            return None;
        }
        let mut value = 0i64;
        for digit in &self.digits[..=self.exponent as usize] {
            value = value.checked_mul(10)?.checked_add(*digit as i64)?;
        }
        if self.sign == 2 { value.checked_neg() } else { Some(value) }
    }

    fn truncated(self) -> Self {
        if self.is_zero() || self.exponent < 0 { return Self::ZERO; }
        let mut result = self;
        result.digits[self.exponent as usize + 1..].fill(0);
        result
    }

    fn has_fraction(self) -> bool {
        if self.is_zero() { false }
        else if self.exponent < 0 { true }
        else { self.digits[self.exponent as usize + 1..].iter().any(|digit| *digit != 0) }
    }

    fn integral_part(self, floor: bool) -> Option<Self> {
        let mut result = self.truncated();
        if floor && self.sign == 2 && self.has_fraction() {
            result = result.subtract(Self::from_i64(1))?;
        }
        Some(result)
    }

    fn truncated_i64(self) -> Option<i64> {
        if self.is_zero() { return Some(0); }
        if self.exponent < 0 { return Some(0); }
        if self.exponent > 18 { return None; }
        let mut value = 0i64;
        for digit in &self.digits[..=self.exponent as usize] {
            value = value.checked_mul(10)?.checked_add(*digit as i64)?;
        }
        if self.sign == 2 { value.checked_neg() } else { Some(value) }
    }

    pub fn compare_magnitude(self, other: Self) -> core::cmp::Ordering {
        if self.is_zero() {
            return if other.is_zero() {
                core::cmp::Ordering::Equal
            } else {
                core::cmp::Ordering::Less
            };
        }
        if other.is_zero() {
            return core::cmp::Ordering::Greater;
        }
        self.exponent.cmp(&other.exponent)
            .then_with(|| self.digits.cmp(&other.digits))
    }

    fn sine_cosine(self) -> Option<(Self, Self)> {
        let pi = Self::parse(b"3.1415926535897932384626433832795")?;
        let two_pi = pi.multiply(Self::from_i64(2))?;
        let quotient = self.divide(two_pi)?.truncated_i64()?;
        let mut x = self.subtract(Self::from_i64(quotient).multiply(two_pi)?)?;
        if x.sign == 1 && x.compare_magnitude(pi) == core::cmp::Ordering::Greater {
            x = x.subtract(two_pi)?;
        } else if x.sign == 2 && x.absolute().compare_magnitude(pi) == core::cmp::Ordering::Greater {
            x = x.add(two_pi)?;
        }
        let x2 = x.multiply(x)?;
        let neg_x2 = x2.negate();

        let mut sin_term = x;
        let mut sin_sum = x;
        for index in 1..=40i64 {
            let denominator = Self::from_i64((2 * index * (2 * index + 1)) as i64);
            sin_term = sin_term.multiply(neg_x2)?.divide(denominator)?;
            sin_sum = sin_sum.add(sin_term)?;
            if sin_term.is_zero() || sin_term.exponent < sin_sum.exponent - 30 { break; }
        }

        let mut cos_term = Self::from_i64(1);
        let mut cos_sum = cos_term;
        for index in 1..=40i64 {
            let denominator = Self::from_i64(((2 * index - 1) * 2 * index) as i64);
            cos_term = cos_term.multiply(neg_x2)?.divide(denominator)?;
            cos_sum = cos_sum.add(cos_term)?;
            if cos_term.is_zero() || cos_term.exponent < cos_sum.exponent - 30 { break; }
        }
        sin_sum.round_precision(DECIMAL_CW_DIGITS)?;
        cos_sum.round_precision(DECIMAL_CW_DIGITS)?;
        Some((sin_sum, cos_sum))
    }

    fn trig(self, angle: CalcAngle, kind: u8) -> Option<Self> {
        let radians = match angle {
            CalcAngle::Deg => self.multiply(
                Self::parse(b"3.1415926535897932384626433832795")?
            )?.divide(Self::from_i64(180))?,
            CalcAngle::Gra => self.multiply(
                Self::parse(b"3.1415926535897932384626433832795")?
            )?.divide(Self::from_i64(200))?,
            CalcAngle::Rad => self,
        };
        // Beyond this range, binary64's argument reduction is used by the
        // legacy path; the decimal path avoids claiming false high precision.
        if radians.exponent > 8 { return None; }
        let (sine, cosine) = radians.sine_cosine()?;
        match kind {
            0 => Some(sine),
            1 => Some(cosine),
            2 if cosine.is_zero() || cosine.exponent < -20 => None,
            2 => sine.divide(cosine),
            _ => None,
        }
    }

    fn hyperbolic(self, kind: u8) -> Option<Self> {
        let positive = self.exponential()?;
        let negative = self.negate().exponential()?;
        let sum = positive.add(negative)?;
        let difference = positive.subtract(negative)?;
        let two = Self::from_i64(2);
        match kind {
            0 => difference.divide(two),
            1 => sum.divide(two),
            2 => difference.divide(sum),
            _ => None,
        }
    }

    fn arctangent(self) -> Option<Self> {
        if self.is_zero() { return Some(Self::ZERO); }
        let negative = self.sign == 2;
        let mut x = self.absolute();
        let mut complement = false;
        if x.compare_magnitude(Self::from_i64(1)) == core::cmp::Ordering::Greater {
            x = Self::from_i64(1).divide(x)?;
            complement = true;
        }
        // Repeated half-angle reduction keeps the alternating series quickly
        // convergent while retaining decimal precision throughout.
        for _ in 0..3 {
            let square = x.multiply(x)?;
            let root = Self::from_i64(1).add(square)?.square_root()?;
            x = x.divide(Self::from_i64(1).add(root)?)?;
        }
        let square = x.multiply(x)?;
        let mut term = x;
        let mut sum = x;
        for index in 1..=96i64 {
            term = term.multiply(square)?.negate();
            let addend = term.divide(Self::from_i64(2 * index + 1))?;
            sum = sum.add(addend)?;
            if addend.is_zero() || addend.exponent < sum.exponent - 30 { break; }
        }
        sum = sum.multiply(Self::from_i64(8))?;
        if complement {
            let half_pi = Self::parse(b"1.5707963267948966192313216916398")?;
            sum = half_pi.subtract(sum)?;
        }
        if negative { sum = sum.negate(); }
        sum.round_precision(DECIMAL_CW_DIGITS)?;
        Some(sum)
    }

    fn inverse_trig(self, kind: u8, angle: CalcAngle) -> Option<Self> {
        let half_pi = Self::parse(b"1.5707963267948966192313216916398")?;
        let radians = match kind {
            0 => {
                if self.absolute().compare_magnitude(Self::from_i64(1)) ==
                    core::cmp::Ordering::Greater { return None; }
                if self.absolute().compare_magnitude(Self::from_i64(1)) ==
                    core::cmp::Ordering::Equal {
                    if self.sign == 2 { half_pi.negate() } else { half_pi }
                } else {
                    let denominator = Self::from_i64(1).subtract(self.multiply(self)?)?.square_root()?;
                    self.divide(denominator)?.arctangent()?
                }
            }
            1 => half_pi.subtract(self.inverse_trig(0, CalcAngle::Rad)?)?,
            2 => self.arctangent()?,
            _ => return None,
        };
        let converted = match angle {
            CalcAngle::Rad => radians,
            CalcAngle::Deg => radians.multiply(Self::from_i64(180))?.divide(
                Self::parse(b"3.1415926535897932384626433832795")?)?,
            CalcAngle::Gra => radians.multiply(Self::from_i64(200))?.divide(
                Self::parse(b"3.1415926535897932384626433832795")?)?,
        };
        Some(converted)
    }

    /// Inverse cosine in the active calculator angle unit, retaining decimal
    /// precision for values close to either endpoint of [-1, 1].
    pub fn inverse_cosine(self, angle: CalcAngle) -> Option<Self> {
        if self.compare_magnitude(Self::from_i64(1)) == core::cmp::Ordering::Equal {
            if self.sign == 2 {
                return match angle {
                    CalcAngle::Deg => Some(Self::from_i64(180)),
                    CalcAngle::Gra => Some(Self::from_i64(200)),
                    CalcAngle::Rad => Self::parse(
                        b"3.1415926535897932384626433832795"),
                };
            }
            return Some(Self::ZERO);
        }
        self.inverse_trig(1, angle)
    }

    fn convert_angle(self, source: u8, target: CalcAngle) -> Option<Self> {
        let pi = Self::parse(b"3.1415926535897932384626433832795")?;
        let radians = match source {
            0 => self.multiply(pi)?.divide(Self::from_i64(180))?,
            1 => self,
            2 => self.multiply(pi)?.divide(Self::from_i64(200))?,
            _ => return None,
        };
        match target {
            CalcAngle::Rad => Some(radians),
            CalcAngle::Deg => radians.multiply(Self::from_i64(180))?.divide(pi),
            CalcAngle::Gra => radians.multiply(Self::from_i64(200))?.divide(pi),
        }
    }

    fn inverse_hyperbolic(self, kind: u8) -> Option<Self> {
        let one = Self::from_i64(1);
        let result = match kind {
            0 => {
                let magnitude = self.absolute();
                let root = magnitude.multiply(magnitude)?.add(one)?.square_root()?;
                let value = magnitude.add(root)?.natural_log()?;
                if self.sign == 2 { value.negate() } else { value }
            }
            1 => {
                if self.compare_magnitude(one) == core::cmp::Ordering::Less || self.sign == 2 {
                    return None;
                }
                let root = self.multiply(self)?.subtract(one)?.square_root()?;
                self.add(root)?.natural_log()?
            }
            2 => {
                if self.absolute().compare_magnitude(one) != core::cmp::Ordering::Less {
                    return None;
                }
                let ratio = one.add(self)?.divide(one.subtract(self)?)?;
                ratio.natural_log()?.divide(Self::from_i64(2))?
            }
            _ => return None,
        };
        Some(result)
    }

    pub fn to_f64(self) -> f64 {
        if self.is_zero() {
            return 0.0;
        }
        let mut buffer = [0u8; 64];
        if self.format_scientific(&mut buffer).is_none() {
            return 0.0;
        }
        unsafe { crate::cmath::c_strtod(buffer.as_ptr() as *const core::ffi::c_char) }
    }

    pub fn format_scientific(self, output: &mut [u8]) -> Option<usize> {
        if output.is_empty() {
            return None;
        }
        if self.is_zero() {
            if output.len() < 2 { return None; }
            output[0] = b'0';
            output[1] = 0;
            return Some(1);
        }
        let mut used = 0usize;
        if self.sign == 2 {
            write_byte(output, &mut used, b'-')?;
        }
        write_byte(output, &mut used, b'0' + self.digits[0])?;
        let mut last = self.digits.len();
        while last > 1 && self.digits[last - 1] == 0 { last -= 1; }
        if last > 1 {
            write_byte(output, &mut used, b'.')?;
            for digit in &self.digits[1..last] {
                write_byte(output, &mut used, b'0' + *digit)?;
            }
        }
        write_byte(output, &mut used, b'e')?;
        let mut exponent = self.exponent as i32;
        if exponent < 0 {
            write_byte(output, &mut used, b'-')?;
            exponent = -exponent;
        } else {
            write_byte(output, &mut used, b'+')?;
        }
        let mut digits = [0u8; 6];
        let mut count = 0usize;
        loop {
            digits[count] = (exponent % 10) as u8;
            count += 1;
            exponent /= 10;
            if exponent == 0 { break; }
        }
        while count != 0 {
            count -= 1;
            write_byte(output, &mut used, b'0' + digits[count])?;
        }
        if used >= output.len() { return None; }
        output[used] = 0;
        Some(used)
    }

    fn normalize(&mut self) -> Option<()> {
        let first = self.digits.iter().position(|digit| *digit != 0);
        let Some(first) = first else {
            *self = Self::ZERO;
            return Some(());
        };
        if first != 0 {
            self.digits.copy_within(first.., 0);
            self.digits[DECIMAL_DIGITS - first..].fill(0);
            self.exponent = self.exponent.checked_sub(first as i16)?;
        }
        if self.exponent < DECIMAL_MIN_EXPONENT || self.exponent > DECIMAL_MAX_EXPONENT {
            return None;
        }
        Some(())
    }

    fn round_working_precision(&mut self) -> Option<()> {
        self.round_precision(DECIMAL_WORK_DIGITS)
    }
}

/// Evaluate the real arithmetic subset with decimal operands. Expressions with
/// unsupported functions or complex values are left to the general evaluator.
pub fn evaluate_simple(
    expression: &[u8],
    engine: &CalculatorEngine,
    has_x: bool,
    x: f64,
) -> SimpleEvaluation {
    evaluate_simple_with_range(expression, engine, has_x, x, false, None,
                                core::ptr::null(), core::ptr::null(), 0, None, 0)
}

pub fn evaluate_simple_cw(
    expression: &[u8], engine: &CalculatorEngine, has_x: bool, x: f64,
) -> SimpleEvaluation {
    evaluate_simple_with_range(expression, engine, has_x, x, true, None,
                                core::ptr::null(), core::ptr::null(), 0, None, 0)
}

pub fn evaluate_simple_cw_variable(
    expression: &[u8], engine: &CalculatorEngine, variable: u8, value: Decimal,
) -> SimpleEvaluation {
    if !matches!(variable, b'x' | b'y' | b'z' | b'A'..=b'F') ||
        !value.is_within_cw_range() {
        return SimpleEvaluation::Error(CalcStatus::ErrorArgument);
    }
    evaluate_simple_with_range(expression, engine, false, 0.0, true, None,
                               core::ptr::null(), core::ptr::null(), 0,
                               Some((variable, value)), 0)
}

pub fn evaluate_simple_cw_result_node(
    expression: &[u8], engine: &CalculatorEngine, node: Decimal,
) -> SimpleEvaluation {
    evaluate_simple_with_range(expression, engine, false, 0.0, true, Some(node),
                                core::ptr::null(), core::ptr::null(), 0, None, 0)
}

pub fn evaluate_simple_cw_result_nodes(
    expression: &[u8], engine: &CalculatorEngine, nodes: *const f64,
    count: u8,
) -> SimpleEvaluation {
    if nodes.is_null() || count == 0 || count > 21 {
        return SimpleEvaluation::Unsupported;
    }
    evaluate_simple_with_range(expression, engine, false, 0.0, true, None,
                               nodes, core::ptr::null(), count, None, 0)
}

pub fn evaluate_simple_cw_decimal_result_nodes(
    expression: &[u8], engine: &CalculatorEngine, nodes: *const Decimal,
    count: u8,
) -> SimpleEvaluation {
    if nodes.is_null() || count == 0 || count > 21 {
        return SimpleEvaluation::Unsupported;
    }
    evaluate_simple_with_range(expression, engine, false, 0.0, true, None,
                               core::ptr::null(), nodes, count, None, 0)
}

fn evaluate_simple_with_range(
    expression: &[u8], engine: &CalculatorEngine, has_x: bool, x: f64,
    cw_range: bool, result_node: Option<Decimal>,
    result_node_values: *const f64, result_node_decimals: *const Decimal,
    result_node_count: u8, variable_override: Option<(u8, Decimal)>, depth: u8,
) -> SimpleEvaluation {
    const FUNCTION_BASE: u8 = 128;
    // A recursive argument frame owns about 3.6 KiB of stack on F407.
    // Ordinary grouping is iterative and does not consume this budget.
    let eval_argument = |argument: &[u8]| {
        if depth == 2 {
            return SimpleEvaluation::Error(CalcStatus::ErrorCapacity);
        }
        evaluate_simple_with_range(argument, engine, has_x, x, cw_range,
            result_node, result_node_values, result_node_decimals,
            result_node_count, variable_override, depth + 1)
    };
    let mut values = [Decimal::ZERO; 48];
    let mut operators = [0u8; 64];
    let mut value_count = 0usize;
    let mut operator_count = 0usize;
    let mut position = 0usize;
    let mut expect_value = true;
    let mut last_was_value = false;
    while position < expression.len() {
        let byte = expression[position];
        if byte.is_ascii_whitespace() {
            position += 1;
            continue;
        }
        if byte == 0x1d {
            let (node, token_length) = if result_node_count != 0 {
                if (result_node_values.is_null() && result_node_decimals.is_null()) ||
                    position + 1 >= expression.len() {
                    return SimpleEvaluation::Unsupported;
                }
                let encoded_index = expression[position + 1];
                if encoded_index == 0 || encoded_index > result_node_count {
                    return SimpleEvaluation::Unsupported;
                }
                let node = if !result_node_decimals.is_null() {
                    let node = unsafe {
                        *result_node_decimals.add((encoded_index - 1) as usize)
                    };
                    if !node.is_valid() {
                        return SimpleEvaluation::Error(CalcStatus::ErrorArgument);
                    }
                    node
                } else {
                    let Some(node) = Decimal::from_f64(unsafe {
                        *result_node_values.add((encoded_index - 1) as usize)
                    }) else {
                        return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
                    };
                    node
                };
                (node, 2usize)
            } else {
                let Some(node) = result_node else {
                    return SimpleEvaluation::Unsupported;
                };
                (node, 1usize)
            };
            if !expect_value && last_was_value {
                if !push_operator(&mut values, &mut value_count, &mut operators,
                    &mut operator_count, b'*', true, engine.angle, cw_range) {
                    return SimpleEvaluation::Unsupported;
                }
                expect_value = true;
                last_was_value = false;
                continue;
            }
            if !expect_value || value_count == values.len() ||
                (cw_range && !node.is_within_cw_range()) {
                return SimpleEvaluation::Unsupported;
            }
            values[value_count] = node;
            value_count += 1;
            position += token_length;
            expect_value = false;
            last_was_value = true;
            continue;
        }
        if !expect_value && last_was_value {
            let (operator, token_length) = if expression[position..].starts_with(b"nPr") {
                (PERMUTATION, 3usize)
            } else if expression[position..].starts_with(b"nCr") {
                (COMBINATION, 3usize)
            } else {
                (0, 0)
            };
            if operator != 0 {
                if !push_operator(&mut values, &mut value_count, &mut operators,
                    &mut operator_count, operator, false, engine.angle, cw_range) {
                    return SimpleEvaluation::Unsupported;
                }
                position += token_length;
                expect_value = true;
                last_was_value = false;
                continue;
            }
        }
        let begins_value = byte == b'(' || byte == b'.' || byte.is_ascii_digit() ||
            byte.is_ascii_alphabetic();
        if !expect_value && begins_value && last_was_value {
            if !push_operator(&mut values, &mut value_count, &mut operators,
                &mut operator_count, b'*', true, engine.angle, cw_range) {
                return SimpleEvaluation::Unsupported;
            }
            expect_value = true;
            last_was_value = false;
            continue;
        }
        if byte == b'(' {
            if operator_count == operators.len() {
                return SimpleEvaluation::Unsupported;
            }
            operators[operator_count] = b'(';
            operator_count += 1;
            position += 1;
            expect_value = true;
            last_was_value = false;
            continue;
        }
        if byte == b')' {
            if expect_value {
                return SimpleEvaluation::Unsupported;
            }
            while operator_count != 0 && operators[operator_count - 1] != b'(' {
                operator_count -= 1;
                if let Some(error) = reduce_simple(&mut values, &mut value_count,
                    operators[operator_count], engine.angle, cw_range) {
                    return SimpleEvaluation::Error(error);
                }
            }
            if operator_count == 0 {
                return SimpleEvaluation::Unsupported;
            }
            operator_count -= 1;
            if operator_count != 0 &&
                (FUNCTION_BASE..=FUNCTION_BASE + 21).contains(&operators[operator_count - 1]) {
                operator_count -= 1;
                if let Some(error) = reduce_simple(&mut values, &mut value_count,
                    operators[operator_count], engine.angle, cw_range) {
                    return SimpleEvaluation::Error(error);
                }
            }
            position += 1;
            expect_value = false;
            last_was_value = true;
            continue;
        }
        if byte == b'!' {
            if expect_value || value_count == 0 {
                return SimpleEvaluation::Unsupported;
            }
            // In LineI, exponentiation and factorial share one priority level
            // and are evaluated from left to right: `2^3!` means `(2^3)!`.
            if matches!(engine.display_settings.output & 0x03, 1 | 3) {
                while operator_count != 0 && operators[operator_count - 1] == b'^' {
                    operator_count -= 1;
                    if let Some(error) = reduce_simple(&mut values, &mut value_count,
                        b'^', engine.angle, cw_range) {
                        return SimpleEvaluation::Error(error);
                    }
                }
            }
            values[value_count - 1] = match values[value_count - 1].factorial() {
                Ok(value) => value,
                Err(error) => return SimpleEvaluation::Error(error),
            };
            if cw_range && !values[value_count - 1].is_within_cw_range() {
                return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
            }
            position += 1;
            continue;
        }
        if byte == b'%' {
            if expect_value || value_count == 0 {
                return SimpleEvaluation::Unsupported;
            }
            let current = values[value_count - 1];
            let next = if byte == b'%' {
                current.divide(Decimal::from_i64(100))
            } else {
                let Some(n) = current.integer_value() else {
                    return SimpleEvaluation::Unsupported;
                };
                if !(0..=99).contains(&n) {
                    return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
                }
                let mut product = Decimal::from_i64(1);
                for factor in 2..=n {
                    let Some(value) = product.multiply(Decimal::from_i64(factor as i64)) else {
                        return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
                    };
                    product = value;
                }
                Some(product)
            };
            let Some(mut next) = next else {
                return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
            };
            if next.round_precision(DECIMAL_CW_DIGITS).is_none() {
                return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
            }
            values[value_count - 1] = next;
            if cw_range && !next.is_within_cw_range() {
                return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
            }
            position += 1;
            continue;
        }
        if byte.is_ascii_digit() || byte == b'.' {
            if !expect_value || value_count == values.len() {
                return SimpleEvaluation::Unsupported;
            }
            let start = position;
            let mut has_dot = false;
            while position < expression.len() {
                let current = expression[position];
                if current.is_ascii_digit() {
                    position += 1;
                } else if current == b'.' && !has_dot {
                    has_dot = true;
                    position += 1;
                } else {
                    break;
                }
            }
            if position < expression.len() &&
                (expression[position] == b'e' || expression[position] == b'E') {
                let marker = position;
                let mut exponent_cursor = position + 1;
                if exponent_cursor < expression.len() &&
                    (expression[exponent_cursor] == b'+' || expression[exponent_cursor] == b'-') {
                    exponent_cursor += 1;
                }
                if exponent_cursor < expression.len() && expression[exponent_cursor].is_ascii_digit() {
                    position = exponent_cursor + 1;
                    while position < expression.len() && expression[position].is_ascii_digit() {
                        position += 1;
                    }
                } else {
                    return SimpleEvaluation::Unsupported;
                }
                if marker == start { return SimpleEvaluation::Unsupported; }
            }
            let Some(mut value) = Decimal::parse(&expression[start..position]) else {
                return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
            };
            if value.round_precision(DECIMAL_CW_DIGITS).is_none() {
                return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
            }
            values[value_count] = value;
            value_count += 1;
            expect_value = false;
            last_was_value = true;
            continue;
        }
        if byte.is_ascii_alphabetic() {
            if !expect_value || value_count == values.len() {
                return SimpleEvaluation::Unsupported;
            }
            let start = position;
            while position < expression.len() && expression[position].is_ascii_alphanumeric() {
                position += 1;
            }
            let identifier = &expression[start..position];
            if position < expression.len() && expression[position] == b'(' {
                if identifier == b"Rnd" {
                    let argument_start = position + 1;
                    let mut cursor = argument_start;
                    let mut depth = 0usize;
                    let mut separator = None;
                    let mut close = None;
                    while cursor < expression.len() {
                        match expression[cursor] {
                            b'(' => depth += 1,
                            b')' if depth == 0 => { close = Some(cursor); break; }
                            b')' => depth -= 1,
                            b',' if depth == 0 && separator.is_none() => separator = Some(cursor),
                            _ => {}
                        }
                        cursor += 1;
                    }
                    let Some(close) = close else { return SimpleEvaluation::Unsupported; };
                    let (value, custom_precision) = if let Some(separator) = separator {
                        let value = match eval_argument(&expression[argument_start..separator]) {
                            SimpleEvaluation::Value(value) => value,
                            SimpleEvaluation::Error(error) => return SimpleEvaluation::Error(error),
                            SimpleEvaluation::Unsupported => return SimpleEvaluation::Unsupported,
                        };
                        let precision = match eval_argument(&expression[separator + 1..close]) {
                            SimpleEvaluation::Value(value) => value,
                            SimpleEvaluation::Error(error) => return SimpleEvaluation::Error(error),
                            SimpleEvaluation::Unsupported => return SimpleEvaluation::Unsupported,
                        };
                        let Some(precision) = precision.integer_value() else {
                            return SimpleEvaluation::Error(CalcStatus::ErrorArgument);
                        };
                        if !(-10..=9).contains(&precision) {
                            return SimpleEvaluation::Error(CalcStatus::ErrorArgument);
                        }
                        (value, Some(precision))
                    } else {
                        let value = match eval_argument(&expression[argument_start..close]) {
                            SimpleEvaluation::Value(value) => value,
                            SimpleEvaluation::Error(error) => return SimpleEvaluation::Error(error),
                            SimpleEvaluation::Unsupported => return SimpleEvaluation::Unsupported,
                        };
                        (value, None)
                    };
                    let format = engine.display_settings.number_format;
                    let (significant, precision) = match custom_precision {
                        Some(value) if value < 0 => (true, (-value) as usize),
                        Some(value) => (false, value as usize),
                        None => match format {
                            1..=9 => (false, format as usize),
                            10..=18 => (true, (format - 9) as usize),
                            19 => (false, 0),
                            20 => (true, 10),
                            _ => (true, 10),
                        },
                    };
                    let rounded = if significant {
                        let mut rounded = value;
                        rounded.round_precision(precision).map(|_| rounded)
                    } else {
                        value.round_decimal_places(precision)
                    };
                    let Some(rounded) = rounded else {
                        return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
                    };
                    if cw_range && !rounded.is_within_cw_range() {
                        return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
                    }
                    values[value_count] = rounded;
                    value_count += 1;
                    position = close + 1;
                    expect_value = false;
                    last_was_value = true;
                    continue;
                }
                if matches!(identifier, b"log" | b"logbase") {
                    let argument_start = position + 1;
                    let mut cursor = argument_start;
                    let mut depth = 0usize;
                    let mut separator = None;
                    let mut close = None;
                    while cursor < expression.len() {
                        match expression[cursor] {
                            b'(' => depth += 1,
                            b')' if depth == 0 => { close = Some(cursor); break; }
                            b')' => depth -= 1,
                            b',' if depth == 0 && separator.is_none() => separator = Some(cursor),
                            _ => {}
                        }
                        cursor += 1;
                    }
                    if let (Some(separator), Some(close)) = (separator, close) {
                        let base = match eval_argument(&expression[argument_start..separator]) {
                            SimpleEvaluation::Value(value) => value,
                            SimpleEvaluation::Error(error) => return SimpleEvaluation::Error(error),
                            SimpleEvaluation::Unsupported => return SimpleEvaluation::Unsupported,
                        };
                        let value = match eval_argument(&expression[separator + 1..close]) {
                            SimpleEvaluation::Value(value) => value,
                            SimpleEvaluation::Error(error) => return SimpleEvaluation::Error(error),
                            SimpleEvaluation::Unsupported => return SimpleEvaluation::Unsupported,
                        };
                        if base.sign != 1 || base.compare_magnitude(Decimal::from_i64(1)) ==
                            core::cmp::Ordering::Equal || value.sign != 1 {
                            return SimpleEvaluation::Error(CalcStatus::ErrorDomain);
                        }
                        let Some(numerator) = value.natural_log() else {
                            return SimpleEvaluation::Error(CalcStatus::ErrorDomain);
                        };
                        let Some(denominator) = base.natural_log() else {
                            return SimpleEvaluation::Error(CalcStatus::ErrorDomain);
                        };
                        let Some(mut result) = numerator.divide(denominator) else {
                            return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
                        };
                        if result.round_precision(DECIMAL_CW_DIGITS).is_none() {
                            return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
                        }
                        if cw_range && !result.is_within_cw_range() {
                            return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
                        }
                        values[value_count] = result;
                        value_count += 1;
                        position = close + 1;
                        expect_value = false;
                        last_was_value = true;
                        continue;
                    }
                }
                if matches!(identifier, b"const" | b"conv") {
                    let argument_start = position + 1;
                    let mut cursor = argument_start;
                    let mut depth = 0usize;
                    let mut starts = [argument_start; 2];
                    let mut ends = [0usize; 2];
                    let mut argument_count = 1usize;
                    let mut close = None;
                    while cursor < expression.len() {
                        match expression[cursor] {
                            b'(' => depth += 1,
                            b')' if depth == 0 => {
                                ends[argument_count - 1] = cursor;
                                close = Some(cursor);
                                break;
                            }
                            b')' => depth -= 1,
                            b',' if depth == 0 => {
                                if argument_count == 2 {
                                    return SimpleEvaluation::Unsupported;
                                }
                                ends[argument_count - 1] = cursor;
                                starts[1] = cursor + 1;
                                argument_count += 1;
                            }
                            _ => {}
                        }
                        cursor += 1;
                    }
                    let Some(close) = close else {
                        return SimpleEvaluation::Unsupported;
                    };
                    let expected_count = if identifier == b"const" { 1 } else { 2 };
                    if argument_count != expected_count {
                        return SimpleEvaluation::Unsupported;
                    }
                    let mut arguments = [Decimal::ZERO; 2];
                    for index in 0..argument_count {
                        match eval_argument(&expression[starts[index]..ends[index]]) {
                            SimpleEvaluation::Value(value) => arguments[index] = value,
                            SimpleEvaluation::Error(error) => return SimpleEvaluation::Error(error),
                            SimpleEvaluation::Unsupported => return SimpleEvaluation::Unsupported,
                        }
                    }
                    let result = if identifier == b"const" {
                        crate::catalog::constant_decimal(arguments[0])
                    } else {
                        crate::catalog::convert_decimal(arguments[0], arguments[1])
                    };
                    let mut result = match result {
                        Ok(value) => value,
                        Err(error) => return SimpleEvaluation::Error(error),
                    };
                    if result.round_precision(DECIMAL_CW_DIGITS).is_none() {
                        return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
                    }
                    if cw_range && !result.is_within_cw_range() {
                        return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
                    }
                    values[value_count] = result;
                    value_count += 1;
                    position = close + 1;
                    expect_value = false;
                    last_was_value = true;
                    continue;
                }
                if identifier == b"mod" {
                    let argument_start = position + 1;
                    let mut cursor = argument_start;
                    let mut depth = 0usize;
                    let mut separator = None;
                    let mut close = None;
                    while cursor < expression.len() {
                        match expression[cursor] {
                            b'(' => depth += 1,
                            b')' if depth == 0 => { close = Some(cursor); break; }
                            b')' => depth -= 1,
                            b',' if depth == 0 && separator.is_none() => separator = Some(cursor),
                            _ => {}
                        }
                        cursor += 1;
                    }
                    let (Some(separator), Some(close)) = (separator, close) else {
                        return SimpleEvaluation::Unsupported;
                    };
                    let left = match eval_argument(&expression[argument_start..separator]) {
                        SimpleEvaluation::Value(value) => value,
                        SimpleEvaluation::Error(error) => return SimpleEvaluation::Error(error),
                        SimpleEvaluation::Unsupported => return SimpleEvaluation::Unsupported,
                    };
                    let right = match eval_argument(&expression[separator + 1..close]) {
                        SimpleEvaluation::Value(value) => value,
                        SimpleEvaluation::Error(error) => return SimpleEvaluation::Error(error),
                        SimpleEvaluation::Unsupported => return SimpleEvaluation::Unsupported,
                    };
                    let Some(mut result) = left.remainder(right) else {
                        return SimpleEvaluation::Error(CalcStatus::ErrorDivideByZero);
                    };
                    if result.round_precision(DECIMAL_CW_DIGITS).is_none() {
                        return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
                    }
                    if cw_range && !result.is_within_cw_range() {
                        return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
                    }
                    values[value_count] = result;
                    value_count += 1;
                    position = close + 1;
                    expect_value = false;
                    last_was_value = true;
                    continue;
                }
                if matches!(identifier, b"GCD" | b"LCM") {
                    let argument_start = position + 1;
                    let mut cursor = argument_start;
                    let mut depth = 0usize;
                    let mut separator = None;
                    let mut close = None;
                    while cursor < expression.len() {
                        match expression[cursor] {
                            b'(' => depth += 1,
                            b')' if depth == 0 => { close = Some(cursor); break; }
                            b')' => depth -= 1,
                            b',' if depth == 0 && separator.is_none() => separator = Some(cursor),
                            _ => {}
                        }
                        cursor += 1;
                    }
                    let (Some(separator), Some(close)) = (separator, close) else {
                        return SimpleEvaluation::Unsupported;
                    };
                    let left = match eval_argument(&expression[argument_start..separator]) {
                        SimpleEvaluation::Value(value) => value,
                        SimpleEvaluation::Error(error) => return SimpleEvaluation::Error(error),
                        SimpleEvaluation::Unsupported => return SimpleEvaluation::Unsupported,
                    };
                    let right = match eval_argument(&expression[separator + 1..close]) {
                        SimpleEvaluation::Value(value) => value,
                        SimpleEvaluation::Error(error) => return SimpleEvaluation::Error(error),
                        SimpleEvaluation::Unsupported => return SimpleEvaluation::Unsupported,
                    };
                    let (Some(mut a), Some(mut b)) = (left.integer_i64(), right.integer_i64()) else {
                        return SimpleEvaluation::Error(CalcStatus::ErrorDomain);
                    };
                    if a < 0 || b < 0 || a > 9_000_000_000_000_000 ||
                        b > 9_000_000_000_000_000 || (identifier == b"GCD" && a == 0 && b == 0) {
                        return SimpleEvaluation::Error(CalcStatus::ErrorDomain);
                    }
                    let (original_a, original_b) = (a, b);
                    while b != 0 {
                        let remainder = a % b;
                        a = b;
                        b = remainder;
                    }
                    let result = if identifier == b"GCD" {
                        Decimal::from_i64(a)
                    } else if original_a == 0 || original_b == 0 {
                        Decimal::ZERO
                    } else {
                        let value = (original_a / a).checked_mul(original_b);
                        let Some(value) = value else {
                            return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
                        };
                        if value > 9_000_000_000_000_000 {
                            return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
                        }
                        Decimal::from_i64(value)
                    };
                    values[value_count] = result;
                    value_count += 1;
                    position = close + 1;
                    expect_value = false;
                    last_was_value = true;
                    continue;
                }
                if matches!(identifier, b"dms" | b"mix") {
                    let argument_start = position + 1;
                    let mut cursor = argument_start;
                    let mut depth = 0usize;
                    let mut starts = [0usize; 3];
                    let mut ends = [0usize; 3];
                    let mut argument_count = 1usize;
                    starts[0] = argument_start;
                    let mut close = None;
                    while cursor < expression.len() {
                        match expression[cursor] {
                            b'(' => depth += 1,
                            b')' if depth == 0 => {
                                ends[argument_count - 1] = cursor;
                                close = Some(cursor);
                                break;
                            }
                            b')' => depth -= 1,
                            b',' if depth == 0 => {
                                if argument_count == 3 {
                                    return SimpleEvaluation::Unsupported;
                                }
                                ends[argument_count - 1] = cursor;
                                starts[argument_count] = cursor + 1;
                                argument_count += 1;
                            }
                            _ => {}
                        }
                        cursor += 1;
                    }
                    let Some(close) = close else {
                        return SimpleEvaluation::Unsupported;
                    };
                    let mut arguments = [Decimal::ZERO; 3];
                    for index in 0..argument_count {
                        match eval_argument(&expression[starts[index]..ends[index]]) {
                            SimpleEvaluation::Value(value) => arguments[index] = value,
                            SimpleEvaluation::Error(error) => return SimpleEvaluation::Error(error),
                            SimpleEvaluation::Unsupported => return SimpleEvaluation::Unsupported,
                        }
                    }
                    let result = if identifier == b"dms" {
                        if argument_count == 0 || argument_count > 3 {
                            return SimpleEvaluation::Unsupported;
                        }
                        let minutes = arguments[1];
                        let seconds = arguments[2];
                        let sixty = Decimal::from_i64(60);
                        if (argument_count >= 2 && (minutes.sign == 2 ||
                                minutes.compare_magnitude(sixty) != core::cmp::Ordering::Less)) ||
                            (argument_count >= 3 && (seconds.sign == 2 ||
                                seconds.compare_magnitude(sixty) != core::cmp::Ordering::Less)) {
                            return SimpleEvaluation::Error(CalcStatus::ErrorDomain);
                        }
                        let minute_fraction = if argument_count >= 2 {
                            match minutes.divide(sixty) {
                                Some(value) => value,
                                None => return SimpleEvaluation::Error(CalcStatus::ErrorOverflow),
                            }
                        } else { Decimal::ZERO };
                        let second_fraction = if argument_count >= 3 {
                            match seconds.divide(Decimal::from_i64(3600)) {
                                Some(value) => value,
                                None => return SimpleEvaluation::Error(CalcStatus::ErrorOverflow),
                            }
                        } else { Decimal::ZERO };
                        let Some(fraction) = minute_fraction.add(second_fraction) else {
                            return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
                        };
                        if arguments[0].sign == 2 {
                            arguments[0].subtract(fraction)
                        } else {
                            arguments[0].add(fraction)
                        }
                    } else {
                        if argument_count != 3 || arguments[2].is_zero() ||
                            arguments[1].sign == 2 || arguments[2].sign == 2 {
                            return SimpleEvaluation::Error(CalcStatus::ErrorDomain);
                        }
                        let Some(fraction) = arguments[1].divide(arguments[2]) else {
                            return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
                        };
                        if arguments[0].sign == 2 {
                            arguments[0].subtract(fraction)
                        } else {
                            arguments[0].add(fraction)
                        }
                    };
                    let Some(mut result) = result else {
                        return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
                    };
                    if result.round_precision(DECIMAL_CW_DIGITS).is_none() {
                        return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
                    }
                    if cw_range && !result.is_within_cw_range() {
                        return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
                    }
                    values[value_count] = result;
                    value_count += 1;
                    position = close + 1;
                    expect_value = false;
                    last_was_value = true;
                    continue;
                }
                if identifier == b"root" {
                    let argument_start = position + 1;
                    let mut cursor = argument_start;
                    let mut depth = 0usize;
                    let mut separator = None;
                    let mut close = None;
                    while cursor < expression.len() {
                        match expression[cursor] {
                            b'(' => depth += 1,
                            b')' if depth == 0 => { close = Some(cursor); break; }
                            b')' => depth -= 1,
                            b',' if depth == 0 && separator.is_none() => separator = Some(cursor),
                            _ => {}
                        }
                        cursor += 1;
                    }
                    let (Some(separator), Some(close)) = (separator, close) else {
                        return SimpleEvaluation::Unsupported;
                    };
                    let index = match eval_argument(&expression[argument_start..separator]) {
                        SimpleEvaluation::Value(value) => value,
                        SimpleEvaluation::Error(error) => return SimpleEvaluation::Error(error),
                        SimpleEvaluation::Unsupported => return SimpleEvaluation::Unsupported,
                    };
                    let radicand = match eval_argument(&expression[separator + 1..close]) {
                        SimpleEvaluation::Value(value) => value,
                        SimpleEvaluation::Error(error) => return SimpleEvaluation::Error(error),
                        SimpleEvaluation::Unsupported => return SimpleEvaluation::Unsupported,
                    };
                    let Some(index) = index.integer_value() else {
                        return SimpleEvaluation::Error(CalcStatus::ErrorDomain);
                    };
                    let mut result = match radicand.nth_root(index) {
                        Ok(value) => value,
                        Err(error) => return SimpleEvaluation::Error(error),
                    };
                    if result.round_precision(DECIMAL_CW_DIGITS).is_none() {
                        return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
                    }
                    if cw_range && !result.is_within_cw_range() {
                        return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
                    }
                    values[value_count] = result;
                    value_count += 1;
                    position = close + 1;
                    expect_value = false;
                    last_was_value = true;
                    continue;
                }
                let function = match identifier {
                    b"sqrt" => Some(0u8),
                    b"cbrt" => Some(1u8),
                    b"abs" | b"Abs" => Some(2u8),
                    b"exp" => Some(3u8),
                    b"ln" => Some(4u8),
                    b"log" | b"log10" => Some(5u8),
                    b"sin" => Some(6u8),
                    b"cos" => Some(7u8),
                    b"tan" => Some(8u8),
                    b"sinh" => Some(9u8),
                    b"cosh" => Some(10u8),
                    b"tanh" => Some(11u8),
                    b"asin" | b"arcsin" => Some(12u8),
                    b"acos" | b"arccos" => Some(13u8),
                    b"atan" | b"arctan" => Some(14u8),
                    b"asinh" | b"arcsinh" => Some(15u8),
                    b"acosh" | b"arccosh" => Some(16u8),
                    b"atanh" | b"arctanh" => Some(17u8),
                    b"Int" => Some(18u8),
                    b"Intg" => Some(19u8),
                    b"Frac" => Some(20u8),
                    b"fact" => Some(21u8),
                    b"deg" => Some(22u8),
                    b"rad" => Some(23u8),
                    b"grad" => Some(24u8),
                    b"Re" => Some(25u8),
                    b"Im" => Some(26u8),
                    b"conj" => Some(27u8),
                    b"arg" => Some(28u8),
                    _ => None,
                };
                let Some(function) = function else {
                    return SimpleEvaluation::Unsupported;
                };
                if operator_count + 2 > operators.len() {
                    return SimpleEvaluation::Unsupported;
                }
                operators[operator_count] = FUNCTION_BASE + function;
                operators[operator_count + 1] = b'(';
                operator_count += 2;
                position += 1;
                expect_value = true;
                last_was_value = false;
                continue;
            }
            let override_value = variable_override.and_then(|(variable, value)| {
                let matches = match identifier {
                    [name] if (b'A'..=b'F').contains(name) => *name == variable,
                    [name] if matches!(variable, b'x' | b'y' | b'z') => {
                        name.to_ascii_lowercase() == variable
                    }
                    _ => false,
                };
                if matches { Some(value) } else { None }
            });
            let value = if let Some(value) = override_value {
                value
            } else { match identifier {
                b"pi" | b"Pi" | b"PI" => Decimal::parse(
                    b"3.1415926535897932384626433832795").unwrap(),
                b"e" => Decimal::parse(
                    b"2.7182818284590452353602874713527").unwrap(),
                b"Ans" => {
                    if engine.decimal_valid_mask & DECIMAL_ANS_VALID == 0 ||
                        engine.complex_ans.imag != 0.0 {
                        return SimpleEvaluation::Unsupported;
                    }
                    engine.decimal_ans
                }
                [name] if (b'A'..=b'F').contains(name) => {
                    let index = (*name - b'A') as usize;
                    if engine.decimal_valid_mask & (DECIMAL_VARIABLE_VALID_BASE << index) == 0 {
                        return SimpleEvaluation::Unsupported;
                    }
                    engine.decimal_variable[index]
                }
                [name] if (*name == b'x' || *name == b'X') && has_x => {
                    let Some(value) = Decimal::from_f64(x) else {
                        return SimpleEvaluation::Unsupported;
                    };
                    value
                }
                [b'X' | b'x'] => {
                    if engine.decimal_valid_mask & DECIMAL_EXTRA_VALID_BASE == 0 {
                        return SimpleEvaluation::Unsupported;
                    }
                    engine.decimal_extra_variable[0]
                }
                [b'Y' | b'y'] => {
                    if engine.decimal_valid_mask & (DECIMAL_EXTRA_VALID_BASE << 1) == 0 {
                        return SimpleEvaluation::Unsupported;
                    }
                    engine.decimal_extra_variable[1]
                }
                [b'Z' | b'z' | b'M'] => {
                    if engine.decimal_valid_mask & (DECIMAL_EXTRA_VALID_BASE << 2) == 0 {
                        return SimpleEvaluation::Unsupported;
                    }
                    engine.decimal_extra_variable[2]
                }
                _ => return SimpleEvaluation::Unsupported,
            }};
            if cw_range && !value.is_within_cw_range() {
                return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
            }
            values[value_count] = value;
            value_count += 1;
            expect_value = false;
            last_was_value = true;
            continue;
        }
        if matches!(byte, b'+' | b'-' | b'*' | b'/' | b'^') {
            if expect_value {
                if byte == b'+' {
                    position += 1;
                    continue;
                }
                if byte != b'-' || operator_count == operators.len() {
                    return SimpleEvaluation::Unsupported;
                }
                operators[operator_count] = NEGATE;
                operator_count += 1;
                position += 1;
                continue;
            }
            if !push_operator(&mut values, &mut value_count, &mut operators,
                &mut operator_count, byte,
                (engine.display_settings.output & 0x03) != 1 &&
                (engine.display_settings.output & 0x03) != 3,
                engine.angle, cw_range) {
                return SimpleEvaluation::Unsupported;
            }
            position += 1;
            expect_value = true;
            last_was_value = false;
            continue;
        }
        return SimpleEvaluation::Unsupported;
    }
    if expect_value || value_count == 0 {
        return SimpleEvaluation::Unsupported;
    }
    while operator_count != 0 {
        operator_count -= 1;
        if operators[operator_count] == b'(' {
            return SimpleEvaluation::Unsupported;
        }
        if let Some(error) = reduce_simple(&mut values, &mut value_count,
            operators[operator_count], engine.angle, cw_range) {
            return SimpleEvaluation::Error(error);
        }
    }
    if value_count != 1 {
        return SimpleEvaluation::Unsupported;
    }
    if cw_range && !values[0].is_within_cw_range() {
        return SimpleEvaluation::Error(CalcStatus::ErrorOverflow);
    }
    SimpleEvaluation::Value(values[0])
}

/// Returns `Some(false)` only when a numeric literal is outside the CW
/// exponent range. `None` leaves malformed or otherwise unsupported literal
/// syntax to the regular parser, which supplies the user-facing syntax error.
pub fn cw_literal_ranges_valid(expression: &[u8]) -> Option<bool> {
    let mut position = 0usize;
    while position < expression.len() {
        if !expression[position].is_ascii_digit()
            && !(expression[position] == b'.'
                && position + 1 < expression.len()
                && expression[position + 1].is_ascii_digit())
        {
            position += 1;
            continue;
        }
        let start = position;
        let mut decimal = false;
        while position < expression.len() {
            match expression[position] {
                b'0'..=b'9' => position += 1,
                b'.' if !decimal => { decimal = true; position += 1; }
                _ => break,
            }
        }
        if position < expression.len()
            && (expression[position] == b'e' || expression[position] == b'E')
        {
            position += 1;
            if position < expression.len()
                && (expression[position] == b'+' || expression[position] == b'-')
            {
                position += 1;
            }
            let exponent_start = position;
            while position < expression.len() && expression[position].is_ascii_digit() {
                position += 1;
            }
            if exponent_start == position {
                return None;
            }
        }
        let Some(value) = Decimal::parse(&expression[start..position]) else {
            return None;
        };
        if !value.is_within_cw_range() {
            return Some(false);
        }
    }
    Some(true)
}

fn precedence(operator: u8) -> u8 {
    match operator {
        b'+' | b'-' => 1,
        PERMUTATION | COMBINATION => 2,
        b'*' | b'/' => 3,
        NEGATE => 4,
        b'^' => 5,
        _ => 0,
    }
}

const NEGATE: u8 = 1;
const PERMUTATION: u8 = 160;
const COMBINATION: u8 = 161;

fn push_operator(
    values: &mut [Decimal; 48],
    value_count: &mut usize,
    operators: &mut [u8; 64],
    operator_count: &mut usize,
    operator: u8,
    power_right_associative: bool,
    angle: CalcAngle,
    cw_range: bool,
) -> bool {
    while *operator_count != 0 && operators[*operator_count - 1] != b'(' {
        let top = operators[*operator_count - 1];
        if precedence(top) < precedence(operator) ||
            (precedence(top) == precedence(operator) &&
             operator == b'^' && power_right_associative) {
            break;
        }
        *operator_count -= 1;
        if reduce_simple(values, value_count, top, angle, cw_range).is_some() {
            return false;
        }
    }
    if *operator_count == operators.len() {
        return false;
    }
    operators[*operator_count] = operator;
    *operator_count += 1;
    true
}

fn reduce_simple(values: &mut [Decimal; 48], count: &mut usize,
                 operator: u8, angle: CalcAngle, cw_range: bool) -> Option<CalcStatus> {
    if operator == NEGATE {
        if *count == 0 { return Some(CalcStatus::ErrorSyntax); }
        values[*count - 1] = values[*count - 1].negate();
        return None;
    }
    if (128..=156).contains(&operator) {
        if *count == 0 { return Some(CalcStatus::ErrorSyntax); }
        let input = values[*count - 1];
        let result = match operator - 128 {
            0 => input.square_root(),
            1 => input.cube_root(),
            2 => Some(input.absolute()),
            3 => input.exponential(),
            4 => input.natural_log(),
            5 => {
                let ln_ten = Decimal::parse(
                    b"2.3025850929940456840179914546844").unwrap();
                input.natural_log().and_then(|value| value.divide(ln_ten))
            }
            6 => input.trig(angle, 0),
            7 => input.trig(angle, 1),
            8 => input.trig(angle, 2),
            9 => input.hyperbolic(0),
            10 => input.hyperbolic(1),
            11 => input.hyperbolic(2),
            12 => input.inverse_trig(0, angle),
            13 => input.inverse_trig(1, angle),
            14 => input.inverse_trig(2, angle),
            15 => input.inverse_hyperbolic(0),
            16 => input.inverse_hyperbolic(1),
            17 => input.inverse_hyperbolic(2),
            18 => input.integral_part(false),
            19 => input.integral_part(true),
            20 => input.subtract(input.truncated()),
            21 => match input.factorial() {
                Ok(value) => Some(value),
                Err(error) => return Some(error),
            },
            22 => input.convert_angle(0, angle),
            23 => input.convert_angle(1, angle),
            24 => input.convert_angle(2, angle),
            25 | 27 => Some(input),
            26 => Some(Decimal::ZERO),
            28 if input.is_zero() || input.sign == 1 => Some(Decimal::ZERO),
            28 if angle == CalcAngle::Deg => Some(Decimal::from_i64(180)),
            28 if angle == CalcAngle::Gra => Some(Decimal::from_i64(200)),
            28 => Decimal::parse(b"3.1415926535897932384626433832795"),
            _ => return Some(CalcStatus::ErrorSyntax),
        };
        let Some(mut result) = result else {
            return Some(if operator == 131 { CalcStatus::ErrorOverflow }
                else { CalcStatus::ErrorDomain });
        };
        if result.round_precision(DECIMAL_CW_DIGITS).is_none() {
            return Some(CalcStatus::ErrorOverflow);
        }
        if cw_range && !result.is_within_cw_range() {
            return Some(CalcStatus::ErrorOverflow);
        }
        values[*count - 1] = result;
        return None;
    }
    if operator == PERMUTATION || operator == COMBINATION {
        if *count < 2 { return Some(CalcStatus::ErrorSyntax); }
        let Some(n) = values[*count - 2].integer_value() else {
            return Some(CalcStatus::ErrorDomain);
        };
        let Some(r) = values[*count - 1].integer_value() else {
            return Some(CalcStatus::ErrorDomain);
        };
        if n < 0 || r < 0 || r > n {
            return Some(CalcStatus::ErrorDomain);
        }
        let terms = if operator == COMBINATION { r.min(n - r) } else { r };
        let mut result = Decimal::from_i64(1);
        for index in 1..=terms {
            let factor = n - terms + index;
            let Some(product) = result.multiply(Decimal::from_i64(factor as i64)) else {
                return Some(CalcStatus::ErrorOverflow);
            };
            result = if operator == COMBINATION {
                let Some(quotient) = product.divide(Decimal::from_i64(index as i64)) else {
                    return Some(CalcStatus::ErrorOverflow);
                };
                quotient
            } else {
                product
            };
        }
        if result.round_precision(DECIMAL_CW_DIGITS).is_none() {
            return Some(CalcStatus::ErrorOverflow);
        }
        if cw_range && !result.is_within_cw_range() {
            return Some(CalcStatus::ErrorOverflow);
        }
        *count -= 1;
        values[*count - 1] = result;
        return None;
    }
    if *count < 2 { return Some(CalcStatus::ErrorSyntax); }
    let right = values[*count - 1];
    let left = values[*count - 2];
    let mut result = match operator {
        b'+' => left.add(right),
        b'-' => left.subtract(right),
        b'*' => left.multiply(right),
        b'/' if right.is_zero() => return Some(CalcStatus::ErrorDivideByZero),
        b'/' => left.divide(right),
        b'^' => {
            if left.is_zero() && right.sign == 2 {
                return Some(CalcStatus::ErrorDivideByZero);
            }
            if left.sign == 2 && right.integer_value().is_none() {
                return Some(CalcStatus::ErrorDomain);
            }
            left.real_power(right)
        }
        _ => return Some(CalcStatus::ErrorSyntax),
    };
    let Some(mut result) = result.take() else {
        return Some(CalcStatus::ErrorOverflow);
    };
    if result.round_precision(DECIMAL_CW_DIGITS).is_none() {
        return Some(CalcStatus::ErrorOverflow);
    }
    if cw_range && !result.is_within_cw_range() {
        return Some(CalcStatus::ErrorOverflow);
    }
    *count -= 1;
    values[*count - 1] = result;
    None
}

fn compare_digits(left: &[u8; DECIMAL_DIGITS], right: &[u8; DECIMAL_DIGITS]) -> core::cmp::Ordering {
    left.iter().cmp(right.iter())
}

fn compare_extended_digits<const N: usize>(left: &[u8; N], right: &[u8; N]) -> core::cmp::Ordering {
    left.iter().cmp(right.iter())
}

fn subtract_extended_digits<const N: usize>(left: &mut [u8; N], right: &[u8; N]) {
    let mut borrow = 0i16;
    for index in (0..N).rev() {
        let difference = left[index] as i16 - right[index] as i16 - borrow;
        if difference < 0 {
            left[index] = (difference + 10) as u8;
            borrow = 1;
        } else {
            left[index] = difference as u8;
            borrow = 0;
        }
    }
}

fn shift_decimal_left(value: &mut [u8; DECIMAL_DIGITS + 1]) {
    value.copy_within(1.., 0);
    value[DECIMAL_DIGITS] = 0;
}

fn write_byte(output: &mut [u8], used: &mut usize, byte: u8) -> Option<()> {
    if *used + 1 >= output.len() {
        return None;
    }
    output[*used] = byte;
    *used += 1;
    Some(())
}

#[cfg(test)]
mod tests {
    use super::*;

    // The original full-length multiplication and repeated-subtraction division
    // are kept here as an independent arithmetic reference.
    fn legacy_multiply(left: Decimal, right: Decimal) -> Option<Decimal> {
        if left.is_zero() || right.is_zero() {
            return Some(Decimal::ZERO);
        }
        let mut product = [0u8; DECIMAL_DIGITS * 2];
        for i in (0..DECIMAL_DIGITS).rev() {
            let mut carry = 0u16;
            for j in (0..DECIMAL_DIGITS).rev() {
                let index = i + j + 1;
                let value = u16::from(product[index])
                    + u16::from(left.digits[i]) * u16::from(right.digits[j])
                    + carry;
                product[index] = (value % 10) as u8;
                carry = value / 10;
            }
            let mut index = i;
            while carry != 0 {
                let value = u16::from(product[index]) + carry;
                product[index] = (value % 10) as u8;
                carry = value / 10;
                if index == 0 {
                    break;
                }
                index -= 1;
            }
        }
        let first = product.iter().position(|&digit| digit != 0)?;
        let exponent = i32::from(left.exponent) + i32::from(right.exponent) + 1 - first as i32;
        if !(-99..=99).contains(&exponent) {
            return None;
        }
        let mut result = Decimal::ZERO;
        result.sign = if left.sign == right.sign { 1 } else { 2 };
        result.exponent = exponent as i16;
        result.digits.copy_from_slice(&product[first..first + DECIMAL_DIGITS]);
        result.round_working_precision()?;
        Some(result)
    }

    fn legacy_divide(left: Decimal, right: Decimal) -> Option<Decimal> {
        if right.is_zero() {
            return None;
        }
        if left.is_zero() {
            return Some(Decimal::ZERO);
        }
        let mut remainder = [0; DECIMAL_DIGITS + 1];
        let mut divisor = [0; DECIMAL_DIGITS + 1];
        remainder[1..].copy_from_slice(&left.digits);
        divisor[1..].copy_from_slice(&right.digits);
        let mut exponent = i32::from(left.exponent) - i32::from(right.exponent);
        if compare_extended_digits(&remainder, &divisor).is_lt() {
            shift_decimal_left(&mut remainder);
            exponent -= 1;
        }
        if !(-99..=99).contains(&exponent) {
            return None;
        }
        let mut result = Decimal::ZERO;
        result.sign = if left.sign == right.sign { 1 } else { 2 };
        result.exponent = exponent as i16;
        for digit in &mut result.digits {
            while !compare_extended_digits(&remainder, &divisor).is_lt() {
                subtract_extended_digits(&mut remainder, &divisor);
                *digit += 1;
            }
            shift_decimal_left(&mut remainder);
        }
        result.round_working_precision()?;
        Some(result)
    }

    #[test]
    fn optimized_arithmetic_matches_full_decimal_results() {
        let mut seed = 0x2784_b2c9u32;
        let mut next = || {
            seed = seed.wrapping_mul(1664525).wrapping_add(1013904223);
            seed >> 16
        };
        let mut value = |length: usize| {
            let mut decimal = Decimal::ZERO;
            if length != 0 {
                decimal.sign = (next() % 2 + 1) as u8;
                decimal.exponent = (next() % 199) as i16 - 99;
                decimal.digits[0] = (next() % 9 + 1) as u8;
                for digit in &mut decimal.digits[1..length] {
                    *digit = (next() % 10) as u8;
                }
            }
            decimal
        };
        let minimum = Decimal::parse(b"1e-99").unwrap();
        let maximum = Decimal::parse(b"9.999999999e99").unwrap();
        for i in 0..4096 {
            let lengths = [0, 1, 2, 4, 7, 8, 9, 18, 36];
            let left = value(lengths[i % lengths.len()]);
            let right = value(lengths[(i / lengths.len()) % lengths.len()]);
            assert_eq!(left.multiply(right), legacy_multiply(left, right));
            assert_eq!(left.divide(right), legacy_divide(left, right));
            assert_eq!(left.is_within_cw_range(), left.is_zero() ||
                (!left.compare_magnitude(minimum).is_lt() &&
                 !left.compare_magnitude(maximum).is_gt()));
        }
        for literal in [b"9.999999999e99".as_slice(), b"9.9999999991e99"] {
            let value = Decimal::parse(literal).unwrap();
            assert_eq!(value.is_within_cw_range(), literal == b"9.999999999e99");
            assert_eq!(value.negate().is_within_cw_range(), value.is_within_cw_range());
        }
        for (a, b) in [
            (b"1".as_slice(), b"2".as_slice()),
            (b"1", b"3"),
            (b"1.00000000000000000000000000000000001", b"0.25"),
            (b"99.9999999999999999999999999999999999", b"99999999"),
        ] {
            let (a, b) = (Decimal::parse(a).unwrap(), Decimal::parse(b).unwrap());
            assert_eq!(a.divide(b), legacy_divide(a, b));
        }
    }

    #[test]
    #[ignore = "opt-in host microbenchmark"]
    fn basic_decimal_kernel_benchmark() {
        use core::hint::black_box;
        use std::time::{Duration, Instant};
        type Operation = fn(Decimal, Decimal) -> Option<Decimal>;
        let cases: [(&str, &[u8], &[u8], Operation, Operation); 3] = [
            ("12.34 * 56.78", b"12.34", b"56.78", legacy_multiply, Decimal::multiply),
            ("1 / 3", b"1", b"3", legacy_divide, Decimal::divide),
            ("123.456 / 0.25", b"123.456", b"0.25", legacy_divide, Decimal::divide),
        ];
        fn measure(operation: Operation, a: Decimal, b: Decimal) -> Duration {
            let start = Instant::now();
            for _ in 0..10_000 {
                black_box(operation(black_box(a), black_box(b)));
            }
            start.elapsed()
        }
        for (label, a, b, legacy, optimized) in cases {
            let a = Decimal::parse(a).unwrap();
            let b = Decimal::parse(b).unwrap();
            let mut before = [Duration::ZERO; 5];
            let mut after = before;
            for (old, new) in before.iter_mut().zip(&mut after) {
                *old = measure(legacy, a, b);
                *new = measure(optimized, a, b);
            }
            before.sort_unstable();
            after.sort_unstable();
            std::println!("{label}: {:?} -> {:?} per 10,000 operations", before[2], after[2]);
        }
    }

    fn text(value: Decimal) -> std::string::String {
        let mut buffer = [0u8; 64];
        let length = value.format_scientific(&mut buffer).unwrap();
        std::string::String::from_utf8(buffer[..length].to_vec()).unwrap()
    }

    #[test]
    fn parses_decimal_and_scientific_notation() {
        assert_eq!(text(Decimal::parse(b"-123.45").unwrap()), "-1.2345e+2");
        assert_eq!(text(Decimal::parse(b"1.25E-1").unwrap()), "1.25e-1");
        assert_eq!(text(Decimal::parse(b".0005").unwrap()), "5e-4");
        assert_eq!(Decimal::parse(b"1e100"), None);
    }

    #[test]
    fn compact_decimal_round_trip_and_canonical_validation() {
        for source in [
            b"0".as_slice(),
            b"-1.2345678901234567890123456789012e-99".as_slice(),
            b"9.999999999e99".as_slice(),
        ] {
            let value = Decimal::parse(source).unwrap();
            let compact = value.to_compact().unwrap();
            assert_eq!(Decimal::from_compact(compact), Some(value));
        }
        let mut invalid_bcd = Decimal::from_i64(1).to_compact().unwrap();
        invalid_bcd.digits_bcd[0] = 0xfa;
        assert!(Decimal::from_compact(invalid_bcd).is_none());
        let mut noncanonical_zero = CalcDecimalCompact::ZERO;
        noncanonical_zero.exponent = 1;
        assert!(Decimal::from_compact(noncanonical_zero).is_none());
    }

    #[test]
    fn arithmetic_retains_digits_lost_by_binary_float() {
        let large = Decimal::parse(b"1e25").unwrap();
        let one = Decimal::parse(b"1").unwrap();
        assert_eq!(text(large.add(one).unwrap().subtract(large).unwrap()), "1e+0");
        let separated = Decimal::parse(b"1e40").unwrap();
        assert_eq!(text(separated.add(one).unwrap()), "1e+40");
        assert_eq!(text(one.add(separated).unwrap()), "1e+40");
        assert_eq!(text(
            Decimal::parse(b"0.1").unwrap()
                .add(Decimal::parse(b"0.2").unwrap())
                .unwrap()
        ), "3e-1");
    }

    #[test]
    fn magnitude_comparison_orders_zero_and_nonzero_values() {
        let zero = Decimal::ZERO;
        let tiny = Decimal::parse(b"1e-99").unwrap();
        let unit = Decimal::from_i64(1);
        assert_eq!(zero.compare_magnitude(zero), core::cmp::Ordering::Equal);
        assert_eq!(zero.compare_magnitude(tiny), core::cmp::Ordering::Less);
        assert_eq!(tiny.compare_magnitude(zero), core::cmp::Ordering::Greater);
        assert_eq!(tiny.negate().compare_magnitude(tiny), core::cmp::Ordering::Equal);
        assert_eq!(unit.compare_magnitude(tiny), core::cmp::Ordering::Greater);
    }

    #[test]
    fn multiply_divide_and_integer_power() {
        let left = Decimal::parse(b"1.2345678901234567890123456789").unwrap();
        let right = Decimal::parse(b"9.876543210987654321").unwrap();
        assert_eq!(text(left.multiply(right).unwrap()), "1.2193263113702179522496570642237e+1");
        assert_eq!(text(Decimal::from_i64(1).divide(Decimal::from_i64(3)).unwrap()),
                   "3.3333333333333333333333333333333e-1");
        assert_eq!(text(Decimal::from_i64(2).integer_power(10).unwrap()), "1.024e+3");
        assert_eq!(Decimal::from_i64(2).integer_power(-3).unwrap().to_f64(), 0.125);
        assert_eq!(text(Decimal::from_i64(362_880).multiply(Decimal::from_i64(10)).unwrap()),
                   "3.6288e+6");
        let mut factorial = Decimal::from_i64(1);
        for factor in 2..=10 {
            factorial = factorial.multiply(Decimal::from_i64(factor)).unwrap();
        }
        assert_eq!(text(factorial), "3.6288e+6");
    }

    #[test]
    fn f64_bridge_retains_round_trip_precision() {
        let value = 1.234_567_890_123_456_7e24;
        assert_eq!(Decimal::from_f64(value).unwrap().to_f64(), value);
    }

    #[test]
    fn simple_expression_path_preserves_cancellation_and_state_values() {
        let mut engine = core::mem::MaybeUninit::<CalculatorEngine>::uninit();
        unsafe {
            crate::api::calculator_engine_init(engine.as_mut_ptr());
            let mut engine = engine.assume_init();
            let first = evaluate_simple(b"1e20+1-1e20", &engine, false, 0.0);
            let SimpleEvaluation::Value(first) = first else { panic!("decimal evaluation failed") };
            assert_eq!(first.to_f64(), 1.0);
            engine.decimal_variable[0] = Decimal::parse(b"1e20").unwrap();
            engine.decimal_valid_mask |= DECIMAL_VARIABLE_VALID_BASE;
            let second = evaluate_simple(b"A+1-1e20", &engine, false, 0.0);
            let SimpleEvaluation::Value(second) = second else { panic!("decimal variable evaluation failed") };
            assert_eq!(second.to_f64(), 1.0);
            let original_a = engine.decimal_variable[0];
            let original_mask = engine.decimal_valid_mask;
            let SimpleEvaluation::Value(overridden_a) = evaluate_simple_cw_variable(
                b"A^2+1", &engine, b'A', Decimal::from_i64(3)) else {
                    panic!("decimal solve variable override failed")
                };
            assert_eq!(overridden_a, Decimal::from_i64(10));
            assert_eq!(engine.decimal_variable[0], original_a);
            assert_eq!(engine.decimal_valid_mask, original_mask);
            let SimpleEvaluation::Value(nested_override) = evaluate_simple_cw_variable(
                b"sqrt(A^2)+1", &engine, b'A', Decimal::from_i64(3)) else {
                    panic!("decimal nested solve variable override failed")
                };
            assert_eq!(nested_override, Decimal::from_i64(4));
            let SimpleEvaluation::Value(overridden_y) = evaluate_simple_cw_variable(
                b"y+1", &engine, b'y', Decimal::from_i64(3)) else {
                    panic!("decimal extra-variable override failed")
                };
            assert_eq!(overridden_y, Decimal::from_i64(4));
            let factorial_cancellation = evaluate_simple(
                b"1e22+10!-1e22", &engine, false, 0.0);
            let SimpleEvaluation::Value(factorial_cancellation) = factorial_cancellation else {
                panic!("decimal factorial expression failed")
            };
            assert_eq!(text(factorial_cancellation), "3.6288e+6");
            let ten_factorial = evaluate_simple(b"10!", &engine, false, 0.0);
            let SimpleEvaluation::Value(ten_factorial) = ten_factorial else {
                panic!("decimal factorial failed: {:?}", ten_factorial)
            };
            assert_eq!(text(ten_factorial), "3.6288e+6");
            for (expression, expected) in [
                (b"5nPr2".as_slice(), 20.0),
                (b"5 nCr 2".as_slice(), 10.0),
                (b"5 nPr 2+5 nCr 2".as_slice(), 30.0),
                (b"5 nCr 0".as_slice(), 1.0),
            ] {
                let SimpleEvaluation::Value(value) =
                    evaluate_simple(expression, &engine, false, 0.0) else {
                        panic!("decimal permutation/combination failed: {}",
                            core::str::from_utf8(expression).unwrap())
                    };
                assert_eq!(value.to_f64(), expected);
            }
            assert_eq!(evaluate_simple(b"5 nPr 6", &engine, false, 0.0),
                SimpleEvaluation::Error(CalcStatus::ErrorDomain));
            for (expression, expected) in [
                (b"GCD(24,36)".as_slice(), 12.0),
                (b"LCM(4,6)".as_slice(), 12.0),
                (b"GCD(LCM(4,6),GCD(12,18))".as_slice(), 6.0),
                (b"1e20+GCD(24,36)-1e20".as_slice(), 12.0),
            ] {
                let SimpleEvaluation::Value(value) =
                    evaluate_simple(expression, &engine, false, 0.0) else {
                        panic!("decimal GCD/LCM failed: {}",
                            core::str::from_utf8(expression).unwrap())
                    };
                assert_eq!(value.to_f64(), expected);
            }
            assert_eq!(evaluate_simple(b"GCD(0,0)", &engine, false, 0.0),
                SimpleEvaluation::Error(CalcStatus::ErrorDomain));
            assert_eq!(evaluate_simple_cw(
                b"log(1e99*1e99,1e99)", &engine, false, 0.0),
                SimpleEvaluation::Error(CalcStatus::ErrorOverflow));
            let decimal_node = [Decimal::parse(b"12.5").unwrap()];
            let dms_node_expression = [
                b'd', b'm', b's', b'(', 0x1d, 1, b',', b'0', b',', b'0', b')'];
            assert_eq!(evaluate_simple_cw_decimal_result_nodes(
                &dms_node_expression, &engine, decimal_node.as_ptr(), 1),
                SimpleEvaluation::Value(decimal_node[0]));
            let logarithm_node = [Decimal::from_i64(1000)];
            let log_node_expression = [
                b'l', b'o', b'g', b'(', b'1', b'0', b',', 0x1d, 1, b')'];
            assert_eq!(evaluate_simple_cw_decimal_result_nodes(
                &log_node_expression, &engine, logarithm_node.as_ptr(), 1),
                SimpleEvaluation::Value(Decimal::from_i64(3)));
            let constant_id_node = [Decimal::from_i64(3)];
            let constant_node_expression = [b'c', b'o', b'n', b's', b't',
                b'(', 0x1d, 1, b')'];
            assert_eq!(evaluate_simple_cw_decimal_result_nodes(
                &constant_node_expression, &engine, constant_id_node.as_ptr(), 1),
                SimpleEvaluation::Value(Decimal::from_i64(299_792_458)));
            let conversion_nodes = [Decimal::parse(b"1.25").unwrap(), Decimal::from_i64(1)];
            let conversion_node_expression = [b'c', b'o', b'n', b'v', b'(',
                0x1d, 1, b',', 0x1d, 2, b')'];
            assert_eq!(evaluate_simple_cw_decimal_result_nodes(
                &conversion_node_expression, &engine, conversion_nodes.as_ptr(), 2),
                SimpleEvaluation::Value(Decimal::parse(b"3.175").unwrap()));
            let mod_node_expression = [
                b'm', b'o', b'd', b'(', 0x1d, 1, b',', b'2', b')'];
            assert_eq!(evaluate_simple_cw_decimal_result_nodes(
                &mod_node_expression, &engine, decimal_node.as_ptr(), 1),
                SimpleEvaluation::Value(Decimal::parse(b"0.5").unwrap()));
            let rnd_node_expression = [
                b'R', b'n', b'd', b'(', 0x1d, 1, b',', b'0', b')'];
            assert_eq!(evaluate_simple_cw_decimal_result_nodes(
                &rnd_node_expression, &engine, decimal_node.as_ptr(), 1),
                SimpleEvaluation::Value(Decimal::from_i64(13)));
            let integer_node = [Decimal::from_i64(12)];
            let gcd_node_expression = [
                b'G', b'C', b'D', b'(', b'2', b'4', b',', 0x1d, 1, b')'];
            assert_eq!(evaluate_simple_cw_decimal_result_nodes(
                &gcd_node_expression, &engine, integer_node.as_ptr(), 1),
                SimpleEvaluation::Value(integer_node[0]));
            let lcm_node_expression = [
                b'L', b'C', b'M', b'(', b'4', b',', 0x1d, 1, b')'];
            assert_eq!(evaluate_simple_cw_decimal_result_nodes(
                &lcm_node_expression, &engine, integer_node.as_ptr(), 1),
                SimpleEvaluation::Value(Decimal::from_i64(12)));
            assert_eq!(evaluate_simple(b"dms(1,60,0)", &engine, false, 0.0),
                SimpleEvaluation::Error(CalcStatus::ErrorDomain));
            assert_eq!(evaluate_simple(b"root(2,-4)", &engine, false, 0.0),
                SimpleEvaluation::Error(CalcStatus::ErrorDomain));
            engine.display_settings.number_format = 3;
            let SimpleEvaluation::Value(rnd_fix) = evaluate_simple(
                b"Rnd(10/3)*3", &engine, false, 0.0) else {
                    panic!("Fix Rnd evaluation failed")
                };
            assert_eq!(rnd_fix.to_f64(), 9.999);
            engine.display_settings.number_format = 12;
            let SimpleEvaluation::Value(rnd_sci) = evaluate_simple(
                b"Rnd(10/3)*3", &engine, false, 0.0) else {
                    panic!("Sci Rnd evaluation failed")
                };
            assert_eq!(rnd_sci.to_f64(), 9.99);
            assert_eq!(evaluate_simple(b"Rnd(1.5,0)", &engine, false, 0.0),
                SimpleEvaluation::Value(Decimal::from_i64(2)));
            assert_eq!(evaluate_simple(b"Rnd(1.5,10)", &engine, false, 0.0),
                SimpleEvaluation::Error(CalcStatus::ErrorArgument));
            let SimpleEvaluation::Value(sin30) =
                evaluate_simple(b"sin(30)", &engine, false, 0.0) else {
                    panic!("decimal trigonometric evaluation failed")
                };
            assert_eq!(sin30.to_f64(), 0.5);
            engine.angle = CalcAngle::Rad;
            let SimpleEvaluation::Value(sin_half_pi) = evaluate_simple(
                b"sin(pi/2)", &engine, false, 0.0) else {
                    panic!("decimal radian evaluation failed")
                };
            assert!((sin_half_pi.to_f64() - 1.0).abs() < 1.0e-14);
            engine.angle = CalcAngle::Gra;
            let SimpleEvaluation::Value(cos_hundred_grad) = evaluate_simple(
                b"cos(100)", &engine, false, 0.0) else {
                    panic!("decimal gradian evaluation failed")
                };
            assert!(cos_hundred_grad.to_f64().abs() < 1.0e-14);
            engine.angle = CalcAngle::Deg;
            for (expression, expected) in [
                (b"cos(60)".as_slice(), 0.5),
                (b"tan(45)".as_slice(), 1.0),
                (b"sinh(0)".as_slice(), 0.0),
                (b"cosh(0)".as_slice(), 1.0),
                (b"tanh(0)".as_slice(), 0.0),
            ] {
                let SimpleEvaluation::Value(value) =
                    evaluate_simple(expression, &engine, false, 0.0) else {
                        panic!("decimal trig/hyperbolic evaluation failed")
                    };
                assert!((value.to_f64() - expected).abs() < 1.0e-13,
                    "{} != {}", value.to_f64(), expected);
            }
            let math_mode = evaluate_simple(b"2^3!", &engine, false, 0.0);
            let SimpleEvaluation::Value(math_mode) = math_mode else {
                panic!("MathI power/factorial evaluation failed")
            };
            assert_eq!(math_mode.to_f64(), 64.0);
            engine.display_settings.output = 1;
            let line_factorial = evaluate_simple(b"2^3!", &engine, false, 0.0);
            let SimpleEvaluation::Value(line_factorial) = line_factorial else {
                panic!("LineI power/factorial evaluation failed")
            };
            assert_eq!(line_factorial.to_f64(), 40320.0);
            let line_mode = evaluate_simple(b"2^3^2", &engine, false, 0.0);
            let SimpleEvaluation::Value(line_mode) = line_mode else {
                panic!("line-mode decimal evaluation failed")
            };
            assert_eq!(line_mode.to_f64(), 64.0);
            assert_eq!(evaluate_simple(b"1/0", &engine, false, 0.0),
                       SimpleEvaluation::Error(CalcStatus::ErrorDivideByZero));
            let square = evaluate_simple(b"2^100", &engine, false, 0.0);
            let SimpleEvaluation::Value(square) = square else {
                panic!("large integer power failed")
            };
            assert_eq!(square.to_f64(), 1.2676506002282294e30);
            assert_eq!(evaluate_simple(b"0^-1", &engine, false, 0.0),
                       SimpleEvaluation::Error(CalcStatus::ErrorDivideByZero));
            assert_eq!(evaluate_simple(b"0^-0.5", &engine, false, 0.0),
                       SimpleEvaluation::Error(CalcStatus::ErrorDivideByZero));
            for (expression, expected) in [
                (b"sqrt(2)".as_slice(), crate::cmath::c_sqrt(2.0)),
                (b"cbrt(27)".as_slice(), 3.0),
                (b"exp(ln(2))".as_slice(), 2.0),
                (b"log(100)".as_slice(), 2.0),
                (b"log(2,8)".as_slice(), 3.0),
                (b"logbase(10,1000)".as_slice(), 3.0),
                (b"deg(180)".as_slice(), 180.0),
                (b"rad(pi)".as_slice(), 180.0),
                (b"grad(200)".as_slice(), 180.0),
                (b"mod(5.5,2)".as_slice(), 1.5),
                (b"mod(-5.5,2)".as_slice(), -1.5),
                (b"mod(5,-2)".as_slice(), 1.0),
                (b"mod(1e20+1,3)".as_slice(), 2.0),
                (b"2^0.5".as_slice(), crate::cmath::c_sqrt(2.0)),
                (b"4^-0.5".as_slice(), 0.5),
                (b"0^0.5".as_slice(), 0.0),
                (b"asin(0.5)".as_slice(), 30.0),
                (b"acos(0.5)".as_slice(), 60.0),
                (b"atan(1)".as_slice(), 45.0),
                (b"atan(2)".as_slice(), crate::cmath::c_atan(2.0) * 180.0 /
                    crate::cmath::M_PI),
                (b"asinh(1)".as_slice(), crate::cmath::c_asinh(1.0)),
                (b"acosh(2)".as_slice(), crate::cmath::c_acosh(2.0)),
                (b"atanh(0.5)".as_slice(), crate::cmath::c_atanh(0.5)),
                (b"Int(-1.5)".as_slice(), -1.0),
                (b"Intg(-1.5)".as_slice(), -2.0),
                (b"Frac(-1.5)".as_slice(), -0.5),
                (b"Int(1.9)".as_slice(), 1.0),
                (b"Intg(1.9)".as_slice(), 1.0),
                (b"Frac(1.9)".as_slice(), 0.9),
                (b"fact(10)".as_slice(), 3_628_800.0),
                (b"Abs(-12.5)".as_slice(), 12.5),
                (b"const(3)".as_slice(), 299_792_458.0),
                (b"const(36)".as_slice(), 6.02214076e23),
                (b"conv(1,1)".as_slice(), 2.54),
                (b"conv(2.54,2)".as_slice(), 1.0),
                (b"conv(36,23)".as_slice(), 10.0),
                (b"conv(10,24)".as_slice(), 36.0),
                (b"conv(4.1858,35)".as_slice(), 1.0),
                (b"conv(1,36)".as_slice(), 4.1858),
                (b"conv(32,39)".as_slice(), 0.0),
                (b"conv(0,40)".as_slice(), 32.0),
                (b"1e16+conv(1,1)-1e16".as_slice(), 2.54),
                (b"root(3,-8)".as_slice(), -2.0),
                (b"root(-3,8)".as_slice(), 0.5),
                (b"root(4,16)".as_slice(), 2.0),
                (b"root(2,2)".as_slice(), crate::cmath::c_sqrt(2.0)),
                (b"1e16+root(3,1728)-1e16".as_slice(), 12.0),
                (b"dms(12,30,0)".as_slice(), 12.5),
                (b"dms(-12,30,0)".as_slice(), -12.5),
                (b"mix(-2,1,3)".as_slice(), -2.0 - 1.0 / 3.0),
                (b"1e16+dms(0,0,43.2)-1e16".as_slice(), 0.012),
            ] {
                let value = evaluate_simple(expression, &engine, false, 0.0);
                let SimpleEvaluation::Value(value) = value else {
                    panic!("decimal scientific function failed: {} ({:?})",
                        core::str::from_utf8(expression).unwrap(), value)
                };
                assert!((value.to_f64() - expected).abs() < 1.0e-14,
                    "{} != {}", value.to_f64(), expected);
            }
            assert_eq!(evaluate_simple_cw(
                b"conv(9e99,1)", &engine, false, 0.0),
                SimpleEvaluation::Error(CalcStatus::ErrorOverflow));
            engine.angle = CalcAngle::Rad;
            let SimpleEvaluation::Value(angle_radians) =
                evaluate_simple(b"deg(180)", &engine, false, 0.0) else {
                    panic!("degree-to-radian conversion failed")
                };
            assert!((angle_radians.to_f64() - crate::cmath::M_PI).abs() < 1.0e-14);
        }
    }

    #[test]
    fn real_complex_projection_functions_preserve_decimal_values() {
        let mut engine = core::mem::MaybeUninit::<CalculatorEngine>::uninit();
        unsafe {
            crate::api::calculator_engine_init(engine.as_mut_ptr());
            let engine = engine.assume_init();
            let input = Decimal::parse(b"1.0000000000000000000001").unwrap();
            let source = "1.0000000000000000000001";

            for prefix in ["Re(", "conj("] {
                let mut formula = std::string::String::from(prefix);
                formula.push_str(&source);
                formula.push(')');
                let SimpleEvaluation::Value(value) = evaluate_simple(
                    formula.as_bytes(), &engine, false, 0.0) else {
                    panic!("decimal projection failed: {formula}")
                };
                assert_eq!(value, input);
            }
            assert_eq!(evaluate_simple(
                format!("Im({source})").as_bytes(), &engine, false, 0.0),
                SimpleEvaluation::Value(Decimal::ZERO));
            assert_eq!(evaluate_simple(b"arg(-2)", &engine, false, 0.0),
                SimpleEvaluation::Value(Decimal::from_i64(180)));

            let mut radians = engine;
            radians.angle = CalcAngle::Rad;
            assert_eq!(evaluate_simple(b"arg(-2)", &radians, false, 0.0),
                SimpleEvaluation::Value(Decimal::parse(
                    b"3.1415926535897932384626").unwrap()));
        }
    }
}
