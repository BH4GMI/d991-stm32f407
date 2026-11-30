//! 课程含参稳定性：完整劳斯推导及指定根实部边界的平移证明。
use crate::doc_sink::CnDocSink;
use crate::routh::clib_routh_table;
use crate::types::*;

/// Static Q03 reference: no fields, numerical model, transfer or plot request.
#[no_mangle]
pub unsafe extern "C" fn cn_rust_doc_conversion(sink:*mut CnDocSink)->i32 {
    if sink.is_null() {return CLIB_STATUS_INVALID;}
    let sink=&mut *sink;
    sink.body_line("零初始条件");
    sink.line(b"",7);
    if sink.overflow!=0 {CLIB_STATUS_OVERFLOW} else {CLIB_STATUS_OK}
}

/// C 契约见 d991_control_doc.h；复用调用方的劳斯工作区，无新增常驻内存。
#[no_mangle]
pub unsafe extern "C" fn cn_rust_doc_course_range(
    question: i32,
    gain: f64,
    table: *mut ClbRouthResult,
    sink: *mut CnDocSink,
) -> i32 {
    if sink.is_null() || table.is_null() || !gain.is_finite() || !matches!(question, 13 | 14) {
        return CLIB_STATUS_INVALID;
    }
    let s = &mut *sink;
    let upper;
    if question == 13 {
        s.body_line("【题】单位负反馈，求稳定K范围");
        s.body_line("$G(s)=\\frac{K}{s(s^2+s+1)(s+2)}$");
        s.step(0, "由 $1+G(s)=0$ 得特征式");
        s.body_line("$s(s^2+s+1)(s+2)+K=0$");
        s.body_line("$P(s)=s^4+3s^3+3s^2+2s+K=0$");
        s.step(1, "首两行按降幂交替填入");
        s.body_line("$b=\\frac{3×3-1×2}{3}=\\frac{7}{3}$");
        s.body_line("$c=\\frac{2b-3K}{b}=2-\\frac{9}{7}K$");
        s.line(&[], 4); // 按需生成符号表，不占用96字节文字槽。
        s.step(2, "首列均为正，全部根在左半平面");
        s.body_line("$K>0,\\quad 2-\\frac{9}{7}K>0$");
        s.body_line("【答】$0<K<\\frac{14}{9}$，渐近稳定");
        s.body_line("端点不取：K=0时有原点根");
        s.body_line("$K=14/9: P=(s^2+2/3)(s^2+3s+7/3)$");
        s.body_line("单重虚轴根，余根在左半平面");
        s.body_line("故上限为临界稳定，不计入");
        upper = 14.0 / 9.0;
        let coeff = [1.0, 3.0, 3.0, 2.0, gain];
        clib_routh_table(coeff.as_ptr(), 4, table);
    } else {
        s.body_line("【题】单位负反馈，求稳定K范围");
        s.body_line("再求全部根在Re=-1左侧的范围");
        s.body_line("$G(s)=10(s+K)/[s(s+2)(s+10)]$");
        s.step(0, "由 $1+G(s)=0$ 得特征式");
        s.body_line("$P(s)=s^3+12s^2+30s+10K$");
        s.step(1, "列劳斯表，计算第三行");
        s.body_line("$b=(12×30-10K)/12$");
        s.line(&[], 5);
        s.body_line("首列均为正：$K>0,\\quad b>0$");
        s.body_line("【答】(1) $0<K<36$");
        s.body_line("K=0有原点根，K=36有虚轴根");
        s.step(2, "要求 $\\mathrm{Re}(s)<-1$");
        s.body_line("令 $z=s+1$，即 $s=z-1$");
        s.body_line("等价于全部z根在左半平面");
        s.step(3, "将 $s=z-1$ 代入特征式");
        s.body_line("$P(z-1)=(z-1)^3+12(z-1)^2$");
        s.body_line("$\\quad +30(z-1)+10K$");
        s.body_line("$=z^3+9z^2+9z+10K-19$");
        s.step(4, "对平移后的多项式列劳斯表");
        s.body_line("$c=[9×9-(10K-19)]/9$");
        s.body_line("$c=(100-10K)/9$");
        s.line(&[], 6);
        s.step(5, "首列为正，联立两个不等式");
        s.body_line("$10K-19>0,\\quad 100-10K>0$");
        s.body_line("【答】(2) $19/10<K<10$");
        s.body_line("即 $1.9<K<10$，端点均不取");
        s.body_line("K=1.9时z=0，对应s=-1");
        s.body_line("$K=10: P(z-1)=(z+9)(z^2+9)$");
        s.body_line("此时 $s=-10,-1±3j$，在边界上");
        upper = 36.0;
        let coeff = [1.0, 12.0, 30.0, 10.0 * gain];
        clib_routh_table(coeff.as_ptr(), 3, table);
    }
    s.value("K", gain, "");
    s.body_line(if gain > 0.0 && gain < upper {
        "核验：当前K满足渐近稳定"
    } else {
        "核验：当前K不满足渐近稳定"
    });
    if question == 14 {
        s.body_line(if gain > 1.9 && gain < 10.0 {
            "全部根满足Re<-1"
        } else {
            "全部根在Re<-1的条件不满足"
        });
    }
    if s.overflow != 0 { CLIB_STATUS_OVERFLOW } else { CLIB_STATUS_OK }
}
