//! control_lib 的 C ABI 镜像:容量常量、状态码与全部跨边界结构体。
//!
//! 字段顺序与类型必须与 `driver/control_native/include/control_lib.h`
//! 逐项一致;`driver/tests/test_abi_layout.c` 经 ffi 探针锁死 sizeof。
//! 五个 Mason 相关容量在 `embedded-trim` feature 下取固件裁剪值,与
//! keil_project/CMakeLists.txt 传入 C 编译的 CLIB_MAX_* 宏同步。

use core::ffi::c_int;

/* --- 容量上限(与 control_lib.h 逐项对应) --- */
pub const CLIB_MAX_ORDER: usize = 12; // 劳斯多项式阶次 1..=12(VM 上限)
pub const CLIB_MAX_TABLE_ROWS: usize = 13; // order + 1 行
pub const CLIB_MAX_TABLE_COLS: usize = 7; // (order + 2) / 2 列
pub const CLIB_MAX_N: usize = 8; // 状态空间阶次
pub const CLIB_MAX_PZ: usize = 24; // 根轨迹极点/零点数
pub const CLIB_MAX_DEG: usize = 12; // 传递函数多项式阶次
#[cfg(not(feature = "embedded-trim"))]
pub const CLIB_MAX_NODES: usize = 12; // Mason 信号流图节点
#[cfg(feature = "embedded-trim")]
pub const CLIB_MAX_NODES: usize = 10;
#[cfg(not(feature = "embedded-trim"))]
pub const CLIB_MAX_EDGES: usize = 32; // Mason 边
#[cfg(feature = "embedded-trim")]
pub const CLIB_MAX_EDGES: usize = 24;
#[cfg(not(feature = "embedded-trim"))]
pub const CLIB_MAX_PATHS: usize = 64; // Mason 前向通路
#[cfg(feature = "embedded-trim")]
pub const CLIB_MAX_PATHS: usize = 16;
#[cfg(not(feature = "embedded-trim"))]
pub const CLIB_MAX_LOOPS: usize = 64; // Mason 回路
#[cfg(feature = "embedded-trim")]
pub const CLIB_MAX_LOOPS: usize = 16;
pub const CLIB_MAX_NT_ORDER: usize = 8; // 非接触回路子集的最大阶
#[cfg(not(feature = "embedded-trim"))]
pub const CLIB_MAX_TERMS: usize = 128; // 非接触回路子集项数
#[cfg(feature = "embedded-trim")]
pub const CLIB_MAX_TERMS: usize = 32;
pub const CLIB_MAX_INTERVALS: usize = 16; // 劳斯参量 K 稳定区间
pub const CLIB_MAX_ASYMPTOTES: usize = 24; // 根轨迹渐近线角
pub const CLIB_MAX_SEGMENTS: usize = 12; // 实轴根轨迹段

/* --- 状态码(镜像 VM 状态字) --- */
pub const CLIB_STATUS_OK: c_int = 1; // 结果有效
pub const CLIB_STATUS_INFINITE: c_int = 2; // 稳态误差无穷大
pub const CLIB_STATUS_INVALID: c_int = -1; // 非法输入/定义域
pub const CLIB_STATUS_DIVERGED: c_int = -2; // 迭代不收敛
pub const CLIB_STATUS_SINGULAR: c_int = -3; // 不可对角化/奇异
pub const CLIB_STATUS_OVERFLOW: c_int = -4; // 容量溢出

#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct ClbCplx {
    pub re: f64,
    pub im: f64,
}

impl ClbCplx {
    pub const fn new(re: f64, im: f64) -> Self {
        Self { re, im }
    }
}

/* --- 劳斯(ClibRouthResult:固定系数全表过程输出) --- */
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct ClbRouthResult {
    pub order: c_int,
    pub row_count: c_int, // order + 1
    pub col_count: c_int, // (order + 2) / 2,行内零填充
    pub table: [[f64; CLIB_MAX_TABLE_COLS]; CLIB_MAX_TABLE_ROWS],
    pub first_column: [f64; CLIB_MAX_TABLE_ROWS], // 按构建原样
    pub sign_changes: c_int,                      // 右半平面根数
    pub stable: c_int,                            // 1 = 渐近稳定
    pub zero_row: c_int,                          // 1 = 出现全零行
    pub zero_row_index: c_int,                    // 首个全零行行号,-1
    pub epsilon_substituted: c_int, // 1 = epsilon=1e-10 替换过主元
    pub epsilon_row: c_int,         // 使用 epsilon 的行号,-1
}

/* 参量 K 扫描:coeff_i(K) = offset_i + slope_i * K(降幂)。 */
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct ClbRouthIntervals {
    pub interval_count: c_int,
    pub lo: [f64; CLIB_MAX_INTERVALS],
    pub hi: [f64; CLIB_MAX_INTERVALS],
    pub sample_count: c_int,
}

/* 临界增益与振荡频率。 */
#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct ClbRouthCritical {
    pub k_critical: f64,
    pub omega: f64,
    pub omega_component: c_int, // 0 = 对虚部二分,1 = 对实部
}

/* --- 时域(二阶系统指标) --- */
#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct ClbTimeMetrics {
    pub zeta: f64,
    pub wn: f64,
    pub underdamped: c_int, // zeta < 1
    pub mp_percent: f64,    // 100 exp(-zeta pi / sqrt(1-zeta^2)),否则 0
    pub tp: f64,            // pi / (wn sqrt(1-zeta^2)),否则 0
    pub ts: f64,            // 4 / (zeta wn)(2% 准则)
}

/* --- 稳态误差 --- */
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct ClbErrorConstants {
    pub system_type: c_int, // L 的自由积分环节数
    pub kp: f64,            // 位置误差常数
    pub kv: f64,            // 速度误差常数
    pub ka: f64,            // 加速度误差常数
    pub kp_infinite: c_int,
    pub kv_infinite: c_int,
    pub ka_infinite: c_int,
    /* 阶数等于系统型的 K:L 最低阶非零系数之比(VM "kp" 输出槽,
     * 如 I 型回路的 Kv)。L 含纯微分环节时为无穷。 */
    pub k_type: f64,
    pub k_type_infinite: c_int,
}

#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct ClbSteadyResult {
    pub constants: ClbErrorConstants,
    pub ess: f64,             // 总稳态误差
    pub ess_step: f64,        // 阶跃分量(复合输入)
    pub ess_ramp: f64,        // 斜坡分量
    pub ess_parabola: f64,    // 抛物线分量
    pub component_infinite: c_int, // 任一分量发散
}

/* --- 根轨迹 --- */
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct ClbRootAsymptotes {
    pub pole_count: c_int,
    pub zero_count: c_int,
    pub pole_sum_re: f64, // Σp、Σz(虚部抵消)
    pub zero_sum_re: f64,
    pub asymptote_count: c_int, // n - m
    pub centroid: f64,          // (Σp - Σz)/(n - m)
    pub angles_deg: [f64; CLIB_MAX_ASYMPTOTES], // (2k+1)180/(n-m)
    pub segment_count: c_int,   // 实轴根轨迹段数
    pub segment_lo: [f64; CLIB_MAX_SEGMENTS],
    pub segment_hi: [f64; CLIB_MAX_SEGMENTS],
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct ClbRootBreakaway {
    pub d: f64,    // dK/ds = 0 的分离点
    pub k: f64,    // K = -N(d)/D(d)
    pub dkds: f64, // Σ1/(s-p) - Σ1/(s-z) 残差(≈0)
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct ClbRootCrossing {
    pub omega: f64, // 穿越频率
    pub k: f64,     // 穿越处 K = -Re(N(jw)/D(jw))
    pub ratio_re: f64,
    pub ratio_im: f64, // N(jw)/D(jw) 分量
}

#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct ClbRootAngle {
    pub angle_deg: f64, // 折叠到 (-180, 180]
    pub base: f64,      // 180(公式基项)
    pub zero_angles: [f64; CLIB_MAX_PZ], // Σ∠(p - z) 贡献
    pub pole_angles: [f64; CLIB_MAX_PZ], // Σ∠(p - q) 贡献
    pub zero_angle_count: c_int,
    pub pole_angle_count: c_int,
}

/* 三个实极点 s(s+a)(s+b):闭式分离点对与 K。 */
#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct ClbRootThreeReal {
    pub d1: f64, // (-(a+b) ± sqrt(a^2-ab+b^2))/3
    pub d2: f64,
    pub k: f64, // -d1 (d1+a) (d1+b)
}

/* --- 幅值/相角裕度 --- */
#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct ClbMarginGain {
    pub omega_pc: f64, // 相角穿越频率
    pub l_re: f64,
    pub l_im: f64, // K·L(jω_pc)
    pub gm_ratio: f64, // 1 / |Re L|
    pub gm_db: f64,    // 20 log10 GM
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct ClbMarginPhase {
    pub omega_gc: f64, // 增益穿越频率
    pub l_re: f64,
    pub l_im: f64, // K·L(jω_gc)
    pub phase_deg: f64, // 折叠到 (-360, 0]
    pub pm_deg: f64,    // 180 + phase
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct ClbMarginKmax {
    pub omega: f64, // 达到目标 PM 的频率
    pub k_max: f64, // 1 / |L1(jω)|
    pub target_pm_deg: f64,
    pub l1_re: f64,
    pub l1_im: f64,
}

/* 积分器 + 滞后网络峰值设计。 */
#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct ClbMarginIntLag {
    pub x: f64, // sqrt((sqrt(T^4+4w^2)-T^2)/2)
    pub phi_deg: f64,
    pub phase_deg: f64, // 90 - phi_deg
}

/* 超前校正(alpha, T)。 */
#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct ClbMarginLead {
    pub omega_m: f64, // 1 / (T sqrt(alpha))
    pub phi_m_deg: f64,
}

/* --- Mason 增益公式 --- */
#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct ClbEdge {
    pub from: c_int,
    pub to: c_int,
    pub gain: f64,
}

#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct ClbMasonPath {
    pub gain: f64,
    pub node_count: c_int,
    pub nodes: [c_int; CLIB_MAX_NODES], // 有序访问表
    pub edge_count: c_int,
    pub edges: [c_int; CLIB_MAX_NODES], // 沿路径的边索引
    pub node_mask: u32,
    pub delta_k: f64, // 该通路的余因子
}

#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct ClbMasonLoop {
    pub gain: f64,
    pub node_count: c_int,
    pub nodes: [c_int; CLIB_MAX_NODES], // 规范(最小节点起)回路
    pub node_mask: u32,
}

#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct ClbMasonTerm {
    pub order: c_int, // 集合内回路数
    pub loop_idx: [c_int; CLIB_MAX_NT_ORDER],
    pub product: f64, // Π L_i
}

#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct ClbMasonResult {
    pub path_count: c_int,
    pub paths: [ClbMasonPath; CLIB_MAX_PATHS],
    pub loop_count: c_int,
    pub loops: [ClbMasonLoop; CLIB_MAX_LOOPS],
    pub term_count: c_int, // 全部阶的非接触子集
    pub terms: [ClbMasonTerm; CLIB_MAX_TERMS],
    pub delta: f64,      // 1 - ΣL + ΣLL - ...
    pub numerator: f64,  // Σ Pk Δk
    pub transfer: f64,   // numerator / delta
    pub has_transfer: c_int, // delta == 0 时为 0
}

/* 嵌套反馈结构。 */
#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct ClbMasonNested {
    pub inner: f64,
    pub o1: f64,
    pub o2: f64,
    pub o3: f64,
}

/* --- 状态空间 --- */
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct ClbCtrlResult {
    pub order: c_int,
    pub q: [f64; CLIB_MAX_N * CLIB_MAX_N], // 列 k = A^k B,行主序
    pub rank: c_int,
    pub controllable: c_int,
}

#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct ClbObsResult {
    pub order: c_int,
    pub q: [f64; CLIB_MAX_N * CLIB_MAX_N], // 行 k = C A^k
    pub rank: c_int,
    pub observable: c_int,
}

#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct ClbTransferResult {
    pub order: c_int,
    pub den_desc: [f64; CLIB_MAX_N + 1], // 单位首一特征多项式,降幂
    pub num_desc: [f64; CLIB_MAX_N + 1], // 降幂,与 den 对齐
}

#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct ClbEigenResult {
    pub order: c_int,
    pub char_poly_desc: [f64; CLIB_MAX_N + 1],
    pub eig_re: [f64; CLIB_MAX_N],
    pub eig_im: [f64; CLIB_MAX_N],
    /* 第 k 个特征向量占行 [k*order, k*order+order),
     * 即 V[row][k] = 向量 k 的 row 分量(VM 布局)。 */
    pub vec_re: [f64; CLIB_MAX_N * CLIB_MAX_N],
    pub vec_im: [f64; CLIB_MAX_N * CLIB_MAX_N],
}
