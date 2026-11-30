//! 解答页共用的文档槽位与拼行工具；产品编排独立于数值内核。
//!
//! C 侧提供 `cn_doc_sink_t`(指向 `cn_context_t` 的 doc 数组),这里把一行行文字
//! 写进去;数字与多项式的格式化一律复用 `clib_fmt_double` / `clib_fmt_poly_*`,
//! 保证和 C 版 `cn_sb_num` / `poly_desc` 逐字符一致。

use core::ffi::{c_char, c_int};

use crate::core::{clib_fmt_complex, clib_fmt_double, clib_fmt_poly_asc, clib_fmt_poly_desc};
use crate::types::{
    CLIB_STATUS_DIVERGED, CLIB_STATUS_INFINITE, CLIB_STATUS_OK, CLIB_STATUS_OVERFLOW,
    CLIB_STATUS_SINGULAR,
};

pub const LINE_BYTES: usize = 96;

fn c_len(buf: &[c_char]) -> usize {
    buf.iter().position(|&c| c == 0).unwrap_or(buf.len())
}
pub const ITEM_TEXT: u8 = 0;
pub const ITEM_TABLE: u8 = 1;

/// 调用方提供的文档槽位(布局与 `driver/d991_control_doc.h::cn_doc_sink_t` 一致)。
#[repr(C)]
pub struct CnDocSink {
    pub text: *mut u8,
    pub height: *mut u16,
    pub width: *mut u16,
    pub kind: *mut u8,
    pub line_bytes: u16,
    pub max_lines: u16,
    pub count: u16,
    pub overflow: u8,
    pub plot_request: u8,
    pub plot_zeta: f64,
    pub plot_wn: f64,
}

/// 一条正在拼的文本行；超长向文档报告，不能把截断公式作为完整解答。
pub struct Line {
    buf: [u8; LINE_BYTES],
    len: usize,
    overflow: bool,
}

impl Line {
    pub fn new() -> Self {
        Self {
            buf: [0; LINE_BYTES],
            len: 0,
            overflow: false,
        }
    }

    pub fn s(&mut self, text: &str) {
        for &byte in text.as_bytes() {
            self.ch(byte);
        }
    }

    pub fn ch(&mut self, byte: u8) {
        if self.len + 1 >= LINE_BYTES {
            self.overflow = true;
            return;
        }
        self.buf[self.len] = byte;
        self.len += 1;
    }

    pub fn bytes(&mut self, raw: &[u8]) {
        for &byte in raw {
            self.ch(byte);
        }
    }

    /// 数字一律走 `clib_fmt_double`,和 C 侧 `cn_sb_num` 同一个格式化器。
    pub fn num(&mut self, value: f64) {
        let mut tmp = [0 as c_char; 32];
        unsafe {
            clib_fmt_double(tmp.as_mut_ptr(), tmp.len(), value);
        }
        self.cstr(&tmp);
    }

    /// Preserve small rational values exactly when the displayed fraction
    /// reproduces the computed floating-point value.
    pub fn small_ratio(&mut self, value: f64) {
        if value.is_finite() && value.abs() <= 10_000.0 {
            let magnitude = value.abs();
            let mut term = magnitude;
            let (mut p0, mut p1, mut q0, mut q1) = (0_i32, 1_i32, 1_i32, 0_i32);
            for _ in 0..9 {
                if term > 100.0 && q1 != 0 { break; }
                let whole = term as i32;
                let (p, q) = (whole * p1 + p0, whole * q1 + q0);
                if q > 100 { break; }
                if p as f64 / q as f64 == magnitude {
                    if value < 0.0 { self.ch(b'-'); }
                    if q == 1 {
                        self.int(p);
                    } else {
                        self.s("\\frac{");
                        self.int(p);
                        self.s("}{");
                        self.int(q);
                        self.ch(b'}');
                    }
                    return;
                }
                let fraction = term - whole as f64;
                if fraction == 0.0 { break; }
                term = 1.0 / fraction;
                (p0, p1, q0, q1) = (p1, p, q1, q);
            }
        }
        self.num(value);
    }

    pub fn int(&mut self, value: c_int) {
        let mut digits = [0u8; 12];
        let mut len = 0usize;
        let negative = value < 0;
        let mut magnitude = if negative {
            -(value as i64)
        } else {
            value as i64
        };
        if magnitude == 0 {
            digits[0] = b'0';
            len = 1;
        }
        while magnitude > 0 && len < digits.len() {
            digits[len] = b'0' + (magnitude % 10) as u8;
            magnitude /= 10;
            len += 1;
        }
        if negative {
            self.ch(b'-');
        }
        while len > 0 {
            len -= 1;
            self.ch(digits[len]);
        }
    }

    /// 步骤可以超过九步，长解答不能把后续编号都夹成 (9)。
    pub fn mark(&mut self, step: c_int) {
        self.ch(b'(');
        self.int(step.max(0).saturating_add(1));
        self.ch(b')');
    }

    pub fn factor(&mut self,value:f64) {self.s("(");self.num(value);self.s(")");}
    pub fn fits(&self)->bool {!self.overflow}

    /// 追加一段以 NUL 结尾的 C 字符串。
    pub fn cstr(&mut self, src: &[c_char]) {
        let mut index = 0usize;
        while index < src.len() && src[index] != 0 {
            self.ch(src[index] as u8);
            index += 1;
        }
    }

    /// 多项式按 C 侧同一个格式化器写出。
    pub fn poly(&mut self, coeff: &[f64], degree: c_int, ascending: bool) {
        self.poly_var(coeff, degree, ascending, b's');
    }

    pub fn poly_var(&mut self, coeff: &[f64], degree: c_int, ascending: bool, variable: u8) {
        let mut tmp = [0 as c_char; LINE_BYTES];
        unsafe {
            if ascending {
                clib_fmt_poly_asc(tmp.as_mut_ptr(), tmp.len(), coeff.as_ptr(), degree);
            } else {
                clib_fmt_poly_desc(tmp.as_mut_ptr(), tmp.len(), coeff.as_ptr(), degree);
            }
        }
        if c_len(&tmp) >= LINE_BYTES - 1 {
            self.overflow = true;
            return;
        }
        for &ch in tmp.iter().take(c_len(&tmp)) {
            self.ch(if ch as u8 == b's' { variable } else { ch as u8 });
        }
    }

    /// 复数按 C 侧同一个格式化器写出(`a+bj` / `-bj` 的形状由它决定)。
    pub fn complex(&mut self, re: f64, im: f64) {
        let mut tmp = [0 as c_char; LINE_BYTES];
        unsafe {
            clib_fmt_complex(tmp.as_mut_ptr(), tmp.len(), re, im);
        }
        self.cstr(&tmp);
    }

    pub fn as_bytes(&self) -> &[u8] {
        &self.buf[..self.len]
    }
}

impl Default for Line {
    fn default() -> Self {
        Self::new()
    }
}

impl CnDocSink {
    /// 一个完整数学行，公式拼装与定界符只在这里维护。
    pub unsafe fn math(&mut self,write:impl FnOnce(&mut Line)) {
        let mut line=Line::new();line.s("  $");write(&mut line);line.s("$");self.text_line(&line);
    }
    pub unsafe fn value(&mut self,label:&str,value:f64,unit:&str) {
        self.math(|l| {l.s(label);l.num(value);l.s(unit);});
    }
    pub unsafe fn fraction_value(&mut self,lhs:&str,num:&[f64],den:&[f64],result:f64,unit:&str) {
        self.math(|l| {
            l.s(lhs);l.s("=\\frac{");
            for &v in num {l.factor(v);} if num.is_empty(){l.s("1");}
            l.s("}{");for &v in den {l.factor(v);}if den.is_empty(){l.s("1");}
            l.s("}=");l.num(result);l.s(unit);
        });
    }
    /// 传函过长时逐项展开，每项仍是闭合的行内公式。
    pub unsafe fn polynomial_lines(&mut self, name: &str, a: &[f64], n: i32, descending: bool) {
        self.body_line(name);
        let mut index = 0i32;
        let mut any = false;
        while index <= n {
            let value = a[index as usize];
            let power = if descending { n - index } else { index };
            index += 1;
            if value == 0.0 {
                continue;
            }
            any = true;
            let mut line = Line::new();
            line.s("$");
            if value > 0.0 {
                line.s("+");
            }
            line.num(value);
            if power != 0 {
                line.s("s^{");
                line.int(power);
                line.s("}");
            }
            line.s("$");
            self.text_line(&line);
        }
        if !any {
            self.body_line("$0$");
        }
    }

    /// `$G(s)=\frac{N}{D}$`;整行装不下时退回"N(s)/D(s) + 逐项"。
    pub unsafe fn transfer_line(
        &mut self,
        num: &[f64],
        nd: i32,
        den: &[f64],
        dd: i32,
        descending: bool,
    ) {
        self.transfer_named_line("G",num,nd,den,dd,descending);
    }

    /// Named transfer helper for a model whose output uses a different
    /// convention, such as the open-loop `L(s)` used by the course guide.
    pub unsafe fn transfer_named_line(
        &mut self,
        name:&str,
        num:&[f64],
        nd:i32,
        den:&[f64],
        dd:i32,
        descending:bool,
    ) {
        let (mut a, mut b) = ([0 as c_char; LINE_BYTES], [0 as c_char; LINE_BYTES]);
        if descending {
            clib_fmt_poly_desc(a.as_mut_ptr(), a.len(), num.as_ptr(), nd);
            clib_fmt_poly_desc(b.as_mut_ptr(), b.len(), den.as_ptr(), dd);
        } else {
            clib_fmt_poly_asc(a.as_mut_ptr(), a.len(), num.as_ptr(), nd);
            clib_fmt_poly_asc(b.as_mut_ptr(), b.len(), den.as_ptr(), dd);
        }
        let total = c_len(&a) + c_len(&b) + name.len() + 18;
        if c_len(&a) < LINE_BYTES - 1 && c_len(&b) < LINE_BYTES - 1 && total < LINE_BYTES {
            let mut line = Line::new();
            line.s("$");line.s(name);line.s("(s)=\\frac{");
            line.cstr(&a);
            line.s("}{");
            line.cstr(&b);
            line.s("}$");
            self.text_line(&line);
            return;
        }
        let mut line=Line::new();line.s("$");line.s(name);line.s("(s)=\\frac{N(s)}{D(s)}$");
        self.text_line(&line);
        self.polynomial_lines("分子N(s)：各项相加", num, nd, descending);
        self.polynomial_lines("分母D(s)：各项相加", den, dd, descending);
    }

    pub unsafe fn polynomial(&mut self, name: &str, a: &[f64], n: i32, descending: bool) {
        let mut line = Line::new();
        line.s("$");
        line.s(name);
        line.s("=");
        line.poly(a, n, !descending);
        line.s("$");
        if line.overflow {
            self.polynomial_lines(name, a, n, descending);
        } else {
            self.text_line(&line);
        }
    }

    pub unsafe fn line(&mut self, bytes: &[u8], kind: u8) {
        let index = self.count as usize;
        if index >= self.max_lines as usize {
            self.overflow = 1;
            return;
        }
        let stride = self.line_bytes as usize;
        if stride == 0 || self.text.is_null() {
            self.overflow = 1;
            return;
        }
        let dst = self.text.add(index * stride);
        if bytes.len() >= stride {
            self.overflow = 1;
            return;
        }
        let length = bytes.len();
        core::ptr::copy_nonoverlapping(bytes.as_ptr(), dst, length);
        *dst.add(length) = 0;
        if !self.height.is_null() {
            *self.height.add(index) = 0;
        }
        if !self.width.is_null() {
            *self.width.add(index) = 0;
        }
        if !self.kind.is_null() {
            *self.kind.add(index) = kind;
        }
        self.count += 1;
    }

    pub unsafe fn text_line(&mut self, line: &Line) {
        if line.overflow {
            self.overflow = 1;
            return;
        }
        self.line(line.as_bytes(), ITEM_TEXT);
    }

    /// 不带步骤号的一行(缩进的解释、答案、注)。
    pub unsafe fn body_line(&mut self, body: &str) {
        let mut line = Line::new();
        line.s(body);
        self.text_line(&line);
    }

    pub unsafe fn step(&mut self, step: c_int, body: &str) {
        let mut line = Line::new();
        line.mark(step);
        line.ch(b' ');
        line.s(body);
        self.text_line(&line);
    }

    pub unsafe fn step_line(&mut self, step: c_int, body: &Line) {
        if body.overflow {
            self.overflow = 1;
            return;
        }
        let mut line = Line::new();
        line.mark(step);
        line.ch(b' ');
        line.bytes(body.as_bytes());
        self.text_line(&line);
    }

    /// 表项:内容留空,排版时由 `cn_routh_array_source` 按需生成。
    pub unsafe fn table(&mut self) {
        self.line(&[], ITEM_TABLE);
    }
}

/// 零极点清单最多三项一行。ASCII 用 6px 步进预算，长复数独占一行。
/// 不依赖堆和 C 的字体调用，根轨迹与裕度共用。
pub unsafe fn pz_line(sink: &mut CnDocSink, label: &str, items: &[crate::types::ClbCplx]) {
    let mut line = Line::new();
    line.s(label);
    if items.is_empty() {
        line.s(" 无");
        sink.text_line(&line);
        return;
    }
    let mut width: usize = label
        .chars()
        .map(|c| if c.is_ascii() { 6 } else { 11 })
        .sum();
    let mut count = 0;
    for item in items {
        let mut value = Line::new();
        if item.im == 0.0 {
            value.num(item.re);
        } else {
            value.complex(item.re, item.im);
        }
        let value_width = 6 * value.len;
        if count == 3 || width + 6 + value_width > 180 {
            sink.text_line(&line);
            line = Line::new();
            line.s("  ");
            width = 12;
            count = 0;
        }
        line.ch(b' ');
        line.bytes(value.as_bytes());
        width += 6 + value_width;
        count += 1;
    }
    sink.text_line(&line);
}

/// 状态码 -> 一句说明;`OK`/`INFINITE` 不占行。
pub unsafe fn status_line(sink: &mut CnDocSink, status: c_int) {
    if status == CLIB_STATUS_OK || status == CLIB_STATUS_INFINITE {
        return;
    }
    let body = if status == CLIB_STATUS_DIVERGED {
        "【结论】未取得通过核验的解"
    } else if status == CLIB_STATUS_OVERFLOW {
        "超出当前计算容量"
    } else if status == CLIB_STATUS_SINGULAR {
        "矩阵奇异或不可对角化"
    } else {
        "参数不满足计算条件"
    };
    sink.body_line(body);
}
