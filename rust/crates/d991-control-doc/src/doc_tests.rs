//! 解答语义反例：校验条件、数值和完整性，不把文案快照当作正确性依据。
extern crate std;

use self::std::string::String;
use crate::doc_margin::{cn_rust_doc_margin, CnMarginInput};
use crate::doc_mason::{cn_rust_doc_mason, CnMasonInput};
use crate::doc_routh::{cn_rust_doc_routh,cn_rust_doc_routh_course,CnRouthInput};
use crate::doc_sink::{CnDocSink, Line, LINE_BYTES};
use crate::doc_state::{cn_rust_doc_state, CnStateInput};
use crate::doc_steady::{cn_rust_doc_steady,cn_rust_doc_steady_course,CnSteadyInput};
use crate::course_frequency_doc::cn_rust_course_frequency_document;
use crate::doc_time::{cn_rust_doc_time,cn_rust_doc_time_course,CnTimeInput};
use crate::types::*;
use crate::doc_course::cn_rust_doc_course_range;

struct Document {
    text: [[u8; LINE_BYTES]; 192],
}

#[test]
fn course_guides_cover_all_visible_lessons_without_overflow() {
    for q in (1..=17).chain(21..=32) {
        let mut doc=Document::new();let mut kinds=[0u8;192];let mut sink=doc.sink();sink.kind=kinds.as_mut_ptr();
        unsafe {assert_eq!(crate::course_guide::cn_rust_course_guide(q,&mut sink),CLIB_STATUS_OK);}
        assert_eq!(sink.overflow,0);assert!(sink.count<24);
        if q==3 {assert_eq!(sink.count,2);assert_eq!(kinds[1],7);}
        else {
            let expected=if [1,2,4,10,12,14,15].contains(&q){1}else{0};
            assert_eq!(kinds[..sink.count as usize].iter().filter(|&&x|x>=32).count(),expected);
        }
    }
}

#[test]
fn revised_q04_q09_q15_guides_have_the_compact_reference_content() {
    for q in [4,9,15] {
        let mut doc=Document::new();let mut kinds=[0u8;192];let mut sink=doc.sink();sink.kind=kinds.as_mut_ptr();
        unsafe {assert_eq!(crate::course_guide::cn_rust_course_guide(q,&mut sink),CLIB_STATUS_OK);}
        let text=doc.read(&sink);
        match q {
            4=>{assert_eq!(kinds[1],40);assert!(text.contains("阶跃")&&text.contains("斜坡")&&text.contains("二次"));
                assert!(text.contains("\\frac{1}{1+K_p}")&&text.contains("\\frac{1}{K_v}")&&text.contains("\\frac{1}{K_a}"));}
            9=>{assert_eq!(kinds[1],0);assert!(text.contains("$r(t)=a_0+a_1t+a_2t^2$")&&text.contains("2型：$e_{ss}=\\frac{2a_2}{K_a}$"));
                assert!(!text.contains("H=1")&&!text.contains("a_2$此处表示加速度"));}
            _=>{assert!(kinds[..sink.count as usize].contains(&41));assert!(text.contains("$t_p=π/ω_d$"));
                assert!(text.contains("0<ζ<1")&&text.contains("相对超调量 $M_p=")
                    &&text.contains("$Y/R=9/(s^2+s+9)$"));}
        }
    }
}

#[test]
fn course_guide_states_q12_asymptote_and_q13_q14_general_conditions() {
    for q in [12,13,14,15] {
        let mut doc=Document::new();let mut sink=doc.sink();
        unsafe {assert_eq!(crate::course_guide::cn_rust_course_guide(q,&mut sink),CLIB_STATUS_OK);}
        let text=doc.read(&sink);
        let first=|needle:&str| text.lines().take(9).any(|line|line.contains(needle));
        match q {
            12=>{
                assert!(first("渐近幅频折线")&&first("最小相位"));
                assert!(first("+20零点")&&first("20\\lg|K|="));
                assert!(text.contains("用渐近折线读数代入渐近式"));
                assert!(text.contains("K=1")&&text.contains("ζ待定"));
            }
            13=>assert!(text.contains("Δ_2")&&text.contains("Δ_3")&&text.contains("0<K<14/9")),
            14=>assert!(first("z=s+α")&&first("P(z-α)")&&first("根落在边界时排除")),
            _=>assert!(first("$t_p=π/ω_d$")&&first("0<ζ<1")&&first("5%")&&first("2%")),
        }
    }
}

#[test]
fn course_design_tools_accept_changed_coefficients_and_check_stability() {
    use crate::course_guide::cn_rust_course_calculate as solve;
    unsafe {
        for (q,v,constant) in [(16,[0.05,1.,1.,0.5],20.),(16,[2.,3.,4.,0.75],2.),
                               (17,[1.,2.,4.,3.],9.),(17,[0.5,3.,2.,4.],8.)] {
            let mut doc=Document::new();let mut sink=doc.sink();let mut num=[0.;13];let mut den=num;
            assert_eq!(solve(q,v.as_ptr(),num.as_mut_ptr(),den.as_mut_ptr(),&mut sink),CLIB_STATUS_OK);
            assert!((num[0]-constant).abs()<1e-10);assert_eq!(den[0],num[0]);
            assert_eq!(den[1],v[1]);assert_eq!(den[2],v[0]);assert_eq!(sink.plot_request,1);
        }
        for (target,expected_status) in [(1.,CLIB_STATUS_OK),(0.01,CLIB_STATUS_DIVERGED)] {
            let mut doc=Document::new();let mut sink=doc.sink();let mut num=[0.;13];let mut den=num;
            num[0]=1.;den[..4].copy_from_slice(&[0.,5.,6.,1.]);let v=[1.,target,0.,3.];
            assert_eq!(solve(6,v.as_ptr(),num.as_mut_ptr(),den.as_mut_ptr(),&mut sink),expected_status);
            assert!((num[0]-5./target).abs()<1e-10);
            let text=doc.read(&sink);
            if target==1.0 {
                assert!(text.contains("由稳态误差反求K")&&text.contains("K_{v0}=\\lim sL_0=")
                    &&text.contains("首列")&&text.contains("目标值复核"),"{text}");
            } else {
                assert!(text.contains("稳态误差公式不适用")&&!text.contains("$e_{ss}=v/K_v="),"{text}");
            }
        }
        let mut doc=Document::new();let mut sink=doc.sink();let mut num=[0.;13];let mut den=num;
        assert_eq!(solve(16,[1.,2.,1.,-1.].as_ptr(),num.as_mut_ptr(),den.as_mut_ptr(),&mut sink),CLIB_STATUS_INVALID);
        let mut doc=Document::new();let mut sink=doc.sink();let mut num=[0.;13];let mut den=num;
        assert_eq!(solve(6,[1.,0.1,1.5,2.].as_ptr(),num.as_mut_ptr(),den.as_mut_ptr(),&mut sink),CLIB_STATUS_INVALID);

        /* The design pages must show the solve, the back-substitution and the
         * resulting indices, not just K. */
        let mut doc=Document::new();let mut sink=doc.sink();let mut num=[0.;13];let mut den=num;
        assert_eq!(solve(16,[0.05,1.,1.,0.5].as_ptr(),num.as_mut_ptr(),den.as_mut_ptr(),&mut sink),CLIB_STATUS_OK);
        let text=doc.read(&sink);
        assert!(text.contains("由阻尼比反求K")&&text.contains("K=b^2/(4acζ^2)")
            &&text.contains("回算")&&text.contains("P.O.=16.3034%")
            &&text.contains("$t_r=")&&text.contains("ts≈"),"{text}");
        let mut doc=Document::new();let mut sink=doc.sink();let mut num=[0.;13];let mut den=num;
        assert_eq!(solve(17,[1.,2.,4.,3.].as_ptr(),num.as_mut_ptr(),den.as_mut_ptr(),&mut sink),CLIB_STATUS_OK);
        let text=doc.read(&sink);
        assert!(text.contains("由固有频率反求K")&&text.contains("K=aω_n^2/c")
            &&text.contains("回算")&&text.contains("P.O.=")&&text.contains("$t_r="),"{text}");
    }
}

#[test]
fn course_composite_summary_reuses_the_same_stability_and_error_result() {
    unsafe fn render(num:&[f64],den:&[f64],a0:f64,a1:f64,a2:f64)->(i32,String){
        let mut doc=Document::new();let mut sink=doc.sink();
        let mut routh:ClbRouthResult=core::mem::zeroed();
        let mut steady:ClbSteadyResult=core::mem::zeroed();
        let mut input=CnSteadyInput{
            num_deg:num.len() as i32-1,den_deg:den.len() as i32-1,h_num_deg:0,h_den_deg:0,
            num:[0.;CLIB_MAX_DEG+1],den:[0.;CLIB_MAX_DEG+1],h_num:[0.;CLIB_MAX_DEG+1],h_den:[0.;CLIB_MAX_DEG+1],
            signal:0,reference:0,dist_signal:0,amp:1.,a0,a1,a2,a:0.,target:0.,
            routh:&mut routh,steady:&mut steady,
        };
        input.num[..num.len()].copy_from_slice(num);input.den[..den.len()].copy_from_slice(den);
        let status=cn_rust_doc_steady_course(&input,1,9,&mut sink);
        (status,doc.read(&sink))
    }
    unsafe {
        let (status,text)=render(&[1.],&[0.],1.,0.,0.);
        assert_eq!(status,CLIB_STATUS_INVALID);
        assert_eq!(text,"输入有误\n分母不能全为0\n请修改分母系数\nAC返回修改\n");
        for forbidden in ["【计算过程】","【题】","【答】","G=(","e_{ss}="] {
            assert!(!text.contains(forbidden),"invalid course model leaked {forbidden}: {text}");
        }

        let (status,text)=render(&[1.],&[0.,1.,0.],1.,0.,0.);
        assert_eq!(status,CLIB_STATUS_OK);
        assert!(text.contains("闭环渐近稳定")&&text.contains("Q09 稳态误差=")
            &&text.contains("$G(s)=\\frac{1}{s}$"));
        assert!(text.contains("$D_c(s)=D_g+N_g=")&&text.contains("K_v=\\lim sG="),
            "steady derivation must show D_c and the Kv limit: {text}");

        let (status,text)=render(&[1.,0.,1.],&[2.,1.,-1.],1.,0.,0.);
        assert_eq!(status,CLIB_STATUS_OK);
        assert!(text.contains("闭环渐近稳定")&&text.contains("Q09 稳态误差=0.666667")
            &&text.contains("$G(s)=\\frac{1+s^2}{2+s-s^2}$")
            &&text.contains("$r(t)=1$")&&text.contains("$R=a_0/s+a_1/s^2+2a_2/s^3$"),"{text}");

        let (status,text)=render(&[1.],&[0.,1.],0.,0.,1.);
        assert_eq!(status,CLIB_STATUS_INFINITE);
        assert!(text.contains("至少一个输入分量无界")&&text.contains("$r(t)=t^2$")
            &&text.contains("$R=a_0/s+a_1/s^2+2a_2/s^3$")&&text.contains("+2a_2/K_a$"));

        let (status,text)=render(&[1.,1.],&[0.,0.,1.],1.,0.,0.5);
        assert_eq!(status,CLIB_STATUS_OK);
        assert!(text.contains("\\frac{1+s}{s^2}"),"course model must use a true fraction: {text}");
        assert!(!text.contains("【题】"));

        let (status,text)=render(&[1.],&[1.,-3.,1.],1.,0.,0.);
        assert_eq!(status,CLIB_STATUS_DIVERGED);
        assert!(text.contains("Q09 闭环不稳定")&&text.contains("闭环不稳定，不使用稳态误差终值"));
        assert!(!text.contains("总稳态误差 $e_{ss}="));
    }
}

#[test]
fn course_q15_summary_uses_worked_solution_metrics_for_all_damping_cases() {
    unsafe fn render(a:f64,b:f64)->(i32,String){
        let mut doc=Document::new();let mut sink=doc.sink();
        let input=CnTimeInput{zeta:0.,wn:0.,mp:0.,a,b,sigma:0.,wd:0.,gain:0.,pole:0.,target_zeta:0.};
        let status=cn_rust_doc_time_course(&input,2,&mut sink);
        (status,doc.read(&sink))
    }
    unsafe {
        let (status,text)=render(0.,4.);
        assert_eq!(status,CLIB_STATUS_OK);
        assert!(text.contains("Q15 二阶指标")&&text.contains("$D(s)=s^2+4$")
            &&text.contains("ζ=0")&&text.contains("无阻尼")&&text.contains("无有限调节时间"),"{text}");
        let (status,text)=render(-1.,4.);
        assert_eq!(status,CLIB_STATUS_INVALID);
        assert!(text.contains("$D(s)=s^2-s+4$")&&text.contains("负阻尼")&&text.contains("闭环不稳定"));
        assert!(!text.contains("Mp(%)")&&!text.contains("调节时间≈"));
        let (status,text)=render(2.,0.);
        assert_eq!(status,CLIB_STATUS_INVALID);
        assert!(text.contains("原点根")&&text.contains("不渐近稳定"));
        let (status,text)=render(2.,-1.);
        assert_eq!(status,CLIB_STATUS_INVALID);
        assert!(text.contains("一正一负")&&text.contains("闭环不稳定"));
        let (status,text)=render(2.,1.);
        assert_eq!(status,CLIB_STATUS_OK);
        assert!(text.contains("ζ≥1")&&!text.contains("Mp(%)=")&&text.contains("不使用欠阻尼近似"));
        let (status,text)=render(2.,3.);
        assert_eq!(status,CLIB_STATUS_OK);
        assert!(text.contains("$D(s)=s^2+2s+3$")&&text.contains("P.O.=")
            &&text.contains("5%调节时间≈")&&text.contains("2%调节时间≈")
            &&text.contains("峰值时间=")&&text.contains("上升时间t_r="));
        let (status,text)=render(1.,9.);
        assert_eq!(status,CLIB_STATUS_OK);
        assert!(text.contains("$M_p=e^{-0.531026}=0.588001$")
            &&text.contains("P.O.=58.8001%")
            &&text.contains("ts≈6s(5%)、8s(2%)"),"{text}");
        let (status,text)=render(f64::NAN,4.);
        assert_eq!(status,CLIB_STATUS_INVALID);
        assert!(text.contains("输入有误")&&!text.contains("Q15 二阶指标"));
    }
}

#[test]
fn course_frequency_summary_uses_the_entered_omega_and_distinguishes_singular_models(){
    unsafe {
        let mut doc=Document::new();let mut sink=doc.sink();
        let n=[1.0];let d=[1.0,1.0];
        assert_eq!(cn_rust_course_frequency_document(10,n.as_ptr(),0,d.as_ptr(),1,1.0,&mut sink),CLIB_STATUS_OK);
        let text=doc.read(&sink);
        assert!(text.starts_with("Q10 ω=1 rad/s\n"));
        assert!(text.contains("L(s)=\\frac{1}{1+s}"));
        assert!(text.contains("L(jω)=")&&text.contains("A(ω)=0.707107")&&text.contains("φ(ω)=-45"));
        assert!(text.contains("【依据】")&&!text.contains("【题】")&&!text.contains("【结论】"));

        let mut doc=Document::new();let mut sink=doc.sink();let zero=[0.0];
        assert_eq!(cn_rust_course_frequency_document(10,n.as_ptr(),0,zero.as_ptr(),0,1.0,&mut sink),CLIB_STATUS_INVALID);
        let text=doc.read(&sink);
        assert!(text.contains("分母不能全为0")&&!text.contains("G(s)="));

        let mut doc=Document::new();let mut sink=doc.sink();let pole=[1.0,0.0,1.0];
        assert_eq!(cn_rust_course_frequency_document(12,n.as_ptr(),0,pole.as_ptr(),2,1.0,&mut sink),CLIB_STATUS_SINGULAR);
        let text=doc.read(&sink);
        assert!(text.contains("该频率处无有限响应")&&!text.contains("分母不能全为0"));

        /* Three real poles: the sketch needs the -180° crossing; it must be
         * found from Im(N/D), not from Im(N) or Im(D) alone. */
        let mut doc=Document::new();let mut sink=doc.sink();
        let gain=[10.0];let poles=[2.0,2.9,1.0,0.1];
        assert_eq!(cn_rust_course_frequency_document(10,gain.as_ptr(),0,poles.as_ptr(),3,1.0,&mut sink),CLIB_STATUS_OK);
        let text=doc.read(&sink);
        assert!(text.contains("实轴交点 $Re=-0.37037$，$ω=5.38516$"),"{text}");

        /* First-order lag never touches the negative real axis. */
        let mut doc=Document::new();let mut sink=doc.sink();
        assert_eq!(cn_rust_course_frequency_document(10,n.as_ptr(),0,d.as_ptr(),1,1.0,&mut sink),CLIB_STATUS_OK);
        assert!(doc.read(&sink).contains("扫描频带内未见实轴交点"));
    }
}

#[test]
fn q03_is_only_a_static_conversion_reference() {
    let mut doc=Document::new();let mut kinds=[0u8;192];let mut sink=doc.sink();
    sink.kind=kinds.as_mut_ptr();
    unsafe {
        assert_eq!(crate::doc_course::cn_rust_doc_conversion(&mut sink),CLIB_STATUS_OK);
        assert_eq!(sink.count,2);assert_eq!(&kinds[..2],&[0,7]);
        assert_eq!(sink.plot_request,0);
        let text=doc.read(&sink);
        assert!(text.contains("零初始条件"));
        assert!(!text.contains("G(s)") && !text.contains("【答】"));
        let mut source=[0u8;1024];
        let n=crate::doc_routh_array::cn_rust_routh_array_source(core::ptr::null(),0,7,
            source.as_mut_ptr(),source.len() as u32);
        let source=core::str::from_utf8(&source[..n as usize]).unwrap();
        for rule in ["y(t)&Y(s)","\\dot{y}(t)&sY(s)","\\ddot{y}(t)&s^2Y(s)",
            "\\dddot{y}(t)&s^3Y(s)","\\int_0^t y(τ)\\mathrm{d}τ&\\frac{Y(s)}{s}",
            "\\int_0^t\\int_0^τ y(u)\\mathrm{d}u\\mathrm{d}τ&\\frac{Y(s)}{s^2}",
            "r(t)&R(s)","\\dot{r}(t)&sR(s)","\\ddot{r}(t)&s^2R(s)"] {
            assert!(source.contains(rule),"missing {rule}");
        }
    }
}

#[test]
fn course_range_answers_include_shift_and_exclude_both_boundaries() {
    unsafe {
        for gain in [0.0, 1.0, 1.9, 5.0, 10.0, 36.0] {
            let mut table: ClbRouthResult=core::mem::zeroed();
            let mut doc=Document::new();
            let mut sink=doc.sink();
            assert_eq!(cn_rust_doc_course_range(14,gain,&mut table,&mut sink),CLIB_STATUS_OK);
            let text=doc.read(&sink);
            assert!(text.contains("【答】(1) $0<K<36$"));
            assert!(text.contains("$=z^3+9z^2+9z+10K-19$"));
            assert!(text.contains("【答】(2) $19/10<K<10$"));
            assert!(text.contains("s=-10,-1±3j"));
            assert_eq!(text.contains("全部根满足Re<-1"),gain>1.9&&gain<10.0);
            // Independent numerical check after substituting s=z-1.
            let shifted=[1.0,9.0,9.0,10.0*gain-19.0];
            crate::routh::clib_routh_table(shifted.as_ptr(),3,&mut table);
            assert_eq!(table.stable==1,gain>1.9&&gain<10.0);
        }
        let mut table: ClbRouthResult=core::mem::zeroed();
        let mut doc=Document::new();let mut sink=doc.sink();
        assert_eq!(cn_rust_doc_course_range(13,1.0,&mut table,&mut sink),CLIB_STATUS_OK);
        let text=doc.read(&sink);
        assert!(text.contains("2-\\frac{9}{7}K"));
        assert!(text.contains("【答】$0<K<\\frac{14}{9}$"));
        assert!(text.contains("单重虚轴根"));
    }
}

#[test]
fn feedback_routh_builds_actual_table_and_all_real_intervals() {
    unsafe {
        let mut table: ClbRouthResult = core::mem::zeroed();
        let mut input = CnRouthInput {
            order: 4, constant: [0.0; CLIB_MAX_ORDER + 1], slope: [0.0; CLIB_MAX_ORDER + 1],
            k_lo: 0.0, k_hi: 0.0, w_lo: 0.0, w_hi: 0.0, a: 0.0, b: 0.0, routh: &mut table,
        };
        input.constant[..5].copy_from_slice(&[1.0, 3.0, 3.0, 2.0, 0.0]);
        input.slope[4] = 1.0;
        let mut document = Document::new();
        let mut sink = document.sink();
        assert_eq!(cn_rust_doc_routh(&input, 4, &mut sink), CLIB_STATUS_OK);
        let text = document.read(&sink);
        assert!(text.contains("P(s,K)=s^4+3s^3+3s^2+2s+K"));
        assert!(text.contains("0<K<\\frac{14}{9}"));
        assert!(text.contains("有原点根") && text.contains("系统临界稳定"));
        let mut source = [0; 1024];
        let length = crate::doc_routh_array::cn_rust_routh_parameter_array_source(
            input.constant.as_ptr(), input.slope.as_ptr(), 4, 0, source.as_mut_ptr(), 1024);
        let array = core::str::from_utf8(&source[..length as usize]).unwrap();
        assert!(array.contains("s^4&1&3&K") && array.contains("s^2&\\frac{7}{3}&K&0"));
        assert!(array.contains("s^1&2-\\frac{9}{7}K&0&0"));

        let factors = [[1.0, 0.0, 0.0, 0.0, 0.0],
                       [1.0, 2.0, 0.0, 0.0, 0.0],
                       [1.0, 2.0, 2.0, 0.0, 0.0]];
        let lengths = [2, 2, 3];
        let mut document = Document::new();
        let mut sink = document.sink();
        assert_eq!(crate::doc_routh::cn_rust_doc_routh_factored(
            &mut input, factors.as_ptr().cast(), lengths.as_ptr(), 3, &mut sink), CLIB_STATUS_OK);
        let text = document.read(&sink);
        assert_eq!(&input.constant[..5], &[1.0, 4.0, 6.0, 4.0, 0.0]);
        assert!(text.contains("(s+2)(s^2+2s+2)") && text.contains("=s^3+4s^2+6s+4"));
        assert!(text.contains("s^4+4s^3+6s^2+4s+K=0"));
        assert!(text.contains("4×6-1×4") && text.contains("(5)×4-4×(K)"));
        assert!(text.contains("4-\\frac{4}{5}K>0") && text.contains("0<K<5"));

        input.order = 2;
        input.constant[..3].copy_from_slice(&[1.0, 2.0, 1.0]);
        input.slope[..3].copy_from_slice(&[1.0, 1.0, 1.0]);
        let mut document = Document::new();
        let mut sink = document.sink();
        assert_eq!(cn_rust_doc_routh(&input, 4, &mut sink), CLIB_STATUS_OK);
        let text = document.read(&sink);
        assert!(text.contains("$K<-2$") && text.contains("$-1<K$"));
        assert!(text.contains("最高次项消失") && text.contains("临界稳定"));

        input.order = 1;
        input.constant[..2].copy_from_slice(&[1.0, -2_000_000.0]);
        input.slope[..2].copy_from_slice(&[0.0, 1.0]);
        let mut document = Document::new();
        let mut sink = document.sink();
        assert_eq!(cn_rust_doc_routh(&input, 1, &mut sink), CLIB_STATUS_OK);
        let text = document.read(&sink);
        assert!(text.contains("2e+06<K"), "{text}");
        assert!(text.contains("有原点根"));
    }
}

#[test]
fn course_q13_q14_summary_reuses_exact_intervals_and_endpoint_inclusion() {
    unsafe fn render(question:i32,lo:f64,hi:f64)->String{
        let mut doc=Document::new();let mut kinds=[0u8;192];let mut sink=doc.sink();
        sink.kind=kinds.as_mut_ptr();
        let mut table:ClbRouthResult=core::mem::zeroed();
        let mut input=CnRouthInput{order:3,constant:[0.;CLIB_MAX_ORDER+1],
            slope:[0.;CLIB_MAX_ORDER+1],k_lo:lo,k_hi:hi,w_lo:0.,w_hi:0.,a:0.,b:0.,routh:&mut table};
        input.constant[..4].copy_from_slice(&[1.,2.,3.,0.]);input.slope[3]=1.;
        let status=cn_rust_doc_routh_course(&input,1,question,&mut sink);
        assert_eq!(status,CLIB_STATUS_OK);
        doc.read(&sink)
    }
    unsafe {
        let text=render(13,-1e6,1e6);
        assert!(text.starts_with("Q13 稳定K范围"));
        assert!(text.contains("$0<K<6$")&&text.contains("【答】"),"{text}");
        let text=render(14,-1e6,1e6);
        assert!(text.starts_with("Q14 平移后稳定K范围"));
        assert!(text.contains("$0<K<6$"));
    }
}

impl Document {
    fn new() -> Self {
        Self {
            text: [[0; LINE_BYTES]; 192],
        }
    }

    fn sink(&mut self) -> CnDocSink {
        CnDocSink {
            text: self.text.as_mut_ptr().cast(),
            height: core::ptr::null_mut(),
            width: core::ptr::null_mut(),
            kind: core::ptr::null_mut(),
            line_bytes: LINE_BYTES as u16,
            max_lines: 192,
            count: 0,
            overflow: 0,
            plot_request: 0,
            plot_zeta: 0.0,
            plot_wn: 0.0,
        }
    }

    fn read(&self, sink: &CnDocSink) -> String {
        assert_eq!(sink.overflow, 0, "完整解答不应被截断");
        let mut result = String::new();
        for line in &self.text[..sink.count as usize] {
            let n = line.iter().position(|&c| c == 0).unwrap();
            let text = core::str::from_utf8(&line[..n]).expect("UTF-8 完整");
            assert_eq!(text.bytes().filter(|&c| c == b'$').count() % 2, 0, "{text}");
            result.push_str(text);
            result.push('\n');
        }
        result
    }
}

#[test]
fn positive_local_margins_do_not_prove_closed_loop_stability() {
    unsafe {
        let mut input: CnMarginInput = core::mem::zeroed();
        input.pole_count = 3;
        input.poles[0].re = 0.0;
        input.poles[1].re = -1.0;
        input.poles[2].re = -2.0;
        input.gain = 1.0;
        input.lo = 0.01;
        input.hi = 100.0;
        for kind in 0..2 {
            let mut doc = Document::new();
            let mut sink = doc.sink();
            assert_eq!(
                cn_rust_doc_margin(&mut input, kind, &mut sink),
                CLIB_STATUS_OK
            );
            let text = doc.read(&sink);
            assert!(text.contains("单个交越点不能判定闭环稳定性"));
            assert!(!text.contains("闭环稳定\n"));
            assert!(!text.contains("闭环不稳定"));
        }
    }
}

#[test]
fn critical_search_rejects_unstable_endpoints_and_qualifies_a_verified_candidate() {
    unsafe {
        let mut input: CnRouthInput = core::mem::zeroed();
        input.order = 3;
        input.constant[..4].copy_from_slice(&[1.0, -2.0, 2.0, -1.0]);
        input.slope[..4].copy_from_slice(&[0.0, 1.0, -1.0, 0.0]);
        input.k_lo = 0.5;
        input.k_hi = 1.5;
        input.w_lo = 0.5;
        input.w_hi = 1.5;
        let mut doc = Document::new();
        let mut sink = doc.sink();
        // (s-1)(s²+1) at K=1 has an imaginary pair, but both K endpoints
        // remain unstable. This boundary-search API must reject this bracket.
        assert_eq!(cn_rust_doc_routh(&input, 2, &mut sink), CLIB_STATUS_INVALID);
        assert!(doc.read(&sink).contains("【答】未找到通过核验的虚轴根"));
        input.constant[..4].copy_from_slice(&[1.0, 2.0, 2.0, 0.0]);
        input.slope[..4].copy_from_slice(&[0.0, 0.0, 0.0, 1.0]);
        input.k_lo = 1.0;
        input.k_hi = 6.0;
        input.w_lo = 0.1;
        input.w_hi = 10.0;
        let mut doc = Document::new();
        let mut sink = doc.sink();
        assert_eq!(cn_rust_doc_routh(&input, 2, &mut sink), CLIB_STATUS_OK);
        let text = doc.read(&sink);
        assert!(text.contains("【答】$K_c=4$ 时临界稳定"));
        assert!(text.contains("$Q(s)=s+2$"));
        assert!(text.contains("其余根全在左半平面，虚轴根单重"));
        assert!(!text.contains("即临界稳定"));
    }
}

#[test]
fn negative_leading_coefficient_and_search_endpoints_are_not_rejected_as_unstable() {
    unsafe {
        let mut input: CnRouthInput = core::mem::zeroed();
        input.order = 1;
        input.constant[..2].copy_from_slice(&[-1.0, -1.0]);
        input.k_lo = -1e6;
        input.k_hi = 1e6;
        let mut doc = Document::new();
        let mut sink = doc.sink();
        assert_eq!(cn_rust_doc_routh_course(&input, 1, 13, &mut sink), CLIB_STATUS_OK);
        let text = doc.read(&sink);
        assert!(text.contains("以下范围内系统渐近稳定"));
        assert!(text.contains("任意 K"));
        assert!(!text.contains("端点为临界稳定"));
    }
}

#[test]
fn zero_row_without_sign_changes_does_not_claim_sign_changes_exist() {
    unsafe {
        let mut input: CnRouthInput = core::mem::zeroed();
        let mut table: ClbRouthResult = core::mem::zeroed();
        input.routh = &mut table;
        input.order = 2;
        input.constant[..3].copy_from_slice(&[1.0, 0.0, 1.0]);
        let mut doc = Document::new();
        let mut sink = doc.sink();
        assert_eq!(cn_rust_doc_routh(&input, 0, &mut sink), CLIB_STATUS_OK);
        assert_eq!(table.sign_changes, 0);
        assert_eq!(table.stable, 0);
        let text = doc.read(&sink);
        assert!(text.contains("$N_R=0$"));
        assert!(text.contains("【答】未达到渐近稳定"));
        assert!(!text.contains("首列有符号变化"));
    }
}

#[test]
fn inverse_overshoot_answers_an_equality_and_keeps_percent_outside_math() {
    unsafe {
        let mut input: CnTimeInput = core::mem::zeroed();
        input.mp = 20.0;
        let mut doc = Document::new();
        let mut sink = doc.sink();
        assert_eq!(cn_rust_doc_time(&input, 1, &mut sink), CLIB_STATUS_OK);
        let text = doc.read(&sink);
        assert!(text.contains("【答】$ζ=0.45595"));
        assert!(!text.contains("ζ≥"));
        assert!(!text.contains("%$"));
    }
}

#[test]
fn damping_cases_do_not_reuse_underdamped_settling_time_or_duplicate_answers() {
    unsafe {
        for zeta in [0.0, 1.0, 2.0] {
            let mut input: CnTimeInput = core::mem::zeroed();
            input.zeta = zeta;
            input.wn = 2.0;
            input.gain = 4.0;
            input.pole = 0.0;
            input.target_zeta = zeta;
            for kind in [0, 4] {
                let mut doc = Document::new();
                let mut sink = doc.sink();
                assert_eq!(cn_rust_doc_time(&input, kind, &mut sink), CLIB_STATUS_OK);
                let text = doc.read(&sink);
                assert_eq!(text.matches("【答】").count(), 1);
                assert!(!text.contains("振荡收敛"));
                assert!(!text.contains("取 2% 带"));
            }
        }
    }
}

#[test]
fn tachometer_response_defines_amplitude_and_phase() {
    unsafe {
        let mut input: CnTimeInput = core::mem::zeroed();
        input.gain = 4.0;
        input.pole = 1.0;
        input.target_zeta = 0.5;
        let mut doc = Document::new();
        let mut sink = doc.sink();
        assert_eq!(cn_rust_doc_time(&input, 4, &mut sink), CLIB_STATUS_OK);
        let text = doc.read(&sink);
        assert!(text.contains("$A=1/\\sqrt{1-ζ^2}$"));
        assert!(text.contains("$β=\\arccos ζ$"));
    }
}

#[test]
fn disturbance_formula_matches_error_definition_and_injection_position() {
    unsafe {
        let mut input: CnSteadyInput = core::mem::zeroed();
        let mut routh: ClbRouthResult = core::mem::zeroed();
        let mut steady: ClbSteadyResult = core::mem::zeroed();
        input.routh = &mut routh;
        input.steady = &mut steady;
        input.num[0] = 1.0;
        input.den[..2].copy_from_slice(&[1.0, 1.0]);
        input.den_deg = 1;
        input.h_num[0] = 2.0;
        input.h_den[0] = 1.0;
        input.amp = 3.0;
        for reference in 0..2 {
            input.reference = reference;
            for position in 0..2 {
                input.dist_signal = position;
                let mut doc = Document::new();
                let mut sink = doc.sink();
                assert_eq!(cn_rust_doc_steady(&input, 3, &mut sink), CLIB_STATUS_OK);
                assert!((steady.ess + if reference == 0 { 1.0 } else { 2.0 }).abs() < 1e-12);
                let text = doc.read(&sink);
                assert!(text.contains(if reference == 0 { "$E=-Y$" } else { "$E=-HY$" }));
                assert!(text.contains(if position == 0 {
                    "$Y/N=G/(1+GH)$"
                } else {
                    "$Y/N=1/(1+GH)$"
                }));
            }
        }
    }
}

#[test]
fn stable_closed_loop_with_ramp_error_does_not_claim_a_finite_final_value() {
    unsafe {
        let mut input: CnSteadyInput = core::mem::zeroed();
        let mut routh: ClbRouthResult = core::mem::zeroed();
        let mut steady: ClbSteadyResult = core::mem::zeroed();
        input.routh = &mut routh;
        input.steady = &mut steady;
        input.num[0] = 1.0;
        input.den[..2].copy_from_slice(&[1.0, 1.0]);
        input.den_deg = 1;
        input.signal = 1;
        input.amp = 1.0;
        let mut doc = Document::new();
        let mut sink = doc.sink();
        assert_eq!(
            cn_rust_doc_steady(&input, 0, &mut sink),
            CLIB_STATUS_INFINITE
        );
        let text = doc.read(&sink);
        assert!(text.contains("【答】误差无界"));
        assert!(!text.contains("闭环稳定，终值存在"));
    }
}

#[test]
fn design_states_the_model_and_the_minimum_gain() {
    unsafe {
        let mut input: CnSteadyInput = core::mem::zeroed();
        input.a = 2.0;
        input.amp = 3.0;
        input.target = 0.5;
        let mut doc = Document::new();
        let mut sink = doc.sink();
        assert_eq!(cn_rust_doc_steady(&input, 4, &mut sink), CLIB_STATUS_OK);
        let text = doc.read(&sink);
        assert!(text.starts_with("【题】"));
        assert!(text.contains("K_{min}=6/0.5=12"));
        assert!(text.contains("e_{ss}=6/12=0.5"));
    }
}

#[test]
fn complex_eigenvectors_include_both_parts() {
    unsafe {
        let mut input: CnStateInput = core::mem::zeroed();
        let mut eigen: ClbEigenResult = core::mem::zeroed();
        input.eigen = &mut eigen;
        input.order = 2;
        input.a[..4].copy_from_slice(&[0.0, -1.0, 1.0, 0.0]);
        let mut doc = Document::new();
        let mut sink = doc.sink();
        assert_eq!(cn_rust_doc_state(&mut input, 2, &mut sink), CLIB_STATUS_OK);
        let text = doc.read(&sink);
        assert!(text.contains("$P_R=\\begin{array}"));
        assert!(text.contains("$P_I=\\begin{array}"));
    }
}

#[test]
fn long_transfer_and_matrix_fallbacks_keep_closed_math_and_all_terms() {
    unsafe {
        let mut input: CnMasonInput = core::mem::zeroed();
        input.num_degree = 12;
        input.den_degree = 12;
        input.num.fill(123456.0);
        input.den.fill(-987654.0);
        let mut doc = Document::new();
        let mut sink = doc.sink();
        assert_eq!(cn_rust_doc_mason(&mut input, 2, &mut sink), CLIB_STATUS_OK);
        let text = doc.read(&sink);
        assert!(text.contains("s^{12}"));
        assert!(text.contains("$-987654$"));

        let mut input: CnStateInput = core::mem::zeroed();
        let mut result: ClbCtrlResult = core::mem::zeroed();
        input.order = 4;
        input.ctrl = &mut result;
        input.a.copy_from_slice(&[1.23456; 16]);
        input.b = [1.0; 4];
        let mut doc = Document::new();
        let mut sink = doc.sink();
        assert_eq!(cn_rust_doc_state(&mut input, 0, &mut sink), CLIB_STATUS_OK);
        assert!(doc
            .read(&sink)
            .contains("$[1.23456,1.23456,1.23456,1.23456]$"));
    }
}

#[test]
fn byte_overflow_is_reported_instead_of_emitting_broken_utf8_or_math() {
    unsafe {
        let mut doc = Document::new();
        let mut sink = doc.sink();
        let mut line = Line::new();
        for _ in 0..40 {
            line.s("题");
        }
        sink.text_line(&line);
        assert_eq!(sink.overflow, 1);
        assert_eq!(sink.count, 0);
        let mut doc = Document::new();
        let mut sink = doc.sink();
        sink.line(&[b'x'; LINE_BYTES], 0);
        assert_eq!(sink.overflow, 1);
        assert_eq!(sink.count, 0);
    }
}

#[test]
fn long_pole_lists_keep_every_value_without_truncation() {
    unsafe {
        let mut doc = Document::new();
        let mut sink = doc.sink();
        let items = [ClbCplx {
            re: -123456.0,
            im: 987654.0,
        }; 12];
        crate::doc_sink::pz_line(&mut sink, "【题】极点", &items);
        let text = doc.read(&sink);
        assert_eq!(text.matches("-123456+987654i").count(), 12);
    }
}

#[test]
fn fixed_routh_includes_actual_recurrence_substitutions() {
    unsafe {
        let mut input: CnRouthInput = core::mem::zeroed();
        let mut table: ClbRouthResult = core::mem::zeroed();
        input.order = 3;
        input.routh = &mut table;
        input.constant[..4].copy_from_slice(&[1.0, 4.0, 5.0, 2.0]);
        let mut doc = Document::new();
        let mut sink = doc.sink();
        assert_eq!(cn_rust_doc_routh(&input, 0, &mut sink), CLIB_STATUS_OK);
        let text = doc.read(&sink);
        assert!(text.contains("r_{3,1}=\\frac{4×5-1×2}{4}=4.5"));
        assert!(text.contains("r_{4,1}=\\frac{4.5×2-4×0}{4.5}=2"));
        assert!(text.contains("$N_R=0$"));
        assert!(text.contains("【答】系统渐近稳定"));
    }
}

#[test]
fn parameter_routh_prints_coefficient_conditions_and_each_partition_check() {
    unsafe {
        let mut input: CnRouthInput = core::mem::zeroed();
        input.order = 3;
        input.constant[..4].copy_from_slice(&[1.0, 2.0, 3.0, 0.0]);
        input.slope[3] = 1.0;
        input.k_lo = -1e6;
        input.k_hi = 1e6;
        let mut doc = Document::new();
        let mut sink = doc.sink();
        assert_eq!(cn_rust_doc_routh_course(&input, 1, 13, &mut sink), CLIB_STATUS_OK);
        let text = doc.read(&sink);
        assert!(text.contains("$a_3(K)=K$"));
        assert!(text.contains("$Δ_2=6-K$"));
        assert!(text.contains("以下范围内系统渐近稳定"));
        assert!(text.contains("$0<K<6$"));
    }
}
