//! 时域分析五页的解答编排(自 C `build_time` + `doc_time_metrics` 迁移)。

use core::ffi::c_int;

use crate::cmath::{c_atan2, c_log, c_sqrt};
use crate::doc_sink::{status_line, CnDocSink, Line};
use crate::time_domain::{
    clib_time_canonical, clib_time_from_pole, clib_time_full, clib_time_zeta_from_mp,
};
use crate::types::{ClbTimeMetrics, CLIB_STATUS_INVALID, CLIB_STATUS_OK};

const FROM_SCRATCH: i32 = 0;
const FROM_ROOTS: i32 = 1;
const PI: f64 = core::f64::consts::PI;

pub(crate) unsafe fn overshoot_steps(sink: &mut CnDocSink, step: i32, m: &ClbTimeMetrics) {
    let root = c_sqrt(1.0 - m.zeta * m.zeta);
    let exponent = PI * m.zeta / root;
    sink.step(step, "相对超调量 $M_p=e^{-k}$");
    sink.body_line(" $k=\\frac{πζ}{\\sqrt{1-ζ^2}}$");
    let mut line = Line::new();
    line.s(" $k=\\frac{"); line.num(PI); line.s("×"); line.num(m.zeta);
    line.s("}{"); line.num(root); line.s("}=");
    line.num(exponent);
    line.s("$"); sink.text_line(&line);
    let mut line = Line::new();
    line.s(" $M_p=e^{-"); line.num(exponent); line.s("}=");
    line.num(m.mp_percent / 100.0); line.s("$"); sink.text_line(&line);
    let mut line = Line::new();
    line.s(" $\\mathrm{P.O.}=M_p×100$% $=");
    line.num(m.mp_percent); line.s("$%"); sink.text_line(&line);
}

pub(crate) unsafe fn rise_time_step(sink: &mut CnDocSink, step: i32, zeta: f64, wd: f64) -> f64 {
    let beta = c_atan2(c_sqrt(1.0 - zeta * zeta), zeta);
    let tr = (PI - beta) / wd;
    sink.step(step, "上升时间 $t_r=\\frac{π-\\arccos ζ}{ω_d}$");
    let mut line = Line::new();
    line.s(" $β=\\arccos("); line.num(zeta); line.s(")=");
    line.num(beta); line.s("$ rad"); sink.text_line(&line);
    let mut line = Line::new();
    line.s(" $t_r=("); line.num(PI); line.s("-"); line.num(beta);
    line.s(")/"); line.num(wd); line.s("$"); sink.text_line(&line);
    tr
}

#[repr(C)]
pub struct CnTimeInput {
    pub zeta: f64,
    pub wn: f64,
    pub mp: f64,
    pub a: f64,
    pub b: f64,
    pub sigma: f64,
    pub wd: f64,
    pub gain: f64,
    pub pole: f64,
    pub target_zeta: f64,
}

/// 这一页要画阶跃响应:把 ζ、ωn 交给 C 的 `cn_prepare_step` 去准备绘图区。
unsafe fn request_plot(sink: &mut CnDocSink, zeta: f64, wn: f64) {
    sink.plot_request = 1;
    sink.plot_zeta = zeta;
    sink.plot_wn = wn;
}

/// 欠阻尼指标:按"特征根 → 阶跃响应 → 峰值时刻 → 超调量 → 调节时间"逐步写。
/// `known` 说明这页已经知道了什么,只决定从哪一步开始写(步骤号上限是 9)。
unsafe fn metrics(
    sink: &mut CnDocSink,
    m: &ClbTimeMetrics,
    mut step: i32,
    known: i32,
    with_a: bool,
    with_answer: bool,
) {
    if m.zeta == 0.0 {
        sink.step(step, "$ζ=0$，阶跃响应等幅振荡");
        sink.body_line(if with_answer {
            "【答】无阻尼，无有限调节时间"
        } else {
            "  无阻尼衰减，无有限调节时间"
        });
        request_plot(sink, m.zeta, m.wn);
        return;
    }
    if m.zeta >= 1.0 {
        sink.step(
            step,
            if m.zeta == 1.0 {
                "$ζ=1$ 为临界阻尼"
            } else {
                "$ζ>1$ 为过阻尼"
            },
        );
        sink.body_line("  阶跃响应单调无超调，峰值指标不适用");
        sink.body_line("  不使用欠阻尼的 $t_s≈4/(ζω_n)$");
        if with_answer {
            sink.body_line("【答】无超调，未计算 2% 调节时间");
        }
        request_plot(sink, m.zeta, m.wn);
        return;
    }
    /* 全式只写一次特征根:把根号套进分式会让一行高到 29 像素;
    e 的指数里只放 `-σt`、`-k` 这类简单形状,复合指数会按正文字号排出来。 */
    let sigma = m.zeta * m.wn;
    let wd = m.wn * c_sqrt(1.0 - m.zeta * m.zeta);
    let amplitude = 1.0 / c_sqrt(1.0 - m.zeta * m.zeta);

    if known == FROM_SCRATCH {
        sink.step(step, "特征根 $s_1,s_2=-ζω_n±jω_n\\sqrt{1-ζ^2}$");
        step += 1;
    }

    let mut line = Line::new();
    line.mark(step);
    line.s(" $σ=");
    line.num(sigma);
    line.s("$、$ω_d=");
    line.num(wd);
    if with_a {
        /* A 是振幅简写(1/√(1-ζ²));两个 7 位数字占满一行时省掉它。 */
        line.s("$、$A=");
        line.num(amplitude);
    }
    line.s("$");
    sink.text_line(&line);
    step += 1;

    if !with_a {
        sink.body_line("  $A=1/\\sqrt{1-ζ^2}$");
    }
    sink.body_line("  $β=\\arccos ζ$，零初始单位增益模型");
    sink.step(step, "$c(t)=1-Ae^{-σt}\\sin(ω_d t+β)$");
    step += 1;

    let mut line = Line::new();
    line.mark(step);
    line.s(" $dc/dt=0$：$t_p=π/ω_d=");
    line.num(m.tp);
    line.s("$ s");
    sink.text_line(&line);
    step += 1;

    overshoot_steps(sink, step, m);
    step += 1;

    let tr = rise_time_step(sink, step, m.zeta, wd);
    course_plain_value(sink, "上升时间=", tr, "s");
    step += 1;

    sink.step(step, "±5% 带：$t_s≈3/(ζω_n)$");
    course_plain_value(sink, "5%调节时间≈", 3.0 / sigma, "s");
    let mut line = Line::new();
    line.s(" ±2% 带：$t_s≈4/(ζω_n)=");
    line.num(m.ts);
    line.s("$ s");
    sink.text_line(&line);

    if !with_answer {
        request_plot(sink, m.zeta, m.wn);
        return;
    }
    /* 答必须回代数字:四个小数位装不下"三个指标 + 一句结论",所以分两行。 */
    let mut line = Line::new();
    line.s("【答】P.O.=");
    line.num(m.mp_percent);
    line.s("%");
    sink.text_line(&line);

    let mut line = Line::new();
    line.s("      tp=");
    line.num(m.tp);
    line.s("s，ts≈");
    line.num(m.ts);
    line.s("s(2%)");
    sink.text_line(&line);
    request_plot(sink, m.zeta, m.wn);
}

unsafe fn build_zeta_wn(input: &CnTimeInput, sink: &mut CnDocSink) -> c_int {
    let mut line = Line::new();
    line.s("【题】二阶系统 $ζ=");
    line.num(input.zeta);
    line.s("$、$ω_n=");
    line.num(input.wn);
    line.s("$");
    sink.text_line(&line);
    sink.body_line("     求超调及阶跃响应时间");
    if input.zeta < 0.0 || input.wn <= 0.0 {
        status_line(sink, CLIB_STATUS_INVALID);
        return CLIB_STATUS_INVALID;
    }
    let mut m: ClbTimeMetrics = core::mem::zeroed();
    let status = clib_time_full(
        0.0,
        2.0 * input.zeta * input.wn,
        input.wn * input.wn,
        &mut m,
    );
    status_line(sink, status);
    if status == CLIB_STATUS_OK {
        metrics(sink, &m, 0, FROM_SCRATCH, true, true);
    }
    status
}

unsafe fn build_zeta_from_mp(input: &CnTimeInput, sink: &mut CnDocSink) -> c_int {
    let mut v = 0.0f64;
    let mut line = Line::new();
    line.s("【题】百分比超调 P.O.=");
    line.num(input.mp);
    line.s("%");
    sink.text_line(&line);
    sink.body_line("     反求阻尼比");
    let status = clib_time_zeta_from_mp(input.mp, &mut v);
    status_line(sink, status);
    if status != CLIB_STATUS_OK {
        return status;
    }
    /* 反解不背公式:两边取对数把指数撕开,再平方化成 ζ 的二次式;
    ln 暂记为 k,指数里只剩 `-k` 这种简单形状,行高才压得住。 */
    let k = -c_log(input.mp / 100.0);

    sink.step(0, "$M_p=e^{-k}$，$k=πζ/\\sqrt{1-ζ^2}$");
    sink.body_line(" 百分比超调 $\\mathrm{P.O.}=M_p×100$%");

    let mut line = Line::new();
    line.mark(1);
    line.s(" $e^{-k}=");
    line.num(input.mp / 100.0);
    line.s("$，$k=-\\ln");
    line.num(input.mp / 100.0);
    line.s("=");
    line.num(k);
    line.s("$");
    sink.text_line(&line);

    sink.step(2, "两边平方：$k^2(1-ζ^2)=π^2ζ^2$");

    let mut line = Line::new();
    line.mark(3);
    line.s(" 解得 $ζ=k/\\sqrt{π^2+k^2}=");
    line.num(v);
    line.s("$");
    sink.text_line(&line);

    let mut line = Line::new();
    line.s("【答】$ζ=");
    line.num(v);
    line.s("$");
    sink.text_line(&line);
    sink.body_line("      标准欠阻尼二阶模型");
    status
}

unsafe fn course_characteristic_model(input:&CnTimeInput,sink:&mut CnDocSink) {
    let ascending=[input.b,input.a,1.0];
    let descending=[1.0,input.a,input.b];
    let mut line=Line::new();line.s("$D(s)=");line.poly(&descending,2,false);line.s("$");
    if line.fits(){sink.text_line(&line);}
    else{sink.polynomial_lines("$D(s)$",&ascending,2,false);}
}

unsafe fn course_plain_value(sink:&mut CnDocSink,label:&str,value:f64,unit:&str) {
    let mut line=Line::new();line.s(label);line.num(value);line.s(unit);sink.text_line(&line);
}

unsafe fn build_course_characteristic(input:&CnTimeInput,sink:&mut CnDocSink)->c_int {
    if !input.a.is_finite() || !input.b.is_finite() {
        sink.body_line("输入有误");sink.body_line("二阶系数必须为有限数");
        return CLIB_STATUS_INVALID;
    }
    sink.body_line("Q15 二阶指标");
    course_characteristic_model(input,sink);
    if input.b==0.0 {
        sink.body_line(if input.a<0.0 {"b=0含原点根，且负阻尼；闭环不稳定"}
            else {"b=0含原点根，闭环不渐近稳定"});
        return CLIB_STATUS_INVALID;
    }
    if input.b<0.0 {
        sink.body_line("b<0，特征根一正一负，闭环不稳定");
        return CLIB_STATUS_INVALID;
    }
    if input.a<0.0 {
        sink.body_line("a<0为负阻尼，闭环不稳定");
        return CLIB_STATUS_INVALID;
    }

    let mut metrics:ClbTimeMetrics=core::mem::zeroed();
    let status=clib_time_full(0.0,input.a,input.b,&mut metrics);
    if status!=CLIB_STATUS_OK {
        sink.body_line("该模型超出时域指标内核支持范围");
        return status;
    }
    let mut line=Line::new();
    line.s("$ω_n=");line.num(metrics.wn);line.s("$，$ζ=");
    line.num(metrics.zeta);line.s("$");sink.text_line(&line);

    if metrics.zeta==0.0 {
        sink.body_line("a=0：无阻尼等幅振荡，无有限调节时间");
        sink.body_line("【依据】$ω_n^2=b$，$ζ=a/(2ω_n)=0$");
        request_plot(sink,metrics.zeta,metrics.wn);
        return status;
    }
    if metrics.zeta>=1.0 {
        sink.body_line("ζ≥1：单调无超调，不使用欠阻尼近似");
        sink.body_line("【依据】$ω_n^2=b$，$ζ=a/(2ω_n)$");
        sink.body_line("峰值时间不适用；不套$t_s≈4/(ζω_n)$");
        request_plot(sink,metrics.zeta,metrics.wn);
        return status;
    }

    sink.body_line("标准无零点二阶，零初值单位阶跃");
    /* Homework flow: compare with the standard form, then substitute every
     * number before the final answer.  The step numbers are not decoration:
     * each line carries one relation and its numeric value. */
    sink.step(0,"与标准式 $s^2+2ζω_ns+ω_n^2$ 比较");
    let mut line=Line::new();
    line.s(" $ω_n=\\sqrt{b}=\\sqrt{");line.num(input.b);line.s("}=");
    line.num(metrics.wn);line.s("$");sink.text_line(&line);
    let mut line=Line::new();
    line.s(" $ζ=a/(2\\sqrt{b})$");sink.text_line(&line);
    let mut line=Line::new();
    line.s(" $ζ=");line.num(input.a);line.s("/(2×");
    line.num(metrics.wn);line.s(")=");line.num(metrics.zeta);line.s("$");
    sink.text_line(&line);

    let root=c_sqrt(1.0-metrics.zeta*metrics.zeta);
    let wd=metrics.wn*root;
    sink.step(1,"$ω_d=ω_n\\sqrt{1-ζ^2}$");
    let mut line=Line::new();
    line.s(" $=");line.num(metrics.wn);line.s("×");line.num(root);
    line.s("=");line.num(wd);line.s("$ rad/s");sink.text_line(&line);

    sink.step(2,"$t_p=π/ω_d$");
    let mut line=Line::new();
    line.s(" $=");line.num(core::f64::consts::PI);line.s("/");
    line.num(wd);line.s("=");line.num(metrics.tp);line.s("$ s");
    sink.text_line(&line);
    course_plain_value(sink,"峰值时间=",metrics.tp,"s");

    overshoot_steps(sink, 3, &metrics);
    let tr = rise_time_step(sink, 4, metrics.zeta, wd);
    course_plain_value(sink,"上升时间t_r=",tr,"s");

    let ts5=3.0/(metrics.zeta*metrics.wn);
    sink.step(5,"±5%：$t_s≈3/(ζω_n)$");
    let mut line=Line::new();
    line.s(" $=3/");line.num(metrics.zeta*metrics.wn);line.s("=");
    line.num(ts5);line.s("$ s");sink.text_line(&line);
    course_plain_value(sink,"5%调节时间≈",ts5,"s");
    sink.body_line("±2%：$t_s≈4/(ζω_n)$");
    let mut line=Line::new();
    line.s(" $=4/");line.num(metrics.zeta*metrics.wn);line.s("=");
    line.num(metrics.ts);line.s("$ s");sink.text_line(&line);
    course_plain_value(sink,"2%调节时间≈",metrics.ts,"s");

    let td=2.0*core::f64::consts::PI/wd;
    sink.step(6,"$T_d=2π/ω_d$，$N≈t_s/T_d$");
    let mut line=Line::new();
    line.s(" $T_d=");line.num(td);line.s("$ s");sink.text_line(&line);
    let cycles=metrics.ts/td;
    let mut line=Line::new();
    line.s(" 5% $N≈");line.num(ts5/td);line.s("$，2% $N≈");
    line.num(cycles);line.s("$");sink.text_line(&line);

    let mut line=Line::new();
    line.s("【答】P.O.=");line.num(metrics.mp_percent);
    line.s("%，tp=");line.num(metrics.tp);line.s("s");
    sink.text_line(&line);
    let mut line=Line::new();
    line.s("      ts≈");line.num(ts5);line.s("s(5%)、");
    line.num(metrics.ts);line.s("s(2%)");
    sink.text_line(&line);
    request_plot(sink,metrics.zeta,metrics.wn);
    status
}

unsafe fn build_characteristic(input: &CnTimeInput, sink: &mut CnDocSink,
    course_summary: bool) -> c_int {
    if course_summary {return build_course_characteristic(input,sink);}
    let mut m: ClbTimeMetrics = core::mem::zeroed();
    let mut line = Line::new();
    line.s("【题】$D(s)=s^2+as+b$，$a=");
    line.num(input.a);
    line.s("$、$b=");
    line.num(input.b);
    line.s("$");
    sink.text_line(&line);
    sink.step(0, "比对二阶式：$2ζω_n=a$、$ω_n^2=b$");
    let status = clib_time_full(0.0, input.a, input.b, &mut m);
    status_line(sink, status);
    if status != CLIB_STATUS_OK {
        return status;
    }
    let mut line = Line::new();
    line.mark(1);
    line.s(" $ω_n=\\sqrt{b}=");
    line.num(m.wn);
    line.s("$、$ζ=a/(2ω_n)=");
    line.num(m.zeta);
    line.s("$");
    sink.text_line(&line);
    metrics(sink, &m, 2, FROM_SCRATCH, true, true);
    status
}

unsafe fn build_from_pole(input: &CnTimeInput, sink: &mut CnDocSink) -> c_int {
    let mut zeta = 0.0f64;
    let mut wn = 0.0f64;
    /* 题面分两行:极点写法 + 已知值 + "求指标"合起来超 186 像素。 */
    sink.body_line("【题】主导极点 $p_r±jω_d$");
    let mut line = Line::new();
    line.s("     $p_r=");
    line.num(input.sigma);
    line.s("$、$ω_d=");
    line.num(input.wd);
    line.s("$，求指标");
    sink.text_line(&line);
    sink.body_line("  以下按主导二阶模型估算");
    let status = clib_time_from_pole(input.sigma, input.wd, &mut zeta, &mut wn);
    status_line(sink, status);
    if status != CLIB_STATUS_OK {
        return status;
    }
    /* 极点已经给了模长和实部,所以从"模长 → ζ"起步,不再重写特征根。 */
    let mut line = Line::new();
    line.mark(0);
    line.s(" 模长 $ω_n=\\sqrt{p_r^2+ω_d^2}=");
    line.num(wn);
    line.s("$");
    sink.text_line(&line);

    let mut line = Line::new();
    line.mark(1);
    line.s(" $ζ=-p_r/ω_n=");
    line.num(zeta);
    line.s("$");
    sink.text_line(&line);

    let mut m: ClbTimeMetrics = core::mem::zeroed();
    let status = clib_time_full(0.0, 2.0 * zeta * wn, wn * wn, &mut m);
    status_line(sink, status);
    if status != CLIB_STATUS_OK {
        return status;
    }
    metrics(sink, &m, 2, FROM_ROOTS, true, true);
    status
}

unsafe fn build_canonical(input: &CnTimeInput, sink: &mut CnDocSink) -> c_int {
    let mut tau = 0.0f64;
    let mut wn = 0.0f64;
    /* 题面两行:先给对象,再给设计目标(取 ζ=给定值 → 解 τ)。 */
    sink.body_line("【题】$G=K/(s(s+a))$，$H=1+τs$");
    let mut line = Line::new();
    line.s("     $K=");
    line.num(input.gain);
    line.s("$、$a=");
    line.num(input.pole);
    line.s("$，取 $ζ=");
    line.num(input.target_zeta);
    line.s("$");
    sink.text_line(&line);

    let mut line = Line::new();
    line.mark(0);
    line.s(" 闭环 $D(s)=s^2+(a+Kτ)s+K$");
    sink.text_line(&line);

    let status = clib_time_canonical(input.gain, input.pole, input.target_zeta, &mut tau, &mut wn);
    status_line(sink, status);
    if status != CLIB_STATUS_OK {
        return status;
    }
    /* 比对 → 解出 τ → 再按 τ 回算指标,闭合"设计-校验"这一步。 */
    let mut line = Line::new();
    line.mark(1);
    line.s(" $ω_n=√K=");
    line.num(wn);
    line.s("$、$2ζω_n=a+Kτ$");
    sink.text_line(&line);

    let mut line = Line::new();
    line.mark(2);
    if tau < 0.0 {
        line.s(" 解得 $τ=");
        line.num(tau);
        line.s("$ 为负，无物理意义");
        sink.text_line(&line);
        sink.body_line("【答】$τ<0$，测速反馈无法达到目标阻尼");
        return status;
    }
    line.s(" $τ=(2ζω_n-a)/K=");
    line.num(tau);
    line.s("$");
    sink.text_line(&line);

    let mut m: ClbTimeMetrics = core::mem::zeroed();
    let status = clib_time_full(0.0, input.pole + input.gain * tau, input.gain, &mut m);
    status_line(sink, status);
    if status != CLIB_STATUS_OK {
        return status;
    }
    metrics(sink, &m, 3, FROM_ROOTS, false, false);
    /* 被问的是 τ:答先说 τ,再给设计出来的指标,三行各自独立读数。 */
    let mut line = Line::new();
    line.s("【答】$τ=");
    line.num(tau);
    line.s("$");
    sink.text_line(&line);

    let mut line = Line::new();
    line.s("      P.O.=");
    line.num(if m.zeta == 0.0 { 100.0 } else { m.mp_percent });
    line.s("%");
    sink.text_line(&line);

    let mut line = Line::new();
    line.s("      ts=");
    if m.zeta > 0.0 && m.zeta < 1.0 {
        line.num(m.ts);
        line.s("s，欠阻尼近似");
    } else {
        line.s(if m.zeta == 0.0 {
            "∞，等幅振荡"
        } else {
            "未求，无振荡"
        });
    }
    sink.text_line(&line);
    status
}

/// 时域一类(1.0–1.4)的解答页。
///
/// # Safety
/// `input` 与 `sink` 必须是调用方上下文里的有效结构。
unsafe fn write_time_document(
    input: *const CnTimeInput,
    type_index: i32,
    sink: *mut CnDocSink,
    course_summary: bool,
) -> i32 {
    if input.is_null() || sink.is_null() {
        return CLIB_STATUS_INVALID;
    }
    let input = &*input;
    let sink = &mut *sink;
    /* 空态:没请求绘图时清掉上一次的 ζ、ωn,免得陈旧数据被画出来。 */
    sink.plot_request = 0;
    sink.plot_zeta = 0.0;
    sink.plot_wn = 0.0;
    match type_index {
        0 => build_zeta_wn(input, sink),
        1 => build_zeta_from_mp(input, sink),
        2 => build_characteristic(input, sink, course_summary),
        3 => build_from_pole(input, sink),
        _ => build_canonical(input, sink),
    }
}

#[no_mangle]
pub unsafe extern "C" fn cn_rust_doc_time(
    input:*const CnTimeInput,type_index:i32,sink:*mut CnDocSink,
)->i32 {write_time_document(input,type_index,sink,false)}

/// Course-source Q15 variant reuses the worked solution's time metrics.
#[no_mangle]
pub unsafe extern "C" fn cn_rust_doc_time_course(
    input:*const CnTimeInput,type_index:i32,sink:*mut CnDocSink,
)->i32 {write_time_document(input,type_index,sink,true)}
