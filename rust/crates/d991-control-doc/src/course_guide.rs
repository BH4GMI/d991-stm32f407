//! Type-oriented reference sheets. No textbook coefficient is an answer.
use crate::{doc_sink::{CnDocSink,Line},types::*};
unsafe fn lines(s:&mut CnDocSink,items:&[&str]) {for item in items {s.body_line(item);}}

fn slide_exercise(question: i32) -> Option<&'static [&'static str]> {
    Some(match question {
        21 => &[
            "第7页 题2.7(1)",
            "$\\dddot{y}+15\\ddot{y}+50\\dot{y}+500y$",
            "$=\\ddot{r}+2r$",
            "零初值，三阶导数乘 $s^3$",
            "$(s^3+15s^2+50s+500)Y$",
            "$=(s^2+2)R$",
            "$\\frac{Y}{R}=\\frac{s^2+2}{s^3+15s^2+50s+500}$",
        ],
        22 => &[
            "第7页 题2.7(2)",
            "$5\\ddot{y}+25\\dot{y}=0.5\\dot{r}$",
            "零初值，变换得",
            "$(5s^2+25s)Y=0.5sR$",
            "分子分母同时约去 $s$",
            "$\\frac{Y}{R}=\\frac{0.1}{s+5}$",
        ],
        23 => &[
            "第7页 题2.7(3)",
            "$\\ddot{y}+25y=0.5r$",
            "零初值，变换得",
            "$(s^2+25)Y=0.5R$",
            "$\\frac{Y}{R}=\\frac{0.5}{s^2+25}$",
        ],
        24 => &[
            "第7页 题2.7(4)",
            "$\\ddot{y}+3\\dot{y}+6y+4\\int y\\,dt=4r$",
            "零初值，积分项变成 $4Y/s$",
            "$(s^2+3s+6+4/s)Y=4R$",
            "方程两侧同乘 $s$ 整理",
            "$\\frac{Y}{R}=\\frac{4s}{s^3+3s^2+6s+4}$",
        ],
        25 => &[
            "第23页 由传函绘幅频折线",
            "$G=\\frac{10(s+3)}{s(s+2)(s^2+s+2)}$",
            "提取常数：$K=10×3/(2×2)=7.5$",
            "低频由积分环节给出斜率 -20",
            "$L_a(1)=20\\lg 7.5≈17.5$ dB",
            "$ω=\\sqrt{2}$：二阶极点，斜率减40",
            "$ω=2$：一阶极点，斜率再减20",
            "$ω=3$：一阶零点，斜率加20",
            "四段斜率依次 -20、-60、",
            "-80、-60 dB/dec",
            "=看折线与转折点",
        ],
        26 => &[
            "第17页 含一条正反馈",
            "前向依次为 $G_1,G_2,G_3$",
            "$x$ 为 $G_2$ 后取样，$C=G_3x$",
            "第一比较点接输出负反馈 $-C$",
            "第二比较点接正反馈 $+H_1x$",
            "第三比较点接负反馈 $-H_2C$",
            "$x=G_2[G_1(R-C+H_1x)-H_2C]$",
            "以 $C=G_3x$ 代入，合并 $x$ 项",
            "$C/R=G_1G_2G_3/D$",
            "$D=1-G_1G_2H_1+G_2G_3H_2$",
            "$+G_1G_2G_3$",
        ],
        27 => &[
            "第18页上图 四个前向环节",
            "$x$ 为 $G_3$ 后取样，$Y=G_4x$",
            "先化含 $H_3$ 的内环",
            "$G_3$ 到 $x$ 的等效块为 $F$",
            "$F=G_3/(1+G_3G_4H_3)$",
            "再闭合 $H_2$，等效前向为 $B$",
            "$B=G_2F/(1+G_2FH_2)$",
            "最后闭合外环 $H_1$",
            "$Y/R=G_1BG_4/(1+G_1BG_4H_1)$",
        ],
        28 => &[
            "第18页下图 双积分电路",
            "$P=1/R_1$，$Q=1/(sC_1)$",
            "$U=1/R_2$，$V=1/(sC_2)$",
            "令 $x$ 为第一积分器输出",
            "令 $z$ 为第二积分器输入",
            "$x=Q[P(U_i-x)-z]$",
            "$z=U(x-U_o)$，$U_o=Vz$",
            "先闭合右环：$z=Ux/(1+UV)$",
            "代回第一式，令 $x$ 项同侧",
            "$\\frac{U_o}{U_i}=\\frac{PQUV}{(1+PQ)(1+UV)+QU}$",
        ],
        29 => &[
            "第19页 三处取样",
            "令 $x$ 为第三比较点输出",
            "$G_1$ 前反馈为 $-x$",
            "$G_2$ 前反馈为 $-G_3x$",
            "$G_3$ 前反馈为 $-Y$",
            "$Y=G_3G_4x$",
            "$x=G_2[G_1(R-x)-G_3x]-Y$",
            "代入 $Y$，将含 $x$ 项移到左边",
            "$Y/R=G_1G_2G_3G_4/D$",
            "$D=1+G_1G_2+G_2G_3+G_3G_4$",
        ],
        30 => &[
            "第2～5页 开环闭环与调速器",
            "性能要求：稳、准、快",
            "稳看稳定性，准看稳态误差",
            "快看响应及调节时间",
            "开环控制不取输出反馈",
            "结构简单，难自行纠正偏差",
            "闭环测量输出，比较后校正",
            "抗扰性强，设计时须保证稳定",
            "给定与测量反馈在比较点作差",
            "控制器按偏差运算，执行器驱动",
            "被控对象产生输出，测量环节送回",
            "离心调速：转速升高，飞锤外张",
            "经杠杆和液压机构关小油门",
            "转速降低时反向动作",
        ],
        31 => &[
            "第2页 稳定性与减小误差",
            "受扰后回到平衡是渐近稳定",
            "连续系统特征根须全在左半平面",
            "有右半平面根则不稳定",
            "虚轴单根与重复根应分别讨论",
            "允许的稳定裕度内提高开环增益",
            "增加积分可提高系统型别",
            "按已知输入或扰动设计前馈补偿",
            "改动后须复核闭环稳定性",
            "$ω_n$：无阻尼固有频率",
            "$ω_d=ω_n\\sqrt{1-ζ^2}$ 为欠阻尼振荡频率",
        ],
        32 => &[
            "第2页 穿越频率与稳定裕度",
            "幅值穿越 $ω_c$：$|L(jω_c)|=1$",
            "相位穿越 $ω_g$：相位达 $-180°$",
            "相位裕量：$γ=180°+φ(ω_c)$",
            "幅值裕量：$G_m=1/|L(jω_g)|$",
            "分贝值：$-20\\lg|L(jω_g)|$",
            "Nyquist判据：$Z=P+N$",
            "$P$ 为开环右半平面极点数",
            "$N$ 为完整轨迹顺时针净绕数",
            "绕点 $-1$，虚轴极点须绕避",
            "轨迹不经过 $-1$ 且 $Z=0$ 时稳定",
        ],
        _ => return None,
    })
}

#[no_mangle]
pub unsafe extern "C" fn cn_rust_course_guide(q:i32,sink:*mut CnDocSink)->i32 {
    if sink.is_null() {return CLIB_STATUS_INVALID;}
    let s=&mut *sink;
    if let Some(items) = slide_exercise(q) {
        lines(s, items);
        return if s.overflow != 0 {CLIB_STATUS_OVERFLOW} else {CLIB_STATUS_OK};
    }
    if !(1..=17).contains(&q) {return CLIB_STATUS_INVALID;}
    if q==3 {return crate::doc_course::cn_rust_doc_conversion(s);}
    let (title,figure)=match q {
        1=>("Q01 反馈与框图",crate::course_figures::FEEDBACK_SIMPLE_KIND),2=>("Q02 机械系统建模",43),
        4=>("Q04 型别与误差系数",40),5=>("Q05 斜坡误差",0),
        6=>("Q06 误差设计增益",0),7=>("Q07 常值与斜坡",0),
        8=>("Q08 稳定惯性回路误差",0),9=>("Q09 二次输入与型别",0),
        10=>("Q10 频率特性",45),11=>("Q11 串联惯性环节",0),
        12=>("Q12 最小相位辨识",44),13=>("Q13 含参稳定范围",0),
        14=>("Q14 指定根实部边界",46),15=>("Q15 标准欠阻尼",41),
        16=>("Q16 按阻尼比设计",0),_=>("Q17 按固有频率设计",0),
    };
    let mut heading=Line::new();heading.s(title);
    heading.s(match q {
        1 => "",
        12 => "  =看折线",
        14 => "  =录平移式",
        _ => "  =代入",
    });
    s.text_line(&heading);
    if figure!=0 && !matches!(q, 12|14|15) {s.line(&[],figure);}
    match q {
        1=>lines(s,&["单环：$Y/R=G/(1±GH)$", "分母负反馈取+，正反馈取-",
            "串联相乘，并联相加", "同一比较点所有支路保留原符号",
            "取样点移至 $G$ 后，取样支路除以 $G$",
            "取样点移至 $G$ 前，取样支路乘 $G$",
            "比较点移至 $G$ 后，外来支路乘 $G$",
            "比较点移至 $G$ 前，外来支路除以 $G$",
            "先合并内环，再化外环",
            "回路交叉时可按比较点列方程"]),
        2=>lines(s,&["$m\\ddot{x}+c\\dot{x}+kx=f(t)$", "零初值：$X/F=1/(ms^2+cs+k)$",
            "以外力方向为位移正方向", "弹簧力和阻尼力写成 $-kx$、$-c\\dot{x}$",
            "=代入m,c,k计算"]),
        4=>lines(s,&["单位输入，先验闭环稳定",
            "(1) 判型：分母提出 $s$，ν=1",
            "0型：阶跃$e_{ss}=\\frac{1}{1+K_p}$；斜坡无界",
            "1型：阶跃0；斜坡$e_{ss}=\\frac{1}{K_v}$",
            "2型：阶跃/斜坡0；二次$e_{ss}=\\frac{1}{K_a}$",
            "$K_p=L(0)$，$K_v=\\lim_{s→0}sL(s)$",
            "$K_a=\\lim_{s→0}s^2L(s)$", "型别=未约去的原点极点数ν",
            "(2) 第10页：$L=K/[s(s^2+4s+200)]$",
            "$K_p=∞$，$K_v=K/200$，$K_a=0$",
            "(3) 阶跃$e=0$；斜坡$e=a_1/(K/200)$",
            "即 $e_{ss}=200a_1/K$",
            "二次输入按$r(t)=t^2/2$，$e_{ss}=1/K_a$",
            "ν<2时二次项无界，不能套 $1/K_a$",
            "此模型闭环稳定须 $0<K<800$",
            "=输入任意N(s),D(s)及信号"]),
        5=>lines(s,&["单位负反馈，闭环渐近稳定",
            "$r=vt$，$e_{ss}=v/K_v$",
            "$K_v=\\lim_{s→0}sL(s)$",
            "斜率非零：0型无界，1型有限非零",
            "2型及以上：斜坡误差为0",
            "若$L=K/[sQ(s)]$，$K_v=K/Q(0)$"]),
        6=>lines(s,&["开环模型按$L=KL_0$缩放",
            "目标增益$K=\\frac{v}{e_{ss}K_{v0}}$",
            "$K_{v0}=\\lim_{s→0}sL_0(s)$，单位负反馈",
            "求K后核验 $D_0(s)+KN_0(s)$ 稳定",
            "第11页：$K_{v0}=1/5=0.2$；取单位斜坡",
            "按 $e=v/(KK_{v0})$ 解得",
            "$K=1/(0.01×0.2)=500$",
            "劳斯判稳要求 $0<K<30$",
            "增益500时闭环不稳，目标不可达",
            "=输入L0与斜坡/误差目标"]),
        7=>lines(s,&["稳定单位负反馈，$r(t)=a_0+a_1t$",
            "常值$e_0=\\frac{a_0}{1+K_p}$，斜坡$e_1=\\frac{a_1}{K_v}$",
            "总误差$e_{ss}=e_0+e_1$，分别求后相加", "1型系统阶跃项为0",
            "纯斜坡题直接令 $a_0=0$",
            "第10页：$L=50/[s(0.1s+1)(s+5)]$",
            "$K_v=50/(1×5)=10$",
            "$e_0=2/(1+∞)=0$，$e_1=2/10=0.2$",
            "第11页：$L=10/[s(s+4)(5s+1)]$",
            "$K_v=10/4=2.5$",
            "$e_0=0$，$e_1=4/2.5=1.6$",
            "=换系数与输入计算"]),
        8=>lines(s,&["单位负反馈；$K,T_1,T_2>0$",
            "(1) $L(s)=K/[s(1+T_1s)(1+T_2s)]$",
            "(2) 展开分母列劳斯",
            "稳定条件：$T_1+T_2>KT_1T_2$",
            "(3) $K_v=\\lim sL=K$",
            "(4) $r=A+vt$：$e_0=A/(1+∞)=0$",
            "(5) $e_{ss}=e_0+e_1=v/K$",
            "惯性因子低频趋于1，故$K_v=K$",
            "=输入实际K,T1,T2"]),
        9=>lines(s,&["$r(t)=a_0+a_1t+a_2t^2$",
            "0/1型：二次项非零→无界",
            "2型：$e_{ss}=\\frac{2a_2}{K_a}$；先判闭环稳定",
            "a2是t²系数，即加速度/2",
            "组合工具原样填入a2，不再换算",
            "单位负反馈，各项误差叠加",
            "第13页输入 $r=4+6t+3t^2$",
            "系统(a)为1型，二次误差无界",
            "系统(b)为2型，$K_a=10/4=2.5$",
            "$e_2=2a_2/K_a=6/2.5=2.4$",
            "3型及以上：二次误差为0"]),
        10=>lines(s,&["$L(jω)=\\frac{N(jω)}{D(jω)}$", "$A=|L|$，$φ=\\arg N-\\arg D$",
            "$L_{dB}=20\\lg A$", "原点积分：每个贡献-90度",
            "惯性因子：$-\\arctan(ωT)$", "零点因子：$+\\arctan(ωT)$",
            "从 $ω→0^+$、$ω→∞$ 求两端极限",
            "解 $\\mathrm{Im}(L)=0$，代回算实轴交点",
            "沿频率增大方向连接各点",
            "读点相角是主值，画图须展开",
            "=输入任意系数看频率轨迹"]),
        11=>lines(s,&["$L(s)=\\frac{K}{\\prod_{i=1}^3(1+T_i s)}$",
            "要求$K>0$且$T_1,T_2,T_3>0$", "转折频率$ω_i=1/T_i$",
            "每环节幅值斜率-20 dB/dec",
            "每环节相角$-\\arctan(ωT_i)$",
            "$A=\\frac{|K|}{\\prod_{i=1}^3\\sqrt{1+(ωT_i)^2}}$",
            "$φ=-\\sum_{i=1}^3\\arctan(ωT_i)$",
            "正频率从 $(K,0)$ 向下出发",
            "$φ=-180°$ 穿过负实轴",
            "由分母虚部为零解交点频率",
            "$ω^2=\\frac{T_1+T_2+T_3}{T_1T_2T_3}$",
            "代回 $L(jω)$ 取实部",
            "末端 $φ→-270°$，从上方趋近原点",
            "=用实际N,D绘图"]),
        12=>{
            lines(s,&["最小相位；渐近幅频折线",
                "低频斜率-20ν：原点积分ν个",
                "Δ斜率+20零点；-20极点",
                "$20\\lg|K|=L_a(ω_0)-L_{0a}(ω_0)$",
                "斜率单位dB/dec，$L_{0a}$取$K=1$",
                "斜率变±40：两阶，ζ待定"]);
            s.line(&[],figure);
            lines(s,&["第20～22页 低频斜率 -20，含 $1/s$",
                "$ω=0.1$ 斜率加20：分子因子",
                "$ω=1,20$ 各减20：两个分母因子",
                "$20=20\\lg(K/0.1)$，得 $K=1$",
                "$G=\\frac{1+10s}{s(1+s)(1+s/20)}$",
                "用渐近折线读数代入渐近式",
                "CALC核对实际频率响应"]);
        },
        13=>lines(s,&["$a_0$为最高次系数",
            "$P(s)=a_0s^3+a_1s^2+a_2s+a_3$", "$a_0,a_1,a_2,a_3>0$",
            "$Δ_2=a_1a_2-a_0a_3>0$", "参数模型$P=A(s)+KB(s)$",
            "劳斯首列同号，首项先化正", "四阶再加第三Hurwitz条件",
            "$Δ_3=a_3Δ_2-a_1^2a_4>0$",
            "边界等号单独讨论，不并入稳定区", "零首元/全零行不能按普通表硬除",
            "三阶练习：$s^3+12s^2+30s+10K$",
            "首列：$1,12,30-10K/12,K×10$",
            "联立首列条件得 $0<K<36$",
            "四阶练习：$s^4+3s^3+3s^2+2s+K$",
            "首列：$1,3,7/3,2-9K/7,K$",
            "稳定范围 $0<K<14/9$",
            "=输入多项式与K所在幂次求区间"]),
        14=>{
            lines(s,&["要求全部根$\\mathrm{Re}(s)<-α$",
                "令$z=s+α$，边界移到虚轴",
                "对$P(z-α)$用劳斯判据", "根落在边界时排除",
                "含K时分别平移A和B",
                "一般n阶按二项式展开$P(z-α)$"]);
            s.line(&[],figure);
            lines(s,&["三阶：$P(s)=a_0s^3+a_1s^2+a_2s+a_3$",
            "$b_0=a_0$，$b_1=a_1-3αa_0$",
            "$b_2=a_2-2αa_1+3α^2a_0$",
            "$b_3=a_3-αa_2+α^2a_1-α^3a_0$",
            "a_i、b_i是本例降幂系数",
            "第25页上图：令 $z=s+1$",
            "$P=z^3+9z^2+9z+10K-19$",
            "首列为 $1,9,(100-10K)/9,10K-19$",
            "得 $1.9<K<10$",
            "下图同样平移，特征式为",
            "$0.015z^3+0.305z^2+0.345z+K$",
            "$-0.665$，判稳得 $0.665<K<7.68$",
            "=录入平移式和含K的项"]);
        },
        15=>{
            lines(s,&["题3.14：$G=9/[s(s+1)]$",
                "$Y/R=9/(s^2+s+9)$，$a=1,b=9$",
                "标准二阶，无零点，$0<ζ<1$",
                "$ω_d=ω_n\\sqrt{1-ζ^2}$，$t_p=π/ω_d$",
                "±5%：$t_s≈3/(ζω_n)$",
                "±2%：$t_s≈4/(ζω_n)$",
                "$ω_n=\\sqrt{b}$，$ζ=\\frac{a}{2\\sqrt{b}}$",
                "相对超调量 $M_p=e^{-k}$",
                "$k=\\frac{πζ}{\\sqrt{1-ζ^2}}$",
                "百分比超调 $\\mathrm{P.O.}=M_p×100$%",
                "$t_r$首次达稳态值，$t_p$首次达峰"]);
            s.line(&[],figure);
            lines(s,&[
            "$a_2s^2+a_1s+a_0$，先除以$a_2$",
            "$ω_n=\\sqrt{a_0/a_2}$，$ζ=a_1/(2\\sqrt{a_0a_2})$",
            "上升时间 $t_r=\\frac{π-\\arccos ζ}{ω_d}$",
            "入带前周期数估计$N≈t_sω_d/(2π)$",
            "=分母除以a2后输入系数"]);
        },
        16|17=> {
            lines(s,&["闭环特征式$D_c=as^2+bs+cK$，$a,b,c>0$",
                if q==16 {"目标阻尼比$ζ>0$"} else {"目标固有频率$ω_n>0$"},
                if q==16 {"$K=\\frac{b^2}{4acζ^2}$"} else {"$K=\\frac{aω_n^2}{c}$"},
                "$ω_n=\\sqrt{cK/a}$", "$ζ=b/(2\\sqrt{acK})$"]);
            lines(s,&["先反求K，再复核稳定性与动态指标", "不要把ωd误当ωn",
                "目标超调量先换算为ζ", "=输入实际a,b,c与设计目标"]);
        },
        _=>{}
    }
    if s.overflow!=0 {CLIB_STATUS_OVERFLOW}else{CLIB_STATUS_OK}
}

unsafe fn emit_fraction(s:&mut CnDocSink,label:&str,num:&[f64],nd:i32,den:&[f64],dd:i32) {
    let mut numerator=[0.0;13];let mut denominator=[0.0;13];
    for i in 0..=nd as usize {numerator[i]=num[nd as usize-i];}
    for i in 0..=dd as usize {denominator[i]=den[dd as usize-i];}
    let mut line=Line::new();
    line.s("$");line.s(label);line.s("=\\frac{");line.poly(&numerator[..=nd as usize],nd,false);
    line.s("}{");line.poly(&denominator[..=dd as usize],dd,false);line.s("}$");
    if line.fits() {s.text_line(&line);}
    else {
        let numerator=if label=="X/F" {"$X/F=N(s)/D(s)$"} else {"$L(s)=N(s)/D(s)$"};
        s.body_line(numerator);
        s.polynomial_lines("$N(s)$",num,nd,true);
        s.polynomial_lines("$D(s)$",den,dd,true);
    }
}

unsafe fn plain_value(s:&mut CnDocSink,label:&str,value:f64,unit:&str) {
    let mut line=Line::new();line.s(label);line.num(value);line.s(unit);s.text_line(&line);
}

/// Q16/Q17: solve K from the closed-loop characteristic, substitute it back,
/// then evaluate every dynamic index with its own numeric substitution.
unsafe fn course_design_doc(q:i32,a:f64,b:f64,c:f64,k:f64,target:f64,
    wn:f64,zeta:f64,s:&mut CnDocSink)->i32 {
    s.body_line(if q==16{"Q16 由阻尼比反求K"}else{"Q17 由固有频率反求K"});
    let mut line=Line::new();line.mark(0);
    line.s(" 闭环 $D_c=as^2+bs+cK$");s.text_line(&line);
    let mut line=Line::new();
    line.s(" $a=");line.num(a);line.s("$，$b=");line.num(b);
    line.s("$，$c=");line.num(c);line.s("$");s.text_line(&line);
    s.step(1,"与标准式比较：$2ζω_n=b/a$，$ω_n^2=cK/a$");
    if q==16 {
        let mut line=Line::new();line.mark(2);
        line.s(" 令 $ζ=");line.num(target);line.s("$：$K=b^2/(4acζ^2)$");
        s.text_line(&line);
        let mut line=Line::new();
        line.s(" $K=\\frac{");line.num(b);line.s("^2}{4×");line.num(a);
        line.s("×");line.num(c);line.s("×");line.num(target);line.s("^2}$");
        s.text_line(&line);
    } else {
        let mut line=Line::new();line.mark(2);
        line.s(" 令 $ω_n=");line.num(target);line.s("$：$K=aω_n^2/c$");
        s.text_line(&line);
        let mut line=Line::new();
        line.s(" $K=\\frac{");line.num(a);line.s("×");line.num(target);
        line.s("^2}{");line.num(c);line.s("}$");s.text_line(&line);
    }
    plain_value(s,"解得 K=",k,"");
    let mut line=Line::new();line.s(" $D_c=");line.poly(&[a,b,c*k],2,false);
    line.s("$");s.text_line(&line);
    s.body_line("a,b,c,K均为正，闭环渐近稳定");
    let mut line=Line::new();line.mark(3);
    line.s(" 回算 $ω_n=\\sqrt{cK/a}$");s.text_line(&line);
    let mut line=Line::new();
    line.s(" $=\\sqrt{");line.num(c*k);line.s("/");line.num(a);line.s("}=");
    line.num(wn);line.s("$");s.text_line(&line);
    let mut line=Line::new();line.mark(4);
    line.s(" $ζ=b/(2\\sqrt{acK})$");s.text_line(&line);
    let mut line=Line::new();
    line.s(" $=");line.num(b);line.s("/(2×");
    line.num(crate::cmath::c_sqrt(a*c*k));
    line.s(")=");line.num(zeta);line.s("$");s.text_line(&line);
    let mut line=Line::new();
    line.s("$ω_n=");line.num(wn);line.s("$，$ζ=");line.num(zeta);line.s("$");
    s.text_line(&line);
    if zeta>=1.0 {
        s.body_line("ζ≥1：单调无超调，不列tp与Mp");
        let mut line=Line::new();line.s("【答】K=");line.num(k);
        line.s("，ζ=");line.num(zeta);s.text_line(&line);
        return CLIB_STATUS_OK;
    }
    s.body_line("标准无零点二阶，零初值单位阶跃");
    let root=crate::cmath::c_sqrt(1.0-zeta*zeta);
    let wd=wn*root;
    let mut line=Line::new();line.mark(5);
    line.s(" $ω_d=ω_n\\sqrt{1-ζ^2}$");s.text_line(&line);
    let mut line=Line::new();
    line.s(" $=");line.num(wn);line.s("×");line.num(root);line.s("=");
    line.num(wd);line.s("$ rad/s");s.text_line(&line);
    let mut m:ClbTimeMetrics=core::mem::zeroed();
    let status=crate::time_domain::clib_time_from_zeta_wn(zeta,wn,&mut m);
    if status!=CLIB_STATUS_OK {
        s.body_line("该模型超出时域指标内核支持范围");return status;
    }
    let mut line=Line::new();line.mark(6);
    line.s(" $t_p=π/ω_d$");s.text_line(&line);
    let mut line=Line::new();
    line.s(" $=");line.num(core::f64::consts::PI);line.s("/");line.num(wd);
    line.s("=");line.num(m.tp);line.s("$ s");s.text_line(&line);
    crate::doc_time::overshoot_steps(s, 7, &m);
    let tr = crate::doc_time::rise_time_step(s, 8, zeta, wd);
    plain_value(s,"上升时间=",tr,"s");
    let ts5=3.0/(zeta*wn);let ts2=4.0/(zeta*wn);
    let mut line=Line::new();line.mark(9);
    line.s(" ±5%：$t_s≈3/(ζω_n)$");s.text_line(&line);
    let mut line=Line::new();
    line.s(" $=3/");line.num(zeta*wn);line.s("=");line.num(ts5);
    line.s("$ s");s.text_line(&line);
    s.body_line(" ±2%：$t_s≈4/(ζω_n)$");
    let mut line=Line::new();
    line.s(" $=4/");line.num(zeta*wn);line.s("=");line.num(ts2);
    line.s("$ s");s.text_line(&line);
    let mut line=Line::new();line.s("【答】K=");line.num(k);
    line.s("，ζ=");line.num(zeta);line.s("，ωn=");line.num(wn);
    s.text_line(&line);
    let mut line=Line::new();line.s("      P.O.=");line.num(m.mp_percent);
    line.s("%，tp=");line.num(m.tp);line.s("s");s.text_line(&line);
    let mut line=Line::new();line.s("      ts≈");line.num(ts5);
    line.s("s(5%)、");line.num(ts2);line.s("s(2%)");s.text_line(&line);
    CLIB_STATUS_OK
}

#[no_mangle]
pub unsafe extern "C" fn cn_rust_course_calculate(q:i32,values:*const f64,
    num:*mut f64,den:*mut f64,sink:*mut CnDocSink)->i32 {
    if values.is_null() || num.is_null() || den.is_null() || sink.is_null() {return CLIB_STATUS_INVALID;}
    let v=core::slice::from_raw_parts(values,4);let s=&mut *sink;
    if v.iter().any(|n|!n.is_finite()) {s.body_line("参数必须是有限数");return CLIB_STATUS_INVALID;}
    if q==6 {
        if !(0.0..=12.0).contains(&v[2]) || !(1.0..=12.0).contains(&v[3]) ||
            v[2] as i32 as f64!=v[2] || v[3] as i32 as f64!=v[3] {
            s.body_line("分子/分母次数须为有效整数");return CLIB_STATUS_INVALID;
        }
        let nd=v[2] as i32;let dd=v[3] as i32;
        if v[0]<=0.0 || v[1]<=0.0 || !(0..=12).contains(&nd) || !(1..=12).contains(&dd) {
            s.body_line("斜坡、目标误差须为正");return CLIB_STATUS_INVALID;
        }
        let n=core::slice::from_raw_parts_mut(num,13);let d=core::slice::from_raw_parts(den,13);
        let low_n=n[..=nd as usize].iter().position(|&x|x!=0.0);
        let low_d=d[..=dd as usize].iter().position(|&x|x!=0.0);
        let (Some(i),Some(j))=(low_n,low_d) else {s.body_line("分子分母不能全为0");return CLIB_STATUS_INVALID;};
        if j!=i+1 {s.body_line("反求有限正K要求回路为1型");return CLIB_STATUS_INVALID;}
        let kv0=n[i]/d[j];let k=v[0]/(v[1]*kv0);
        if !k.is_finite() || k<=0.0 {s.body_line("当前符号下无有限正增益K");return CLIB_STATUS_INVALID;}
        for value in &mut n[..=nd as usize] {*value*=k;}
        if n.iter().any(|x|!x.is_finite()) {s.body_line("增益缩放溢出");return CLIB_STATUS_OVERFLOW;}
        if n[..=nd as usize].iter().chain(d[..=dd as usize].iter()).any(|x|!x.is_finite()) {
            s.body_line("L0系数必须是有限数");return CLIB_STATUS_INVALID;
        }
        let mut r:ClbRouthResult=core::mem::zeroed();
        let stability=crate::course::clib_course_stability(n.as_ptr(),nd,d.as_ptr(),dd,&mut r);
        if stability!=CLIB_STATUS_OK && stability!=CLIB_STATUS_DIVERGED {
            s.body_line("当前系数不满足稳定性判据的输入条件");return CLIB_STATUS_INVALID;
        }
        let stable=stability==CLIB_STATUS_OK;
        s.body_line("Q06 由稳态误差反求K");
        s.step(0,"单位负反馈，$L=KL_0$，$L_0$ 为1型");
        let mut line=Line::new();
        line.s(" $K_{v0}=\\lim sL_0=");line.num(kv0);line.s("$");
        s.text_line(&line);
        s.step(1,"由 $e_{ss}=v/(KK_{v0})$ 反求");
        let mut line=Line::new();
        line.s(" $K=v/(e_{ss}K_{v0})=");line.num(v[0]);line.s("/(");
        line.num(v[1]);line.s("×");line.num(kv0);line.s(")=");
        line.num(k);line.s("$");s.text_line(&line);
        s.step(2,"将 $K$ 代入 $D_c=D_0+KN_0$ 列劳斯表");
        let mut line=Line::new();line.s(" 首列：");
        for index in 0..r.row_count as usize {
            if index>0 {line.s("，");}
            line.num(r.first_column[index]);
        }
        s.text_line(&line);
        s.body_line(if stable{" 通过劳斯判据，闭环渐近稳定"}
            else{" 未通过劳斯判据，闭环不渐近稳定"});
        if stable {
            s.step(3,"目标值复核");
            let mut line=Line::new();
            line.s(" $K_v=KK_{v0}=");line.num(k*kv0);line.s("$");
            s.text_line(&line);
            let mut line=Line::new();
            line.s(" $e_{ss}=v/K_v=");line.num(v[0]);line.s("/");
            line.num(k*kv0);line.s("=");
            line.num(v[0]/(k*kv0));line.s("$");s.text_line(&line);
        } else {
            s.body_line("稳态误差公式不适用");
        }
        emit_fraction(s,"L(s)",&n[..=nd as usize],nd,&d[..=dd as usize],dd);
        let mut input=Line::new();input.s("斜坡输入 $v=");input.num(v[0]);
        input.s("$，目标误差=");input.num(v[1]);s.text_line(&input);
        if stable {
            let mut line=Line::new();line.s("【答】K=");line.num(k);
            line.s("，$e_{ss}=");line.num(v[0]/(k*kv0));line.s("$，目标可达");
            s.text_line(&line);
        } else {
            let mut line=Line::new();line.s("【答】目标不可达");
            s.text_line(&line);
            let mut line=Line::new();line.s("      K=");line.num(k);
            line.s(" 时闭环不渐近稳定");s.text_line(&line);
        }
        return if stable {CLIB_STATUS_OK}else{CLIB_STATUS_DIVERGED};
    }
    let (a,b,c,k,c_scaled)=if q==2 {
        if v[0]<=0.0 || v[1]<0.0 || v[2]<=0.0 {s.body_line("m,k须为正，c不能为负");return CLIB_STATUS_INVALID;}
        (v[0],v[1],v[2],1.0,v[2])
    } else if matches!(q,16|17) {
        if v.iter().any(|&x|x<=0.0) {s.body_line("a,b,c与目标须为正");return CLIB_STATUS_INVALID;}
        let k=if q==16 {v[1]*v[1]/(4.0*v[0]*v[2]*v[3]*v[3])}else{v[0]*v[3]*v[3]/v[2]};
        if !k.is_finite() || k<=0.0 {s.body_line("目标对应的K超出数值范围");return CLIB_STATUS_OVERFLOW;}
        (v[0],v[1],v[2],k,v[2]*k)
    } else {return CLIB_STATUS_INVALID;};
    let wn=crate::cmath::c_sqrt(c_scaled/a);let zeta=b/(2.0*crate::cmath::c_sqrt(a*c_scaled));
    if !wn.is_finite() || !zeta.is_finite() {s.body_line("系数比例超出数值范围");return CLIB_STATUS_OVERFLOW;}
    for i in 0..13 {*num.add(i)=0.0;*den.add(i)=0.0;}
    *num=if q==2 {1.0}else{c_scaled};*den=c_scaled;*den.add(1)=b;*den.add(2)=a;
    let d=core::slice::from_raw_parts(den,13);
    if q==2 {
        s.body_line("Q02 运动方程");
        let mut line=Line::new();
        line.s("$");line.num(a);line.s("\\ddot{x}");
        if b!=0.0 {line.s("+");line.num(b);line.s("\\dot{x}");}
        line.s("+");line.num(c);line.s("x=f(t)$");
        s.text_line(&line);
        s.body_line("沿位移正向列受力平衡");
        emit_fraction(s,"X/F",&[1.0],0,&d[..3],2);
        let mut line=Line::new();line.s("$ω_n=");line.num(wn);line.s(", ζ=");line.num(zeta);line.s("$");s.text_line(&line);
        if v[1]==0.0{s.body_line("c=0：无阻尼振荡，不渐近稳定");}
        else if zeta<1.0{s.body_line("0<ζ<1：欠阻尼，振荡衰减");}
        else if (zeta-1.0).abs()<=1e-12{s.body_line("ζ=1：临界阻尼");}
        else{s.body_line("ζ>1：过阻尼，无振荡");}
    } else {
        let status=course_design_doc(q,a,b,c,k,v[3],wn,zeta,s);
        s.plot_request=1;s.plot_zeta=zeta;s.plot_wn=wn;
        return status;
    }
    let mut m:ClbTimeMetrics=core::mem::zeroed();
    if v[1]==0.0 {
        s.body_line("c=0：无阻尼振荡不衰减，调节时间不存在");
    } else if crate::time_domain::clib_time_full(0.0,b/a,c/a,&mut m)==CLIB_STATUS_OK {
        if m.underdamped!=0 {
            let root=crate::cmath::c_sqrt(1.0-zeta*zeta);
            let rise=(core::f64::consts::PI-crate::cmath::c_atan2(root,zeta))/(wn*root);
            plain_value(s,"峰值时间=",m.tp,"s");
            plain_value(s,"百分比超调 P.O.=",m.mp_percent,"%");
            plain_value(s,"5%调节时间≈",3.0/(zeta*wn),"s");
            plain_value(s,"2%调节时间≈",4.0/(zeta*wn),"s");
            plain_value(s,"上升时间=",rise,"s");
        } else {s.body_line("非欠阻尼，不列峰值时间和超调公式");}
    }
    s.plot_request=1;s.plot_zeta=zeta;s.plot_wn=wn;
    CLIB_STATUS_OK
}
