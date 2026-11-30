//! 根轨迹五页的解答编排(自 C `build_root_locus` + `doc_pz` 迁移)。
//!
//! 绘图准备仍留在 C(`prepare_pz` 是画布状态);这里只负责把每一页的文字写进槽位。

use core::ffi::c_int;

use crate::doc_sink::{pz_line, status_line, CnDocSink, Line};
use crate::root_locus::{
    clib_root_angle, clib_root_asymptotes, clib_root_breakaway, clib_root_crossing,
    clib_root_three_real,
};
use crate::types::{
    ClbCplx, ClbRootAngle, ClbRootAsymptotes, ClbRootBreakaway, ClbRootCrossing, ClbRootThreeReal,
    CLIB_STATUS_OK,
};

pub const MAX_PZ: usize = 12;

#[repr(C)]
pub struct CnRootInput {
    pub pole_count: i32,
    pub zero_count: i32,
    pub poles: [ClbCplx; MAX_PZ],
    pub zeros: [ClbCplx; MAX_PZ],
    pub a: f64,
    pub b: f64,
    pub selected: i32,
    pub kind: i32,
    pub asym: *mut ClbRootAsymptotes,
    pub br: *mut ClbRootBreakaway,
    pub cr: *mut ClbRootCrossing,
    pub ang: *mut ClbRootAngle,
    pub tr: *mut ClbRootThreeReal,
}

unsafe fn build_asymptotes(input: &CnRootInput, sink: &mut CnDocSink) -> c_int {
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
    sink.body_line("  求正增益根轨迹的实轴段与渐近线");
    sink.step(0, "实轴段：右侧实零极点数为奇数");
    let asym = &mut *input.asym;
    let status = clib_root_asymptotes(
        input.poles.as_ptr(),
        input.pole_count,
        input.zeros.as_ptr(),
        input.zero_count,
        asym,
    );
    status_line(sink, status);
    if status != CLIB_STATUS_OK {
        return status;
    }
    let mut index = 0i32;
    while index < asym.segment_count {
        let mut line = Line::new();
        line.s("  $(");
        let lo = asym.segment_lo[index as usize];
        if !lo.is_finite() || lo < -1e30 {
            line.s("-∞");
        } else {
            line.num(lo);
        }
        line.s(",\\,");
        line.num(asym.segment_hi[index as usize]);
        line.s(")$ 为根轨迹段");
        sink.text_line(&line);
        index += 1;
    }
    sink.step(1, "渐近线：条数、交点、角度");

    let mut line = Line::new();
    line.s("  $n-m=");
    line.int(asym.asymptote_count);
    line.s("$、$σ_a=");
    line.num(asym.centroid);
    line.s("$");
    sink.text_line(&line);

    let mut line = Line::new();
    line.s("  $θ_k=");
    let mut index = 0i32;
    while index < asym.asymptote_count {
        if index != 0 {
            line.s(",\\,");
        }
        line.num(asym.angles_deg[index as usize]);
        line.s("°");
        index += 1;
    }
    line.s("$");
    sink.text_line(&line);

    let mut line = Line::new();
    line.s("【答】");
    line.int(asym.asymptote_count);
    line.s(" 条渐近线，$σ_a=");
    line.num(asym.centroid);
    line.s("$");
    sink.text_line(&line);
    status
}

unsafe fn build_breakaway(input: &CnRootInput, sink: &mut CnDocSink) -> c_int {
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
    let mut line = Line::new();
    line.s("  搜索 $s\\in[");
    line.num(input.a);
    line.s(",");
    line.num(input.b);
    line.s("]$");
    sink.text_line(&line);
    sink.step(0, "由 $1+KL_0=0$ 得 $K=-D(s)/N(s)$");
    sink.step(1, "由 $dK/ds=0$ 解出候选 $s$");
    let br = &mut *input.br;
    let status = clib_root_breakaway(
        input.poles.as_ptr(),
        input.pole_count,
        input.zeros.as_ptr(),
        input.zero_count,
        input.a,
        input.b,
        br,
    );
    status_line(sink, status);
    if status != CLIB_STATUS_OK {
        return status;
    }
    let mut line = Line::new();
    line.s("  $s=");
    line.num(br.d);
    line.s("$，$K=");
    line.num(br.k);
    line.s("$，$K>0$");
    sink.text_line(&line);

    let mut line = Line::new();
    line.s("【答】分离点 $s=");
    line.num(br.d);
    line.s("$，$K=");
    line.num(br.k);
    line.s("$");
    sink.text_line(&line);
    sink.body_line("  已筛 $K>0$；区间内候选不保证穷尽");
    status
}

unsafe fn build_crossing(input: &CnRootInput, sink: &mut CnDocSink) -> c_int {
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
    let mut line = Line::new();
    line.s("  搜索 $ω\\in[");
    line.num(input.a);
    line.s(",");
    line.num(input.b);
    line.s("]$ rad/s");
    sink.text_line(&line);
    sink.step(0, "令 $s=jω$ 代入 $1+KL_0=0$");
    sink.step(1, "虚部为零定 $ω$，实部为零定 $K_c$");
    let cr = &mut *input.cr;
    let status = clib_root_crossing(
        input.poles.as_ptr(),
        input.pole_count,
        input.zeros.as_ptr(),
        input.zero_count,
        input.a,
        input.b,
        cr,
    );
    status_line(sink, status);
    if status != CLIB_STATUS_OK {
        return status;
    }
    let mut line = Line::new();
    line.s("  $ω=");
    line.num(cr.omega);
    line.s("$，$K_c=");
    line.num(cr.k);
    line.s("$");
    sink.text_line(&line);

    let mut line = Line::new();
    line.s("【答】$K_c=");
    line.num(cr.k);
    line.s("$，虚轴根为");
    sink.text_line(&line);
    let mut line = Line::new();
    line.s("      $s=±j");
    line.num(cr.omega);
    line.s("$");
    sink.text_line(&line);
    sink.body_line("  这是虚轴根候选，未核验整体稳定性");
    status
}

unsafe fn build_angle(input: &CnRootInput, sink: &mut CnDocSink) -> c_int {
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
    sink.step(0, "求所选点各向量角并求和");
    sink.body_line(if input.kind == 0 {
        "  $S_z=Σarg(p-z)$，$S_p=Σarg(p-p_i)$"
    } else {
        "  $S_z=Σarg(z-z_i)$，$S_p=Σarg(z-p)$"
    });
    sink.body_line("  同类点的求和排除所选点自身");
    sink.body_line(if input.kind == 0 {
        "  $θ_p=180°+S_z-S_p$"
    } else {
        "  $θ_z=180°-S_z+S_p$"
    });
    let mut line = Line::new();
    line.s(if input.kind == 0 {
        "  所选极点序号 "
    } else {
        "  所选零点序号 "
    });
    line.int(input.selected + 1);
    sink.text_line(&line);
    let ang = &mut *input.ang;
    let status = clib_root_angle(
        input.poles.as_ptr(),
        input.pole_count,
        input.zeros.as_ptr(),
        input.zero_count,
        input.selected,
        input.kind,
        ang,
    );
    status_line(sink, status);
    if status != CLIB_STATUS_OK {
        return status;
    }
    let mut index = 0i32;
    while index < ang.zero_angle_count {
        let mut line = Line::new();
        line.s("  零点对应向量角");
        line.int(index + 1);
        line.s(" $=");
        line.num(ang.zero_angles[index as usize]);
        line.s("°$");
        sink.text_line(&line);
        index += 1;
    }
    let mut index = 0i32;
    while index < ang.pole_angle_count {
        let mut line = Line::new();
        line.s("  极点对应向量角");
        line.int(index + 1);
        line.s(" $=");
        line.num(ang.pole_angles[index as usize]);
        line.s("°$");
        sink.text_line(&line);
        index += 1;
    }
    let mut line = Line::new();
    line.s("【答】所求角 $θ=");
    line.num(ang.angle_deg);
    line.s("°$");
    sink.text_line(&line);
    sink.body_line("  向量由其余点指向所选点");
    sink.body_line("  范围 $(-180°,180°]$，按上述向量计");
    status
}

unsafe fn build_three_real(input: &CnRootInput, sink: &mut CnDocSink) -> c_int {
    sink.body_line("【题】$G(s)=K/(s(s+a)(s+b))$");
    let mut line = Line::new();
    line.s("  $a=");
    line.num(input.a);
    line.s("$、$b=");
    line.num(input.b);
    line.s("$，求正增益分离点");
    sink.text_line(&line);
    sink.step(0, "$K=-s(s+a)(s+b)$，令 $dK/ds=0$");
    sink.body_line("  得 $3s^2+2(a+b)s+ab=0$");
    let tr = &mut *input.tr;
    let status = clib_root_three_real(input.a, input.b, tr);
    status_line(sink, status);
    if status != CLIB_STATUS_OK {
        return status;
    }
    sink.step(1, "解二次方程并筛 $K>0$");

    let mut line = Line::new();
    line.s("  $s_1=");
    line.num(tr.d1);
    line.s("$、$s_2=");
    line.num(tr.d2);
    line.s("$");
    sink.text_line(&line);

    let mut line = Line::new();
    line.s("【答】分离点 $s=");
    line.num(tr.d1);
    line.s("$，$K=");
    line.num(tr.k);
    line.s("$");
    sink.text_line(&line);
    status
}

/// 根轨迹一类(3.0–3.4)的解答页。
///
/// # Safety
/// `input` 与 `sink` 必须是调用方上下文里的有效结构。
#[no_mangle]
pub unsafe extern "C" fn cn_rust_doc_root(
    input: *const CnRootInput,
    type_index: i32,
    sink: *mut CnDocSink,
) -> i32 {
    if input.is_null() || sink.is_null() {
        return crate::types::CLIB_STATUS_INVALID;
    }
    let input = &*input;
    let sink = &mut *sink;
    match type_index {
        0 => build_asymptotes(input, sink),
        1 => build_breakaway(input, sink),
        2 => build_crossing(input, sink),
        3 => build_angle(input, sink),
        _ => build_three_real(input, sink),
    }
}
