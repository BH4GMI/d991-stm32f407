//! Conservative exact arithmetic: rational numbers, pi multiples and sums of
//! square roots. Unsupported operations fall back to the numerical evaluator;
//! decimal values are never guessed to be a nearby fraction or radical.
use crate::types::{CalcAngle, CalcStatus};
use core::ffi::c_char;
use core::fmt::{self, Write};

#[derive(Clone, Copy)]
struct Term {
    n: i64,
    d: i64,
    root: i64,
}
const ZERO: Term = Term {
    n: 0,
    d: 1,
    root: 1,
};
#[derive(Clone, Copy)]
struct Value {
    terms: [Term; 4],
    simplify: bool,
}
fn gcd(mut a: i64, mut b: i64) -> i64 {
    a = a.abs();
    b = b.abs();
    while b != 0 {
        let r = a % b;
        a = b;
        b = r;
    }
    a.max(1)
}
impl Term {
    fn new_mode(n: i64, d: i64, root: i64, simplify: bool) -> Option<Self> {
        if d == 0 || n.abs() > 1_000_000_000 || d.abs() > 1_000_000_000 {
            return None;
        }
        let g = (if simplify { gcd(n, d) } else { 1 }) * if d < 0 { -1 } else { 1 };
        Some(Self {
            n: n / g,
            d: d / g,
            root,
        })
    }
    fn mul(self, b: Self, simplify: bool) -> Option<Self> {
        if self.n == 0 || b.n == 0 {
            return Some(ZERO);
        }
        if self.root == 0 && b.root == 0 {
            return None;
        } // pi squared
        let mut root = self.root.checked_mul(b.root)?;
        let mut n = self.n.checked_mul(b.n)?;
        if self.root == 0 || b.root == 0 {
            if self.root > 1 || b.root > 1 {
                return None;
            }
            root = 0;
        } else {
            let common = gcd(self.root, b.root);
            n = n.checked_mul(common)?;
            root /= common * common;
        }
        Self::new_mode(n, self.d.checked_mul(b.d)?, root, simplify)
    }
}
impl Value {
    fn rational_mode(n: i64, d: i64, simplify: bool) -> Option<Self> {
        let mut result = Self { terms: [ZERO; 4], simplify };
        result.terms[0] = Term::new_mode(n, d, 1, simplify)?;
        Some(result)
    }
    fn term(t: Term, simplify: bool) -> Self {
        let mut v = Self { terms: [ZERO; 4], simplify };
        v.terms[0] = t;
        v
    }
    fn push(&mut self, t: Term) -> Option<()> {
        if t.n == 0 {
            return Some(());
        }
        for a in &mut self.terms {
            if a.n != 0 && a.root == t.root {
                *a = Term::new_mode(
                    a.n.checked_mul(t.d)?.checked_add(t.n.checked_mul(a.d)?)?,
                    a.d.checked_mul(t.d)?,
                    a.root,
                    self.simplify,
                )?;
                return Some(());
            }
        }
        for a in &mut self.terms {
            if a.n == 0 {
                *a = t;
                return Some(());
            }
        }
        None
    }
    fn add(mut self, b: Self, sign: i64) -> Option<Self> {
        for mut t in b.terms {
            t.n *= sign;
            self.push(t)?;
        }
        Some(self)
    }
    fn mul(self, b: Self) -> Option<Self> {
        let mut v = Self::rational_mode(0, 1, self.simplify)?;
        for a in self.terms {
            for b in b.terms {
                v.push(a.mul(b, self.simplify)?)?;
            }
        }
        Some(v)
    }
    fn div(self, b: Self) -> Option<Self> {
        let mut nonzero = b.terms.iter().filter(|t| t.n != 0);
        let a = *nonzero.next()?;
        if let Some(second) = nonzero.next() {
            if nonzero.next().is_some() || a.root == 0 || second.root == 0 {
                return None;
            }
            let mut conjugate = b;
            // A binomial in square roots is rationalized by conjugating one
            // radical term. Flipping both terms is only correct when one of
            // them is rational; with two different radicals it leaves a
            // spurious sqrt(u*v) term and loses an otherwise exact result.
            let radical = conjugate.terms.iter().rposition(|term| term.n != 0 && term.root > 1)?;
            for (index, term) in conjugate.terms.iter_mut().enumerate() {
                if index == radical {
                    term.n = -term.n;
                }
            }
            return self.mul(conjugate)?.div(b.mul(conjugate)?);
        }
        let inverse = if a.root == 0 {
            return None;
        } else {
            Term::new_mode(a.d, a.n.checked_mul(a.root)?, a.root, self.simplify)?
        };
        self.mul(Self::term(inverse, self.simplify))
    }
    fn integer(self) -> Option<i64> {
        if self.terms.iter().skip(1).any(|t| t.n != 0) {
            return None;
        }
        let t = self.terms[0];
        if t.n == 0 {
            return Some(0);
        }
        if t.root != 1 || t.d != 1 {
            return None;
        }
        Some(t.n)
    }

    fn power(self, exponent: i64) -> Option<Self> {
        if exponent.abs() > 24 {
            return None;
        }
        let simplify = self.simplify;
        let mut result = Self::rational_mode(1, 1, simplify)?;
        for _ in 0..exponent.abs() {
            result = result.mul(self)?;
        }
        if exponent < 0 {
            Self::rational_mode(1, 1, simplify)?.div(result)
        } else {
            Some(result)
        }
    }
    fn sqrt(self) -> Option<Self> {
        let t = self.terms[0];
        if self.terms.iter().skip(1).any(|t| t.n != 0) || t.root != 1 || t.n < 0 {
            return None;
        }
        let mut radicand = t.n.checked_mul(t.d)?;
        if radicand > 1_000_000_000 {
            return None;
        }
        let mut outside = 1i64;
        let mut p = 2i64;
        while p * p <= radicand {
            while radicand != 0 && radicand % (p * p) == 0 {
                radicand /= p * p;
                outside *= p;
            }
            p += 1;
        }
        if radicand == 0 {
            return Self::rational_mode(0, 1, self.simplify);
        }
        Some(Self::term(Term::new_mode(outside, t.d, radicand, self.simplify)?, self.simplify))
    }

    fn cbrt(self) -> Option<Self> {
        let t = self.terms[0];
        if self.terms.iter().skip(1).any(|t| t.n != 0) || t.root != 1 || t.d <= 0 {
            return None;
        }
        let numerator = exact_integer_cuberoot(t.n)?;
        let denominator = exact_integer_cuberoot(t.d)?;
        Self::rational_mode(numerator, denominator, self.simplify)
    }
}

fn exact_integer_cuberoot(value: i64) -> Option<i64> {
    if value == 0 {
        return Some(0);
    }
    let negative = value < 0;
    let magnitude = value.checked_abs()?;
    let mut low = 0i64;
    // All exact rational terms are bounded to 1e9, so 1001 safely brackets
    // every representable integer cube root without overflowing i64 mid^3.
    let mut high = magnitude.min(1_001);
    while low <= high {
        let middle = low + (high - low) / 2;
        let cube = middle.checked_mul(middle)?.checked_mul(middle)?;
        if cube == magnitude {
            return Some(if negative { -middle } else { middle });
        }
        if cube < magnitude {
            low = middle + 1;
        } else {
            high = middle - 1;
        }
    }
    None
}

/// Recognizes sums and differences whose operands are DMS angle literals,
/// optionally grouped and signed. Other arithmetic and function calls are
/// deliberately excluded so presentation does not imply dimensional rules.
pub fn is_dms_angle_sum(text: &[u8]) -> bool {
    if text.is_empty() || text.len() > 191 { return false; }
    let mut position = 0usize;
    let mut depth = 0usize;
    let mut expect_operand = true;
    let mut found_dms = false;
    while position < text.len() {
        let byte = text[position];
        if byte.is_ascii_whitespace() { position += 1; continue; }
        if byte == b'+' || byte == b'-' {
            if !expect_operand { expect_operand = true; }
            position += 1;
            continue;
        }
        if byte == b'(' {
            if !expect_operand { return false; }
            depth += 1;
            position += 1;
            continue;
        }
        if byte == b')' {
            if expect_operand || depth == 0 { return false; }
            depth -= 1;
            position += 1;
            continue;
        }
        if text[position..].starts_with(b"dms(") {
            if !expect_operand { return false; }
            if position != 0 && (text[position - 1].is_ascii_alphanumeric() ||
                                text[position - 1] == b'_') { return false; }
            let mut nested = 1usize;
            let mut commas = 0u8;
            position += 4;
            while position < text.len() && nested != 0 {
                match text[position] {
                    b'(' => nested += 1,
                    b')' => nested -= 1,
                    b',' => commas = commas.saturating_add(1),
                    b'0'..=b'9' | b'.' | b'+' | b'-' | b'e' | b'E' => {},
                    byte if byte.is_ascii_whitespace() => {},
                    _ => {}
                }
                if !matches!(text[position], b'(' | b')' | b',' | b'0'..=b'9' |
                    b'.' | b'+' | b'-' | b'e' | b'E') &&
                    !text[position].is_ascii_whitespace() { return false; }
                position += 1;
            }
            if nested != 0 || !(1..=2).contains(&commas) { return false; }
            found_dms = true;
            expect_operand = false;
            continue;
        }
        return false;
    }
    found_dms && !expect_operand && depth == 0
}
fn exact_sin(degrees: i64, simplify: bool) -> Option<Value> {
    let mut angle = degrees.rem_euclid(360);
    let sign = if angle > 180 {
        angle -= 180;
        -1
    } else {
        1
    };
    if angle > 90 {
        angle = 180 - angle;
    }
    let base = match angle {
        0 => Value::term(Term::new_mode(0, 1, 1, simplify)?, simplify),
        15 | 75 => {
            let mut value = Value::rational_mode(0, 1, simplify)?;
            let second_sign = if angle == 15 { -1 } else { 1 };
            value.push(Term::new_mode(1, 4, 6, simplify)?)?;
            value.push(Term::new_mode(second_sign, 4, 2, simplify)?)?;
            value
        }
        30 => Value::term(Term::new_mode(1, 2, 1, simplify)?, simplify),
        45 => Value::term(Term::new_mode(1, 2, 2, simplify)?, simplify),
        60 => Value::term(Term::new_mode(1, 2, 3, simplify)?, simplify),
        90 => Value::term(Term::new_mode(1, 1, 1, simplify)?, simplify),
        _ => return None,
    };
    if sign < 0 {
        Value::rational_mode(-1, 1, simplify)?.mul(base)
    } else {
        Some(base)
    }
}
fn trig(value: Value, angle: CalcAngle, kind: u8) -> Option<Value> {
    let mut terms = value.terms.iter().filter(|t| t.n != 0);
    let t = *terms.next().unwrap_or(&ZERO);
    if terms.next().is_some() {
        return None;
    }
    let (n, d) = match angle {
        CalcAngle::Deg if t.root == 1 => (t.n, t.d),
        CalcAngle::Gra if t.root == 1 => (t.n * 9, t.d * 10),
        CalcAngle::Rad if t.root == 0 || t.n == 0 => (t.n * 180, t.d),
        _ => return None,
    };
    if n % d != 0 {
        return None;
    }
    let degrees = n / d;
    match kind {
        0 => exact_sin(degrees, value.simplify),
        1 => exact_sin(degrees + 90, value.simplify),
        _ => exact_sin(degrees, value.simplify)?.div(exact_sin(degrees + 90, value.simplify)?),
    }
}
const NEG: u8 = 1;
const SQRT: u8 = 2;
const CBRT: u8 = 3;
const SIN: u8 = 4;
const COS: u8 = 5;
const TAN: u8 = 6;
fn precedence(op: u8) -> u8 {
    match op {
        b'+' | b'-' => 1,
        b'*' | b'/' => 2,
        NEG => 3,
        b'^' => 4,
        SQRT..=TAN => 5,
        _ => 0,
    }
}
#[inline(never)]
fn reduce(values: &mut [Value; 8], used: &mut usize, op: u8, angle: CalcAngle, simplify: bool) -> Option<()> {
    if *used == 0 {
        return None;
    }
    if op <= TAN {
        let a = values[*used - 1];
        values[*used - 1] = match op {
            NEG => Value::rational_mode(-1, 1, simplify)?.mul(a)?,
            SQRT => a.sqrt()?,
            CBRT => a.cbrt()?,
            SIN => trig(a, angle, 0)?,
            COS => trig(a, angle, 1)?,
            TAN => trig(a, angle, 2)?,
            _ => return None,
        };
        return Some(());
    }
    if *used < 2 {
        return None;
    }
    let b = values[*used - 1];
    let a = values[*used - 2];
    let value = match op {
        b'+' => a.add(b, 1)?,
        b'-' => a.add(b, -1)?,
        b'*' => a.mul(b)?,
        b'/' => a.div(b)?,
        b'^' => {
            if let Some(exponent) = b.integer() {
                if exponent.abs() > 12 {
                    return None;
                }
                a.power(exponent)?
            } else {
                let mut exponent = b.terms.iter().filter(|term| term.n != 0);
                let term = *exponent.next()?;
                if exponent.next().is_some() || term.root != 1 || term.d <= 0 {
                    return None;
                }
                let common = gcd(term.n, term.d);
                let numerator = term.n / common;
                let mut denominator = term.d / common;
                let mut rooted = a;
                while denominator % 2 == 0 {
                    rooted = rooted.sqrt()?;
                    denominator /= 2;
                }
                while denominator % 3 == 0 {
                    rooted = rooted.cbrt()?;
                    denominator /= 3;
                }
                if denominator != 1 {
                    return None;
                }
                rooted.power(numerator)?
            }
        }
        _ => return None,
    };
    *used -= 1;
    values[*used - 1] = value;
    Some(())
}
/// Fixed-capacity shunting yard; nesting never grows the task stack.
#[inline(never)]
fn evaluate(text: &[u8], angle: CalcAngle, simplify: bool) -> Option<Value> {
    let empty = Value { terms: [ZERO; 4], simplify };
    let mut values = [empty; 8];
    let mut operators = [0u8; 64];
    let mut used = 0usize;
    let mut ops = 0usize;
    let mut position = 0usize;
    let mut expect_value = true;
    while position < text.len() {
        let c = text[position];
        if c.is_ascii_whitespace() {
            position += 1;
            continue;
        }
        if !expect_value && c == b'%' {
            values[used - 1] = values[used - 1].div(Value::rational_mode(100, 1, simplify)?)?;
            position += 1;
            continue;
        }
        if !expect_value && c == b')' {
            while ops > 0 && operators[ops - 1] != b'(' {
                ops -= 1;
                reduce(&mut values, &mut used, operators[ops], angle, simplify)?;
            }
            if ops == 0 {
                return None;
            }
            ops -= 1;
            if ops > 0 && (SQRT..=TAN).contains(&operators[ops - 1]) {
                ops -= 1;
                reduce(&mut values, &mut used, operators[ops], angle, simplify)?;
            }
            position += 1;
            continue;
        }
        if !expect_value {
            let implicit = c == b'(' || c.is_ascii_alphabetic() || c.is_ascii_digit();
            let op = if implicit { b'*' } else { c };
            if !matches!(op, b'+' | b'-' | b'*' | b'/' | b'^') {
                return None;
            }
            while ops > 0
                && operators[ops - 1] != b'('
                && (precedence(operators[ops - 1]) > precedence(op)
                    || (precedence(operators[ops - 1]) == precedence(op) && op != b'^'))
            {
                ops -= 1;
                reduce(&mut values, &mut used, operators[ops], angle, simplify)?;
            }
            if ops == operators.len() {
                return None;
            }
            operators[ops] = op;
            ops += 1;
            expect_value = true;
            if !implicit {
                position += 1;
            }
            continue;
        }
        if c == b'+' || c == b'-' {
            if c == b'-' {
                if ops == operators.len() {
                    return None;
                }
                operators[ops] = NEG;
                ops += 1;
            }
            position += 1;
            continue;
        }
        let function = if text[position..].starts_with(b"sqrt(") {
            Some((SQRT, 5))
        } else if text[position..].starts_with(b"cbrt(") {
            Some((CBRT, 5))
        } else if text[position..].starts_with(b"sin(") {
            Some((SIN, 4))
        } else if text[position..].starts_with(b"cos(") {
            Some((COS, 4))
        } else if text[position..].starts_with(b"tan(") {
            Some((TAN, 4))
        } else {
            None
        };
        if let Some((op, length)) = function {
            if ops + 2 > operators.len() {
                return None;
            }
            operators[ops] = op;
            operators[ops + 1] = b'(';
            ops += 2;
            position += length;
            continue;
        }
        if c == b'(' {
            if ops == operators.len() {
                return None;
            }
            operators[ops] = c;
            ops += 1;
            position += 1;
            continue;
        }
        let value = if text[position..].starts_with(b"pi") {
            position += 2;
            Value::term(Term::new_mode(1, 1, 0, simplify)?, simplify)
        } else {
            let start = position;
            let mut n = 0i64;
            let mut d = 1i64;
            let mut digits = 0usize;
            let mut decimal = false;
            while position < text.len() {
                let current = text[position];
                if current.is_ascii_digit() {
                    n = n
                        .checked_mul(10)?
                        .checked_add((current - b'0') as i64)?;
                    if n > 1_000_000_000 {
                        return None;
                    }
                    if decimal {
                        d = d.checked_mul(10)?;
                        if d > 1_000_000_000 {
                            return None;
                        }
                    }
                    digits += 1;
                    position += 1;
                } else if current == b'.' && !decimal {
                    decimal = true;
                    position += 1;
                } else {
                    break;
                }
            }
            if digits == 0 || position == start {
                return None;
            }
            if position < text.len() && text[position] == b'E' {
                position += 1;
                let exponent_sign = if position < text.len() && text[position] == b'-' {
                    position += 1;
                    -1i8
                } else {
                    if position < text.len() && text[position] == b'+' {
                        position += 1;
                    }
                    1i8
                };
                let mut exponent = 0u8;
                let mut exponent_digits = 0usize;
                while position < text.len() && text[position].is_ascii_digit() {
                    exponent = exponent
                        .checked_mul(10)?
                        .checked_add(text[position] - b'0')?;
                    if exponent > 18 {
                        return None;
                    }
                    exponent_digits += 1;
                    position += 1;
                }
                if exponent_digits == 0 {
                    return None;
                }
                for _ in 0..exponent {
                    if exponent_sign > 0 {
                        n = n.checked_mul(10)?;
                        if n > 1_000_000_000 {
                            return None;
                        }
                    } else {
                        d = d.checked_mul(10)?;
                        if d > 1_000_000_000 {
                            return None;
                        }
                    }
                }
            }
            Value::rational_mode(n, d, simplify)?
        };
        if used == values.len() {
            return None;
        }
        values[used] = value;
        used += 1;
        expect_value = false;
    }
    if expect_value {
        return None;
    }
    while ops > 0 {
        ops -= 1;
        if operators[ops] == b'(' {
            return None;
        }
        reduce(&mut values, &mut used, operators[ops], angle, simplify)?;
    }
    if used == 1 {
        Some(values[0])
    } else {
        None
    }
}
struct Output<'a> {
    bytes: &'a mut [u8],
    used: usize,
}
impl Write for Output<'_> {
    fn write_str(&mut self, s: &str) -> fmt::Result {
        if self.used + s.len() >= self.bytes.len() {
            return Err(fmt::Error);
        }
        self.bytes[self.used..self.used + s.len()].copy_from_slice(s.as_bytes());
        self.used += s.len();
        Ok(())
    }
}
pub unsafe fn format(expression: *const c_char, text: *mut c_char, capacity: usize) -> CalcStatus {
    format_angle(expression, CalcAngle::Deg, text, capacity)
}
pub unsafe fn format_angle(
    expression: *const c_char,
    angle: CalcAngle,
    text: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    format_angle_mode(expression, angle, true, text, capacity)
}
pub unsafe fn format_angle_mode(
    expression: *const c_char,
    angle: CalcAngle,
    simplify: bool,
    text: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    if expression.is_null() || text.is_null() || capacity == 0 {
        return CalcStatus::ErrorArgument;
    }
    let mut length = 0usize;
    while *expression.add(length) != 0 {
        length += 1;
        if length > 191 {
            return CalcStatus::ErrorDomain;
        }
    }
    let Some(value) = evaluate(
        core::slice::from_raw_parts(expression as *const u8, length),
        angle,
        simplify,
    ) else {
        return CalcStatus::ErrorDomain;
    };
    let mut denominator = 1i64;
    for t in value.terms {
        denominator = match (denominator / gcd(denominator, t.d)).checked_mul(t.d) {
            Some(d) if d <= 1_000_000_000 => d,
            _ => return CalcStatus::ErrorDomain,
        };
    }
    let mut out = Output {
        bytes: core::slice::from_raw_parts_mut(text as *mut u8, capacity),
        used: 0,
    };
    let render = (|| -> fmt::Result {
        let mut first = true;
        let fraction = denominator != 1;
        let pi_only = value.terms.iter().filter(|t| t.n != 0).count() == 1
            && value.terms.iter().any(|t| t.n != 0 && t.root == 0);
        if fraction {
            out.write_char('\x1e')?;
        }
        for t in value.terms {
            if t.n == 0 {
                continue;
            }
            let n = t.n * (denominator / t.d);
            if n < 0 {
                out.write_char('-')?;
            } else if !first {
                out.write_char('+')?;
            }
            if n.abs() != 1 || t.root == 1 || (pi_only && fraction) {
                write!(out, "{}", n.abs())?;
            }
            if t.root != 1 && !(pi_only && fraction) {
                if t.root == 0 {
                    out.write_str("pi")?;
                } else {
                    write!(out, "sqrt({})", t.root)?;
                }
            }
            first = false;
        }
        if first {
            out.write_char('0')?;
        }
        if fraction {
            write!(out, "\x1f/\x1e{}\x1f", denominator)?;
        }
        if fraction && pi_only {
            out.write_str("pi")?;
        }
        Ok(())
    })();
    if render.is_err() {
        return CalcStatus::ErrorCapacity;
    }
    out.bytes[out.used] = 0;
    CalcStatus::Ok
}

pub unsafe fn simplify_fraction(
    expression: *const c_char,
    angle: CalcAngle,
    divisor: i64,
    text: *mut c_char,
    capacity: usize,
    value_out: *mut f64,
    factor_out: *mut i64,
) -> CalcStatus {
    if expression.is_null() || text.is_null() || capacity == 0 ||
        value_out.is_null() || factor_out.is_null() || divisor < 0 {
        return CalcStatus::ErrorArgument;
    }
    let mut length = 0usize;
    while *expression.add(length) != 0 {
        length += 1;
        if length > 191 { return CalcStatus::ErrorDomain; }
    }
    let Some(value) = evaluate(
        core::slice::from_raw_parts(expression as *const u8, length), angle, false,
    ) else { return CalcStatus::ErrorDomain; };
    let mut terms = value.terms.iter().filter(|term| term.n != 0);
    let Some(term) = terms.next() else { return CalcStatus::ErrorDomain; };
    if terms.next().is_some() || term.root != 1 || term.d <= 0 {
        return CalcStatus::ErrorDomain;
    }
    let common = gcd(term.n, term.d);
    let factor = if divisor > 0 {
        divisor
    } else {
        let mut candidate = 2i64;
        while candidate.checked_mul(candidate).unwrap_or(i64::MAX) <= common &&
              common % candidate != 0 {
            candidate += if candidate == 2 { 1 } else { 2 };
        }
        if common % candidate == 0 { candidate } else { common }
    };
    if factor <= 1 || term.n % factor != 0 || term.d % factor != 0 {
        return CalcStatus::ErrorDomain;
    }
    let numerator = term.n / factor;
    let denominator = term.d / factor;
    let mut out = Output {
        bytes: core::slice::from_raw_parts_mut(text as *mut u8, capacity),
        used: 0,
    };
    if write!(out, "F={}, {}/{}", factor, numerator, denominator).is_err() {
        return CalcStatus::ErrorCapacity;
    }
    out.bytes[out.used] = 0;
    *value_out = numerator as f64 / denominator as f64;
    *factor_out = factor;
    CalcStatus::Ok
}

#[cfg(test)]
mod tests {
    use super::{evaluate, is_dms_angle_sum, Term, Value, ZERO};
    use crate::types::CalcAngle;

    fn assert_value(actual: Value, expected: Value) {
        for term in actual.terms {
            if term.n == 0 { continue; }
            let matching = expected.terms.iter().find(|candidate| candidate.root == term.root).unwrap();
            assert_eq!(term.n, matching.n);
            assert_eq!(term.d, matching.d);
        }
    }

    #[test]
    fn special_trig_angles_combine_exactly() {
        assert!(evaluate(b"sin(75)", CalcAngle::Deg, true).is_some());
        assert!(evaluate(b"cos(75)", CalcAngle::Deg, true).is_some());
        assert!(evaluate(b"tan(75)", CalcAngle::Deg, true).is_some());
        let expression = evaluate(b"sin(60)+tan(75)", CalcAngle::Deg, true).unwrap();
        let mut expected = Value { terms: [ZERO; 4], simplify: true };
        expected.push(Term::new_mode(2, 1, 1, true).unwrap()).unwrap();
        expected.push(Term::new_mode(3, 2, 3, true).unwrap()).unwrap();
        assert_value(expression, expected);

        for (input, sign, radians) in [
            (b"sin(15)".as_slice(), 1, false),
            (b"sin(-15)".as_slice(), -1, false),
            (b"sin(pi/12)".as_slice(), 1, true),
        ] {
            let angle = if radians { CalcAngle::Rad } else { CalcAngle::Deg };
            let value = evaluate(input, angle, true).unwrap();
            let mut expected = Value { terms: [ZERO; 4], simplify: true };
            expected.push(Term::new_mode(sign, 4, 6, true).unwrap()).unwrap();
            expected.push(Term::new_mode(-sign, 4, 2, true).unwrap()).unwrap();
            assert_value(value, expected);
        }
        assert!(evaluate(b"sin(16)", CalcAngle::Deg, true).is_none());
    }

    #[test]
    fn dms_angle_sum_classifier_is_top_level_and_narrow() {
        for expression in [
            b"dms(85,12,0)-dms(17,24,36)+dms(0,0,43)".as_slice(),
            b"-(dms(85,12,0)-(dms(17,24,36)))".as_slice(),
            b"dms(85,12)".as_slice(),
        ] {
            assert!(is_dms_angle_sum(expression));
        }
        for expression in [
            b"sin(dms(30,0,0))".as_slice(),
            b"dms(sin(30),0,0)".as_slice(),
            b"dms(1,0,0)/dms(2,0,0)".as_slice(),
            b"fooddms(1,0,0)".as_slice(),
            b"Pol(dms(3,0,0),4)".as_slice(),
        ] {
            assert!(!is_dms_angle_sum(expression));
        }
    }
}
