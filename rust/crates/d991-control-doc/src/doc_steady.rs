//! 稳态误差五页的解答编排(迁移后继续进行语义审校)。

use core::ffi::c_int;

use crate::analysis::{clib_feedback_stability, clib_parameter_solve};
use crate::doc_sink::{status_line, CnDocSink, Line};
use crate::steady::{
    clib_steady_composite, clib_steady_disturbance, clib_steady_reference, clib_steady_typical,
};
use crate::types::{
    ClbRouthResult, ClbSteadyResult, CLIB_MAX_DEG, CLIB_STATUS_DIVERGED,
    CLIB_STATUS_INFINITE, CLIB_STATUS_INVALID, CLIB_STATUS_OK, CLIB_STATUS_OVERFLOW,
};

#[repr(C)]
pub struct CnSteadyInput {
    pub num_deg: i32,
    pub den_deg: i32,
    pub h_num_deg: i32,
    pub h_den_deg: i32,
    pub num: [f64; CLIB_MAX_DEG + 1],
    pub den: [f64; CLIB_MAX_DEG + 1],
    pub h_num: [f64; CLIB_MAX_DEG + 1],
    pub h_den: [f64; CLIB_MAX_DEG + 1],
    pub signal: i32,
    pub reference: i32,
    pub dist_signal: i32,
    pub amp: f64,
    pub a0: f64,
    pub a1: f64,
    pub a2: f64,
    pub a: f64,
    pub target: f64,
    pub routh: *mut ClbRouthResult,
    pub steady: *mut ClbSteadyResult,
}

const TYPICAL_FORMS: [&str; 3] = ["$r(t)=A$", "$r(t)=At$", "$r(t)=At^2/2$"];

/// 题面第一行:把 G(和 H)按升幂多项式写出来。
unsafe fn statement_g(input: &CnSteadyInput, sink: &mut CnDocSink, with_h: bool) {
    if input.routh.is_null() || input.steady.is_null() {return;}
    let course_summary = false;
    statement_g_mode(input,sink,with_h,course_summary);
}

unsafe fn statement_g_mode(input:&CnSteadyInput,sink:&mut CnDocSink,with_h:bool,course_summary:bool) {
    if course_summary && !with_h {
        let mut line=Line::new();
        line.s("$G(s)=\\frac{");line.poly(&input.num,input.num_deg,true);
        line.s("}{");line.poly(&input.den,input.den_deg,true);line.s("}$");
        if line.fits() {sink.text_line(&line);}
        else {
            sink.body_line("$G(s)=N(s)/D(s)$");
            sink.polynomial_lines("$N(s)$",&input.num,input.num_deg,true);
            sink.polynomial_lines("$D(s)$",&input.den,input.den_deg,true);
        }
        if !course_summary {sink.body_line("  单位负反馈，求稳态误差");}
        return;
    }
    let mut line = Line::new();
    line.s(if with_h {
        "【题】$G=("
    } else {
        "【题】$G(s)=("
    });
    line.poly(&input.num, input.num_deg, true);
    line.s(")/(");
    line.poly(&input.den, input.den_deg, true);
    line.s(")$");
    sink.text_line(&line);
    if with_h {
        let mut line = Line::new();
        line.s("  $H=(");
        line.poly(&input.h_num, input.h_num_deg, true);
        line.s(")/(");
        line.poly(&input.h_den, input.h_den_deg, true);
        line.s(")$");
        sink.text_line(&line);
    } else {
        sink.body_line("  单位负反馈，求稳态误差");
    }
}

/// 误差系数一行:无穷用 ∞ 而不是溢出的大数。
unsafe fn coefficient_line(sink: &mut CnDocSink, input: &CnSteadyInput) {
    let result = &*input.steady;
    let constants = &result.constants;
    let mut line = Line::new();
    line.s("  $ν=");
    line.int(constants.system_type);
    line.s("$、$K_p=");
    if constants.kp_infinite != 0 {
        line.s("∞");
    } else {
        line.num(constants.kp);
    }
    line.s("$、$K_v=");
    if constants.kv_infinite != 0 {
        line.s("∞");
    } else {
        line.num(constants.kv);
    }
    line.s("$、$K_a=");
    if constants.ka_infinite != 0 {
        line.s("∞");
    } else {
        line.num(constants.ka);
    }
    line.s("$");
    sink.text_line(&line);
}

fn course_q_prefix(line:&mut Line,question:i32){
    line.s("Q");if question>=0&&question<10{line.s("0");}line.int(question);
}

unsafe fn build_typical(input: &CnSteadyInput, sink: &mut CnDocSink, composite: bool,
    course_summary: bool,course_question:i32) -> c_int {
    let mut q = input.signal;
    let mut prefetched_stability = CLIB_STATUS_INVALID;
    let mut prefetched_composite = CLIB_STATUS_INVALID;
    if q < 0 {
        q = 0;
    }
    if q > 2 {
        q = 2;
    }
    if course_summary && composite {
        if !(0..=CLIB_MAX_DEG as c_int).contains(&input.num_deg)
            || !(0..=CLIB_MAX_DEG as c_int).contains(&input.den_deg) {
            sink.body_line("输入有误");
            sink.body_line("分子或分母次数无效");
            sink.body_line("请检查模型次数");
            sink.body_line("AC返回修改");
            return CLIB_STATUS_INVALID;
        }
        if input.den[..=input.den_deg as usize].iter().all(|&v|v==0.0) {
            sink.body_line("输入有误");
            sink.body_line("分母不能全为0");
            sink.body_line("请修改分母系数");
            sink.body_line("AC返回修改");
            return CLIB_STATUS_INVALID;
        }
        if input.num[..=input.num_deg as usize].iter()
            .chain(input.den[..=input.den_deg as usize].iter())
            .any(|v|!v.is_finite()) || ![input.a0,input.a1,input.a2].iter().all(|v|v.is_finite()) {
            sink.body_line("输入有误");
            sink.body_line("系数必须为有限数");
            sink.body_line("请检查模型系数和输入");
            sink.body_line("AC返回修改");
            return CLIB_STATUS_INVALID;
        }
        let one = [1.0f64];
        prefetched_stability = clib_feedback_stability(
            input.num.as_ptr(),input.num_deg,input.den.as_ptr(),input.den_deg,
            one.as_ptr(),0,one.as_ptr(),0,&mut *input.routh);
        if prefetched_stability!=CLIB_STATUS_OK && prefetched_stability!=CLIB_STATUS_DIVERGED {
            sink.body_line("输入有误");
            sink.body_line(if prefetched_stability==CLIB_STATUS_OVERFLOW {
                "闭环特征式超出数值范围"
            } else {"闭环特征式无效"});
            sink.body_line("请修改N(s)或D(s)");
            sink.body_line("AC返回修改");
            return prefetched_stability;
        }
        if prefetched_stability == CLIB_STATUS_OK {
            prefetched_composite = clib_steady_composite(
                input.num.as_ptr(),input.num_deg,input.den.as_ptr(),input.den_deg,
                input.a0,input.a1,input.a2,&mut *input.steady);
            if prefetched_composite!=CLIB_STATUS_OK && prefetched_composite!=CLIB_STATUS_INFINITE {
                sink.body_line("输入有误");
                sink.body_line(if prefetched_composite==CLIB_STATUS_OVERFLOW {
                    "稳态误差计算超出数值范围"
                } else {"稳态误差输入无效"});
                sink.body_line("请检查模型和输入幅值");
                sink.body_line("AC返回修改");
                return prefetched_composite;
            }
        }
    }
    if course_summary && composite {
        let mut line=Line::new();
        if prefetched_stability!=CLIB_STATUS_OK {
            course_q_prefix(&mut line,course_question);line.s(" 闭环不稳定");
        } else if course_question==4 {
            line.s("Q04 ");line.int((*input.steady).constants.system_type);line.s("型");
        } else {
            course_q_prefix(&mut line,course_question);line.s(" 稳态误差=");
            if prefetched_composite==CLIB_STATUS_INFINITE || (*input.steady).component_infinite!=0
                || !(*input.steady).ess.is_finite() {line.s("无界");}
            else {line.num((*input.steady).ess);}
        }
        sink.text_line(&line);
    }
    statement_g_mode(input, sink, false, course_summary && composite);
    if composite {
        if course_summary && course_question==4 {
            /* Q04 asks for error constants only; no signal was supplied. */
        } else if course_summary && (course_question==5||course_question==8) {
            let signal=[0.0,input.a1,0.0];let mut line=Line::new();
            line.s("$r(t)=");line.poly_var(&signal,2,true,b't');line.s("$");sink.text_line(&line);
        } else if course_summary && course_question==7 {
            let signal=[input.a0,input.a1,0.0];let mut line=Line::new();
            line.s("$r(t)=");line.poly_var(&signal,2,true,b't');line.s("$");sink.text_line(&line);
        } else if course_summary && course_question==9 {
            let signal=[input.a0,input.a1,input.a2];let mut line=Line::new();
            line.s("$r(t)=");line.poly_var(&signal,2,true,b't');line.s("$");sink.text_line(&line);
            sink.body_line("  $R=a_0/s+a_1/s^2+2a_2/s^3$");
        } else {
            let mut line = Line::new();
            line.s("  $r(t)=");line.num(input.a0);line.s("+(");line.num(input.a1);
            line.s(")t+(");line.num(input.a2);line.s(")t^2$");sink.text_line(&line);
            sink.body_line("  $R=a_0/s+a_1/s^2+2a_2/s^3$");
        }
    } else {
        let mut line = Line::new();
        line.s("  输入 ");
        line.s(TYPICAL_FORMS[q as usize]);
        line.s("，$A=");
        line.num(input.amp);
        line.s("$");
        sink.text_line(&line);
    }
    if course_summary && composite {
        if prefetched_stability==CLIB_STATUS_OK {
            sink.body_line("闭环渐近稳定");
            if course_question==4 {coefficient_line(sink,input);}
        } else {
            sink.body_line("闭环不稳定，不使用稳态误差终值");
        }
        sink.body_line("【依据】");
        sink.body_line("单位负反馈");
    }
    sink.step(0, "以 $D_c=D_g+N_g$ 作劳斯判稳");
    if course_summary && composite {course_closed_loop(input,sink);}
    let one = [1.0f64];
    let routh = &mut *input.routh;
    let stability = if course_summary && composite {prefetched_stability} else {
        clib_feedback_stability(
            input.num.as_ptr(),input.num_deg,input.den.as_ptr(),input.den_deg,
            one.as_ptr(),0,one.as_ptr(),0,routh)
    };
    if stability != CLIB_STATUS_OK {
        sink.body_line("  未通过闭环稳定核验");
        status_line(sink, stability);
        if !course_summary {sink.body_line("【答】不据终值定理给出稳态误差");}
        return stability;
    }
    if !course_summary {sink.body_line("  闭环稳定，再检查误差的终值极限");}

    sink.step(1, "误差 $E(s)=R(s)/(1+G)$");
    let steady = &mut *input.steady;
    let status = if course_summary && composite {prefetched_composite} else if composite {
        clib_steady_composite(
            input.num.as_ptr(),
            input.num_deg,
            input.den.as_ptr(),
            input.den_deg,
            input.a0,
            input.a1,
            input.a2,
            steady,
        )
    } else {
        clib_steady_typical(
            input.num.as_ptr(),
            input.num_deg,
            input.den.as_ptr(),
            input.den_deg,
            q,
            input.amp,
            steady,
        )
    };
    status_line(sink, status);
    if status != CLIB_STATUS_OK && status != CLIB_STATUS_INFINITE {
        return status;
    }
    sink.step(2, "计算 $e_{ss}=\\lim_{s→0}sE(s)$");
    sink.body_line("  $K_p=\\lim G$，$K_v=\\lim sG$");
    sink.body_line("  $K_a=\\lim s^2G$，均令 $s→0$");
    if !course_summary || course_question!=4 {coefficient_line(sink, input);}
    if course_summary && composite && course_question!=4 {
        course_limit_substitution(input,sink);
    }

    let result = &*input.steady;
    if course_summary && composite {
        let mut line=Line::new();
        match course_question {
            5|8=>line.s("误差关系：$e_{ss}=v/K_v$"),
            7=>line.s("误差关系：$e_{ss}=a_0/(1+K_p)+a_1/K_v$"),
            9=>{line.s("误差关系：$e_{ss}=a_0/(1+K_p)+a_1/K_v$");sink.text_line(&line);
                let mut second=Line::new();second.s("      $+2a_2/K_a$");sink.text_line(&second);line=Line::new();},
            _=>{}
        }
        let unbounded=result.component_infinite!=0||!result.ess.is_finite();
        if course_question==5||course_question==7||course_question==8||course_question==9 {
            course_component_substitution(input,course_question,result,sink);
        }
        if unbounded {
            sink.body_line("至少一个输入分量无界");
        } else if course_question!=4 {
            if course_question!=9 {sink.text_line(&line);}
            let mut components=Line::new();components.s("误差分量：");
            if course_question==5||course_question==8 {
                components.s("斜坡 ");components.num(result.ess_ramp);
            } else if course_question==7 {
                components.s("常值 ");components.num(result.ess_step);components.s("、斜坡 ");
                components.num(result.ess_ramp);
            } else {
                components.s("常值 ");components.num(result.ess_step);components.s("、斜坡 ");
                components.num(result.ess_ramp);components.s("、二次 ");components.num(result.ess_parabola);
            }
            sink.text_line(&components);
            let mut total=Line::new();total.s("分量相加=");
            if course_question==5||course_question==8 {total.num(result.ess_ramp);}
            else if course_question==7 {total.num(result.ess_step);total.s("+");total.num(result.ess_ramp);}
            else {total.num(result.ess_step);total.s("+");total.num(result.ess_ramp);total.s("+");total.num(result.ess_parabola);}
            total.s("=");total.num(result.ess);sink.text_line(&total);
        }
        return status;
    }
    let mut line = Line::new();
    line.s("【答】");
    if result.component_infinite != 0 {
        line.s("误差无界，不能用有限终值表示");
    } else {
        line.s("$e_{ss}=");
        line.num(result.ess);
        line.s("$");
    }
    sink.text_line(&line);
    status
}

unsafe fn build_feedback(
    input: &CnSteadyInput,
    sink: &mut CnDocSink,
    reference_input: bool,
) -> c_int {
    statement_g(input, sink, true);
    sink.body_line(if reference_input {
        "  非单位反馈，求 $e_{ss}$"
    } else {
        "  扰动 $n(t)$ 作用，参考输入为零"
    });
    let mut line = Line::new();
    if reference_input {
        line.s("  ");
        line.s(TYPICAL_FORMS[input.dist_signal.clamp(0, 2) as usize]);
        line.s("，$A=");
    } else {
        sink.body_line(if input.dist_signal == 0 {
            "  扰动加在对象输入端"
        } else {
            "  扰动加在对象输出端"
        });
        line.s("  阶跃扰动 $n(t)=A$，$A=");
    }
    line.num(input.amp);
    line.s("$");
    sink.text_line(&line);
    sink.step(0, "判稳：$D_c=D_gD_h+N_gN_h$");
    let routh = &mut *input.routh;
    let stability = clib_feedback_stability(
        input.num.as_ptr(),
        input.num_deg,
        input.den.as_ptr(),
        input.den_deg,
        input.h_num.as_ptr(),
        input.h_num_deg,
        input.h_den.as_ptr(),
        input.h_den_deg,
        routh,
    );
    if stability != CLIB_STATUS_OK {
        sink.body_line("  未通过闭环稳定核验");
        status_line(sink, stability);
        sink.body_line("【答】不据终值定理给出稳态误差");
        return stability;
    }
    sink.body_line("  闭环稳定，再检查误差的终值极限");

    sink.step(
        1,
        if reference_input {
            "由 $E/R$ 取终值"
        } else {
            "由扰动通道求误差传递函数"
        },
    );
    sink.body_line(if input.reference == 0 {
        "  按跟踪误差 $e=r-y$ 计"
    } else {
        "  按比较点误差 $e=r-Hy$ 计"
    });
    if reference_input {
        sink.body_line(if input.reference == 0 {
            "  $E/R=1-G/(1+GH)$"
        } else {
            "  $E/R=1/(1+GH)$"
        });
    } else {
        sink.body_line(if input.dist_signal == 0 {
            "  $Y/N=G/(1+GH)$"
        } else {
            "  $Y/N=1/(1+GH)$"
        });
        sink.body_line(if input.reference == 0 {
            "  $E=-Y$"
        } else {
            "  $E=-HY$"
        });
    }
    sink.step(2, "代入 $e_{ss}=\\lim_{s→0}sE(s)$");

    let steady = &mut *input.steady;
    let status = if reference_input {
        clib_steady_reference(
            input.num.as_ptr(),
            input.num_deg,
            input.den.as_ptr(),
            input.den_deg,
            input.h_num.as_ptr(),
            input.h_num_deg,
            input.h_den.as_ptr(),
            input.h_den_deg,
            input.reference,
            input.dist_signal,
            input.amp,
            steady,
        )
    } else {
        clib_steady_disturbance(
            input.num.as_ptr(),
            input.num_deg,
            input.den.as_ptr(),
            input.den_deg,
            input.h_num.as_ptr(),
            input.h_num_deg,
            input.h_den.as_ptr(),
            input.h_den_deg,
            input.reference,
            input.dist_signal,
            input.amp,
            steady,
        )
    };
    status_line(sink, status);
    if status != CLIB_STATUS_OK && status != CLIB_STATUS_INFINITE {
        return status;
    }
    let result = &*input.steady;
    let mut line = Line::new();
    line.s("【答】");
    if result.component_infinite != 0 {
        line.s("误差无界，不能用有限终值表示");
    } else {
        line.s("$e_{ss}=");
        line.num(result.ess);
        line.s("$");
    }
    sink.text_line(&line);
    status
}

unsafe fn build_design(input: &CnSteadyInput, sink: &mut CnDocSink) -> c_int {
    sink.body_line("【题】$G=K/(s(s+a))$，单位负反馈");
    let mut line = Line::new();
    line.s("  斜坡 $r=At$，$a=");
    line.num(input.a);
    line.s("$、$A=");
    line.num(input.amp);
    line.s("$");
    sink.text_line(&line);
    let mut line = Line::new();
    line.s("  要求 $e_{ss}≤");
    line.num(input.target);
    line.s("$，求最小 K");
    sink.text_line(&line);
    let mut gain = 0.0f64;
    let poly = [input.target, 0.0, input.amp * input.a];
    let mut status = clib_parameter_solve(0, poly.as_ptr(), &mut gain);
    if input.a <= 0.0 || input.amp <= 0.0 || input.target <= 0.0 {
        status = CLIB_STATUS_INVALID;
    }
    status_line(sink, status);
    if status != CLIB_STATUS_OK {
        return status;
    }
    sink.step(0, "I 型系统 $K_v=K/a$，$e_{ss}=Aa/K$");
    let mut line = Line::new();
    line.s("  代入 $A=");
    line.num(input.amp);
    line.s("$、$a=");
    line.num(input.a);
    line.s("$、$e_{ss}≤");
    line.num(input.target);
    line.s("$");
    sink.text_line(&line);

    let mut line = Line::new();
    line.s("  ⇒ $K≥K_{min}=");
    line.num(input.amp * input.a);
    line.s("/");
    line.num(input.target);
    line.s("=");
    line.num(gain);
    line.s("$");
    sink.text_line(&line);

    let mut line = Line::new();
    line.s("核验 $D_c=s^2+");
    line.num(input.a);
    line.s("s+");
    line.num(gain);
    line.s("$ 首列全正");
    sink.step_line(1, &line);

    let mut line = Line::new();
    line.s("【答】$K=");
    line.num(gain);
    line.s("$，$e_{ss}=");
    line.num(input.amp * input.a);
    line.s("/");
    line.num(gain);
    line.s("=");
    line.num(input.amp * input.a / gain);
    line.s("$");
    sink.text_line(&line);
    status
}

/// Closed-loop characteristic of the unit-feedback course model, written out
/// before the Routh table so the numbers in the first column have a source.
unsafe fn course_closed_loop(input:&CnSteadyInput,sink:&mut CnDocSink) {
    let nd=input.num_deg.max(0) as usize;
    let dd=input.den_deg.max(0) as usize;
    let deg=nd.max(dd);
    if deg>CLIB_MAX_DEG as usize {return;}
    let mut sum=[0.0f64;CLIB_MAX_DEG+1];
    for index in 0..=deg {sum[index]=input.num[index]+input.den[index];}
    let mut desc=[0.0f64;CLIB_MAX_DEG+1];
    for index in 0..=deg {desc[index]=sum[deg-index];}
    let mut line=Line::new();
    line.s(" $D_c(s)=D_g+N_g=");line.poly(&desc[..=deg],deg as i32,false);line.s("$");
    if line.fits(){sink.text_line(&line);}
    else {
        sink.body_line("$D_c(s)=D_g+N_g$");
        sink.polynomial_lines("$D_c(s)$",&desc[..=deg],deg as i32,false);
    }
}

/// Where each error constant comes from: the lowest non-zero coefficients of
/// N(s)/D(s), not just the final constant value.
unsafe fn course_limit_substitution(input:&CnSteadyInput,sink:&mut CnDocSink) {
    let nd=input.num_deg.max(0) as usize;
    let dd=input.den_deg.max(0) as usize;
    let Some(ni)=input.num[..=nd].iter().position(|&value|value!=0.0) else {return;};
    let Some(dj)=input.den[..=dd].iter().position(|&value|value!=0.0) else {return;};
    let n0=input.num[ni];let d0=input.den[dj];
    let system_type=dj as i32-ni as i32;
    if system_type<=0 {
        let mut line=Line::new();
        line.s(" $K_p=G(0)=");line.num(n0);line.s("/");line.num(d0);
        line.s("=");line.num(n0/d0);line.s("$");sink.text_line(&line);
        sink.body_line(" $K_v=0$，$K_a=0$，0型");
    } else if system_type==1 {
        sink.body_line(" $K_p=∞$，1型系统");
        let mut line=Line::new();
        line.s(" $K_v=\\lim sG=");line.num(n0);line.s("/");line.num(d0);
        line.s("=");line.num(n0/d0);line.s("$");sink.text_line(&line);
        sink.body_line(" $K_a=0$");
    } else {
        sink.body_line(" $K_p=∞$，$K_v=∞$，2型及以上");
        let mut line=Line::new();
        line.s(" $K_a=\\lim s^2G=");line.num(n0);line.s("/");line.num(d0);
        line.s("=");line.num(n0/d0);line.s("$");sink.text_line(&line);
    }
}

/// One line per input component: the formula, the substituted numbers and the
/// component error. Infinite constants remove the corresponding component.
unsafe fn course_component_substitution(input:&CnSteadyInput,question:i32,
    result:&ClbSteadyResult,sink:&mut CnDocSink) {
    let constants=&result.constants;
    if question==7||question==9 {
        if constants.kp_infinite!=0 {
            sink.body_line(" 常值：$K_p=∞$，$e_0=0$");
        } else {
            let mut line=Line::new();
            line.s(" $e_0=a_0/(1+K_p)=");line.num(input.a0);line.s("/(1+");
            line.num(constants.kp);line.s(")=");line.num(result.ess_step);line.s("$");
            sink.text_line(&line);
        }
    }
    if question==5||question==7||question==8||question==9 {
        if constants.kv_infinite!=0 {
            sink.body_line(" 斜坡：$K_v=∞$，$e_1=0$");
        } else if constants.kv==0.0 {
            sink.body_line(" 斜坡：$K_v=0$，$e_1$无界");
        } else {
            let mut line=Line::new();
            line.s(" $e_1=a_1/K_v=");line.num(input.a1);line.s("/");
            line.num(constants.kv);line.s("=");line.num(result.ess_ramp);line.s("$");
            sink.text_line(&line);
        }
    }
    if question==9 {
        if constants.ka_infinite!=0 {
            sink.body_line(" 二次：$K_a=∞$，$e_2=0$");
        } else if constants.ka==0.0 {
            sink.body_line(" 二次：$K_a=0$，$e_2$无界");
        } else {
            let mut line=Line::new();
            line.s(" $e_2=2a_2/K_a=");line.num(2.0*input.a2);line.s("/");
            line.num(constants.ka);line.s("=");line.num(result.ess_parabola);line.s("$");
            sink.text_line(&line);
        }
    }
}

/// 稳态误差一类(2.0–2.4)的解答页。
///
/// # Safety
/// `input` 与 `sink` 必须是调用方上下文里的有效结构。
unsafe fn write_steady_document(
    input: *const CnSteadyInput,
    type_index: i32,
    sink: *mut CnDocSink,
    course_summary: bool,
    course_question:i32,
) -> i32 {
    if input.is_null() || sink.is_null() {
        return CLIB_STATUS_INVALID;
    }
    let input = &*input;
    let sink = &mut *sink;
    match type_index {
        0 => build_typical(input, sink, false, false,0),
        1 => build_typical(input, sink, true, course_summary,course_question),
        2 => build_feedback(input, sink, true),
        3 => build_feedback(input, sink, false),
        _ => build_design(input, sink),
    }
}

#[no_mangle]
pub unsafe extern "C" fn cn_rust_doc_steady(
    input: *const CnSteadyInput,type_index:i32,sink:*mut CnDocSink,
)->i32 {write_steady_document(input,type_index,sink,false,0)}

/// Course-guide variant: reuse the process' stability and composite-error
/// results to put a short verdict before the unchanged worked solution.
#[no_mangle]
pub unsafe extern "C" fn cn_rust_doc_steady_course(
    input: *const CnSteadyInput,type_index:i32,question:i32,sink:*mut CnDocSink,
)->i32 {write_steady_document(input,type_index,sink,true,question)}
