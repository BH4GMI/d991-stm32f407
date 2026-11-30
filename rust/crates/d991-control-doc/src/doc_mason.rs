//! 建模三页的解答编排(自 C `build_mason` + `doc_transfer`/`doc_polynomial` 迁移)。

use core::ffi::c_int;

use crate::analysis::clib_feedback_nested;
use crate::doc_sink::{status_line, CnDocSink, Line};
use crate::mason::clib_mason;
use crate::types::{ClbEdge, ClbMasonResult, CLIB_STATUS_INVALID, CLIB_STATUS_OK};

pub const MAX_EDGES: usize = 24;
pub const MAX_POLY: usize = 13;

#[repr(C)]
pub struct CnMasonInput {
    pub node_count: i32,
    pub source: i32,
    pub sink_node: i32,
    pub edge_count: i32,
    pub edges: [ClbEdge; MAX_EDGES],
    /// 0 = 正常,1 = 节点/边数非法,2 = 支路非法。
    pub input_error: i32,
    pub nested: [f64; 6],
    pub num_degree: i32,
    pub den_degree: i32,
    pub num: [f64; MAX_POLY],
    pub den: [f64; MAX_POLY],
    pub mason: *mut ClbMasonResult,
    /// 输出:1 = 这一页有伯德图(分母最高次非零)。
    pub plot_ok: i32,
}

/// 5.2 由微分方程写传递函数。
unsafe fn build_ode(input: &CnMasonInput, sink: &mut CnDocSink, plot_ok: &mut i32) -> c_int {
    let nd = input.num_degree;
    let dd = input.den_degree;
    let num = &input.num[..(nd.max(0) as usize + 1).min(MAX_POLY)];
    let den = &input.den[..(dd.max(0) as usize + 1).min(MAX_POLY)];

    sink.body_line("【题】由分子分母系数求传递函数");
    sink.polynomial("N(s)", num, nd, false);
    sink.polynomial("D(s)", den, dd, false);
    sink.body_line("  对应线性微分方程，取零初始条件");

    sink.step(0, "零初值取拉氏变换");
    sink.body_line(" $D(s)Y=N(s)U$");
    sink.step(1, "两边同除 $U(s)D(s)$ 得 $G=N/D$");
    if input.den[(dd.max(0) as usize).min(MAX_POLY - 1)] == 0.0 {
        sink.body_line("  分母最高次系数为零，不能作传函");
        sink.body_line("【答】无有效传递函数");
        return CLIB_STATUS_INVALID;
    }
    sink.step(2, "代入系数，比较分子分母阶次");
    sink.transfer_line(num, nd, den, dd, false);
    sink.body_line("【答】传递函数如上式");
    *plot_ok = 1;
    CLIB_STATUS_OK
}

/// 5.0 信号流图:前向通路、回路、互不接触项、Δ 与总传函。
unsafe fn build_graph(input: &CnMasonInput, sink: &mut CnDocSink) -> c_int {
    if input.input_error == 1 {
        sink.body_line("【答】节点与边数须为有效整数");
        return CLIB_STATUS_INVALID;
    }
    if input.input_error == 2 {
        sink.body_line("【答】支路须为起点/终点/增益");
        sink.body_line("  节点编号为有效整数");
        return CLIB_STATUS_INVALID;
    }
    let mut line = Line::new();
    line.s("【题】信号流图 ");
    line.int(input.node_count);
    line.s(" 节点，源 ");
    line.int(input.source);
    line.s(" 汇 ");
    line.int(input.sink_node);
    sink.text_line(&line);

    /* 一行三条支路:四个"a→b(g)"已经超过 186 像素,箭头是 10 像素符号字形。 */
    let mut line = Line::new();
    let mut index = 0i32;
    while index < input.edge_count {
        let edge = &input.edges[index as usize];
        if index % 3 == 0 {
            line = Line::new();
            line.s(if index == 0 { "  支路 " } else { "       " });
        } else {
            line.ch(b' ');
        }
        line.int(edge.from);
        line.s("→");
        line.int(edge.to);
        line.ch(b'(');
        line.num(edge.gain);
        line.ch(b')');
        if index % 3 == 2 || index + 1 == input.edge_count {
            sink.text_line(&line);
        }
        index += 1;
    }

    let mason = &mut *input.mason;
    let status = clib_mason(
        input.node_count,
        input.source,
        input.sink_node,
        input.edges.as_ptr(),
        input.edge_count,
        mason,
    );
    status_line(sink, status);
    if status != CLIB_STATUS_OK {
        return status;
    }
    let limit = sink.max_lines.saturating_sub(40);
    sink.step(0, "找前向通路 $P_k$ 及其 $Δ_k$");
    let mut index = 0i32;
    while index < mason.path_count && sink.count < limit {
        let path = &mason.paths[index as usize];
        let mut line = Line::new();
        line.s("  $P_");
        line.int(index + 1);
        line.s("=");
        line.num(path.gain);
        line.s("$（");
        let mut j = 0i32;
        while j < path.node_count {
            if j != 0 {
                line.s("→");
            }
            line.int(path.nodes[j as usize]);
            j += 1;
        }
        line.s("，$Δ_");
        line.int(index + 1);
        line.s("=");
        line.num(path.delta_k);
        line.s("$）");
        sink.text_line(&line);
        index += 1;
    }
    if index < mason.path_count {
        sink.overflow = 1;
    }

    let limit = sink.max_lines.saturating_sub(24);
    sink.step(1, "找简单回路及其增益 $L_i$");
    let mut index = 0i32;
    while index < mason.loop_count && sink.count < limit {
        let item = &mason.loops[index as usize];
        let mut line = Line::new();
        line.s("  $L_");
        line.int(index + 1);
        line.s("=");
        line.num(item.gain);
        line.s("$（");
        let mut j = 0i32;
        while j < item.node_count {
            if j != 0 {
                line.s("→");
            }
            line.int(item.nodes[j as usize]);
            j += 1;
        }
        if item.node_count != 0 {
            line.s("→");
            line.int(item.nodes[0]);
        }
        line.s("）");
        sink.text_line(&line);
        index += 1;
    }
    if index < mason.loop_count {
        sink.overflow = 1;
    }

    let limit = sink.max_lines.saturating_sub(12);
    sink.step(2, "按互不接触回路组合求 $Δ$");
    sink.body_line("  $Δ=1-ΣL_i+ΣL_iL_j-\\cdots$");
    if mason.term_count > 0 {
        let mut index = 0i32;
        while index < mason.term_count && sink.count < limit {
            let term = &mason.terms[index as usize];
            let mut line = Line::new();
            line.s("  ");
            let mut j = 0i32;
            while j < term.order {
                if j != 0 {
                    line.ch(b'*');
                }
                line.ch(b'L');
                line.int(term.loop_idx[j as usize] + 1);
                j += 1;
            }
            line.ch(b'=');
            line.num(term.product);
            sink.text_line(&line);
            index += 1;
        }
        if index < mason.term_count {
            sink.overflow = 1;
        }
    } else {
        sink.body_line("  无互不接触回路，$Δ=1-ΣL_i$");
    }

    let mut line = Line::new();
    line.s("  $Δ=");
    line.num(mason.delta);
    line.s("$、$ΣP_kΔ_k=");
    line.num(mason.numerator);
    line.s("$");
    sink.text_line(&line);

    if mason.has_transfer != 0 {
        sink.step(3, "$T=\\frac{ΣP_kΔ_k}{Δ}$");
        let mut line = Line::new();
        line.s("【答】$T=");
        line.num(mason.transfer);
        line.s("$（数值支路增益）");
        sink.text_line(&line);
    } else {
        sink.body_line("【答】输入或数值条件错误");
    }
    status
}

/// 5.1 三级负反馈:由内到外逐环化简。
unsafe fn build_nested(input: &CnMasonInput, sink: &mut CnDocSink) -> c_int {
    let mut line = Line::new();
    line.s("【题】三级负反馈 $G_1=");
    line.num(input.nested[0]);
    line.s("$、$G_2=");
    line.num(input.nested[1]);
    line.s("$、$G_3=");
    line.num(input.nested[2]);
    line.s("$");
    sink.text_line(&line);

    let mut line = Line::new();
    line.s("  $H_1=");
    line.num(input.nested[3]);
    line.s("$、$H_2=");
    line.num(input.nested[4]);
    line.s("$、$H_3=");
    line.num(input.nested[5]);
    line.s("$");
    sink.text_line(&line);

    sink.step(0, "内环 $T_3=\\frac{G_3}{1+G_3H_3}$");
    sink.step(1, "中环 $T_2=\\frac{G_2T_3}{1+G_2T_3H_2}$");
    sink.step(2, "外环 $T_1=\\frac{G_1T_2}{1+G_1T_2H_1}$");

    let mut r = [0.0f64; 3];
    let status = clib_feedback_nested(input.nested.as_ptr(), r.as_mut_ptr());
    status_line(sink, status);
    if status != CLIB_STATUS_OK {
        return status;
    }
    let mut line = Line::new();
    line.s("  $T_3=");
    line.num(r[0]);
    line.s("$、$T_2=");
    line.num(r[1]);
    line.s("$");
    sink.text_line(&line);

    let mut line = Line::new();
    line.s("【答】$T=T_1=");
    line.num(r[2]);
    line.s("$");
    sink.text_line(&line);
    status
}

/// 建模一类(5.0–5.2)的解答页。
///
/// # Safety
/// `input` 与 `sink` 必须是调用方上下文里的有效结构。
#[no_mangle]
pub unsafe extern "C" fn cn_rust_doc_mason(
    input: *mut CnMasonInput,
    type_index: i32,
    sink: *mut CnDocSink,
) -> i32 {
    if input.is_null() || sink.is_null() {
        return CLIB_STATUS_INVALID;
    }
    let view = core::ptr::read(input);
    let sink = &mut *sink;
    let mut plot_ok = 0i32;
    let status = match type_index {
        2 => build_ode(&view, sink, &mut plot_ok),
        0 => build_graph(&view, sink),
        _ => build_nested(&view, sink),
    };
    if type_index == 2 {
        (*input).plot_ok = plot_ok;
    }
    status
}
