//! 稳定裕度五页的解答编排(自 C `build_margin` 迁移)。
//!
//! 绘图准备全部留在 C(`prepare_pz` 与 `plot_*` 是画布状态);这里只写文字。

use core::ffi::c_int;

use crate::doc_sink::{pz_line, status_line, CnDocSink, Line};
use crate::margin::{
    clib_margin_gain, clib_margin_integrator_lag, clib_margin_kmax, clib_margin_lead,
    clib_margin_phase,
};
use crate::types::{
    ClbCplx, ClbMarginGain, ClbMarginIntLag, ClbMarginKmax, ClbMarginLead, ClbMarginPhase,
    CLIB_STATUS_INVALID, CLIB_STATUS_OK,
};

pub const MAX_PZ: usize = 12;

#[repr(C)]
pub struct CnMarginInput {
    pub pole_count: i32,
    pub zero_count: i32,
    pub poles: [ClbCplx; MAX_PZ],
    pub zeros: [ClbCplx; MAX_PZ],
    pub gain: f64,
    pub lo: f64,
    pub hi: f64,
    pub a: f64,
    pub b: f64,
    pub target: f64,
    /// 输出:3 型页解出的 K_max,供 C 按它缩放绘图。
    pub plot_gain: f64,
}

unsafe fn search_line(input: &CnMarginInput, sink: &mut CnDocSink, with_gain: bool) {
    let mut line = Line::new();
    if with_gain {
        line.s("  $K=");
        line.num(input.gain);
        line.s("$，");
    }
    line.s("$ω\\in[");
    line.num(input.lo);
    line.s(",");
    line.num(input.hi);
    line.s("]$ rad/s");
    sink.text_line(&line);
}

unsafe fn build_gain(input: &CnMarginInput, sink: &mut CnDocSink) -> c_int {
    pz_line(
        sink,
        "【题】极点",
        &input.poles[..input.pole_count.max(0) as usize],
    );
    pz_line(
        sink,
        "  零点",
        &input.zeros[..input.zero_count.max(0) as usize],
    );
    search_line(input, sink, true);
    sink.body_line("  由上述开环求增益裕度");
    sink.step(0, "穿越点：$\\mathrm{Im}L=0$、$\\mathrm{Re}L<0$");
    let mut g: ClbMarginGain = core::mem::zeroed();
    let status = clib_margin_gain(
        input.poles.as_ptr(),
        input.pole_count,
        input.zeros.as_ptr(),
        input.zero_count,
        input.gain,
        input.lo,
        input.hi,
        &mut g,
    );
    status_line(sink, status);
    if status != CLIB_STATUS_OK {
        return status;
    }
    let mut line = Line::new();
    line.s("  得 $ω_p=");
    line.num(g.omega_pc);
    line.s("$（限搜索区间）");
    sink.text_line(&line);

    sink.step(1, "$h=1/|L(jω_p)|$，$h_{dB}=20\\lg h$");

    let mut line = Line::new();
    line.s("  $h=");
    line.num(g.gm_ratio);
    line.s("$，$h_{dB}=");
    line.num(g.gm_db);
    line.s("$ dB");
    sink.text_line(&line);

    let mut line = Line::new();
    line.s("【答】局部增益裕度 $h=");
    line.num(g.gm_ratio);
    line.s("$");
    sink.text_line(&line);
    sink.body_line("  单个交越点不能判定闭环稳定性");
    status
}

unsafe fn build_phase(input: &CnMarginInput, sink: &mut CnDocSink) -> c_int {
    pz_line(
        sink,
        "【题】极点",
        &input.poles[..input.pole_count.max(0) as usize],
    );
    pz_line(
        sink,
        "  零点",
        &input.zeros[..input.zero_count.max(0) as usize],
    );
    search_line(input, sink, true);
    sink.body_line("  由上述开环求相角裕度");
    sink.step(0, "幅值穿越：解 $|L(jω_c)|=1$");
    let mut p: ClbMarginPhase = core::mem::zeroed();
    let status = clib_margin_phase(
        input.poles.as_ptr(),
        input.pole_count,
        input.zeros.as_ptr(),
        input.zero_count,
        input.gain,
        input.lo,
        input.hi,
        &mut p,
    );
    status_line(sink, status);
    if status != CLIB_STATUS_OK {
        return status;
    }
    let mut line = Line::new();
    line.s("  得 $ω_c=");
    line.num(p.omega_gc);
    line.s("$（限搜索区间）");
    sink.text_line(&line);

    sink.step(1, "$γ=180°+\\arg L(jω_c)$");

    let mut line = Line::new();
    line.s("  $γ=");
    line.num(p.pm_deg);
    line.s("°$");
    sink.text_line(&line);

    let mut line = Line::new();
    line.s("【答】$γ=");
    line.num(p.pm_deg);
    line.s("°$（该交越点）");
    sink.text_line(&line);
    sink.body_line("  单个交越点不能判定闭环稳定性");
    status
}

unsafe fn build_kmax(input: &CnMarginInput, sink: &mut CnDocSink, plot_gain: &mut f64) -> c_int {
    pz_line(
        sink,
        "【题】极点",
        &input.poles[..input.pole_count.max(0) as usize],
    );
    sink.body_line("  $L_0$ 分子为 1，求目标裕度下的 K");
    search_line(input, sink, false);
    let mut line = Line::new();
    line.s("  目标 $γ=");
    line.num(input.target);
    line.s("°$，$L=K·L_0$");
    sink.text_line(&line);

    sink.step(0, "求满足目标裕度的交越频率");
    sink.body_line("  $\\arg L_0(jω_c)=γ-180°$");
    let mut k: ClbMarginKmax = core::mem::zeroed();
    let status = clib_margin_kmax(
        input.poles.as_ptr(),
        input.pole_count,
        input.target,
        input.lo,
        input.hi,
        &mut k,
    );
    status_line(sink, status);
    if status != CLIB_STATUS_OK {
        return status;
    }
    let mut line = Line::new();
    line.s("  $ω_c=");
    line.num(k.omega);
    line.s("$");
    sink.text_line(&line);

    sink.step(1, "幅值为 1，$K=1/|L_0(jω_c)|$");

    let mut line = Line::new();
    line.s("【答】$K=");
    line.num(k.k_max);
    line.s("$（局部交越点成立）");
    sink.text_line(&line);
    /* 3 型页的绘图要按解出的增益重画:把结果交给 C。 */
    *plot_gain = k.k_max;
    status
}

unsafe fn build_int_lag(input: &CnMarginInput, sink: &mut CnDocSink) -> c_int {
    let mut line = Line::new();
    line.s("【题】$L(s)=K/(s(s+a))$，$K=");
    line.num(input.a);
    line.s("$、$a=");
    line.num(input.b);
    line.s("$");
    sink.text_line(&line);

    sink.step(0, "由 $|L(jω_c)|=1$ 得");
    sink.body_line("  $ω_c^2(ω_c^2+a^2)=K^2$");
    let mut r: ClbMarginIntLag = core::mem::zeroed();
    let status = clib_margin_integrator_lag(input.a, input.b, &mut r);
    status_line(sink, status);
    if status != CLIB_STATUS_OK {
        return status;
    }
    let mut line = Line::new();
    line.s("  解得 $ω_c=");
    line.num(r.x);
    line.s("$");
    sink.text_line(&line);

    sink.step(1, "$γ=90°-\\arctan(ω_c/a)$");

    let mut line = Line::new();
    line.s("  $γ=");
    line.num(r.phase_deg);
    line.s("°$，滞后角 $φ=");
    line.num(r.phi_deg);
    line.s("°$");
    sink.text_line(&line);

    let mut line = Line::new();
    line.s("【答】相角裕度 $γ=");
    line.num(r.phase_deg);
    line.s("°$");
    sink.text_line(&line);
    status
}

unsafe fn build_lead(input: &CnMarginInput, sink: &mut CnDocSink) -> c_int {
    sink.body_line("【题】$G_c(s)=(1+αTs)/(1+Ts)$");
    let mut line = Line::new();
    line.s("      $α=");
    line.num(input.a);
    line.s("$、$T=");
    line.num(input.b);
    line.s("$");
    sink.text_line(&line);

    sink.step(0, "最大超前角出现在 $ω_m=1/(T√α)$");
    sink.step(1, "$φ_m=\\arcsin\\frac{α-1}{α+1}$");
    let mut r: ClbMarginLead = core::mem::zeroed();
    let status = clib_margin_lead(input.a, input.b, &mut r);
    status_line(sink, status);
    if status != CLIB_STATUS_OK {
        return status;
    }
    let mut line = Line::new();
    line.s("  $ω_m=");
    line.num(r.omega_m);
    line.s("$，$φ_m=");
    line.num(r.phi_m_deg);
    line.s("°$");
    sink.text_line(&line);

    let mut line = Line::new();
    line.s("【答】网络最大超前 $φ_m=");
    line.num(r.phi_m_deg);
    line.s("°$");
    sink.text_line(&line);
    sink.body_line("  仅求网络特性，未作系统校正设计");
    status
}

/// 稳定裕度一类(4.0–4.4)的解答页。
///
/// # Safety
/// `input` 与 `sink` 必须是调用方上下文里的有效结构。
#[no_mangle]
pub unsafe extern "C" fn cn_rust_doc_margin(
    input: *mut CnMarginInput,
    type_index: i32,
    sink: *mut CnDocSink,
) -> i32 {
    if input.is_null() || sink.is_null() {
        return CLIB_STATUS_INVALID;
    }
    let view = core::ptr::read(input);
    let sink = &mut *sink;
    let mut plot_gain = 0.0f64;
    let status = match type_index {
        0 => build_gain(&view, sink),
        1 => build_phase(&view, sink),
        2 => build_kmax(&view, sink, &mut plot_gain),
        3 => build_int_lag(&view, sink),
        _ => build_lead(&view, sink),
    };
    if type_index == 2 {
        (*input).plot_gain = plot_gain;
    }
    status
}
