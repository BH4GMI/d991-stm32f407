/* 解答页构造器的 Rust ABI(控制工程原生扩展)。
   只依赖 control_lib.h 里的公开结构,两侧各自编译:
   C 侧负责取字段、提供文档槽位,Rust 侧负责把这一页的文字编排出来。 */
#ifndef D991_CONTROL_DOC_H
#define D991_CONTROL_DOC_H

#include <stdint.h>

#include "control_lib.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 调用方提供的文档槽位(指向 cn_context_t 的 doc 数组,无堆、无所有权转移)。
   text 是 max_lines 条、每条 line_bytes 字节的连续区。 */
typedef struct {
    char *text;
    uint16_t *height;
    uint16_t *width;
    uint8_t *kind;
    uint16_t line_bytes;
    uint16_t max_lines;
    uint16_t count;    /* 进入时是已有条数,返回时是写完的条数 */
    uint8_t overflow;
    uint8_t plot_request; /* 1 = 这页需要阶跃响应图 */
    double plot_zeta;
    double plot_wn;
} cn_doc_sink_t;

int32_t cn_rust_quick_count(void);
const char *cn_rust_quick_title(int32_t index);
void cn_rust_quick_document(int32_t index, cn_doc_sink_t *sink);
int32_t cn_rust_concept_count(void);
const char *cn_rust_concept_title(int32_t index);
void cn_rust_concept_document(int32_t index, cn_doc_sink_t *sink);

/* 劳斯一类的输入:b(s)、m(s) 均按降幂给出。 */
typedef struct {
    int32_t order;
    double constant[CLIB_MAX_ORDER + 1];
    double slope[CLIB_MAX_ORDER + 1];
    double k_lo;
    double k_hi;
    double w_lo;
    double w_hi;
    double a;
    double b;
    clib_routh_result_t *routh; /* 输出:表数据,供 cn_routh_array_source 使用 */
} cn_routh_input_t;

int32_t cn_rust_doc_routh(const cn_routh_input_t *input, int32_t type_index,
                          cn_doc_sink_t *sink);
/* Each descending factor occupies five slots; lengths are 1–5. On success
 * the expanded denominator in input->constant is used for the table. */
int32_t cn_rust_doc_routh_factored(cn_routh_input_t *input,
    const double *factors, const uint8_t *lengths, uint8_t count, cn_doc_sink_t *sink);
/* Course-source Q13/Q14: same exact intervals/endpoints as the worked page. */
int32_t cn_rust_doc_routh_course(const cn_routh_input_t *input, int32_t type_index,
                                 int32_t question, cn_doc_sink_t *sink);
/* On-demand array source: kind 1 numeric, 2 general symbolic, 3 monic cubic. */
uint32_t cn_rust_routh_array_source(const clib_routh_result_t *table,
    int32_t order, uint8_t kind, char *buffer, uint32_t capacity);
/* Parameter table populated from the coefficients. Shifted models use z. */
uint32_t cn_rust_routh_parameter_array_source(const double *constant,
    const double *slope, int32_t order, uint8_t shifted, char *buffer, uint32_t capacity);

/* 稳态误差一类的输入:num/den 为 G,h_num/h_den 为 H,均升幂,degree 已是多项式阶数。 */
typedef struct {
    int32_t num_deg;
    int32_t den_deg;
    int32_t h_num_deg;
    int32_t h_den_deg;
    double num[CLIB_MAX_DEG + 1];
    double den[CLIB_MAX_DEG + 1];
    double h_num[CLIB_MAX_DEG + 1];
    double h_den[CLIB_MAX_DEG + 1];
    int32_t signal;     /* 典型输入 0 阶跃 / 1 斜坡 / 2 抛物线 */
    int32_t reference;  /* 误差定义 0 端部 / 1 比较点 */
    int32_t dist_signal;
    double amp;
    double a0, a1, a2;  /* 复合输入系数 */
    double a, target;   /* I 型设计:对象系数、误差指标 */
    clib_routh_result_t *routh;
    clib_steady_result_t *steady;
} cn_steady_input_t;

int32_t cn_rust_doc_steady(const cn_steady_input_t *input, int32_t type_index,
                           cn_doc_sink_t *sink);
/* Course-source composite error: summary and worked solution share one set
   of stability/error calculations. Existing direct-entry ABI is unchanged. */
int32_t cn_rust_doc_steady_course(const cn_steady_input_t *input, int32_t type_index,
                                  int32_t question, cn_doc_sink_t *sink);
/* Course-source Q10/Q11/Q12: one exact frequency evaluation builds both the
   leading answer and the short calculation basis; coefficients are ascending. */
int32_t cn_rust_course_frequency_document(int32_t question,const double *num,int32_t num_deg,
    const double *den,int32_t den_deg,double omega,cn_doc_sink_t *sink);

/* 时域一类的输入:各分支只用到自己那几个量。 */
typedef struct {
    double zeta;
    double wn;
    double mp;
    double a;
    double b;
    double sigma;
    double wd;
    double gain;
    double pole;
    double target_zeta;
} cn_time_input_t;

int32_t cn_rust_doc_time(const cn_time_input_t *input, int32_t type_index,
                         cn_doc_sink_t *sink);
/* Course-source Q15: summary and worked solution share one time-metrics pass. */
int32_t cn_rust_doc_time_course(const cn_time_input_t *input, int32_t type_index,
                                cn_doc_sink_t *sink);

#define CN_DOC_MAX_PZ 12

/* 根轨迹一类的输入:零极点、搜索区间、角度目标,输出写回调用方的结果结构。 */
typedef struct {
    int32_t pole_count;
    int32_t zero_count;
    clib_cplx_t poles[CN_DOC_MAX_PZ];
    clib_cplx_t zeros[CN_DOC_MAX_PZ];
    double a;
    double b;
    int32_t selected;
    int32_t kind;
    clib_root_asymptotes_t *asym;
    clib_root_breakaway_t *br;
    clib_root_crossing_t *cr;
    clib_root_angle_t *ang;
    clib_root_three_real_t *tr;
} cn_root_input_t;

int32_t cn_rust_doc_root(const cn_root_input_t *input, int32_t type_index,
                         cn_doc_sink_t *sink);

/* 稳定裕度一类的输入:零极点 + 增益/搜索区间(0–2 型),或网络参数(3–4 型)。 */
typedef struct {
    int32_t pole_count;
    int32_t zero_count;
    clib_cplx_t poles[CN_DOC_MAX_PZ];
    clib_cplx_t zeros[CN_DOC_MAX_PZ];
    double gain;
    double lo;
    double hi;
    double a;
    double b;
    double target;
    double plot_gain; /* 输出:3 型页解出的 K_max,供 C 缩放绘图 */
} cn_margin_input_t;

int32_t cn_rust_doc_margin(cn_margin_input_t *input, int32_t type_index,
                           cn_doc_sink_t *sink);

#define CN_DOC_MAX_POLY 13
#define CN_DOC_MAX_EDGES 24

/* 建模一类的输入:信号流图(0)、三级反馈(1)、微分方程(2)。 */
typedef struct {
    int32_t node_count;
    int32_t source;
    int32_t sink_node;
    int32_t edge_count;
    clib_edge_t edges[CN_DOC_MAX_EDGES];
    int32_t input_error; /* 0 = 正常,1 = 节点/边数非法,2 = 支路非法 */
    double nested[6];
    int32_t num_degree;
    int32_t den_degree;
    double num[CN_DOC_MAX_POLY];
    double den[CN_DOC_MAX_POLY];
    clib_mason_result_t *mason;
    int32_t plot_ok; /* 输出:1 = 这一页有伯德图(分母最高次非零) */
} cn_mason_input_t;

int32_t cn_rust_doc_mason(cn_mason_input_t *input, int32_t type_index,
                          cn_doc_sink_t *sink);

#define CN_DOC_MAX_STATE 4

/* 状态空间一类的输入:A 阶次 + B/C/d,结果结构由 Rust 写回调用方。 */
typedef struct {
    int32_t order;
    double a[CN_DOC_MAX_STATE * CN_DOC_MAX_STATE];
    double b[CN_DOC_MAX_STATE];
    double c[CN_DOC_MAX_STATE];
    double d;
    clib_ctrl_result_t *ctrl;
    clib_obs_result_t *obs;
    clib_eigen_result_t *eigen;
    clib_transfer_result_t *tf;
    int32_t plot_ok; /* 输出:1 = 这一页有伯德图 */
} cn_state_input_t;

int32_t cn_rust_doc_state(cn_state_input_t *input, int32_t type_index,
                          cn_doc_sink_t *sink);

/* 课程Q13/Q14：普通稳定范围及Re<-1的完整平移证明。
 * 文档kind 4/5/6分别为Q13、Q14原式、Q14平移式的按需符号表。 */
int32_t cn_rust_doc_course_range(int32_t question, double gain,
    clib_routh_result_t *scratch, cn_doc_sink_t *sink);
/* Q03: static symbol conversion table only; no numerical inputs or outputs. */
int32_t cn_rust_doc_conversion(cn_doc_sink_t *sink);

#ifdef __cplusplus
}
#endif

#endif
