//! 劳斯四类本科解答：系数来源、递推代入、判据与区间核验均来自当前输入。
use crate::analysis::{clib_routh_parameter_exact, HurwitzConditions};
use crate::doc_sink::{status_line, CnDocSink, Line};
use crate::doc_routh_array::ratio_polynomial;
use crate::routh::{clib_routh_critical, clib_routh_cubic_parameter, clib_routh_table};
use crate::types::*;
use core::ffi::c_int;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct CnRouthInput {
    pub order: i32,
    pub constant: [f64; CLIB_MAX_ORDER + 1],
    pub slope: [f64; CLIB_MAX_ORDER + 1],
    pub k_lo: f64,
    pub k_hi: f64,
    pub w_lo: f64,
    pub w_hi: f64,
    pub a: f64,
    pub b: f64,
    pub routh: *mut ClbRouthResult,
}

fn factor(line: &mut Line, value: f64) {
    if value < 0.0 {line.s("(");}
    line.num(value);
    if value < 0.0 {line.s(")");}
}

unsafe fn value(sink: &mut CnDocSink, name: &str, n: f64, tail: &str) {
    let mut l = Line::new();
    l.s(name);
    l.num(n);
    l.s(tail);
    sink.text_line(&l);
}
unsafe fn row_values(sink: &mut CnDocSink, name: &str, values: &[f64]) {
    let mut l = Line::new();
    l.s(name);
    for (i, &v) in values.iter().enumerate() {
        if i > 0 {
            l.s(",\\,");
        }
        l.num(v);
    }
    l.s("$");
    sink.text_line(&l);
}

unsafe fn auxiliary(sink: &mut CnDocSink, t: &ClbRouthResult) {
    let r = t.zero_row_index as usize;
    if t.zero_row == 0 || r == 0 || r > t.order as usize {
        return;
    }
    let degree = t.order as usize - r + 1;
    let mut a = [0.0; CLIB_MAX_ORDER + 1];
    let mut d = [0.0; CLIB_MAX_ORDER + 1];
    for c in 0..t.col_count as usize {
        if 2 * c <= degree {
            a[2 * c] = t.table[r - 1][c];
        }
    }
    for i in 0..degree {
        d[i] = a[i] * (degree - i) as f64;
    }
    let mut l = Line::new();
    l.s("  $A(s)=");
    l.poly(&a, degree as i32, false);
    l.s("$");
    sink.text_line(&l);
    let mut l = Line::new();
    l.s("  $A'(s)=");
    l.poly(&d, degree as i32 - 1, false);
    l.s("$");
    sink.text_line(&l);
    sink.body_line("  用导数系数替换零行后继续判稳");
}

unsafe fn positive_condition(sink: &mut CnDocSink, p: &[f64; 5]) {
    let mut l = Line::new();
    l.s("  $");
    l.poly_var(p, 4, true, b'K');
    l.s(">0$");
    sink.text_line(&l);
    if p[2..].iter().all(|&v| v == 0.0) {
        if p[1] == 0.0 {
            sink.body_line(if p[0] > 0.0 {
                "  此条件恒成立"
            } else {
                "  此条件无解"
            });
        } else if p[0] != 0.0 || p[1] != 1.0 {
            let mut l = Line::new();
            l.s(if p[1] > 0.0 { "  ⇒ $K>" } else { "  ⇒ $K<" });
            l.small_ratio(-p[0] / p[1]);
            l.s("$");
            sink.text_line(&l);
        }
    }
}

unsafe fn stability(input: &CnRouthInput, sink: &mut CnDocSink) -> c_int {
    let n = input.order as usize;
    let mut l = Line::new();
    l.s("【题】$D(s)=");
    l.poly(&input.constant, input.order, false);
    l.s("$");
    sink.text_line(&l);
    sink.body_line("      判定系统稳定性并说明依据");
    let t = &mut *input.routh;
    let status = clib_routh_table(input.constant.as_ptr(), input.order, t);
    status_line(sink, status);
    if status != CLIB_STATUS_OK {
        return status;
    }
    sink.step(0, "按降幂系数，奇偶项排前两行");
    for r in 0..2 {
        let mut l = Line::new();
        l.s("  $s^{");
        l.int(input.order - r as i32);
        l.s("}:\\,[");
        for c in 0..t.col_count as usize {
            if c > 0 {
                l.s(",");
            }
            l.num(if r + 2 * c <= n {
                input.constant[r + 2 * c]
            } else {
                0.0
            });
        }
        l.s("]$");
        sink.text_line(&l);
    }
    sink.step(1, "上两行记 A、B，下一行记 C");
    sink.body_line("  $C_j=\\frac{B_1A_{j+1}-A_1B_{j+1}}{B_1}$");
    sink.body_line("  不足的系数补零，逐项代入得");
    for r in 1..=n {
        if t.zero_row != 0 && r == t.zero_row_index as usize {
            sink.body_line("  本行为全零行，构造辅助多项式");
            auxiliary(sink, t);
            continue;
        }
        if t.epsilon_substituted != 0 && r == t.epsilon_row as usize {
            sink.body_line("  首元为零，以 $ε→0^+$ 替代后递推");
        }
        if r < 2 {
            continue;
        }
        for c in 0..((n - r) / 2 + 1) {
            let b1 = t.table[r - 1][0];
            let a1 = t.table[r - 2][0];
            let an = t.table[r - 2].get(c + 1).copied().unwrap_or(0.0);
            let bn = t.table[r - 1].get(c + 1).copied().unwrap_or(0.0);
            let mut l = Line::new();
            l.s("  $r_{");
            l.int(r as i32 + 1);
            l.s(",");
            l.int(c as i32 + 1);
            l.s("}=\\frac{");
            factor(&mut l, b1);
            l.s("×");
            factor(&mut l, an);
            l.s("-");
            factor(&mut l, a1);
            l.s("×");
            factor(&mut l, bn);
            l.s("}{");
            l.num(b1);
            l.s("}=");
            l.num(t.table[r][c]);
            l.s("$");
            sink.text_line(&l);
        }
    }
    sink.step(2, "汇总劳斯表，空项均补零");
    sink.table();
    sink.step(3, "按从上到下的顺序取首列");
    if t.zero_row != 0 {
        sink.body_line("  此首列已用导数系数替换零行");
    }
    for chunk in t.first_column[..t.row_count as usize].chunks(4) {
        row_values(sink, "  $", chunk);
    }
    sink.step(4, "首列变号数等于右半平面根数");
    value(sink, "  $N_R=", t.sign_changes as f64, "$");
    if t.stable == 1 {
        sink.body_line("  首列同号，且无全零行与原点根");
        sink.body_line("  全部特征根位于开左半平面");
        sink.body_line("【答】系统渐近稳定");
    } else if t.sign_changes > 0 {
        sink.body_line("【答】系统不稳定，右半平面根数如上");
    } else {
        sink.body_line("  零行或原点根仍需另查重数");
        sink.body_line("【答】未达到渐近稳定");
    }
    status
}

unsafe fn parameter_statement(input: &CnRouthInput, sink: &mut CnDocSink,question:i32) {
    if question==13||question==14 {
        let variable=if question==14 {b'z'} else {b's'};
        let mut line=Line::new();line.s("$P(");line.ch(variable);line.s(",K)=A(");
        line.ch(variable);line.s(")+KB(");line.ch(variable);line.s(")$");sink.text_line(&line);
        let mut line=Line::new();line.s("$A(");line.ch(variable);line.s(")=");
        line.poly_var(&input.constant,input.order,false,variable);line.s("$");sink.text_line(&line);
        let mut line=Line::new();line.s("$B(");line.ch(variable);line.s(")=");
        line.poly_var(&input.slope,input.order,false,variable);line.s("$");sink.text_line(&line);
    } else {
        sink.body_line("【题】$D(s,K)=b(s)+Km(s)$");
        let mut l = Line::new();l.s("  $b(s)=");l.poly(&input.constant,input.order,false);
        l.s("$");sink.text_line(&l);
        let mut l = Line::new();l.s("  $m(s)=");l.poly(&input.slope,input.order,false);
        l.s("$");sink.text_line(&l);
    }
}
unsafe fn prepend_range_summary(input:&CnRouthInput,sink:&mut CnDocSink,question:i32,
    result:&ClbRouthIntervals,_endpoints:[bool;2],status:c_int) {
    let intervals=if status==CLIB_STATUS_OK {result.interval_count.max(0) as usize}else{0};
    let prefix=if status==CLIB_STATUS_OK {intervals.max(1)+3}else{3};
    let old_count=sink.count as usize;
    if old_count+prefix>sink.max_lines as usize || sink.text.is_null() || sink.line_bytes==0 {
        sink.overflow=1;return;
    }
    let stride=sink.line_bytes as usize;
    core::ptr::copy(sink.text,sink.text.add(prefix*stride),old_count*stride);
    if !sink.height.is_null(){core::ptr::copy(sink.height,sink.height.add(prefix),old_count);}
    if !sink.width.is_null(){core::ptr::copy(sink.width,sink.width.add(prefix),old_count);}
    if !sink.kind.is_null(){core::ptr::copy(sink.kind,sink.kind.add(prefix),old_count);}
    sink.count=0;
    if status!=CLIB_STATUS_OK {
        sink.body_line(if question==14 {"Q14 平移后稳定K范围无法计算"}
            else {"Q13 稳定K范围无法计算"});
        sink.body_line("检查阶数与系数");
        sink.body_line("【依据】");
        sink.count=sink.count.saturating_add(old_count as u16);
        return;
    }
    sink.body_line(if question==14 {"Q14 平移后稳定K范围"}
        else {"Q13 稳定K范围"});
    if intervals==0 {sink.body_line("给定范围内无稳定区间");}
    else {for i in 0..intervals {
        let lo=result.lo[i];let hi=result.hi[i];
        let mut line=Line::new();
        if lo==input.k_lo&&hi==input.k_hi {
            line.s("  任意 K");
        } else {
            line.s("  $");
            if hi==input.k_hi&&lo>input.k_lo {
                line.s("K>");line.small_ratio(lo);
            } else if lo==input.k_lo&&hi<input.k_hi {
                line.s("K<");line.small_ratio(hi);
            } else {
                line.small_ratio(lo);line.s("<K<");line.small_ratio(hi);
            }
            line.s("$");
        }
        sink.text_line(&line);
    }}
    sink.body_line("边界条件取首列为零的位置，均为开区间");
    sink.body_line("【依据】");
    sink.count=sink.count.saturating_add(old_count as u16);
}

struct FactorExpansion {
    count: usize,
    polynomials: [[f64; 5]; 4],
    powers: [i32; 4],
    products: [[f64; 5]; 4],
    product_powers: [i32; 4],
}

unsafe fn write_factor_expansion(expansion: &FactorExpansion, sink: &mut CnDocSink) {
    for i in (0..expansion.count - 1).rev() {
        let mut line = Line::new();
        line.s("  $(");
        line.poly(&expansion.polynomials[i], expansion.powers[i], false);
        line.s(")(");
        line.poly(&expansion.products[i + 1], expansion.product_powers[i + 1], false);
        line.s(")$");
        if line.fits() { sink.text_line(&line); }
        else {
            sink.polynomial("A(s)", &expansion.polynomials[i], expansion.powers[i], true);
            sink.polynomial("B(s)", &expansion.products[i + 1], expansion.product_powers[i + 1], true);
            sink.body_line("  $A(s)B(s)$");
        }
        line = Line::new();
        line.s("  $=");
        line.poly(&expansion.products[i], expansion.product_powers[i], false);
        line.ch(b'$');
        if line.fits() { sink.text_line(&line); }
        else { sink.polynomial_lines("  乘积各项", &expansion.products[i], expansion.product_powers[i], true); }
    }
}

unsafe fn full_range(input: &CnRouthInput, sink: &mut CnDocSink,
    feedback: bool, expansion: Option<&FactorExpansion>) -> c_int {
    if feedback {
        sink.body_line("【题】单位负反馈，求稳定K范围");
        sink.body_line("$G(s)=\\frac{KN(s)}{D(s)}$");
    } else {
        sink.body_line("【题】求使系统渐近稳定的 K 范围");
    }
    let n = input.order as usize;
    let h = match HurwitzConditions::new(&input.constant, &input.slope, n) {
        Ok(h) => h,
        Err(status) => { status_line(sink, status); return status; }
    };
    let Some(radius) = h.boundary_radius() else {
        status_line(sink, CLIB_STATUS_OVERFLOW);
        return CLIB_STATUS_OVERFLOW;
    };
    let mut result: ClbRouthIntervals = core::mem::zeroed();
    let status = clib_routh_parameter_exact(input.constant.as_ptr(), input.slope.as_ptr(),
        input.order, -radius, radius, &mut result);
    if status != CLIB_STATUS_OK { status_line(sink, status); return status; }
    let mut step = 0;
    if feedback {
        sink.polynomial("N(s)", &input.slope, input.order, true);
    }
    if let Some(expansion) = expansion {
        sink.step(0, "从右往左逐个乘分母因子");
        write_factor_expansion(expansion, sink);
        step += 1;
    }
    if feedback {
        sink.polynomial("D(s)", &input.constant, input.order, true);
        sink.step(step, "由 $1+G(s)=0$ 得特征方程");
        sink.body_line("  $P(s,K)=D(s)+KN(s)=0$");
        step += 1;
    }
    let mut polynomial = Line::new();
    polynomial.s("  $P(s,K)=");
    for i in 0..=n {
        let a = input.constant[i];
        let b = input.slope[i];
        if a == 0.0 && b == 0.0 { continue; }
        let power = n - i;
        if i != 0 && (b != 0.0 || a > 0.0) { polynomial.ch(b'+'); }
        if b != 0.0 {
            if power != 0 || (i != 0 && (a < 0.0 || (a == 0.0 && b < 0.0))) { polynomial.ch(b'('); }
            polynomial.poly_var(&[a, b], 1, true, b'K');
            if power != 0 || (i != 0 && (a < 0.0 || (a == 0.0 && b < 0.0))) { polynomial.ch(b')'); }
        } else if power == 0 || a.abs() != 1.0 {
            polynomial.num(a);
        } else if a < 0.0 {
            polynomial.ch(b'-');
        }
        if power != 0 { polynomial.ch(b's'); }
        if power > 1 { polynomial.ch(b'^'); polynomial.int(power as i32); }
    }
    polynomial.s("=0$");
    if polynomial.fits() { sink.text_line(&polynomial); }
    else { sink.body_line("  展开系数见下表前两行"); }

    sink.step(step, "降幂系数交替填前两行");
    if n >= 3 {
        sink.body_line("  $b_1=(a_1a_2-a_0a_3)/a_1$");
        if input.slope[..4].iter().all(|&v| v == 0.0) && input.constant[1] != 0.0 {
            let a = &input.constant;
            let mut line = Line::new();
            line.s("  $b_1=\\frac{");
            factor(&mut line, a[1]); line.s("×"); factor(&mut line, a[2]); line.s("-");
            factor(&mut line, a[0]); line.s("×"); factor(&mut line, a[3]);
            line.s("}{"); line.num(a[1]); line.s("}$");
            if line.fits() { sink.text_line(&line); }
        }
        let mut line = Line::new();
        line.s("  $b_1=");
        ratio_polynomial(&mut line, &h.delta2, &h.coefficients[1]);
        line.s("$");
        if line.fits() { sink.text_line(&line); }
    }
    if n == 4 {
        sink.body_line("  $c_1=(b_1a_3-a_1a_4)/b_1$");
        if input.slope[..4].iter().all(|&v| v == 0.0) && h.delta2[0] != 0.0
            && input.constant[1] != 0.0 {
            let b = h.delta2[0] / input.constant[1];
            let mut line = Line::new();
            line.s("  $c_1=\\frac{("); line.small_ratio(b); line.s(")×");
            factor(&mut line, input.constant[3]); line.s("-");
            factor(&mut line, input.constant[1]); line.s("×(");
            line.poly_var(&h.coefficients[4], 1, true, b'K'); line.s(")}{");
            line.small_ratio(b); line.s("}$");
            if line.fits() { sink.text_line(&line); }
        }
        let mut line = Line::new();
        line.s("  $c_1=");
        ratio_polynomial(&mut line, &h.delta3, &h.delta2);
        line.s("$");
        if line.fits() { sink.text_line(&line); }
    }
    sink.table();
    sink.step(step + 1, "首列各项须与首项同号");
    if input.slope[0] == 0.0 && input.constant[0] != 0.0 {
        let leading = input.constant[0];
        sink.body_line("  先除以首项，再联立正值条件");
        for i in 1..=n {
            let mut p = h.coefficients[i];
            for v in &mut p { *v /= leading; }
            if p[1] != 0.0 || p[0] <= 0.0 { positive_condition(sink, &p); }
        }
        if n >= 3 && (h.delta2[1..].iter().any(|&v| v != 0.0) || h.delta2[0] <= 0.0) {
            positive_condition(sink, &h.delta2);
        }
        if n == 4 {
            let mut p = h.delta3;
            for v in &mut p { *v /= leading * leading * leading; }
            if p[1..].iter().any(|&v| v != 0.0) || p[0] <= 0.0 {
                if leading > 0.0 && h.delta2[0] > 0.0 && h.delta2[1..].iter().all(|&v| v == 0.0) {
                    let mut line = Line::new();
                    line.s("  $");
                    ratio_polynomial(&mut line, &h.delta3, &h.delta2);
                    line.s(">0$");
                    if line.fits() { sink.text_line(&line); }
                }
                positive_condition(sink, &p);
            }
        }
    } else {
        sink.body_line("  $a_0≠0$，各 $a_i/a_0>0$");
        if n >= 3 { sink.body_line("  另须 $Δ_2>0$"); }
        if n == 4 { sink.body_line("  并须 $Δ_3/a_0^3>0$"); }
    }
    sink.body_line("  以条件零点分段，符号在各段内不变");
    sink.step(step + 2, "保留满足稳定条件的开区间");
    if result.interval_count == 0 { sink.body_line("【答】不存在渐近稳定的 K"); }
    else { sink.body_line("【答】系统渐近稳定的 K 范围"); }
    for i in 0..result.interval_count as usize {
        let lo = result.lo[i];
        let hi = result.hi[i];
        let mut line = Line::new();
        line.s("  $");
        if lo != -radius { line.small_ratio(lo); line.ch(b'<'); }
        line.ch(b'K');
        if hi != radius { line.ch(b'<'); line.small_ratio(hi); }
        if lo == -radius && hi == radius { line.s("\\in\\mathrm{R}"); }
        line.ch(b'$');
        sink.text_line(&line);
    }

    if result.interval_count != 0 {
        sink.step(step + 3, "检验稳定区间的有限端点");
        let mut previous = None;
        for i in 0..result.interval_count as usize {
            for k in [result.lo[i], result.hi[i]] {
                if k == -radius || k == radius || previous == Some(k) { continue; }
                describe_feedback_boundary(input, sink, k);
                previous = Some(k);
            }
        }
    }
    status
}

unsafe fn describe_feedback_boundary(input: &CnRouthInput, sink: &mut CnDocSink, k: f64) {
    let n = input.order as usize;
    let mut line = Line::new();
    line.s("  $K="); line.small_ratio(k); line.s("$");
    sink.text_line(&line);
    let mut a = [0.0; 5];
    let mut scale = 0.0_f64;
    for (i, v) in a.iter_mut().enumerate().take(n + 1) {
        *v = input.constant[i] + k * input.slope[i];
        scale = scale.max(v.abs());
    }
    let zero_coefficient = |i: usize| a[i].abs() <= 16.0 * f64::EPSILON *
        input.constant[i].abs().max((k * input.slope[i]).abs());
    let tolerance = 64.0 * f64::EPSILON * scale;
    if zero_coefficient(0) {
        sink.body_line("  最高次项消失，需按实际阶次另判");
        return;
    }
    if zero_coefficient(n) {
        sink.body_line("  有原点根，非渐近稳定");
        return;
    }
    let q = match n {
        2 | 3 => a[2] / a[0],
        4 if a[1] != 0.0 => a[3] / a[1],
        _ => 0.0,
    };
    if q.is_finite() && q > 0.0 {
        let quotient = [a[0], a[1], a[2] - q * a[0]];
        let (r1, r0) = match n {
            2 => (a[1], a[2] - q * quotient[0]),
            3 => (a[2] - q * quotient[0], a[3] - q * quotient[1]),
            _ => (a[3] - q * quotient[1], a[4] - q * quotient[2]),
        };
        let stable_quotient = quotient[1..n - 1].iter().all(|v| v / a[0] > 0.0);
        if r1.abs() <= tolerance && r0.abs() <= tolerance && stable_quotient {
            let mut line = Line::new();
            line.s("  $P=(s^2+"); line.small_ratio(q); line.s(")(");
            for (i, &coefficient) in quotient[..n - 1].iter().enumerate() {
                let power = n - 2 - i;
                if coefficient == 0.0 { continue; }
                if coefficient < 0.0 { line.ch(b'-'); }
                else if i != 0 { line.ch(b'+'); }
                if power == 0 || coefficient.abs() != 1.0 {
                    line.small_ratio(coefficient.abs());
                }
                if power != 0 { line.ch(b's'); }
                if power > 1 { line.ch(b'^'); line.int(power as i32); }
            }
            line.s(")$");
            sink.text_line(&line);
            sink.body_line("  单重虚轴根，余根在左半平面");
            sink.body_line("  系统临界稳定，区间不含该点");
            return;
        }
    }
    sink.body_line("  稳定条件不再严格成立，排除");
    sink.body_line("  虚轴根与重数仍需另行核验");
}

unsafe fn range(input: &CnRouthInput, sink: &mut CnDocSink,course_question:i32) -> c_int {
    parameter_statement(input, sink,course_question);
    if course_question==0 {sink.body_line("      求使系统渐近稳定的 K 范围");}
    if !(1..=4).contains(&input.order) {
        sink.body_line("【答】含参完整判据仅支持 1 至 4 阶");
        if course_question!=0 {prepend_range_summary(input,sink,course_question,&core::mem::zeroed(),[false;2],CLIB_STATUS_INVALID);}
        return CLIB_STATUS_INVALID;
    }
    if !input.k_lo.is_finite() || !input.k_hi.is_finite() || input.k_lo >= input.k_hi {
        sink.body_line("【答】K 范围须有限且下限小于上限");
        if course_question!=0 {prepend_range_summary(input,sink,course_question,&core::mem::zeroed(),[false;2],CLIB_STATUS_INVALID);}
        return CLIB_STATUS_INVALID;
    }
    let n = input.order as usize;
    let h = match HurwitzConditions::new(&input.constant, &input.slope, n) {
        Ok(h) => h,
        Err(s) => {
            status_line(sink, s);
            if course_question!=0 {prepend_range_summary(input,sink,course_question,&core::mem::zeroed(),[false;2],s);}
            return s;
        }
    };
    sink.step(0, "由题给多项式逐项确定系数");
    for i in 0..=n {
        let mut l = Line::new();
        l.s("  $a_");
        l.int(i as i32);
        l.s("(K)=");
        l.poly_var(&h.coefficients[i], 1, true, b'K');
        l.s("$");
        sink.text_line(&l);
    }
    sink.step(1, "用这些系数建立含参劳斯表");
    if n >= 3 {
        sink.body_line("  $Δ_2=a_1a_2-a_0a_3$");
        let mut l = Line::new();
        l.s("  代入得 $Δ_2=");
        l.poly_var(&h.delta2, 2, true, b'K');
        l.s("$");
        sink.text_line(&l);
    }
    if n == 4 {
        sink.body_line("  $Δ_3=a_3Δ_2-a_1^2a_4$");
        let mut l = Line::new();
        l.s("  代入得 $Δ_3=");
        l.poly_var(&h.delta3, 3, true, b'K');
        l.s("$");
        sink.text_line(&l);
    }
    sink.table();
    sink.step(2, "首列必须同号，除以非零首项");
    sink.body_line("  $a_0≠0$，各 $a_i/a_0>0$");
    if n >= 3 {
        sink.body_line("  另须 $Δ_2>0$");
    }
    if n == 4 {
        sink.body_line("  并须 $Δ_3/a_0^3>0$");
    }
    if input.slope[0] == 0.0 && input.constant[0] != 0.0 {
        sink.body_line("  把实际系数代回，逐条化简");
        for i in 1..=n {
            let mut p = h.coefficients[i];
            for v in &mut p {
                *v /= input.constant[0];
            }
            positive_condition(sink, &p);
        }
        if n >= 3 {
            positive_condition(sink, &h.delta2);
        }
        if n == 4 {
            let mut p = h.delta3;
            for v in &mut p {
                *v /= input.constant[0] * input.constant[0] * input.constant[0];
            }
            positive_condition(sink, &p);
        }
    }
    sink.step(3, "令各条件的分子或分母为零");
    sink.body_line("  实数根即稳定边界");
    let mut points = [0.0; 32];
    let count = h.boundaries(input.k_lo, input.k_hi, &mut points);
    /* The search domain is internal plumbing; only real boundaries are shown. */
    let inner_lo = if count > 0 && points[0] == input.k_lo { 1 } else { 0 };
    let inner_hi = if count > 0 && points[count - 1] == input.k_hi { count - 1 } else { count };
    for chunk in points[inner_lo..inner_hi].chunks(4) {
        row_values(sink, "  $K=", chunk);
    }
    sink.step(4, "每段取检验值，代回劳斯首列");
    sink.body_line("  段内各条件无零点，符号不变");
    let mut skipped_edge = false;
    for i in 0..count.saturating_sub(1) {
        let lo = points[i];
        let hi = points[i + 1];
        if lo == input.k_lo || hi == input.k_hi {
            skipped_edge = true;
            continue;
        }
        let k = lo + (hi - lo) * 0.5;
        let mut coeff = [0.0; CLIB_MAX_ORDER + 1];
        for j in 0..=n {
            coeff[j] = input.constant[j] + k * input.slope[j];
        }
        let mut table: ClbRouthResult = core::mem::zeroed();
        let ok = clib_routh_table(coeff.as_ptr(), input.order, &mut table) == CLIB_STATUS_OK
            && table.stable == 1;
        let mut l = Line::new();
        l.s("  $K\\in(");
        l.num(lo);
        l.s(",");
        l.num(hi);
        l.s(")$，取 $");
        l.num(k);
        l.s("$");
        sink.text_line(&l);
        row_values(
            sink,
            "  首列 $",
            &table.first_column[..table.row_count.max(0) as usize],
        );
        sink.body_line(if ok {
            "  同号且无零行，该段满足稳定条件"
        } else {
            "  不满足稳定条件，舍去该段"
        });
    }
    if skipped_edge {
        sink.body_line("  两端按同一条件判断，结论不变");
    }
    let mut result: ClbRouthIntervals = core::mem::zeroed();
    let status = clib_routh_parameter_exact(
        input.constant.as_ptr(),
        input.slope.as_ptr(),
        input.order,
        input.k_lo,
        input.k_hi,
        &mut result,
    );
    status_line(sink, status);
    if status != CLIB_STATUS_OK {
        if course_question!=0 {prepend_range_summary(input,sink,course_question,&result,[false;2],status);}
        return status;
    }
    sink.step(5, "取稳定段的并集，边界均为开区间");
    if result.interval_count == 0 {
        sink.body_line("【答】给定范围内无稳定 K");
        if course_question!=0 {prepend_range_summary(input,sink,course_question,&result,[false;2],status);}
        return status;
    }
    sink.body_line("【答】以下范围内系统渐近稳定");
    for i in 0..result.interval_count as usize {
        let lo = result.lo[i];
        let hi = result.hi[i];
        let mut l = Line::new();
        if lo == input.k_lo && hi == input.k_hi {
            l.s("      任意 K");
        } else {
            l.s("      $");
            if hi == input.k_hi && lo > input.k_lo {
                l.s("K>");
                l.small_ratio(lo);
            } else if lo == input.k_lo && hi < input.k_hi {
                l.s("K<");
                l.small_ratio(hi);
            } else {
                l.small_ratio(lo);
                l.s("<K<");
                l.small_ratio(hi);
            }
            l.s("$");
        }
        sink.text_line(&l);
    }
    if course_question!=0 {prepend_range_summary(input,sink,course_question,&result,[false;2],status);}
    status
}

fn jw_polynomial(input: &CnRouthInput, part: usize) -> Line {
    let mut l = Line::new();
    l.s(if part == 0 { "  $P=" } else { "  $Q=" });
    let mut any = false;
    for power in 0..=input.order as usize {
        if power % 2 != part {
            continue;
        }
        let idx = input.order as usize - power;
        let a = input.constant[idx];
        let b = input.slope[idx];
        if a == 0.0 && b == 0.0 {
            continue;
        }
        let negative = power % 4 >= 2;
        if negative {
            l.s("-");
        } else if any {
            l.s("+");
        }
        l.s("(");
        l.poly_var(&[a, b], 1, true, b'K');
        l.s(")");
        if power > 0 {
            l.s("ω");
            if power > 1 {
                l.s("^{");
                l.int(power as i32);
                l.s("}");
            }
        }
        any = true;
    }
    if !any {
        l.s("0");
    }
    l.s("=0$");
    l
}

unsafe fn critical(input: &CnRouthInput, sink: &mut CnDocSink) -> c_int {
    parameter_statement(input, sink,0);
    sink.body_line("      求虚轴根对应增益与振荡频率");
    let mut l = Line::new();
    l.s("  $ω\\in[");
    l.num(input.w_lo);
    l.s(",");
    l.num(input.w_hi);
    l.s("]$ rad/s");
    sink.text_line(&l);
    sink.step(0, "临界时令 $s=jω$，且 $ω>0$");
    sink.body_line("  $D(jω,K)=P+jQ$，实虚部均为零");
    sink.text_line(&jw_polynomial(input, 0));
    sink.text_line(&jw_polynomial(input, 1));
    let mut c: ClbRouthCritical = core::mem::zeroed();
    let status = clib_routh_critical(
        input.constant.as_ptr(),
        input.slope.as_ptr(),
        input.order,
        input.k_lo,
        input.k_hi,
        input.w_lo,
        input.w_hi,
        &mut c,
    );
    if status != CLIB_STATUS_OK {
        status_line(sink, status);
        sink.body_line("  此搜索要求 K 两端一稳一不稳");
        sink.body_line("  频率区间须包住对应虚轴根");
        sink.body_line("【答】未找到通过核验的虚轴根");
        return status;
    }
    let n = input.order as usize;
    if n < 2 {
        return CLIB_STATUS_INVALID;
    }
    let omega_squared =
        if n == 3 && input.slope[..3].iter().all(|&x| x == 0.0) && input.constant[0] != 0.0 {
            input.constant[2] / input.constant[0]
        } else {
            c.omega * c.omega
        };
    sink.step(1, "先由实虚部方程解出正频率");
    if n == 3 && input.slope[..3].iter().all(|&x| x == 0.0) && input.constant[0] != 0.0 {
        sink.body_line("  $Q=ω(a_2-a_0ω^2)=0$");
        let mut l = Line::new();
        l.s("  $ω^2=a_2/a_0=");
        l.num(input.constant[2]);
        l.s("/");
        l.num(input.constant[0]);
        l.s("=");
        l.num(c.omega * c.omega);
        l.s("$");
        sink.text_line(&l);
    } else {
        sink.body_line("  K 区间一稳一不稳，二分定位边界");
        sink.body_line("  联立 $P=0$、$Q=0$ 并核验残差");
    }
    value(sink, "  $ω_c=", c.omega, "$ rad/s");
    sink.step(2, "把频率代回另一方程求 K");
    if n == 3 && input.slope[..3].iter().all(|&x| x == 0.0) && input.slope[3] != 0.0 {
        sink.body_line("  $a_1ω_c^2=b_3+Km_3$");
        let mut l = Line::new();
        l.s("  $K_c=\\frac{");
        factor(&mut l, input.constant[1]);
        l.s("×");
        factor(&mut l, c.omega * c.omega);
        l.s("-");
        factor(&mut l, input.constant[3]);
        l.s("}{");
        l.num(input.slope[3]);
        l.s("}=");
        l.num(c.k_critical);
        l.s("$");
        sink.text_line(&l);
    } else {
        value(sink, "  联立方程解得 $K_c=", c.k_critical, "$");
    }
    let mut coeff = [0.0; CLIB_MAX_ORDER + 1];
    for i in 0..=n {
        coeff[i] = input.constant[i] + c.k_critical * input.slope[i];
    }
    sink.step(3, "代回特征式，核验其余根与重数");
    let mut l = Line::new();
    l.s("  $D(s,K_c)=");
    l.poly(&coeff, input.order, false);
    l.s("$");
    sink.text_line(&l);
    let mut local: ClbRouthResult = core::mem::zeroed();
    let table = if input.routh.is_null() {
        &mut local
    } else {
        &mut *input.routh
    };
    clib_routh_table(coeff.as_ptr(), input.order, table);
    sink.table();
    let mut q = [0.0; CLIB_MAX_ORDER + 1];
    for i in 0..n - 1 {
        q[i] = coeff[i]
            - if i >= 2 {
                omega_squared * q[i - 2]
            } else {
                0.0
            };
    }
    if table.zero_row != 0 {
        auxiliary(sink, table);
    }
    sink.body_line("  除去因子 $s^2+ω_c^2$，余式核验");
    let remainder = [
        coeff[n - 1]
            - if n >= 3 {
                omega_squared * q[n - 3]
            } else {
                0.0
            },
        coeff[n] - omega_squared * q[n - 2],
    ];
    value(sink, "  余式一次项系数 $", remainder[0], "$");
    value(sink, "  余式常数项 $", remainder[1], "$");
    let mut l = Line::new();
    l.s("  $Q(s)=");
    l.poly(&q, input.order - 2, false);
    l.s("$");
    sink.text_line(&l);
    let mut rest: ClbRouthResult = core::mem::zeroed();
    let scale = coeff[..=n]
        .iter()
        .fold(0.0, |v, a| v * c.omega.abs() + a.abs());
    let residual_ok =
        (remainder[0].abs() * c.omega + remainder[1].abs()) <= 1e-7 * scale.max(1e-300);
    let rest_ok = residual_ok
        && if n == 2 {
            q[0] != 0.0
        } else {
            clib_routh_table(q.as_ptr(), input.order - 2, &mut rest) == CLIB_STATUS_OK
                && rest.stable == 1
        };
    if n == 3 {
        value(sink, "  解 $Q(s)=0$ 得余根 $s_3=", -q[1] / q[0], "$");
    } else if n > 3 {
        row_values(
            sink,
            "  余因子劳斯首列 $",
            &rest.first_column[..rest.row_count.max(0) as usize],
        );
    }
    if rest_ok {
        sink.body_line("  余式通过数值核验，余因子为稳定式");
        sink.body_line("  故其余根全在左半平面，虚轴根单重");
        value(sink, "【答】$K_c=", c.k_critical, "$ 时临界稳定");
    } else {
        value(sink, "【答】虚轴根候选 $K_c=", c.k_critical, "$");
        sink.body_line("  其余根未通过稳定核验，不能判临界");
    }
    value(sink, "      $ω_c=", c.omega, "$ rad/s");
    status
}

unsafe fn cubic(input: &CnRouthInput, sink: &mut CnDocSink) -> c_int {
    sink.body_line("【题】$D(s)=s^3+as^2+bs+K$");
    let mut l = Line::new();
    l.s("      $a=");
    l.num(input.a);
    l.s("$，$b=");
    l.num(input.b);
    l.s("$，求稳定 K 范围");
    sink.text_line(&l);
    let mut product = 0.0;
    let status = clib_routh_cubic_parameter(input.a, input.b, &mut product);
    if status != CLIB_STATUS_OK {
        sink.body_line("  渐近稳定必要条件为 $a>0$、$b>0$");
        sink.body_line("【答】无使该三阶系统稳定的 K");
        return status;
    }
    sink.step(0, "按奇偶系数排前两行");
    sink.body_line("  $s^3:[1,b]$，$s^2:[a,K]$");
    sink.step(1, "逐项递推后两行的首元");
    sink.body_line("  $b_1=\\frac{ab-1×K}{a}=\\frac{ab-K}{a}$");
    let mut l = Line::new();
    l.s("  代入 $b_1=\\frac{");
    factor(&mut l, input.a);
    l.s("×");
    factor(&mut l, input.b);
    l.s("-K}{");
    l.num(input.a);
    l.s("}=\\frac{");
    l.num(product);
    l.s("-K}{");
    l.num(input.a);
    l.s("}$");
    sink.text_line(&l);
    sink.body_line("  $c_1=\\frac{b_1K-a×0}{b_1}=K$");
    sink.body_line("  整理得到完整劳斯表");
    sink.table();
    sink.step(2, "首项为正，首列须全部大于零");
    sink.body_line("  $1>0$，$a>0$，$(ab-K)/a>0$，$K>0$");
    sink.body_line("  因 $a>0$，得 $ab-K>0$");
    sink.step(3, "联立不等式并代入已知参数");
    sink.body_line("  $K>0$ 且 $K<ab$，故 $0<K<ab$");
    let mut l = Line::new();
    l.s("  $ab=");
    factor(&mut l, input.a);
    l.s("×");
    factor(&mut l, input.b);
    l.s("=");
    l.num(product);
    l.s("$");
    sink.text_line(&l);
    sink.step(4, "检查被排除的两个端点");
    sink.body_line("  $K=0$ 时 $D(0)=0$，存在原点根");
    sink.body_line("  $K=ab$ 时 $D=(s+a)(s^2+b)$");
    sink.body_line("  含虚轴根 $±j\\sqrt{b}$，非渐近稳定");
    let mut l = Line::new();
    l.s("【答】$0<K<");
    l.num(product);
    l.s("$ 时系统渐近稳定");
    sink.text_line(&l);
    status
}

/// # Safety
/// 输入、文档槽位和所需的 routh 输出指针有效，阶数由调用方校验。
unsafe fn write_routh_document(
    input: *const CnRouthInput,
    type_index: i32,
    sink: *mut CnDocSink,
    course_question:i32,
) -> i32 {
    if input.is_null() || sink.is_null() {
        return CLIB_STATUS_INVALID;
    }
    let i = &*input;
    let s = &mut *sink;
    match type_index {
        0 => stability(i, s),
        1 if course_question == 0 => full_range(i, s, false, None),
        1 if i.k_lo == 0.0 && i.k_hi == 0.0 => {
            let mut input = *i;
            if let Ok(conditions) = HurwitzConditions::new(&i.constant, &i.slope, i.order as usize) {
                if let Some(radius) = conditions.boundary_radius() {
                    input.k_lo = -radius;
                    input.k_hi = radius;
                }
            }
            range(&input, s, course_question)
        }
        1 => range(i, s, course_question),
        2 => critical(i, s),
        3 => cubic(i, s),
        4 => full_range(i, s, true, None),
        _ => CLIB_STATUS_INVALID,
    }
}

/// # Safety
/// Pointers reference valid input, count factor arrays and lengths, and a writable sink.
#[no_mangle]
pub unsafe extern "C" fn cn_rust_doc_routh_factored(
    input: *mut CnRouthInput, factors: *const f64, lengths: *const u8,
    count: u8, sink: *mut CnDocSink,
) -> i32 {
    if input.is_null() || factors.is_null() || lengths.is_null() || sink.is_null() ||
        !(1..=4).contains(&count) { return CLIB_STATUS_INVALID; }
    let input = &mut *input;
    let sink = &mut *sink;
    let count = count as usize;
    let lengths = core::slice::from_raw_parts(lengths, count);
    let factors = core::slice::from_raw_parts(factors.cast::<[f64; 5]>(), count);
    if !(1..=4).contains(&input.order) || lengths.iter().any(|&n| !(1..=5).contains(&n)) ||
        lengths.iter().map(|&n| i32::from(n) - 1).sum::<i32>() != input.order {
        return CLIB_STATUS_INVALID;
    }
    let mut expansion = FactorExpansion {
        count, polynomials: [[0.0; 5]; 4], powers: [0; 4],
        products: [[0.0; 5]; 4], product_powers: [0; 4],
    };
    for i in 0..count {
        let size = lengths[i] as usize;
        let coefficients = &factors[i][..size];
        if coefficients[0] == 0.0 || coefficients.iter().any(|v| !v.is_finite()) {
            status_line(sink, CLIB_STATUS_INVALID);
            return CLIB_STATUS_INVALID;
        }
        expansion.polynomials[i][..size].copy_from_slice(coefficients);
        expansion.powers[i] = size as i32 - 1;
    }
    let last = count - 1;
    expansion.products[last] = expansion.polynomials[last];
    expansion.product_powers[last] = expansion.powers[last];
    for i in (0..last).rev() {
        let prior = expansion.products[i + 1];
        // Convolution preserves the order whether powers ascend or descend.
        let len = crate::core::poly_mul_asc(&factors[i][..lengths[i] as usize],
            &prior[..=expansion.product_powers[i + 1] as usize], &mut expansion.products[i]);
        expansion.product_powers[i] = len as i32 - 1;
        if expansion.products[i][..len].iter().any(|v| !v.is_finite()) {
            status_line(sink, CLIB_STATUS_OVERFLOW);
            return CLIB_STATUS_OVERFLOW;
        }
    }
    input.constant[..=input.order as usize]
        .copy_from_slice(&expansion.products[0][..=input.order as usize]);
    full_range(input, sink, true, if count == 1 { None } else { Some(&expansion) })
}

#[no_mangle]
pub unsafe extern "C" fn cn_rust_doc_routh(
    input:*const CnRouthInput,type_index:i32,sink:*mut CnDocSink,
)->i32 {write_routh_document(input,type_index,sink,0)}

/// Course-source Q13/Q14 variant prepends a summary from the exact interval
/// result already computed by `range`, including endpoint inclusion checks.
#[no_mangle]
pub unsafe extern "C" fn cn_rust_doc_routh_course(
    input:*const CnRouthInput,type_index:i32,question:i32,sink:*mut CnDocSink,
)->i32 {write_routh_document(input,type_index,sink,question)}
