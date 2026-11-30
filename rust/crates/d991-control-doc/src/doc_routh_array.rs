//! 劳斯表按需生成：数字表与符号表共用真正的 array 组件，不挤进 96 字节文本槽。
use crate::analysis::HurwitzConditions;
use crate::doc_sink::Line;
use crate::types::ClbRouthResult;

struct Source<'a> {
    out: &'a mut [u8],
    used: usize,
    full: bool,
}
impl Source<'_> {
    fn put(&mut self, s: &[u8]) {
        if self.used + s.len() >= self.out.len() {
            self.full = true;
            return;
        }
        self.out[self.used..self.used + s.len()].copy_from_slice(s);
        self.used += s.len();
    }
    fn int(&mut self, n: i32) {
        let mut line = Line::new();
        line.int(n);
        self.put(line.as_bytes());
    }
    fn num(&mut self, n: f64) {
        let mut line = Line::new();
        line.num(n);
        self.put(line.as_bytes());
    }
}

pub(crate) fn ratio_polynomial(line: &mut Line, numerator: &[f64; 5], denominator: &[f64; 5]) {
    if denominator[1..].iter().all(|&value| value == 0.0) && denominator[0] != 0.0 {
        let mut wrote = false;
        for (power, coefficient) in numerator.iter().enumerate() {
            let value = coefficient / denominator[0];
            if value == 0.0 { continue; }
            if value < 0.0 { line.ch(b'-'); }
            else if wrote { line.ch(b'+'); }
            if power == 0 || value.abs() != 1.0 { line.small_ratio(value.abs()); }
            if power != 0 {
                line.ch(b'K');
                if power > 1 { line.ch(b'^'); line.int(power as i32); }
            }
            wrote = true;
        }
        if !wrote { line.ch(b'0'); }
    } else {
        line.s("\\frac{");
        line.poly_var(numerator, 4, true, b'K');
        line.s("}{");
        line.poly_var(denominator, 4, true, b'K');
        line.ch(b'}');
    }
}

/// # Safety
/// Input arrays contain order + 1 coefficients; buffer has capacity bytes.
#[no_mangle]
pub unsafe extern "C" fn cn_rust_routh_parameter_array_source(
    constant: *const f64, slope: *const f64, order: i32, shifted: u8,
    buffer: *mut u8, capacity: u32,
) -> u32 {
    if constant.is_null() || slope.is_null() || buffer.is_null() || capacity == 0 ||
        !(1..=4).contains(&order) { return 0; }
    let n = order as usize;
    let a = core::slice::from_raw_parts(constant, n + 1);
    let b = core::slice::from_raw_parts(slope, n + 1);
    let Ok(h) = HurwitzConditions::new(a, b, n) else { return 0; };
    let mut source = Source {
        out: core::slice::from_raw_parts_mut(buffer, capacity as usize), used: 0, full: false,
    };
    source.out[0] = 0;
    source.put(b"$\\begin{array}{l|");
    let columns = n / 2 + 1;
    for _ in 0..columns { source.put(b"c"); }
    source.put(b"}\\hline ");
    let zero = [0.0; 5];
    let one = [1.0, 0.0, 0.0, 0.0, 0.0];
    for row in 0..=n {
        if row != 0 { source.put(b"\\\\"); }
        if row == 2 { source.put(b"\\hline "); }
        source.put(if shifted != 0 { b"z^" } else { b"s^" });
        source.int((n - row) as i32);
        for column in 0..columns {
            source.put(b"&");
            let (num, den) = match (row, column) {
                (0 | 1, _) if row + 2 * column <= n =>
                    (&h.coefficients[row + 2 * column], &one),
                (2, 0) if n >= 3 => (&h.delta2, &h.coefficients[1]),
                (2, 1) if n == 4 => (&h.coefficients[4], &one),
                (3, 0) if n == 4 => (&h.delta3, &h.delta2),
                (r, 0) if r == n => (&h.coefficients[n], &one),
                _ => (&zero, &one),
            };
            let mut cell = Line::new();
            ratio_polynomial(&mut cell, num, den);
            if !cell.fits() { return 0; }
            source.put(cell.as_bytes());
        }
    }
    source.put(b"\\\\\\hline\\end{array}$");
    if source.full { source.out[0] = 0; return 0; }
    source.out[source.used] = 0;
    source.used as u32
}

/// # Safety
/// buffer 容纳 capacity 字节；数字模式的 table 是有效表，符号模式可为空。
#[no_mangle]
pub unsafe extern "C" fn cn_rust_routh_array_source(
    table: *const ClbRouthResult,
    order: i32,
    kind: u8,
    buffer: *mut u8,
    capacity: u32,
) -> u32 {
    if buffer.is_null() || capacity == 0 {
        return 0;
    }
    let mut s = Source {
        out: core::slice::from_raw_parts_mut(buffer, capacity as usize),
        used: 0,
        full: false,
    };
    s.out[0] = 0;
    if (4..=7).contains(&kind) {
        s.put(match kind {
            4 => b"$\\begin{array}{l|rrr}\\hline s^4&1&3&K\\\\s^3&3&2&0\\\\\\hline s^2&\\frac{7}{3}&K&0\\\\s^1&2-\\frac{9}{7}K&0&0\\\\s^0&K&0&0\\\\\\hline\\end{array}$" as &[u8],
            5 => b"$\\begin{array}{l|rr}\\hline s^3&1&30\\\\s^2&12&10K\\\\\\hline s^1&b&0\\\\s^0&10K&0\\\\\\hline\\end{array}$",
            6 => b"$\\begin{array}{l|rr}\\hline z^3&1&9\\\\z^2&9&10K-19\\\\\\hline z^1&c&0\\\\z^0&10K-19&0\\\\\\hline\\end{array}$",
            // Q03 is a static lookup table, not a model or numerical solution.
            _ => concat!(
                "$\\begin{array}{ll}原来的符号\\qquad\\qquad\\quad&直接替换成\\\\\\hline ",
                "y(t)&Y(s)\\\\\\hline ",
                "\\dot{y}(t)&sY(s)\\\\\\hline ",
                "\\ddot{y}(t)&s^2Y(s)\\\\\\hline ",
                "\\dddot{y}(t)&s^3Y(s)\\\\\\hline ",
                "\\int_0^t y(τ)\\mathrm{d}τ&\\frac{Y(s)}{s}\\\\\\hline ",
                "\\int_0^t\\int_0^τ y(u)\\mathrm{d}u\\mathrm{d}τ&\\frac{Y(s)}{s^2}\\\\\\hline ",
                "r(t)&R(s)\\\\\\hline ",
                "\\dot{r}(t)&sR(s)\\\\\\hline ",
                "\\ddot{r}(t)&s^2R(s)\\\\\\hline\\end{array}$",
            ).as_bytes(),
        });
    } else if kind == 2 || kind == 3 || kind == 8 {
        let source = if kind == 3 {
            "$\\begin{array}{l|cc}\\hline s^3&1&b\\\\s^2&a&K\\\\\\hline s^1&(ab-K)/a&0\\\\s^0&K&0\\\\\\hline\\end{array}$"
        } else if kind == 8 {
            match order {
                1=>"$\\begin{array}{l|c}\\hline z^1&a_0\\\\z^0&a_1\\\\\\hline\\end{array}$",
                2=>"$\\begin{array}{l|cc}\\hline z^2&a_0&a_2\\\\z^1&a_1&0\\\\\\hline z^0&a_2&0\\\\\\hline\\end{array}$",
                3=>"$\\begin{array}{l|cc}\\hline z^3&a_0&a_2\\\\z^2&a_1&a_3\\\\\\hline z^1&Δ_2/a_1&0\\\\z^0&a_3&0\\\\\\hline\\end{array}$",
                4=>"$\\begin{array}{l|ccc}\\hline z^4&a_0&a_2&a_4\\\\z^3&a_1&a_3&0\\\\\\hline z^2&Δ_2/a_1&a_4&0\\\\z^1&Δ_3/Δ_2&0&0\\\\z^0&a_4&0&0\\\\\\hline\\end{array}$",
                _=>return 0,
            }
        } else {
            match order {
            1=>"$\\begin{array}{l|c}\\hline s^1&a_0\\\\s^0&a_1\\\\\\hline\\end{array}$",
            2=>"$\\begin{array}{l|cc}\\hline s^2&a_0&a_2\\\\s^1&a_1&0\\\\\\hline s^0&a_2&0\\\\\\hline\\end{array}$",
            3=>"$\\begin{array}{l|cc}\\hline s^3&a_0&a_2\\\\s^2&a_1&a_3\\\\\\hline s^1&Δ_2/a_1&0\\\\s^0&a_3&0\\\\\\hline\\end{array}$",
            4=>"$\\begin{array}{l|ccc}\\hline s^4&a_0&a_2&a_4\\\\s^3&a_1&a_3&0\\\\\\hline s^2&Δ_2/a_1&a_4&0\\\\s^1&Δ_3/Δ_2&0&0\\\\s^0&a_4&0&0\\\\\\hline\\end{array}$",
            _=>return 0,
        }
        };
        s.put(source.as_bytes());
    } else {
        if table.is_null() {
            return 0;
        }
        let table = &*table;
        if table.row_count <= 0
            || table.row_count as usize > table.table.len()
            || table.col_count <= 0
            || table.col_count as usize > table.table[0].len()
        {
            return 0;
        }
        s.put(b"$\\begin{array}{l|");
        for _ in 0..table.col_count {
            s.put(b"c");
        }
        s.put(b"}\\hline ");
        for r in 0..table.row_count as usize {
            if r > 0 {
                s.put(b"\\\\");
            }
            if r == 2 {
                s.put(b"\\hline ");
            }
            s.put(b"s^{");
            s.int(table.order - r as i32);
            s.put(b"}");
            for c in 0..table.col_count as usize {
                s.put(b"&");
                s.num(
                    if table.zero_row != 0 && r == table.zero_row_index as usize {
                        0.0
                    } else {
                        table.table[r][c]
                    },
                );
            }
        }
        s.put(b"\\\\\\hline\\end{array}$");
    }
    if s.full {
        s.out[0] = 0;
        return 0;
    }
    s.out[s.used] = 0;
    s.used as u32
}
