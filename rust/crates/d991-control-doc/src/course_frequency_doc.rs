//! Course-source frequency response: numeric substitution, limits and the
//! real-axis crossings the Nyquist sketch needs.

use core::ffi::c_int;
use crate::cmath::c_sqrt;
use crate::course::{clib_course_axis_intersection, clib_course_axis_limits,
                    clib_course_frequency};
use crate::doc_sink::{CnDocSink,Line};
use crate::types::{ClbCplx,CLIB_STATUS_INVALID,CLIB_STATUS_OK,CLIB_STATUS_OVERFLOW,CLIB_STATUS_SINGULAR};

unsafe fn input_error(sink:&mut CnDocSink,reason:&str,status:c_int)->c_int{
    sink.body_line("输入有误");
    sink.body_line(reason);
    sink.body_line("请检查模型与观测频率");
    sink.body_line("AC返回修改");
    status
}

/// Horner evaluation of N(jw) or D(jw); the coefficients are ascending.
fn eval_imaginary(coeff:&[f64],w:f64)->(f64,f64){
    let mut re=0.0f64;let mut im=0.0f64;
    for &value in coeff.iter().rev(){
        let next_re=re*0.0-im*w+value;
        let next_im=re*w+im*0.0;
        re=next_re;im=next_im;
    }
    (re,im)
}

/// Im(N/D) up to the positive factor |D|^2; its zeros are the real-axis
/// crossings the kernel then bisects.
fn response_im(n:&[f64],d:&[f64],w:f64)->f64{
    let (nre,nim)=eval_imaginary(n,w);
    let (dre,dim)=eval_imaginary(d,w);
    nim*dre-nre*dim
}

/// # Safety
/// Coefficient arrays cover the declared degrees; `sink` is a caller-owned document.
#[no_mangle]
pub unsafe extern "C" fn cn_rust_course_frequency_document(
    question:i32,num:*const f64,num_deg:i32,den:*const f64,den_deg:i32,
    omega:f64,sink:*mut CnDocSink,
)->i32{
    if num.is_null()||den.is_null()||sink.is_null(){return CLIB_STATUS_INVALID;}
    let s=&mut *sink;
    if !(10..=12).contains(&question)||!(0..=12).contains(&num_deg)||!(0..=12).contains(&den_deg){
        return input_error(s,"多项式次数无效",CLIB_STATUS_INVALID);
    }
    if !omega.is_finite()||omega<1e-9||omega>1e9{
        return input_error(s,"观测频率须在1e-9..1e9 rad/s",CLIB_STATUS_INVALID);
    }
    let n=core::slice::from_raw_parts(num,num_deg as usize+1);
    let d=core::slice::from_raw_parts(den,den_deg as usize+1);
    if d.iter().all(|&x|x==0.0){
        return input_error(s,"分母不能全为0",CLIB_STATUS_INVALID);
    }
    if n.iter().chain(d.iter()).any(|x|!x.is_finite()){
        return input_error(s,"系数必须为有限数",CLIB_STATUS_INVALID);
    }
    let mut value=ClbCplx::new(0.0,0.0);let mut amp=0.0;let mut phase=0.0;
    let status=clib_course_frequency(num,num_deg,den,den_deg,omega,
        &mut value,&mut amp,&mut phase);
    if status==CLIB_STATUS_SINGULAR{
        s.body_line("该频率处无有限响应");
        return status;
    }
    if status!=CLIB_STATUS_OK{
        return input_error(s,if status==CLIB_STATUS_OVERFLOW{"频率计算超出数值范围"}
            else {"频率响应输入无效"},status);
    }

    let mut line=Line::new();line.s("Q");line.int(question);line.s(" ω=");line.num(omega);
    line.s(" rad/s");s.text_line(&line);
    s.transfer_named_line("L",n,num_deg,d,den_deg,false);
    s.body_line("令 $s=jω$，分子分母分别求值");
    let (nre,nim)=eval_imaginary(n,omega);
    let (dre,dim)=eval_imaginary(d,omega);
    let n_amp=c_sqrt(nre*nre+nim*nim);
    let d_amp=c_sqrt(dre*dre+dim*dim);
    s.body_line("$N(jω)=$");
    let mut line=Line::new();line.complex(nre,nim);s.text_line(&line);
    s.body_line("$D(jω)=$");
    let mut line=Line::new();line.complex(dre,dim);s.text_line(&line);
    let mut line=Line::new();
    line.s("$A=|N|/|D|=");line.num(n_amp);line.s("/");line.num(d_amp);
    line.s("=");line.num(amp);line.s("$");s.text_line(&line);
    let mut line=Line::new();
    line.s("$φ=\\arg N-\\arg D=");line.num(phase);line.s("$°");
    s.text_line(&line);
    let mut line=Line::new();line.s("$L(jω)=");line.complex(value.re,value.im);
    line.s("$");s.text_line(&line);
    let mut line=Line::new();line.s("A(ω)=");line.num(amp);s.text_line(&line);
    let mut line=Line::new();line.s("φ(ω)=");line.num(phase);line.s("°");
    s.text_line(&line);
    s.body_line("【依据】$A=\\sqrt{Re^2+Im^2}$，$φ=atan2(Im,Re)$");

    /* The sketch also needs both ends and every real-axis crossing inside the
     * scanned band; these are the points the PPT asks to label. */
    let mut limits=[f64::NAN;2];
    clib_course_axis_limits(num,num_deg,den,den_deg,limits.as_mut_ptr());
    let mut line=Line::new();line.s("$ω→0$：");
    if limits[0].is_finite(){line.s("$G→");line.num(limits[0]);line.s("$");}
    else{line.s("幅值无界");}
    s.text_line(&line);
    let mut line=Line::new();line.s("$ω→∞$：");
    if limits[1].is_finite(){line.s("$G→");line.num(limits[1]);line.s("$");}
    else{line.s("幅值无界");}
    s.text_line(&line);

    let mut w=0.001f64;
    let mut previous_im=response_im(n,d,w);
    let mut crossings=0;
    for _ in 1..=360 {
        w*=1.04;
        let im=response_im(n,d,w);
        if previous_im.is_finite()&&im.is_finite()&&previous_im*im<0.0 {
            let mut point=[0.0f64;2];
            if clib_course_axis_intersection(num,num_deg,den,den_deg,
                w/1.04,w,previous_im,im,point.as_mut_ptr())==CLIB_STATUS_OK {
                let mut line=Line::new();
                line.s("实轴交点 $Re=");line.num(point[0]);line.s("$，$ω=");
                line.num(point[1]);line.s("$");s.text_line(&line);
                crossings+=1;
                if crossings>=2 {break;}
            }
        }
        previous_im=im;
    }
    if crossings==0{s.body_line("扫描频带内未见实轴交点");}

    let mut line=Line::new();
    line.s("【答】$A=");line.num(amp);line.s("$，$φ=");line.num(phase);line.s("$°");
    s.text_line(&line);
    CLIB_STATUS_OK
}
