//! 状态空间四页的解答编排(自 C `build_state` + `doc_matrix` 迁移)。

use core::ffi::{c_char, c_int};

use crate::core::clib_fmt_double;
use crate::doc_sink::{status_line, CnDocSink, Line, LINE_BYTES};
use crate::state_space::{
    clib_controllability, clib_eigen, clib_observability, clib_transfer_function,
};
use crate::types::{
    ClbCtrlResult, ClbEigenResult, ClbObsResult, ClbTransferResult, CLIB_STATUS_INVALID,
    CLIB_STATUS_OK, CLIB_STATUS_SINGULAR,
};

pub const MAX_STATE: usize = 4;

#[repr(C)]
pub struct CnStateInput {
    pub order: i32,
    pub a: [f64; MAX_STATE * MAX_STATE],
    pub b: [f64; MAX_STATE],
    pub c: [f64; MAX_STATE],
    pub d: f64,
    pub ctrl: *mut ClbCtrlResult,
    pub obs: *mut ClbObsResult,
    pub eigen: *mut ClbEigenResult,
    pub tf: *mut ClbTransferResult,
    /// 输出:1 = 这一页有伯德图(传递函数求出来了)。
    pub plot_ok: i32,
}

/// 矩阵按 C 的 `doc_matrix` 写:`\begin{array}` 装得下就用数组,装不下退回逐行 `$[...]`。
unsafe fn matrix_line(sink: &mut CnDocSink, name: &str, a: &[f64], n: i32) {
    let n = n.max(0) as usize;
    let mut line = Line::new();
    line.s("$");
    line.s(name);
    line.s("=\\begin{array}{");
    for _ in 0..n {
        line.ch(b'c');
    }
    line.s("}");
    let mut fits = true;
    for row in 0..n {
        if row != 0 {
            line.s("\\\\");
        }
        for col in 0..n {
            let mut value = [0 as c_char; 32];
            clib_fmt_double(value.as_mut_ptr(), value.len(), a[row * n + col]);
            let digits = value.iter().position(|&ch| ch == 0).unwrap_or(value.len());
            if line.as_bytes().len() + digits + 18 >= LINE_BYTES {
                fits = false;
                break;
            }
            if col != 0 {
                line.ch(b'&');
            }
            line.cstr(&value);
        }
        if !fits {
            break;
        }
    }
    if fits {
        line.s("\\end{array}$");
        sink.text_line(&line);
        return;
    }
    sink.body_line(name);
    for row in 0..n {
        let mut line = Line::new();
        line.s("$[");
        for col in 0..n {
            if col != 0 {
                line.ch(b',');
            }
            line.num(a[row * n + col]);
        }
        line.s("]$");
        sink.text_line(&line);
    }
}

unsafe fn vector_line(sink: &mut CnDocSink, prefix: &str, items: &[f64], suffix: &str) {
    let mut line = Line::new();
    line.s(prefix);
    for (index, item) in items.iter().enumerate() {
        if index != 0 {
            line.s(",\\,");
        }
        line.num(*item);
    }
    line.s(suffix);
    sink.text_line(&line);
}

unsafe fn build_controllability(input: &CnStateInput, sink: &mut CnDocSink) -> c_int {
    let n = input.order;
    sink.body_line("【题】$x'=Ax+Bu$，判可控性");
    matrix_line(sink, "A", &input.a, n);
    vector_line(sink, "  $B=[", &input.b[..n.max(0) as usize], "]^T$");
    sink.step(0, "构造 $Q_c=[B,\\,AB,\\,\\cdots,\\,A^{n-1}B]$");
    let ctrl = &mut *input.ctrl;
    let status = clib_controllability(input.a.as_ptr(), n, input.b.as_ptr(), ctrl);
    status_line(sink, status);
    if status != CLIB_STATUS_OK {
        return status;
    }
    matrix_line(sink, "Q_c", &ctrl.q, n);
    sink.step(1, "消元求 $rank\\,Q_c$");
    let mut line = Line::new();
    line.s("  $rank\\,Q_c=$");
    line.int(ctrl.rank);
    sink.text_line(&line);

    sink.body_line(if ctrl.controllable != 0 {
        "【答】秩等于 $n$，系统完全可控"
    } else {
        "【答】秩小于 $n$，系统不完全可控"
    });
    status
}

unsafe fn build_observability(input: &CnStateInput, sink: &mut CnDocSink) -> c_int {
    let n = input.order;
    sink.body_line("【题】$x'=Ax+Bu$、$y=Cx$，判可观性");
    matrix_line(sink, "A", &input.a, n);
    vector_line(sink, "  $C=[", &input.c[..n.max(0) as usize], "]$");
    sink.step(0, "构造 $Q_o=[C;\\,CA;\\,\\cdots;\\,CA^{n-1}]$");
    let obs = &mut *input.obs;
    let status = clib_observability(input.a.as_ptr(), n, input.c.as_ptr(), obs);
    status_line(sink, status);
    if status != CLIB_STATUS_OK {
        return status;
    }
    matrix_line(sink, "Q_o", &obs.q, n);
    sink.step(1, "消元求 $rank\\,Q_o$");
    let mut line = Line::new();
    line.s("  $rank\\,Q_o=$");
    line.int(obs.rank);
    sink.text_line(&line);

    sink.body_line(if obs.observable != 0 {
        "【答】秩等于 $n$，系统完全可观"
    } else {
        "【答】秩小于 $n$，系统不完全可观"
    });
    status
}

unsafe fn build_eigen(input: &CnStateInput, sink: &mut CnDocSink) -> c_int {
    let n = input.order;
    let count = n.max(0) as usize;
    sink.body_line("【题】$x'=Ax$，求特征值与特征向量");
    matrix_line(sink, "A", &input.a, n);
    sink.step(0, "解 $\\det(λI-A)=0$ 得特征值");
    let eigen = &mut *input.eigen;
    let status = clib_eigen(input.a.as_ptr(), n, eigen);
    status_line(sink, status);
    if status == CLIB_STATUS_SINGULAR {
        /* 特征向量退化:只报特征值,不做对角化。 */
        for index in 0..count {
            let mut line = Line::new();
            line.complex(eigen.eig_re[index], eigen.eig_im[index]);
            sink.text_line(&line);
        }
        sink.body_line("【答】不能构成 $n$ 个独立特征向量");
        return status;
    }
    if status != CLIB_STATUS_OK {
        return status;
    }
    let mut line = Line::new();
    line.s("  $λ=");
    for index in 0..count {
        if index != 0 {
            line.s(",\\,");
        }
        if eigen.eig_im[index] == 0.0 {
            line.num(eigen.eig_re[index]);
        } else {
            line.complex(eigen.eig_re[index], eigen.eig_im[index]);
        }
    }
    line.s("$");
    sink.text_line(&line);

    sink.step(1, "对每个 $λ$ 解 $(A-λI)v=0$");
    if eigen.vec_im.iter().take(count * count).any(|&v| v != 0.0) {
        sink.body_line("  $P=P_R+jP_I$，每列对应同序特征值");
        matrix_line(sink, "P_R", &eigen.vec_re, n);
        matrix_line(sink, "P_I", &eigen.vec_im, n);
    } else {
        matrix_line(sink, "P", &eigen.vec_re, n);
    }
    sink.step(2, "核验 $AP=PΛ$，$P$ 列线性无关");
    sink.body_line("【答】在复数域可对角化，$Λ=diag(λ)$");
    status
}

unsafe fn build_transfer(input: &CnStateInput, sink: &mut CnDocSink, plot_ok: &mut i32) -> c_int {
    let n = input.order;
    sink.body_line("【题】$x'=Ax+Bu$、$y=Cx+du$，求 $G(s)$");
    matrix_line(sink, "A", &input.a, n);
    vector_line(sink, "  $B=[", &input.b[..n as usize], "]^T$");
    vector_line(sink, "  $C=[", &input.c[..n as usize], "]$");
    let mut line = Line::new();
    line.s("  $d=");
    line.num(input.d);
    line.s("$，零初始条件");
    sink.text_line(&line);
    sink.step(0, "零初值取拉氏变换");
    sink.body_line(" $sX=AX+BU$");
    sink.step(1, "消去 $X$ 得 $G=C(sI-A)^{-1}B+d$");
    sink.body_line("  $D(s)=\\det(sI-A)$");
    sink.body_line("  $N=C\\,adj(sI-A)B+dD$");
    let tf = &mut *input.tf;
    let status = clib_transfer_function(
        input.a.as_ptr(),
        n,
        input.b.as_ptr(),
        input.c.as_ptr(),
        input.d,
        tf,
    );
    status_line(sink, status);
    if status != CLIB_STATUS_OK {
        return status;
    }
    sink.step(2, "展开伴随矩阵，比较各项系数");
    sink.transfer_line(&tf.num_desc, n, &tf.den_desc, n, true);
    sink.body_line("【答】传递函数如上，零初始条件");
    *plot_ok = 1;
    status
}

/// 状态空间一类(6.0–6.3)的解答页。
///
/// # Safety
/// `input` 与 `sink` 必须是调用方上下文里的有效结构。
#[no_mangle]
pub unsafe extern "C" fn cn_rust_doc_state(
    input: *mut CnStateInput,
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
        0 => build_controllability(&view, sink),
        1 => build_observability(&view, sink),
        2 => build_eigen(&view, sink),
        _ => build_transfer(&view, sink, &mut plot_ok),
    };
    if type_index == 3 {
        (*input).plot_ok = plot_ok;
    }
    status
}
