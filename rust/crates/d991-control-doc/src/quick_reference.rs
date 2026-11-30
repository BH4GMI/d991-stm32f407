//! Read-only formula cards grouped by the words and givens in the exercise.
use crate::doc_sink::CnDocSink;
use core::ffi::c_char;

struct Card {
    title: &'static str,
    lines: &'static [&'static str],
}

static CARDS: &[Card] = &[
    Card {
        title: "二阶超调与响应时间\0",
        lines: &[
            "标准无零点二阶阶跃，$0<ζ<1$",
            "相对超调 $M_p=e^{-\\frac{πζ}{\\sqrt{1-ζ^2}}}$",
            "峰值时间 $t_p=\\frac{π}{ω_d}$",
            "±5% 调节时间 $t_s≈\\frac{3}{ζω_n}$",
            "±2% 调节时间 $t_s≈\\frac{4}{ζω_n}$",
            "振荡周期 $T_d=\\frac{2π}{ω_d}$",
            "振荡次数 $N≈\\frac{t_s}{T_d}$",
            "按所选误差带代入 $t_s$",
            "百分比超调 $\\mathrm{P.O.}=M_p×100$%",
            "先把分母首项系数化为 1",
            "$s^2+as+b=s^2+2ζω_ns+ω_n^2$",
            "无阻尼固有频率 $ω_n=\\sqrt{b}$",
            "阻尼比 $ζ=\\frac{a}{2\\sqrt{b}}$",
            "有阻尼频率 $ω_d=ω_n\\sqrt{1-ζ^2}$",
            "上升时间 $t_r=\\frac{π-\\arccos ζ}{ω_d}$",
            "$t_r$ 为首次达到稳态值的时间",
            "调节时间为课件近似，角度用弧度",
        ],
    },
    Card {
        title: "由传函求幅值相角\0",
        lines: &[
            "每处 $s$ 换 $j\\omega$，$j^2=-1$",
            "设 $G(jω)=a+jb$，则 $A=\\sqrt{a^2+b^2}$",
            "相角按象限取反正切，注意角度模式",
            "例 $G=\\frac{1}{1+s}$，$\\omega=1$",
            "得 $G(j)=0.5-0.5j$",
            "$A≈0.707$，相角 $-45°$",
        ],
    },
    Card {
        title: "伯德图识别零点极点\0",
        lines: &[
            "低频每少 $20$ dB/dec 为一个 $1/s$",
            "转折后斜率 $+20$：乘 $1+\\frac{s}{\\omega_b}$",
            "转折后斜率 $-20$：除以它",
            "$L=20\\lg A$",
            "量一处幅值，代回已有因子求增益",
            "按最小相位典型因子辨识",
        ],
    },
    Card {
        title: "三类输入稳态误差\0",
        lines: &[
            "先判单位负反馈闭环稳定",
            "输入 $r=a_0+a_1t+a_2t^2$",
            "$e_{ss}=\\frac{a_0}{1+K_p}+\\frac{a_1}{K_v}+\\frac{2a_2}{K_a}$",
            "误差常数 $K_p=\\lim G$、$K_v=\\lim sG$",
            "$K_a=\\lim s^2G$，均令 $s→0$",
            "先约去公共 $s$",
            "阶跃、斜坡、二次各算一项",
            "该项输入为零则略去",
            "有输入且对应分母为零，误差无界",
            "例 $G=\\frac{10}{s(s+2)}$ 单位斜坡差 0.2",
        ],
    },
    Card {
        title: "由稳态误差反求 K\0",
        lines: &[
            "单位负反馈，斜坡 $r=vt$",
            "设 $L=KL_0$，计算 $K_{v0}=\\lim_{s→0}sL_0$",
            "由 $e_{ss}=v/(KK_{v0})$",
            "得 $K=v/(e_{ss}K_{v0})$",
            "回代闭环特征式检验稳定性",
        ],
    },
    Card {
        title: "劳斯判稳和求 K 范围\0",
        lines: &[
            "单位负反馈，$L=KN/D$",
            "闭环特征式 $D(s)+KN(s)=0$",
            "最高次取正，降幂填前两行",
            "用紧邻的上两行 $A,B$ 求新行 $C$",
            "$C_j=\\frac{B_0 A_{j+1}-A_0 B_{j+1}}{B_0}$",
            "首列全正且无特殊行时稳定",
            "首项零或整行零另处理",
            "含 $K$ 时联立首列 $>0$",
            "例 $D_c=s^4+3s^3+3s^2+2s+K$",
            "首列 $1,3,\\frac{7}{3},2-\\frac{9K}{7},K$",
            "得 $0<K<\\frac{14}{9}$",
            "三阶与四阶练习见劳斯判据",
        ],
    },
    Card {
        title: "常用拉氏变换\0",
        lines: &[
            "零初始条件下的符号对照",
            "$y(t)→Y(s)$",
            "$\\dot{y}(t)→sY(s)$",
            "$\\ddot{y}(t)→s^2Y(s)$",
            "$\\dddot{y}(t)→s^3Y(s)$",
            "$\\int_0^t y(τ)\\mathrm{d}τ→\\frac{Y(s)}{s}$",
            "$\\int_0^t\\int_0^τ y(u)\\mathrm{d}u\\mathrm{d}τ→\\frac{Y(s)}{s^2}$",
            "常见信号及变换性质",
            "$f(t)→F(s)$，限于 $t≥0$ 的信号",
            "单位冲激 $δ(t)→1$",
            "单位阶跃 $1→\\frac{1}{s}$",
            "单位斜坡 $t→\\frac{1}{s^2}$",
            "单位抛物 $t^2/2→\\frac{1}{s^3}$",
            "$t^n→\\frac{n!}{s^{n+1}}$，$n=0,1,2,…$",
            "$e^{-at}→\\frac{1}{s+a}$",
            "$\\sin(ωt)→\\frac{ω}{s^2+ω^2}$",
            "$\\cos(ωt)→\\frac{s}{s^2+ω^2}$",
            "叠加：各项分别变换，保留系数",
            "$e^{-at}f(t)→F(s+a)$",
            "$u(t-T)f(t-T)→e^{-Ts}F(s)$",
            "其中 $u$ 为单位阶跃，$T≥0$",
            "微分初值取 $0^-$",
            "$\\dot{f}→sF-f(0^-)$",
            "$\\ddot{f}→s^2F-sf(0^-)-\\dot{f}(0^-)$",
            "零初值时 $n$ 阶导数对应 $s^nF$",
            "$\\int_0^t f(τ)\\,dτ→\\frac{F(s)}{s}$",
            "$f(∞)=\\lim_{s→0}sF(s)$",
            "终值条件：$sF(s)$ 的极点全在左半平面",
        ],
    },
    Card {
        title: "由微分方程求传函\0",
        lines: &[
            "零初值，导数乘 $s$，积分除 $s$",
            "$Y$ 输出，$R$ 输入",
            "$A(s)Y=B(s)R$",
            "$G=\\frac{Y}{R}=\\frac{B}{A}$",
            "例 $\\dot{y}+2y=3r$",
            "$G=\\frac{3}{s+2}$",
        ],
    },
    Card {
        title: "质量弹簧阻尼列方程\0",
        lines: &[
            "沿外力方向取位移正",
            "$m\\ddot{x}+c\\dot{x}+kx=f$",
            "$\\frac{X}{F}=\\frac{1}{ms^2+cs+k}$",
            "例 $m=1,c=2,k=4$",
            "$\\frac{1}{s^2+2s+4}$",
        ],
    },
    Card {
        title: "由阻尼比反求二阶增益\0",
        lines: &[
            "特征式 $as^2+bs+cK$",
            "$a,b,c,K>0$",
            "先除以 $a$，再与标准式对比",
            "$ω_n=\\sqrt{cK/a}$，$ζ=\\frac{b}{2aω_n}$",
            "$K=\\frac{b^2}{4acζ^2}$（给定阻尼比）",
            "$K=aω_n^2/c$（给定固有频率）",
            "回代后再算超调和响应时间",
        ],
    },
    Card {
        title: "一阶阶跃读时间常数\0",
        lines: &[
            "$G=\\frac{K}{Ts+1}$",
            "单位阶跃，零初值，$T>0$",
            "阶跃终值 $K$，$y=K(1-e^{-t/T})$",
            "到终值 63.2% 读 $T$",
            "2% 调节时间 $t_s=-T\\ln(0.02)≈4T$",
            "例 $T=2$ 约 8 s 进 2% 带",
        ],
    },
    Card {
        title: "方框图求等效传函\0",
        lines: &[
            "串联相乘，并联按比较点符号相加",
            "$T=\\frac{G}{1+GH}$",
            "负反馈取 $+$，正反馈取 $-$",
            "$G$ 前向，$H$ 返回",
            "取样移到 $G$ 后：支路除以 $G$",
            "比较移到 $G$ 后：支路乘 $G$",
            "取样移到 $G$ 前：支路乘 $G$",
            "比较移到 $G$ 前：支路除以 $G$",
            "多层回路先化最内层",
            "例 $G=2,H=1$：$T=\\frac{2}{3}$",
        ],
    },
    Card {
        title: "Nyquist 读图判稳\0",
        lines: &[
            "负反馈环路 $L=GH$",
            "逐点画 $L(j\\omega)=a+jb$，横实纵虚",
            "沿频率增大方向标箭头",
            "数开环右半平面极点 $P$",
            "$Z=P+N$",
            "净绕数 $N$ 取顺时针、包围 $-1$",
            "完整轨迹避开 $-1$ 且 $Z=0$ 时稳定",
            "虚轴有开环极点须绕开",
        ],
    },
    Card {
        title: "开环闭环与减小误差\0",
        lines: &[
            "性能要求：稳定性、准确性、快速性",
            "开环：控制动作不利用输出反馈",
            "闭环：测量输出，和给定值比较",
            "比较点偏差 $e=r-b$，驱动执行环节",
            "闭环特征根全在左半平面才渐近稳定",
            "提高增益、提高型别或用前馈补偿",
        ],
    },
    Card {
        title: "穿越频率和稳定裕度\0",
        lines: &[
            "设 $L(s)$ 为负反馈环路传函",
            "$\\gamma=180°+\\phi(\\omega_c)$",
            "$G_m=\\frac{1}{|L(jω_g)|}$",
            "分贝值 $G_{m,dB}=-20\\lg|L(jω_g)|$",
            "其中 $\\omega_c$ 为幅值 0 dB 处频率",
            "同时 $\\omega_g$ 为相角 $-180°$ 处频率",
            "例 $\\phi=-135°$ 得 $\\gamma=45°$",
            "多处穿越分别核对",
        ],
    },
];

// 《控制工程基础复习题》第 2 页，保留课件的题目顺序。
static CONCEPTS: &[Card] = &[
    Card {
        title: "控制系统性能要求\0",
        lines: &[
            "基本要求是稳、快、准。",
            "稳定性：扰动消失后能恢复平衡。",
            "快速性：过渡过程应尽量短。",
            "准确性：稳态误差应尽量小。",
            "三者相互制约，按任务要求选取。",
        ],
    },
    Card {
        title: "典型闭环框图\0",
        lines: &[
            "给定环节产生输入 $R$。",
            "比较环节取偏差 $e=R-b$。",
            "放大及运算环节处理偏差。",
            "执行环节驱动被控对象。",
            "被控对象产生输出 $Y$。",
            "上述三个前向环节合记为 $G(s)$。",
            "测量环节 $H(s)$ 由 $Y$ 得到反馈 $b$。",
            "反馈信号回到比较环节的负端。",
        ],
    },
    Card {
        title: "稳定性与特征根\0",
        lines: &[
            "扰动撤去后，自由响应趋于零，",
            "系统回到原平衡状态，称渐近稳定。",
            "连续线性系统渐近稳定的充要条件",
            "是闭环特征根全部位于左半平面。",
            "即对每个根均有 $\\mathrm{Re}(s_i)<0$。",
            "有右半平面根或虚轴重根时不稳定。",
            "虚轴单根且其余根都在左半平面时，",
            "自由响应不衰减，为临界稳定。",
        ],
    },
    Card {
        title: "两种固有频率\0",
        lines: &[
            "无阻尼固有频率 $ω_n$：无阻尼时",
            "二阶系统自由振荡的角频率。",
            "有阻尼固有频率 $ω_d$：欠阻尼时",
            "自由衰减振荡的角频率。",
            "$ω_d=ω_n\\sqrt{1-ζ^2}$，$0<ζ<1$",
            "对应特征根 $s_{1,2}=-ζω_n±jω_d$。",
        ],
    },
    Card {
        title: "幅值与相位穿越频率\0",
        lines: &[
            "幅值穿越频率 $ω_c$ 对应开环曲线",
            "与单位圆相交，幅值为 1。",
            "$|L(jω_c)|=1$，即幅值为 0 dB。",
            "相位穿越频率 $ω_g$ 对应开环曲线",
            "与负实轴相交，相角为 $-180°$",
            "或与 $-180°$ 相差整周。",
        ],
    },
    Card {
        title: "幅值与相位裕量\0",
        lines: &[
            "幅值裕量是相位穿越时，开环幅值",
            "变到 1 所需的增益倍数。",
            "$G_m=\\frac{1}{|L(jω_g)|}$",
            "分贝值 $G_{m,dB}=-20\\lg|L(jω_g)|$",
            "相位裕量是幅值穿越时，相角到",
            "$-180°$ 的滞后余量。",
            "$γ=180°+\\arg L(jω_c)$",
            "多处穿越时逐一检查。",
        ],
    },
    Card {
        title: "Nyquist 稳定判据\0",
        lines: &[
            "$m$ 为开环右半平面极点数。",
            "沿 $ω$ 从 $0$ 到 $∞$ 的开环轨迹，",
            "数绕 $-1$ 点的净圈数 $N$。",
            "逆时针记正，顺时针记负。",
            "轨迹避开 $-1$ 且 $N=m/2$ 时，",
            "闭环渐近稳定。",
            "虚轴有开环极点时须补绕行弧。",
        ],
    },
    Card {
        title: "降低稳态误差\0",
        lines: &[
            "提高开环增益。",
            "增加开环积分环节，提高系统型别。",
            "用前馈控制或复合控制补偿。",
            "调整后须核对闭环稳定性。",
        ],
    },
    Card {
        title: "开环与闭环比较\0",
        lines: &[
            "开环：输出不反馈到输入端。",
            "结构简单，成本低，调试方便。",
            "输出受扰后无法靠反馈自动纠偏。",
            "闭环：测量输出并与给定值比较，",
            "用所得偏差驱动控制环节。",
            "可提高精度和抗扰能力。",
            "结构较复杂，须校核反馈稳定性。",
        ],
    },
];

fn card_title(cards: &[Card], index: i32) -> *const c_char {
    cards.get(index as usize).map_or(b"\0".as_ptr(), |card| card.title.as_ptr()).cast()
}

unsafe fn write_card(card: &Card, sink: &mut CnDocSink, figure: Option<u8>) {
    sink.body_line(card.title.trim_end_matches('\0'));
    if let Some(kind) = figure {
        sink.line(&[], kind);
    }
    for line in card.lines {
        sink.body_line(line);
    }
}

#[no_mangle]
pub extern "C" fn cn_rust_quick_count() -> i32 {
    CARDS.len() as i32
}

#[no_mangle]
pub extern "C" fn cn_rust_quick_title(index: i32) -> *const c_char {
    card_title(CARDS, index)
}

/// # Safety
/// A non-null sink must refer to the caller's writable document buffers.
#[no_mangle]
pub unsafe extern "C" fn cn_rust_quick_document(index: i32, sink: *mut CnDocSink) {
    let (Some(card), Some(sink)) = (CARDS.get(index as usize), sink.as_mut()) else { return; };
    write_card(card, sink, None);
}

#[no_mangle]
pub extern "C" fn cn_rust_concept_count() -> i32 {
    CONCEPTS.len() as i32
}

#[no_mangle]
pub extern "C" fn cn_rust_concept_title(index: i32) -> *const c_char {
    card_title(CONCEPTS, index)
}

/// # Safety
/// A non-null sink must refer to the caller's writable document buffers.
#[no_mangle]
pub unsafe extern "C" fn cn_rust_concept_document(index: i32, sink: *mut CnDocSink) {
    let (Some(card), Some(sink)) = (CONCEPTS.get(index as usize), sink.as_mut()) else { return; };
    let figure = match index {
        1 => Some(crate::course_figures::FEEDBACK_SIMPLE_KIND),
        6 => Some(crate::course_figures::NYQUIST_ENCIRCLEMENT_KIND),
        _ => None,
    };
    write_card(card, sink, figure);
}
