/* Guided course problems. Models and numerical analysis belong to Rust;
 * this layer supplies the question vocabulary, worked steps and LCD view. */
#include "control_native_internal.h"
#ifdef D991_QEMU_BOARD
#include "qemu_trace.h"
#endif
#include "calculator_ui_text_engine.h"
#include "calculator_ui_zh9_font.h"
#include "calculator_ui_view.h"
#include "d991_control_doc.h"
#include "d991_ink_layout.h"
#include "d991_plot_nav.h"
#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include <limits.h>
#include <string.h>

#define L(s) cn_course_line(ctx, s)
#define V(s,v) cn_course_number(ctx, s, v)
#define F(tag,label,hint,value) \
    cn_course_field_tag(ctx,label,hint,CN_FIELD_NUM,value,tag)
#define C(label,hint,value) \
    cn_course_field_tag(ctx,label,hint,CN_FIELD_CHOICE,value,CN_TAG_CHOICE)
#define FL(tag,label,hint,value) \
    cn_course_field_tag(ctx,label,hint,CN_FIELD_LIST,value,tag)

int cn_course_choice_count(const cn_context_t *ctx)
{ return ctx->type_index==9 ? 2 : 0; }

const char *cn_course_choice_label(const cn_context_t *ctx)
{
    int v=(int)strtol(ctx->fields[ctx->field_cursor].text,NULL,10);
    if (ctx->type_index==9) return v==1 ? "系统(a)" : "系统(b)";
    return "请选择有效选项";
}

void cn_course_form(cn_context_t *ctx)
{
    int q=ctx->type_index+1;
    if(q<=18) {
        ctx->field_count=0;ctx->plot_ready=false;
        if(ctx->course_tool_origin>=0) {
            if(q==2) {
                F(CN_TAG_INPUT,"质量m","kg，必须为正","1");
                F(CN_TAG_INPUT,"阻尼c","N·s/m，不能为负","1");
                F(CN_TAG_INPUT,"刚度k","N/m，必须为正","1");
            } else if(q==6) {
                FL(CN_TAG_INPUT,"L0分子","升幂/分隔，L=K L0","1");
                FL(CN_TAG_INPUT,"L0分母","升幂，须保留原点项0","0/5/6/1");
                F(CN_TAG_INPUT,"斜坡斜率v","r(t)=vt，须为正","1");
                F(CN_TAG_TARGET,"目标误差","正值，与输出同单位","0.01");
            } else if(q==16 || q==17) {
                F(CN_TAG_INPUT,"二次系数a","闭环特征式as²+bs+cK",q==16?"0.05":"1");
                F(CN_TAG_INPUT,"一次系数b","闭环特征式as²+bs+cK","1");
                F(CN_TAG_INPUT,"乘K系数c","不是闭环常数项cK","1");
                F(CN_TAG_TARGET,q==16?"阻尼比ζ":"固有频率ωn",q==16?"ζ>0":"ωn>0 rad/s",q==16?"0.5":"3");
            }
        }
        return;
    }
    if(q==20){ctx->plot_ready=false;cn_course_general_form(ctx);return;}
    ctx->field_count=0;ctx->plot_ready=false;
    if(q==19) {
        int origin=ctx->course_tool_origin;
        FL(CN_TAG_INPUT,"分子N(s)","升幂系数，以/分隔",
            origin==9?"10":origin==11?"1/10":"1");
        FL(CN_TAG_INPUT,"分母D(s)","升幂系数，以/分隔",
            origin==9?"2/2.9/1/0.1":origin==10?"1/3/3/1":origin==11?"0/1/1.05/0.05":"1/1");
        if(ctx->course_tool_origin==9||ctx->course_tool_origin==10||ctx->course_tool_origin==11)
            F(CN_TAG_INPUT,"观测频率ω","rad/s，范围1e-9..1e9","1");
        else {
            F(CN_TAG_INPUT,"频率下限","rad/s，必须大于0","0.01");
            F(CN_TAG_INPUT,"频率上限","rad/s，大于下限","100");
        }
    }
}

static int list(const char *s,double *a)
{
    int count=0; char *end;
    while (*s && count<13) {
        a[count++]=strtod(s,&end);
        if (end==s) return -1;
        s=end;
        if (*s) ++s;
    }
    return *s ? -1 : count;
}

static void transfer(cn_context_t *ctx)
{
    L("传递函数 G(s)=N(s)/D(s)");
    L("N(s)=");
    clib_fmt_poly_asc(ctx->fmt_a,CN_DOC_LINE,ctx->plot_num,ctx->plot_nd);L(ctx->fmt_a);
    L("D(s)=");
    clib_fmt_poly_asc(ctx->fmt_a,CN_DOC_LINE,ctx->plot_den,ctx->plot_dd);L(ctx->fmt_a);
}

/* Conclusion lines must stay on one 192 px row.  The normal number formatter
 * prints enough digits to wrap a lone digit onto the next line, so the final
 * highlighted value uses the same %.4g compact form as the plot readout. */
static void conclusion_value(cn_context_t *ctx,const char *prefix,double value)
{
    char line[CN_DOC_LINE];
    snprintf(line,sizeof(line),"%s%.4g",prefix,value);
    cn_course_line(ctx,line);
}

static void polynomial(cn_context_t *ctx, const char *label, const double *coeff, int degree);
static void routh_work(cn_context_t *ctx);

static void frequency(cn_context_t *ctx,double w,bool course_summary)
{
    clib_cplx_t v;double amp,phase;
    int status=(w>0)?clib_course_frequency(ctx->plot_num,ctx->plot_nd,ctx->plot_den,
        ctx->plot_dd,w,&v,&amp,&phase):CLIB_STATUS_INVALID;
    if(course_summary){
        L("【结论】频率模型在ω0处的响应");
        if(status==CLIB_STATUS_OK){
            V("ω0(rad/s)=",w);V("幅值A=",amp);V("主值相角(度)=",phase);
        }else L("该频率处无有限响应");
        L("【计算过程】");
        transfer(ctx);
    }
    L("将s替换为jω，分子除以分母");
    if(status!=CLIB_STATUS_OK) {L("该频率处无有限响应");return;}
    V("频率ω(rad/s)=",w);V("实部Re=",v.re);V("虚部Im=",v.im);
    V("幅值A(ω)=",amp);V("主值相角(度)=",phase);
    L("A=√(Re²+Im²)");
    L("相角=atan2(Im,Re)");
    if(!course_summary){
        conclusion_value(ctx,"结论：幅值A=",amp);
        conclusion_value(ctx,"主值相角(度)=",phase);
    }
    L("=查看开环频率轨迹");
    L("有虚轴极点时判稳须绕避");
    ctx->plot_omega=w;ctx->plot_omega_doc=w;ctx->plot_ready=true;
}

static void polynomial(cn_context_t *ctx, const char *label, const double *coeff, int degree)
{
    L(label);
    if (degree <= 3) {
        double descending[4];
        bool compact = true;
        for (int i = 0; i <= degree; ++i) {
            descending[i] = coeff[degree-i];
            if (descending[i] != 0.0 && fabs(descending[i]) < 1e-12) compact = false;
        }
        clib_fmt_poly_desc(ctx->fmt_a, CN_DOC_LINE, descending, degree);
        if (compact && strlen(ctx->fmt_a) < CN_DOC_LINE - 8u) {
            L(ctx->fmt_a);
            return;
        }
    }
    L("降幂列出非零系数");
    for (int i = degree; i >= 0; --i) {
        if (coeff[i] == 0.0) continue;
        snprintf(ctx->fmt_a, CN_DOC_LINE, "s^%d: %.4g", i, coeff[i]);
        L(ctx->fmt_a);
    }
}

static void routh_work(cn_context_t *ctx)
{
    char line[CN_DOC_LINE];
    const clib_routh_result_t *r = &ctx->routh;
    L("首两行按奇偶幂排列");
    L("劳斯首列（按降幂）：");
    for (int i = 0; i < r->row_count; ++i) {
        snprintf(line, sizeof(line), "s^%d: %.4g", r->order-i, r->first_column[i]);
        L(line);
    }
    snprintf(line, sizeof(line), "首列变号次数：%d", r->sign_changes);
    L(line);
    if (r->zero_row) L("全零行用辅助多项式处理");
    if (r->epsilon_substituted) L("零主元用正小量代替");
}

static void unit_error(cn_context_t *ctx, int kind, int status, double error)
{
    const char *label = kind == 0 ? "阶跃误差=" : "斜坡误差=";
    if (status == CLIB_STATUS_OK && isfinite(error)) {
        conclusion_value(ctx, label, error);
    } else if (status == CLIB_STATUS_INFINITE) {
        L(kind == 0 ? "阶跃误差无界" : "斜坡误差无界");
    } else {
        L(kind == 0 ? "阶跃误差无法计算" : "斜坡误差无法计算");
    }
}

static void general(cn_context_t *ctx)
{
    double *a = ctx->course_coeff;
    clib_time_metrics_t metrics;
    char line[CN_DOC_LINE];
    int n,d,status,degree,i,step_status=0,ramp_status=0;
    double step_error=0.0,ramp_error=0.0;

    /* Page title stays doc[0]; the stability conclusion and unit errors follow
     * on the first screen, then the numbered worked process below. */
    L("通用系统分析");
    memset(ctx->plot_num,0,sizeof(ctx->plot_num));
    memset(ctx->plot_den,0,sizeof(ctx->plot_den));
    if(!cn_course_read_degrees(ctx,&n,&d)||ctx->field_count!=n+d+4){L("请先确认分子分母次数");return;}
    ++n;
    ++d;
    for(i=0;i<n;++i)ctx->plot_num[n-1-i]=strtod(ctx->fields[2+i].text,NULL);
    for(i=0;i<d;++i)ctx->plot_den[d-1-i]=strtod(ctx->fields[2+n+i].text,NULL);
    while(n>1 && ctx->plot_num[n-1]==0.0)--n;
    while(d>1 && ctx->plot_den[d-1]==0.0)--d;
    if(ctx->plot_den[d-1]==0.0){L("分母不能全为0");return;}
    if(n>d){L("分子次数不能高于分母");return;}
    ctx->plot_nd=n-1;ctx->plot_dd=d-1;
    ctx->plot_ready=true;ctx->plot_index=0;
    {
        double scale=0.0;
        int k,deg=d-1;
        for(k=0;k<deg;++k)
            if(ctx->plot_den[k]!=0.0){
                scale=pow(fabs(ctx->plot_den[k]/ctx->plot_den[deg]),
                          1.0/(double)(deg-k));
                break;
            }
        if(!(scale>0.0) || !isfinite(scale))scale=1.0;
        if(scale<1e-6)scale=1e-6;
        if(scale>1e6)scale=1e6;
        ctx->plot_lo=scale/100.0;ctx->plot_hi=scale*100.0;
        ctx->plot_omega=sqrt(ctx->plot_lo*ctx->plot_hi);
    }
    ctx->plot_omega_doc=ctx->plot_omega;
    ctx->plot_center=-0.5;ctx->plot_span=3.0;
    ctx->plot_home_center=ctx->plot_center;ctx->plot_home_span=ctx->plot_span;

    degree = d - 1;
    for (i = 0; i <= degree; ++i) a[i] = ctx->plot_num[i] + ctx->plot_den[i];
    status = clib_course_stability(ctx->plot_num,n-1,ctx->plot_den,degree,&ctx->routh);
    if (status == CLIB_STATUS_INVALID) {
        L("结论：闭环模型无法判定");
        L("检查特征式的最高次项");
        return;
    }
    if (status == CLIB_STATUS_OK) {
        step_status = clib_steady_typical(ctx->plot_num,n-1,ctx->plot_den,degree,0,1.0,&ctx->steady);
        step_error = ctx->steady.ess;
        ramp_status = clib_steady_typical(ctx->plot_num,n-1,ctx->plot_den,degree,1,1.0,&ctx->steady);
        ramp_error = ctx->steady.ess;
        L("结论：闭环渐近稳定");
        unit_error(ctx, 0, step_status, step_error);
        unit_error(ctx, 1, ramp_status, ramp_error);
    } else {
        L("结论：未达到渐近稳定");
        L("不套用稳态误差公式");
    }

    L("1 闭环模型与稳定性");
    L("单位负反馈，G(s)=N/D");
    polynomial(ctx, "N(s)=", ctx->plot_num, n-1);
    polynomial(ctx, "D(s)=", ctx->plot_den, degree);
    polynomial(ctx, "特征式 P(s)=D+N=", a, degree);
    if (degree == 0) L("常数系统，无动态极点");
    else {
        routh_work(ctx);
        if (a[0] == 0.0) L("常数项为0，存在原点根");
        else if (status != CLIB_STATUS_OK && ctx->routh.sign_changes == 0)
            L("首列未变号仍须检查零项");
    }
    if (status != CLIB_STATUS_OK) {
        L("=查看开环频率轨迹");
        return;
    }

    L("2 稳态误差（单位输入）");
    L("E(s)/R(s)=D(s)/P(s)");
    L("终值定理：ess=lim[sE(s)]");
    L("取s趋于0");
    L("阶跃 R(s)=1/s");
    if (step_status == CLIB_STATUS_OK && isfinite(step_error) && fabs(a[0]) > 1e-12) {
        snprintf(line, sizeof(line), "D(0)/P(0)=%.4g/%.4g", ctx->plot_den[0], a[0]);
        L(line);
    }
    unit_error(ctx, 0, step_status, step_error);
    L("斜坡 R(s)=1/s^2");
    L("取D(s)/[sP(s)]的极限");
    if (ramp_status == CLIB_STATUS_INFINITE && a[0] != 0.0)
        L("D(0)非零，分母含因子s");
    else if (ramp_status == CLIB_STATUS_OK && ctx->plot_den[0] == 0.0 && fabs(a[0]) > 1e-12) {
        snprintf(line, sizeof(line), "D'(0)/P(0)=%.4g/%.4g", ctx->plot_den[1], a[0]);
        L(line);
    }
    unit_error(ctx, 1, ramp_status, ramp_error);

    L("3 单位阶跃的时域指标");
    if (n == 1 && ctx->plot_num[0] == 0.0) L("分子为0，响应恒为0");
    else if (degree < 2) L("非二阶，不列二阶指标");
    else if (degree > 2) L("高阶系统，不套二阶公式");
    else if (n > 1) L("含零点，不套标准二阶公式");
    else if (clib_time_full(a[1]/a[2],a[1]/a[2],a[0]/a[2],&metrics)==CLIB_STATUS_OK) {
        L("P(s)除以首项系数");
        L("与s²+2ζωns+ωn²比较");
        L("ωn=√(a0/a2)");
        L("ζ=a1/(2a2ωn)");
        conclusion_value(ctx,"ωn(rad/s)=",metrics.wn);
        conclusion_value(ctx,"ζ=",metrics.zeta);
        if (metrics.zeta == 0.0) {
            L("无阻尼等幅振荡，无有限调节时间");
        } else if (metrics.underdamped) {
            L("$M_p=e^{-k}$，$k=πζ/\\sqrt{1-ζ^2}$");
            conclusion_value(ctx,"相对超调量=",metrics.mp_percent/100.0);
            conclusion_value(ctx,"百分比超调(%)=",metrics.mp_percent);
            L("$t_s≈4/(ζω_n)$，2%准则");
            conclusion_value(ctx,"调节时间ts(s)≈",metrics.ts);
        } else L("ζ≥1，响应无超调");
    } else L("参数超出时域计算范围");
    L("=查看开环频率轨迹");
}

void cn_course_document(cn_context_t *ctx)
{
    int q=ctx->type_index+1;
    if(q>=21) {
        cn_course_guide_document(ctx);
        if(q==25)cn_prepare_bode_example(ctx);
        return;
    }
    if(q<=18) {
        if(ctx->course_tool_origin>=0)cn_course_calculate_document(ctx);
        else {
            cn_course_guide_document(ctx);
            if(q==12)cn_prepare_bode_example(ctx);
        }
        return;
    }
    if(q==20){general(ctx);return;}
    if(q==19) {
        bool course_frequency=ctx->course_tool_origin==9||ctx->course_tool_origin==10||ctx->course_tool_origin==11;
        double lo=0.0,hi=0.0,omega=0.0;
        int n,d;
        memset(ctx->plot_num,0,sizeof(ctx->plot_num));memset(ctx->plot_den,0,sizeof(ctx->plot_den));
        n=list(ctx->fields[0].text,ctx->plot_num);d=list(ctx->fields[1].text,ctx->plot_den);
        if(n<1||d<1){
            L("输入有误");L(n<1?"分子系数格式无效":"分母系数格式无效");
            L("请检查列表，以/分隔");L("AC返回修改");
            ctx->field_cursor=n<1?0:1;return;
        }
        bool denominator_zero=true;
        for(int i=0;i<d;++i)if(ctx->plot_den[i]!=0.0)denominator_zero=false;
        while(n>1&&ctx->plot_num[n-1]==0)--n;
        while(d>1&&ctx->plot_den[d-1]==0)--d;
        ctx->plot_nd=n-1;ctx->plot_dd=d-1;
        if(course_frequency){
            int question=ctx->course_tool_origin+1,status;
            omega=strtod(ctx->fields[2].text,NULL);
            status=cn_course_frequency_document(ctx,question,omega);
            if(status!=CLIB_STATUS_OK){ctx->field_cursor=denominator_zero?1:2;return;}
            lo=fmax(1e-9,omega/100.0);hi=fmin(1e9,omega*100.0);
        }else{
            lo=strtod(ctx->fields[2].text,NULL);hi=strtod(ctx->fields[3].text,NULL);
            if(!isfinite(lo)||!isfinite(hi)||lo<1e-9||hi<=lo||hi>1e9){L("频率范围须在1e-9到1e9内");return;}
            transfer(ctx);frequency(ctx,sqrt(lo*hi),false);
        }
        if(!isfinite(lo)||!isfinite(hi)||hi<=lo)return;
        ctx->plot_lo=lo;ctx->plot_hi=hi;
        ctx->plot_span=ctx->plot_home_span=3;ctx->plot_center=ctx->plot_home_center=-.5;
        if(ctx->course_tool_origin==9||ctx->course_tool_origin==10) {
            double limits[2];
            clib_course_axis_limits(ctx->plot_num,ctx->plot_nd,ctx->plot_den,ctx->plot_dd,limits);
            double span=ctx->course_tool_origin==10?1.5:3;
            if(isfinite(limits[0]))span=fmin(1e9,fmax(span,1.5*fabs(limits[0])));
            ctx->plot_span=ctx->plot_home_span=span;
        }
        ctx->plot_home_lo=lo;ctx->plot_home_hi=hi;
        ctx->plot_readout=(ctx->course_tool_origin==9||ctx->course_tool_origin==10)?2:0;
        ctx->plot_kind=3;
        if(ctx->plot_readout!=2)cn_bode_autofit(ctx);
        if(course_frequency){
            ctx->plot_omega=ctx->plot_omega_doc=omega;
            ctx->plot_ready=true;ctx->plot_pan=true;
            cn_course_line(ctx,"=看频率轨迹");
        }
    }
}

#define PLOT_MID 32
#define PLOT_X_LEFT 4
#define PLOT_X_RIGHT 188
#define BODE_LEFT 28
#define BODE_TOP 13
#define BODE_BOTTOM 51

static void pixel(d991_native_canvas_t *c,int x,int y)
{
    calculator_ui_surface_t s;
    if(!c)return;
    s=calculator_ui_surface_buffer(c->pixels,c->width,c->height,c->stride);
    calculator_ui_surface_pixel(&s,x,y,true);
}

static void segment(d991_native_canvas_t *c,int x,int y,int u,int v)
{
    calculator_ui_surface_t s;
    if(!c||abs(u-x)>400||abs(v-y)>400)return;
    s=calculator_ui_surface_buffer(c->pixels,c->width,c->height,c->stride);
    calculator_ui_surface_line(&s,x,y,u,v,true);
}

static uint32_t plot_codepoint(const char **cursor)
{
    const unsigned char *s=(const unsigned char *)*cursor;
    uint32_t cp;
    unsigned extra,i;
    if(s[0]<0x80u){*cursor=(const char *)s+1;return s[0];}
    if((s[0]&0xe0u)==0xc0u){cp=s[0]&0x1fu;extra=1u;}
    else if((s[0]&0xf0u)==0xe0u){cp=s[0]&0x0fu;extra=2u;}
    else {*cursor=(const char *)s+1;return (uint32_t)'?';}
    for(i=1u;i<=extra;++i){
        if((s[i]&0xc0u)!=0x80u){*cursor=(const char *)s+1;return (uint32_t)'?';}
        cp=(cp<<6)|(s[i]&0x3fu);
    }
    *cursor=(const char *)s+1u+extra;
    return cp;
}

static void plot_text(d991_native_canvas_t *canvas,calculator_ui_rect_t box,const char *s)
{
    const calculator_ui_font_provider_t *font=calculator_ui_builtin_zh9_font();
    calculator_ui_ink_bounds_t b;
    d991_ink_layout_input_t input={0};d991_ink_layout_t out={0};
    const char *cursor=s;int pen;
    if(!calculator_ui_text_ink_bounds(s,font,CN_DOC_FONT,false,&b)||!b.has_ink)return;
    input.width=box.width;input.height=box.height;input.left=b.left;input.right=b.right;
    input.top=b.top;input.bottom=b.bottom;input.vertical=1;
    d991_ui_align_ink(&input,&out);if(!out.fits)return;
    pen=box.x+out.x;
#ifdef D991_QEMU_BOARD
    d991_qemu_trace_text((int16_t)pen,(int16_t)(box.y+out.baseline-1),s,strlen(s),true);
#endif
    while(*cursor) {
        calculator_ui_glyph_t g;unsigned row,column;
        uint32_t cp=plot_codepoint(&cursor);
        if(!calculator_ui_text_read_glyph(cp,font,CN_DOC_FONT,&g))return;
        for(row=0;row<g.height;++row)for(column=0;column<g.width;++column)
            if(g.rows[row]&(0x8000u>>column))pixel(canvas,pen+g.x_offset+(int)column,
                box.y+out.baseline+1-(int)g.height+g.y_offset+(int)row);
        pen+=g.advance;
    }
}

static void plot_info_line(d991_native_canvas_t *canvas,int row,const char *s)
{
    plot_text(canvas,calculator_ui_rect(2,(int16_t)(2+10*row),188,10),s);
}

static int plot_detail(const cn_context_t *ctx)
{
    double zoom=ctx->plot_home_span/ctx->plot_span;
    return zoom>=4.0?2:zoom>=1.5?1:0;
}

int cn_plot_sample_count(const cn_context_t *ctx)
{
    int detail=plot_detail(ctx);
    return detail==2?1025:detail==1?513:257;
}

/* Tick steps follow 1, 2, 5 decades and use the same spacing on both axes. */
static double plot_tick_step(double target)
{
    double decade=pow(10.0,floor(log10(target)));
    double ratio=target/decade;
    return (ratio<=1?1:ratio<=2?2:ratio<=5?5:10)*decade;
}

static double plot_tick_down(double step)
{
    double decade=pow(10.0,floor(log10(step)+1e-9));
    double ratio=step/decade;
    if(ratio>4.5)return 2.0*decade;
    if(ratio>1.5)return decade;
    return 0.5*decade;
}

static int plot_tick_count(double step,double center,double half)
{
    return (int)floor((center+half)/step+1e-9)-
        (int)ceil((center-half)/step-1e-9)+1;
}

/* Phase axes read in degrees: 90/180/360 rather than 1-2-5 decades. */
static double phase_tick_step(double center,double half)
{
    static const double steps[]={90,180,360,720,1440,2880};
    for(unsigned i=0;i<sizeof(steps)/sizeof(steps[0]);++i) {
        int count=plot_tick_count(steps[i],center,half);
        if(count>=2&&count<=3)return steps[i];
    }
    return 1440;
}

static bool cartesian_point(const cn_context_t *ctx,const d991_native_canvas_t *canvas,
    clib_cplx_t z,int *x,int *y)
{
    double units=ctx->plot_span/48.0;
    double px=96.5+(z.re-ctx->plot_center)/units;
    double py=PLOT_MID+0.5-(z.im-ctx->plot_y_center)/units;
    if(!(px>=0&&px<canvas->width&&py>=0&&py<canvas->height))return false;
    *x=(int)px;
    *y=(int)py;
    return true;
}

static void cartesian_axes(const cn_context_t *ctx,d991_native_canvas_t *canvas)
{
    double units=ctx->plot_span/48.0;
    double step=plot_tick_step(units*28);
    double ox=96.5-ctx->plot_center/units;
    double oy=PLOT_MID+0.5+ctx->plot_y_center/units;
    int spacing=ctx->plot_kind==2?4:1;
    if(oy>=0&&oy<canvas->height) {
        int y=(int)oy;
        double first=ceil((ctx->plot_center-96.5*units)/step)*step;
        for(int x=0;x<canvas->width;x+=spacing)pixel(canvas,x,y);
        for(double px=96.5+(first-ctx->plot_center)/units;px<canvas->width;px+=step/units)
            segment(canvas,(int)px,y-1,(int)px,y+1);
    }
    if(ox>=0&&ox<canvas->width) {
        int x=(int)ox;
        double first=floor((ctx->plot_y_center+(PLOT_MID+0.5)*units)/step)*step;
        for(int y=0;y<canvas->height;y+=spacing)pixel(canvas,x,y);
        for(double py=PLOT_MID+0.5-(first-ctx->plot_y_center)/units;py<canvas->height;py+=step/units)
            segment(canvas,x-1,(int)py,x+1,(int)py);
    }
}

static void plot_cross(d991_native_canvas_t *canvas,int x,int y,bool diagonal)
{
    int dy=diagonal?2:0;
    segment(canvas,x-2,y-dy,x+2,y+dy);
    segment(canvas,x-dy,y+2,x+dy,y-2);
}

typedef struct {
    calculator_ui_rect_t boxes[6];
    unsigned count;
} cn_plot_labels_t;

static void plot_landmark(d991_native_canvas_t *canvas,cn_plot_labels_t *labels,
    int x,int y,const char *name,double horizontal,double vertical,bool diagonal)
{
    calculator_ui_rect_t best={0};
    char text[CN_DOC_LINE];
    calculator_ui_ink_bounds_t ink;
    int best_score=INT_MAX;
    bool needs_leader=false;
    plot_cross(canvas,x,y,diagonal);
    snprintf(text,sizeof(text),"%s(%.3g,%.3g)",name,horizontal,vertical);
    if(!calculator_ui_text_ink_bounds(text,calculator_ui_builtin_zh9_font(),
        CN_DOC_FONT,false,&ink)||!ink.has_ink)return;
    int width=ink.right-ink.left+1;
    static const int directions[][2]={
        {1,-13},{-1,-13},{1,4},{-1,4},{1,-5},{-1,-5},{0,-13},{0,4},
        {0,-24},{0,15},{1,-24},{-1,-24},{1,15},{-1,15},
    };
    for(unsigned i=0;i<sizeof(directions)/sizeof(directions[0]);++i) {
        int left=x+(directions[i][0]==1?4:directions[i][0]==-1?-width-4:-width/2);
        int top=y+directions[i][1];
        bool far=top<y-13||top>y+4;
        int score=far?3:0;
        if(left<1||left+width>=canvas->width||top<1||top+10>=canvas->height)continue;
        for(unsigned j=0;j<labels->count;++j) {
            calculator_ui_rect_t prior=labels->boxes[j];
            if(left<prior.x+prior.width+1&&left+width+1>prior.x&&
               top<prior.y+prior.height&&top+10>prior.y)score+=1000;
        }
        for(int py=top;py<top+10;++py)
            for(int px=left;px<left+width;++px)
                score+=(canvas->pixels[(py/8)*canvas->stride+px]>>(py%8))&1u;
        if(score<best_score) {
            best=calculator_ui_rect((int16_t)left,(int16_t)top,(int16_t)width,10);
            best_score=score;
            needs_leader=far;
        }
        if(score==0)break;
    }
    if(best_score>=1000)return;
    if(needs_leader) {
        int end_x=x<best.x?best.x:x>=best.x+best.width?best.x+best.width-1:x;
        int end_y=best.y>y?best.y-2:best.y+best.height+1;
        segment(canvas,x,y,end_x,end_y);
    }
    plot_text(canvas,best,text);
    if(labels->count<sizeof(labels->boxes)/sizeof(labels->boxes[0]))labels->boxes[labels->count++]=best;
}

static void plot_root_endpoints(const cn_context_t *ctx,d991_native_canvas_t *canvas)
{
    int x,y,k;
    for(k=0;k<ctx->plot_dd;++k)
        if(cartesian_point(ctx,canvas,ctx->plot_poles[k],&x,&y))plot_cross(canvas,x,y,true);
    for(k=0;k<ctx->plot_nd;++k)
        if(cartesian_point(ctx,canvas,ctx->plot_zeros[k],&x,&y)) {
            segment(canvas,x-1,y-2,x+1,y-2);
            segment(canvas,x-1,y+2,x+1,y+2);
            segment(canvas,x-2,y-1,x-2,y+1);
            segment(canvas,x+2,y-1,x+2,y+1);
        }
}

void cn_course_plot(cn_context_t *ctx,d991_native_canvas_t *canvas)
{
    if(canvas==NULL||canvas->pixels==NULL)return;
    int branch,i,stop,x,y;
    int samples=cn_plot_sample_count(ctx);
    double factor=exp((log(ctx->plot_hi)-log(ctx->plot_lo))/(samples-1));
    if(ctx->plot_index==0) {
        ctx->plot_valid[0]=false;ctx->plot_valid[1]=false;
        ctx->sweep.previous_omega=0;
        ctx->sweep.crossing_count=0;
        cartesian_axes(ctx,canvas);
        if(cartesian_point(ctx,canvas,(clib_cplx_t){-1,0},&x,&y))plot_cross(canvas,x,y,true);
    }
    stop=ctx->plot_index+32;if(stop>samples)stop=samples;
    /* Only 32 positive-frequency samples per native time slice. The negative
       branch shares the same sample, reducing soft-double work on Cortex-M4. */
    {double w=ctx->plot_lo*pow(factor,ctx->plot_index);
    for(i=ctx->plot_index;i<stop;++i,w*=factor){clib_cplx_t sample;
        if(clib_course_sample(ctx->plot_num,ctx->plot_nd,ctx->plot_den,ctx->plot_dd,w,&sample)!=CLIB_STATUS_OK){
            ctx->plot_valid[0]=false;ctx->plot_valid[1]=false;ctx->sweep.previous_omega=0;continue;
        }
        double previous=ctx->sweep.previous_imag;
        if(ctx->sweep.previous_omega>0&&ctx->sweep.crossing_count<3&&
           ((previous<0&&sample.im>=0)||(previous>0&&sample.im<=0))) {
            double crossing[2];
            if(clib_course_axis_intersection(ctx->plot_num,ctx->plot_nd,ctx->plot_den,ctx->plot_dd,
               ctx->sweep.previous_omega,w,previous,sample.im,crossing)==CLIB_STATUS_OK&&
               cartesian_point(ctx,canvas,(clib_cplx_t){crossing[0],0},&x,&y))
                ctx->sweep.real_crossings[ctx->sweep.crossing_count++]=crossing[0];
        }
        ctx->sweep.previous_omega=w;
        ctx->sweep.previous_imag=sample.im;
        for(branch=0;branch<2;++branch){clib_cplx_t z=sample;
            if(branch)z.im=-z.im;
            if(!cartesian_point(ctx,canvas,z,&x,&y)){ctx->plot_valid[branch]=false;continue;}
            if(ctx->plot_valid[branch] && (!branch || i%4<2))segment(canvas,ctx->plot_oldx[branch],ctx->plot_oldy[branch],x,y);
            if(ctx->plot_valid[branch] && !branch && i%48==0 && (x!=ctx->plot_oldx[branch]||y!=ctx->plot_oldy[branch])){
                int dx=x-ctx->plot_oldx[branch],dy=y-ctx->plot_oldy[branch],scale=abs(dx)+abs(dy);
                if(scale>0){int ax=dx*4/scale,ay=dy*4/scale;
                    segment(canvas,x,y,x-ax-ay,y-ay+ax);segment(canvas,x,y,x-ax+ay,y-ay-ax);}}
            ctx->plot_oldx[branch]=x;ctx->plot_oldy[branch]=y;ctx->plot_valid[branch]=true;
        }
    }
    }
    ctx->plot_index=stop;
    if(stop==samples) {
        cn_plot_labels_t labels={0};
        double limits[2];
        clib_course_axis_limits(ctx->plot_num,ctx->plot_nd,ctx->plot_den,ctx->plot_dd,limits);
        for(unsigned k=0;k<ctx->sweep.crossing_count;++k) {
            double re=ctx->sweep.real_crossings[k];
            if(cartesian_point(ctx,canvas,(clib_cplx_t){re,0},&x,&y))
                plot_landmark(canvas,&labels,x,y,"R",re,0,false);
        }
        if(cartesian_point(ctx,canvas,(clib_cplx_t){limits[0],0},&x,&y))
            plot_landmark(canvas,&labels,x,y,limits[0]==limits[1]?"0/∞":"0",limits[0],0,false);
        if(limits[1]!=limits[0]&&cartesian_point(ctx,canvas,(clib_cplx_t){limits[1],0},&x,&y))
            plot_landmark(canvas,&labels,x,y,"∞",limits[1],0,false);
        if(cartesian_point(ctx,canvas,(clib_cplx_t){-1,0},&x,&y))
            plot_landmark(canvas,&labels,x,y,"",-1,0,true);
    }
    if(stop==samples&&!ctx->plot_pan){clib_cplx_t z;
        if(clib_course_sample(ctx->plot_num,ctx->plot_nd,ctx->plot_den,ctx->plot_dd,ctx->plot_omega,&z)==CLIB_STATUS_OK &&
           cartesian_point(ctx,canvas,z,&x,&y))plot_cross(canvas,x,y,false);
    }
}

void cn_prepare_step(cn_context_t *ctx,double zeta,double wn)
{
    ctx->course_values[0]=zeta;ctx->course_values[1]=wn;
    ctx->plot_kind=1;ctx->plot_ready=isfinite(zeta)&&isfinite(wn)&&zeta>=0&&wn>0;
    ctx->step_y_center=0.95;
    ctx->plot_lo=0;
    ctx->plot_hi=zeta>1?12*(zeta+sqrt(zeta*zeta-1))/wn:zeta>0?8/(zeta*wn):12/wn;
    ctx->plot_center=ctx->plot_home_center=0;ctx->plot_span=ctx->plot_home_span=1;
    ctx->plot_omega=ctx->plot_omega_doc=ctx->plot_hi/2;ctx->plot_readout=0;
    ctx->plot_pan=false;ctx->plot_y_center=0;
}

/* The two PPT examples use a low-frequency integrator and three breaks.
   Values are plotted from the asymptotes, including at the corners. */
static const struct { double omega[3], delta[3], gain; } bode_examples[] = {
    {{0.1,1,20},{20,-20,-20},1},
    {{1.4142135623730951,2,3},{-40,-20,20},7.5},
};

double cn_bode_example_level(const cn_context_t *ctx,double omega)
{
    unsigned example=ctx->type_index==11?0:1;
    double db=20*log10(bode_examples[example].gain/omega);
    for(unsigned i=0;i<3;++i) {
        double ratio=omega/bode_examples[example].omega[i];
        if(ratio>1)db+=bode_examples[example].delta[i]*log10(ratio);
    }
    return db;
}

void cn_prepare_bode_example(cn_context_t *ctx)
{
    bool identification=ctx->type_index==11;
    ctx->plot_kind=4;
    ctx->plot_ready=true;
    ctx->plot_lo=ctx->plot_home_lo=identification?0.025:0.25;
    ctx->plot_hi=ctx->plot_home_hi=identification?40:8;
    ctx->plot_span=ctx->plot_home_span=identification?1.3:1.7;
    ctx->plot_omega=ctx->plot_omega_doc=1;
    cn_bode_autofit(ctx);
}

/* Fit the vertical view to the traced curve so the axis carries values the
   curve actually visits instead of a fixed +-96 dB window. */
void cn_bode_autofit(cn_context_t *ctx)
{
    enum { SAMPLES=81 };
    double mag_min=INFINITY,mag_max=-INFINITY;
    double phase_min=INFINITY,phase_max=-INFINITY,previous=NAN;
    double span,phase_half;
    bool have_phase=false;

    if(ctx->plot_kind!=3&&ctx->plot_kind!=4)return;
    if(!(ctx->plot_hi>ctx->plot_lo)||!(ctx->plot_lo>0))return;
    for(int i=0;i<SAMPLES;++i) {
        double fraction=(double)i/(SAMPLES-1);
        double omega=ctx->plot_lo*pow(ctx->plot_hi/ctx->plot_lo,fraction);
        double db;
        if(ctx->plot_kind==4) {
            db=cn_bode_example_level(ctx,omega);
        } else {
            clib_cplx_t response;
            double amplitude,phase;
            if(clib_course_frequency(ctx->plot_num,ctx->plot_nd,ctx->plot_den,
                ctx->plot_dd,omega,&response,&amplitude,&phase)!=CLIB_STATUS_OK||
               amplitude<=0)continue;
            db=20*log10(amplitude);
            while(isfinite(previous)&&phase-previous>180)phase-=360;
            while(isfinite(previous)&&phase-previous<-180)phase+=360;
            previous=phase;
            phase_min=fmin(phase_min,phase);phase_max=fmax(phase_max,phase);
            have_phase=true;
        }
        mag_min=fmin(mag_min,db);
        mag_max=fmax(mag_max,db);
    }
    if(!isfinite(mag_min)||!isfinite(mag_max))return;
    ctx->bode_mag_center=ctx->bode_mag_home=(mag_min+mag_max)/2;
    span=(fmax(mag_max-mag_min,2)*0.56+2)/32;
    if(have_phase) {
        ctx->bode_phase_center=ctx->bode_phase_home=(phase_min+phase_max)/2;
        phase_half=(fmax(phase_max-phase_min,10)*0.56+4)/128;
        span=fmax(span,phase_half);
    } else {
        ctx->bode_phase_center=ctx->bode_phase_home=-180;
    }
    if(span<0.05)span=0.05;
    ctx->plot_span=ctx->plot_home_span=span;
}

static double sweep_x(double fraction)
{
    return PLOT_X_LEFT+(PLOT_X_RIGHT-PLOT_X_LEFT)*fraction;
}

static double bode_x(double fraction)
{
    return BODE_LEFT+(PLOT_X_RIGHT-BODE_LEFT)*fraction;
}

static double bode_scale(const cn_context_t *ctx)
{
    return ctx->plot_span*(ctx->plot_readout==1?4:1);
}

static double bode_center(const cn_context_t *ctx)
{
    return ctx->plot_readout==1?ctx->bode_phase_center:ctx->bode_mag_center;
}

static double sweep_y(const cn_context_t *ctx,double value)
{
    if(ctx->plot_kind==1)
        return PLOT_MID-30*(value-ctx->step_y_center)/ctx->plot_span;
    return (BODE_TOP+BODE_BOTTOM)/2.0 -
        (value-bode_center(ctx))/bode_scale(ctx)*(BODE_BOTTOM-BODE_TOP)/(2*PLOT_MID);
}

static double frequency_x(const cn_context_t *ctx,double omega)
{
    return bode_x((log(omega)-log(ctx->plot_lo))/(log(ctx->plot_hi)-log(ctx->plot_lo)));
}

static void bode_axes(const cn_context_t *ctx,d991_native_canvas_t *canvas)
{
    double center=bode_center(ctx), half=PLOT_MID*bode_scale(ctx);
    double step=plot_tick_step(half*0.8);
    double log_mid=(log(ctx->plot_lo)+log(ctx->plot_hi))/2;
    const double ticks[]={ctx->plot_lo,exp(log_mid),ctx->plot_hi};
    char label[CN_DOC_LINE];
    calculator_ui_ink_bounds_t ink;

    /* The default span of a solved response is wide; a single nice step can
       leave one label. Walk down until at least two ticks are on the axis. */
    if(ctx->plot_readout==1)
        step=phase_tick_step(center,half);
    else
        for(int guard=0;guard<6&&plot_tick_count(step,center,half)<2;++guard)
            step=plot_tick_down(step);

    segment(canvas,BODE_LEFT,BODE_TOP,BODE_LEFT,BODE_BOTTOM);
    segment(canvas,BODE_LEFT,BODE_BOTTOM,PLOT_X_RIGHT,BODE_BOTTOM);
    for(unsigned i=0;i<3u;++i) {
        int x=(int)bode_x(i/2.0);
        snprintf(label,sizeof(label),"%.3g",ticks[i]);
        if(calculator_ui_text_ink_bounds(label,calculator_ui_builtin_zh9_font(),
            CN_DOC_FONT,false,&ink)&&ink.has_ink) {
            int width=ink.right-ink.left+1;
            int left=x-width/2;
            if(left+width>canvas->width)left=canvas->width-width;
            segment(canvas,x,BODE_BOTTOM,x,BODE_BOTTOM+2);
            plot_text(canvas,calculator_ui_rect((int16_t)left,54,(int16_t)width,10),label);
        }
    }
    double values[32];
    int pys[32],count=0,stride=1;
    for(double value=ceil((center-half)/step-1e-9)*step;
        value<=center+half+1e-9&&count<32;value+=step) {
        double y=sweep_y(ctx,value);
        if(!(y>=BODE_TOP&&y<=BODE_BOTTOM))continue;
        values[count]=value;
        pys[count]=(int)floor(y+0.5);
        ++count;
    }
    if(count>1) {
        double pitch=fabs((double)(pys[count-1]-pys[0]))/(count-1);
        if(pitch>1e-9&&pitch<9.5)stride=(int)ceil(10.0/pitch);
        if(stride<1)stride=1;
        if(stride>count)stride=count;
    }
    for(int i=count-1;i>=0;i-=stride) {
        int width,left,top;
        snprintf(label,sizeof(label),"%.3g",values[i]==0?0:values[i]);
        if(!calculator_ui_text_ink_bounds(label,calculator_ui_builtin_zh9_font(),
            CN_DOC_FONT,false,&ink)||!ink.has_ink)continue;
        width=ink.right-ink.left+1;
        left=(BODE_LEFT-4-width)/2;
        top=pys[i]-5;
        if(left+width>BODE_LEFT-2)left=BODE_LEFT-2-width;
        if(left<0)left=0;
        if(top<BODE_TOP-2)top=BODE_TOP-2;
        if(top>BODE_BOTTOM-9)top=BODE_BOTTOM-9;
        segment(canvas,BODE_LEFT-3,pys[i],BODE_LEFT,pys[i]);
        plot_text(canvas,calculator_ui_rect((int16_t)left,(int16_t)top,
            (int16_t)width,10),label);
    }
    plot_text(canvas,calculator_ui_rect(1,0,96,10),
        ctx->plot_readout==1?"Bode (deg)":ctx->plot_kind==4?"Bode渐近 (dB)":"Bode (dB)");
    if(ctx->plot_pan)plot_text(canvas,calculator_ui_rect(131,0,60,10),"ω(rad/s)");
}

static void sweep_landmarks(const cn_context_t *ctx,d991_native_canvas_t *canvas)
{
    cn_plot_labels_t labels={0};
    if(ctx->plot_kind==1) {
        const double zeta=ctx->course_values[0],wn=ctx->course_values[1];
        double times[4]={0,INFINITY,INFINITY,INFINITY};
        const char *const names[]={"","P","5%≈","2%≈"};
        clib_time_metrics_t metrics;
        if(clib_time_from_zeta_wn(zeta,wn,&metrics)==CLIB_STATUS_OK) {
            times[1]=metrics.tp;
            times[2]=0.75*metrics.ts;
            times[3]=metrics.ts;
        }
        for(unsigned i=0;i<sizeof(times)/sizeof(times[0]);++i) {
            double value;
            if(times[i]<ctx->plot_lo||times[i]>ctx->plot_hi||
               clib_step_response_value(&ctx->sweep.step_response,times[i],&value)!=CLIB_STATUS_OK)continue;
            double x=sweep_x((times[i]-ctx->plot_lo)/(ctx->plot_hi-ctx->plot_lo));
            double y=sweep_y(ctx,value);
            if(y>=0&&y<canvas->height)plot_landmark(canvas,&labels,(int)x,(int)y,names[i],times[i],value,false);
        }
    } else if(ctx->plot_kind==4) {
        unsigned example=ctx->type_index==11?0:1;
        for(unsigned i=0;i<3;++i) {
            double omega=bode_examples[example].omega[i];
            double db=cn_bode_example_level(ctx,omega);
            double x=frequency_x(ctx,omega),y=sweep_y(ctx,db);
            if(x>=BODE_LEFT+2&&x<=PLOT_X_RIGHT-2&&y>=BODE_TOP+2&&y<=BODE_BOTTOM-2)
                plot_cross(canvas,(int)x,(int)y,true);
        }
    }
}

static void prepare_plot_observation(cn_context_t *ctx)
{
    cn_plot_observation_t *obs=&ctx->sweep.observation;
    *obs=(cn_plot_observation_t){0};
    if(ctx->plot_pan)return;
    if(ctx->plot_kind==1) {
        obs->marker_available=clib_step_response_value(&ctx->sweep.step_response,
            ctx->plot_omega,&obs->value)==CLIB_STATUS_OK;
        obs->x=sweep_x((ctx->plot_omega-ctx->plot_lo)/(ctx->plot_hi-ctx->plot_lo));
    } else {
        obs->x=frequency_x(ctx,ctx->plot_omega);
        if(ctx->plot_kind==4) {
            obs->value=cn_bode_example_level(ctx,ctx->plot_omega);
            obs->marker_available=true;
            return;
        }
        clib_cplx_t response;
        double amplitude,phase;
        if(clib_course_frequency(ctx->plot_num,ctx->plot_nd,ctx->plot_den,
           ctx->plot_dd,ctx->plot_omega,&response,&amplitude,&phase)!=CLIB_STATUS_OK||amplitude<=0)return;
        obs->marker_available=true;
        obs->value=ctx->plot_readout==1?phase:20*log10(amplitude);
    }
}

void cn_plot_info(const cn_context_t *ctx,d991_native_canvas_t *canvas)
{
    bool root=ctx->plot_kind==2,step=ctx->plot_kind==1;
    bool asymptote=ctx->plot_kind==4;
    bool bode=asymptote||(ctx->plot_kind==3&&ctx->plot_readout!=2);
    bool phase=bode&&ctx->plot_readout==1;
    const char *name=root?"根轨迹":step?"阶跃响应":asymptote?"Bode 渐近折线":
        bode?(phase?"Bode 相位":"Bode 幅值"):"Nyquist";
    const char *parameter=root?"K":step?"t(s)":"ω(rad/s)";
    char line[CN_DOC_LINE];
    snprintf(line,sizeof(line),"%s  %s  N=%d",name,ctx->plot_pan?"平移":"读点",cn_plot_sample_count(ctx));
    plot_info_line(canvas,0,line);
    if(ctx->plot_pan)
        snprintf(line,sizeof(line),"%s %.3g..%.3g",parameter,ctx->plot_lo,ctx->plot_hi);
    else
        snprintf(line,sizeof(line),"%s=%.5g",parameter,ctx->plot_omega);
    plot_info_line(canvas,1,line);
    if(root||(ctx->plot_pan&&!step&&!bode)) {
        snprintf(line,sizeof(line),"Re=%.3g Im=%.3g",ctx->plot_center,ctx->plot_y_center);
        plot_info_line(canvas,2,line);
        snprintf(line,sizeof(line),"%.4g /px",ctx->plot_span/48.0);
        plot_info_line(canvas,3,line);
    } else if(step||bode) {
        if(ctx->plot_pan) {
            double center=step?ctx->step_y_center:phase?ctx->bode_phase_center:ctx->bode_mag_center;
            double scale=ctx->plot_span*(step?1.0/30.0:phase?4:1);
            snprintf(line,sizeof(line),"y=%.4g  %.3g/px",center,scale);
            plot_info_line(canvas,2,line);
        } else if(ctx->plot_index>0&&ctx->sweep.observation.marker_available) {
            if(phase&&ctx->plot_index<cn_plot_sample_count(ctx)) {
                plot_info_line(canvas,2,"相位绘制中");
            } else {
                snprintf(line,sizeof(line),"%s=%.5g",step?"y":phase?"deg":"dB",ctx->sweep.observation.value);
                plot_info_line(canvas,2,line);
            }
        }
    } else {
        clib_cplx_t z;
        double amp,angle;
        if(clib_course_frequency(ctx->plot_num,ctx->plot_nd,ctx->plot_den,
            ctx->plot_dd,ctx->plot_omega,&z,&amp,&angle)==CLIB_STATUS_OK) {
            snprintf(line,sizeof(line),"Re=%.4g Im=%.4g",z.re,z.im);
            plot_info_line(canvas,2,line);
            snprintf(line,sizeof(line),"A=%.4g deg=%.4g",amp,angle);
            plot_info_line(canvas,3,line);
        }
    }
    plot_info_line(canvas,4,root?"X极点 O零点 +读点":
        step?"P首峰 5%/2%调节估计":asymptote?"转折点 (ω,dB)":
        bode?"0切图 幅值/相位/Nyq":"R实轴交点 0/∞极限");
    plot_info_line(canvas,5,"=切模式 任意键回图");
}

/* A root-locus point is drawn only after its characteristic-equation
 * residual passes the Rust solver. */
void cn_analysis_plot(cn_context_t *ctx,d991_native_canvas_t *canvas)
{
    int i,stop;
    uint32_t phase_start;
    double parameters[32];
    int samples=cn_plot_sample_count(ctx);
    bool root=ctx->plot_kind==2,step=ctx->plot_kind==1;
    bool phase_plot=ctx->plot_kind==3&&ctx->plot_readout==1;
    if(canvas==NULL||canvas->pixels==NULL)return;
    if(ctx->plot_kind==3&&ctx->plot_readout==2){cn_course_plot(ctx,canvas);return;}
    if(!isfinite(ctx->plot_hi)||ctx->plot_hi<=ctx->plot_lo){ctx->plot_index=samples;return;}
    phase_start=cn_profile_begin(ctx);
    if(ctx->plot_index==0) {
        ctx->plot_valid[0]=false;
        if(root) {
            ctx->plot_root_workspace.degree=0;
            cartesian_axes(ctx,canvas);
            plot_root_endpoints(ctx,canvas);
        } else {
            if(!step)bode_axes(ctx,canvas);
            else {
                int bottom=canvas->height-1;
                double reference=sweep_y(ctx,1);
                segment(canvas,0,bottom,canvas->width-1,bottom);
                segment(canvas,PLOT_X_LEFT,0,PLOT_X_LEFT,bottom);
                if(reference>1&&reference<bottom)
                    for(i=PLOT_X_LEFT;i<=PLOT_X_RIGHT;i+=4)pixel(canvas,i,(int)reference);
                if(plot_detail(ctx)>=1)
                    for(i=PLOT_X_LEFT+46;i<=PLOT_X_RIGHT;i+=46)
                        segment(canvas,i,bottom-2,i,bottom);
                ctx->sweep.step_response=(clib_step_response_t){0};
                (void)clib_step_response_prepare(ctx->course_values[0],
                    ctx->course_values[1],&ctx->sweep.step_response);
            }
            if(phase_plot) {
                ctx->course_values[8]=NAN;
                ctx->course_values[9]=NAN;
            }
            prepare_plot_observation(ctx);
        }
    }
    cn_profile_end(ctx,CN_PHASE_ROOT_SETUP,phase_start);
    phase_start=cn_profile_begin(ctx);
    stop=ctx->plot_index+(root?1:32);
    if(stop>samples)stop=samples;
    if(!step && clib_plot_log_grid(ctx->plot_lo,ctx->plot_hi,
        root?(int)d991_ui_plot_sample_index((uint32_t)ctx->plot_index,(uint32_t)samples):ctx->plot_index,
        stop-ctx->plot_index,samples,parameters)!=CLIB_STATUS_OK) {
        ctx->plot_index=samples;
        return;
    }
    for(i=ctx->plot_index;i<stop;++i) {
        double parameter,value,x,y;
        if(step) {
            parameter=ctx->plot_lo+(ctx->plot_hi-ctx->plot_lo)*i/(samples-1);
            if(clib_step_response_value(&ctx->sweep.step_response,parameter,&value)!=CLIB_STATUS_OK) {
                ctx->plot_valid[0]=false;
                continue;
            }
        } else if(root) {
            double coeff[13];clib_cplx_t roots[12];int k,degree=ctx->plot_dd;
            parameter=parameters[i-ctx->plot_index];
            for(k=0;k<=degree;++k)
                coeff[k]=ctx->plot_den[k]+(k<=ctx->plot_nd?parameter*ctx->plot_num[k]:0);
            if(clib_polynomial_roots_cached(coeff,degree,roots,&ctx->plot_root_workspace)==CLIB_STATUS_OK)
                for(k=0;k<degree;++k) {
                    int px,py;
                    if(cartesian_point(ctx,canvas,roots[k],&px,&py))pixel(canvas,px,py);
                }
            continue;
        } else if(ctx->plot_kind==4) {
            parameter=parameters[i-ctx->plot_index];
            value=cn_bode_example_level(ctx,parameter);
        } else {
            clib_cplx_t response;
            double amp,phase;
            parameter=parameters[i-ctx->plot_index];
            if(clib_course_frequency(ctx->plot_num,ctx->plot_nd,ctx->plot_den,ctx->plot_dd,
                parameter,&response,&amp,&phase)!=CLIB_STATUS_OK||amp<=0) {
                ctx->plot_valid[0]=false;
                continue;
            }
            if(phase_plot) {
                while(phase-ctx->course_values[8]>180)phase-=360;
                while(phase-ctx->course_values[8]<-180)phase+=360;
                ctx->course_values[8]=phase;
                if(isnan(ctx->course_values[9])||parameter<=ctx->plot_omega)ctx->course_values[9]=phase;
            }
            value=phase_plot?phase:20*log10(amp);
        }
        double fraction=(double)i/(samples-1);
        x=step?sweep_x(fraction):bode_x(fraction);
        y=sweep_y(ctx,value);
        if(x>=0&&x<canvas->width&&y>=0&&y<canvas->height&&
           (step||(y>=BODE_TOP&&y<=BODE_BOTTOM))) {
            if(ctx->plot_valid[0])segment(canvas,ctx->plot_oldx[0],ctx->plot_oldy[0],(int)x,(int)y);
            else pixel(canvas,(int)x,(int)y);
            ctx->plot_oldx[0]=(int)x;
            ctx->plot_oldy[0]=(int)y;
            ctx->plot_valid[0]=true;
        } else ctx->plot_valid[0]=false;
    }
    cn_profile_end(ctx,CN_PHASE_SAMPLES,phase_start);
    ctx->plot_index=stop;
    if(stop!=samples)return;
    sweep_landmarks(ctx,canvas);
    if(ctx->plot_pan)return;
    if(root) {
        double coeff[13];clib_cplx_t roots[12];int k;
        for(k=0;k<=ctx->plot_dd;++k)
            coeff[k]=ctx->plot_den[k]+(k<=ctx->plot_nd?ctx->plot_omega*ctx->plot_num[k]:0);
        if(clib_polynomial_roots_cached(coeff,ctx->plot_dd,roots,&ctx->plot_root_workspace)==CLIB_STATUS_OK)
            for(k=0;k<ctx->plot_dd;++k) {
                int x,y;
                if(cartesian_point(ctx,canvas,roots[k],&x,&y))plot_cross(canvas,x,y,false);
            }
    } else if(ctx->sweep.observation.marker_available) {
        cn_plot_observation_t *obs=&ctx->sweep.observation;
        if(phase_plot) {
            while(obs->value-ctx->course_values[9]>180)obs->value-=360;
            while(obs->value-ctx->course_values[9]<-180)obs->value+=360;
        }
        double y=sweep_y(ctx,obs->value);
        if(step) {
            if(obs->x>=PLOT_X_LEFT&&obs->x<=PLOT_X_RIGHT&&y>=0&&y<canvas->height)
                plot_cross(canvas,(int)obs->x,(int)y,false);
        } else {
            char reading[CN_DOC_LINE];
            snprintf(reading,sizeof(reading),"%.3g rad/s %.3g",ctx->plot_omega,obs->value);
            plot_text(canvas,calculator_ui_rect(79,0,112,10),reading);
            if(obs->x>=BODE_LEFT+2&&obs->x<=PLOT_X_RIGHT-2&&y>=BODE_TOP+2&&y<=BODE_BOTTOM-2)
                plot_cross(canvas,(int)obs->x,(int)y,false);
        }
    }
}
