/* control_lib - portable control-algorithms library.
 *
 * C11, freestanding-friendly: only <stdint.h>, <stddef.h>, <math.h>.
 * No dynamic allocation, no global mutable state, fully reentrant: every
 * workspace/buffer is supplied by the caller.  The numerical semantics are
 * ported 1:1 from the verified VM assembly
 * extension_sdk/examples/ControlHomework/control_core.asm (152-case
 * independent baseline suite, 1e-6 relative tolerance).
 *
 * Conventions
 * -----------
 * * Polynomial coefficient arrays are ASCENDING (index = power of s),
 *   matching the VM RAM input layout used by the baseline suite.  The
 *   Routh routines take DESCENDING a_n..a_0 (VM layout at RAM 256).
 * * Every entry point returns a status code; result fields are valid only
 *   when CLIB_STATUS_OK is returned.
 * * "Process output" structs expose the intermediate steps an
 *   undergraduate homework solution needs (full Routh rows, enumerated
 *   forward paths/loops, error constants, ...).  Numeric values are plain
 *   doubles; short text tokens for the 192x64 document view are produced
 *   by the clib_fmt_* helpers (labels/Chinese text live in the UI).
 */

#ifndef CONTROL_LIB_H
#define CONTROL_LIB_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* Capacity limits (fixed-size, caller-owned storage)                  */
/* ------------------------------------------------------------------ */
#ifndef CLIB_MAX_ORDER
#define CLIB_MAX_ORDER 12
#endif      /* Routh polynomial order (1..12, VM limit) */
#define CLIB_MAX_TABLE_ROWS 13 /* order + 1 Routh rows                    */
#define CLIB_MAX_TABLE_COLS 7  /* (order + 2) / 2 Routh columns           */
#define CLIB_MAX_N 8           /* state-space order                       */
#ifndef CLIB_MAX_PZ
#define CLIB_MAX_PZ 24
#endif         /* root-locus poles / zeros                */
#define CLIB_MAX_DEG 12        /* transfer-function polynomial degree     */
#ifndef CLIB_MAX_NODES
#define CLIB_MAX_NODES 12
#endif      /* Mason signal-flow graph nodes           */
#ifndef CLIB_MAX_EDGES
#define CLIB_MAX_EDGES 32
#endif      /* Mason edges                             */
#ifndef CLIB_MAX_PATHS
#define CLIB_MAX_PATHS 64
#endif      /* Mason forward paths                     */
#ifndef CLIB_MAX_LOOPS
#define CLIB_MAX_LOOPS 64
#endif      /* Mason loops                             */
#ifndef CLIB_MAX_NT_ORDER
#define CLIB_MAX_NT_ORDER 8
#endif    /* max order of non-touching loop subsets  */
#ifndef CLIB_MAX_TERMS
#define CLIB_MAX_TERMS 128
#endif     /* non-touching loop subset terms          */
#define CLIB_MAX_INTERVALS 16  /* Routh parametric-K stable intervals     */
#define CLIB_MAX_ASYMPTOTES 24 /* root-locus asymptote angles            */
#define CLIB_MAX_SEGMENTS 12   /* root-locus real-axis segments           */

/* ------------------------------------------------------------------ */
/* Status codes (mirror the VM status word at RAM 48)                  */
/* ------------------------------------------------------------------ */
enum {
    CLIB_STATUS_OK = 1,        /* result valid                           */
    CLIB_STATUS_INFINITE = 2,  /* steady-state error is infinite          */
    CLIB_STATUS_INVALID = -1,  /* invalid input / domain                  */
    CLIB_STATUS_DIVERGED = -2, /* iteration did not converge              */
    CLIB_STATUS_SINGULAR = -3, /* not diagonalizable / singular           */
    CLIB_STATUS_OVERFLOW = -4  /* capacity overflow                       */
};

typedef struct {
    double re;
    double im;
} clib_cplx_t;

/* Explicit equation methods 0..7; args always contains three finite doubles.
 * 0 ax+b=c, 1 Mp%->zeta, 2 zeta,tp->wn, 3 zeta,ts2->wn (approx),
 * 4 step amplitude,final output->DC gain, 5 corner omega->T,
 * 6 mass,stiffness->wn, 7 mass,damping,stiffness->zeta. */
int clib_parameter_solve(int method, const double *args, double *value);
int clib_second_order_response(double zeta, double wn, double t, double *value);
typedef struct {
    double wn, first, second, third;
    int regime;
} clib_step_response_t;
/* Evaluate only after preparation has returned CLIB_STATUS_OK. */
int clib_step_response_prepare(double zeta, double wn, clib_step_response_t *response);
int clib_step_response_value(const clib_step_response_t *response, double t, double *value);
int clib_feedback_nested(const double *args, double *out_three);
int clib_pz_polynomial(const clib_cplx_t *roots, int count, double *coeff_ascending);
int clib_polynomial_roots(const double *coeff_ascending, int degree, clib_cplx_t *roots);
typedef struct {
    clib_cplx_t directions[CLIB_MAX_DEG];
    int degree;
} clib_root_workspace_t;
/* Start with workspace = {0}; it can be reused for any polynomial degree. */
int clib_polynomial_roots_cached(const double *coeff_ascending, int degree,
                                 clib_cplx_t *roots, clib_root_workspace_t *workspace);

/* ------------------------------------------------------------------ */
/* Formatting helpers (numeric/text tokens only; UI owns Chinese)      */
/* ------------------------------------------------------------------ */

/* Render value with %.6g into buf, NUL-terminated; returns buf. */
char *clib_fmt_double(char *buf, size_t cap, double value);

/* Render "re+imi" (sign of imaginary part chosen automatically). */
char *clib_fmt_complex(char *buf, size_t cap, double re, double im);

/* Render an ascending-coefficient polynomial, e.g. "1+2s+s^2"
 * (coeff[0] is the constant term; zero polynomial renders "0"). */
char *clib_fmt_poly_asc(char *buf, size_t cap, const double *coeff,
                        int degree);

/* Render a descending-coefficient polynomial, e.g. "s^2+2s+1". */
char *clib_fmt_poly_desc(char *buf, size_t cap, const double *coeff,
                         int degree);

/* ------------------------------------------------------------------ */
/* Category 0: Routh stability                                         */
/* ------------------------------------------------------------------ */

/* Full Routh process output for a fixed coefficient set
 * (descending a_n..a_0, order 1..12). */
typedef struct {
    int order;
    int row_count; /* order + 1                                   */
    int col_count; /* (order + 2) / 2, rows zero-padded           */
    double table[CLIB_MAX_TABLE_ROWS][CLIB_MAX_TABLE_COLS];
    double first_column[CLIB_MAX_TABLE_ROWS]; /* as built          */
    int sign_changes;                          /* RHP roots        */
    int stable;      /* 1 = asymptotically stable                  */
    int zero_row;    /* 1 = an all-zero row occurred               */
    int zero_row_index;      /* row index of first zero row, -1    */
    int epsilon_substituted; /* 1 = epsilon=1e-10 replaced a pivot */
    int epsilon_row;         /* row where epsilon was used, -1     */
} clib_routh_result_t;

/* Negative feedback characteristic Dg*Dh+Ng*Nh, ascending coefficients.
 * Strict stability only; no hidden unstable cancellation is accepted. */
int clib_feedback_stability(const double *ng, int nd, const double *dg, int dd,
    const double *nh, int hn, const double *dh, int hd, clib_routh_result_t *scratch);

int clib_routh_table(const double *coeff_desc, int order,
                     clib_routh_result_t *out);

/* Parametric K sweep: coeff_i(K) = offset_i + slope_i * K (descending).
 * Samples the domain [k_lo, k_hi] with `steps` intervals (16..4095),
 * bisects each stability transition (64 bisection steps, as in the VM)
 * and reports the stable K intervals. */
typedef struct {
    int interval_count;
    double lo[CLIB_MAX_INTERVALS];
    double hi[CLIB_MAX_INTERVALS];
    int sample_count;
} clib_routh_intervals_t;

int clib_routh_parameter_sweep(const double *offset_desc,
                               const double *slope_desc, int order,
                               double k_lo, double k_hi, int steps,
                               clib_routh_intervals_t *out);
/* Orders 1..4: isolate real roots of Hurwitz determinant polynomials in K.
 * Results are open intervals intersected with the supplied domain. */
int clib_routh_parameter_exact(const double *offset_desc,
                              const double *slope_desc, int order,
                              double k_lo, double k_hi, clib_routh_intervals_t *out);

/* Critical gain and oscillation frequency: bisect K inside a
 * stable/unstable bracket, then bisect Im p(jw)=0 (falling back to
 * Re p(jw)=0) over [w_lo, w_hi] with the critical coefficients. */
typedef struct {
    double k_critical;
    double omega;
    int omega_component; /* 0 = imaginary bisected, 1 = real       */
} clib_routh_critical_t;

int clib_routh_critical(const double *offset_desc, const double *slope_desc,
                        int order, double k_lo, double k_hi, double w_lo,
                        double w_hi, clib_routh_critical_t *out);

/* Specialized cubic design helper s^3 + a s^2 + b s + K: product a*b.
 * Requires finite a>0, b>0; then asymptotic stability requires 0<K<a*b. */
int clib_routh_cubic_parameter(double a, double b, double *product);

/* ------------------------------------------------------------------ */
/* Category 1: time domain                                             */
/* ------------------------------------------------------------------ */

typedef struct {
    double zeta;
    double wn;
    int underdamped;    /* zeta < 1                                  */
    double mp_percent;  /* 100 exp(-zeta pi / sqrt(1-zeta^2)), else 0 */
    double tp;          /* pi / (wn sqrt(1-zeta^2)), else 0          */
    double ts;          /* 4 / (zeta wn) (2% criterion)              */
} clib_time_metrics_t;

/* (zeta, wn) -> Mp%, ts. Requires 0 <= zeta < 1, wn > 0. */
int clib_time_from_zeta_wn(double zeta, double wn,
                           clib_time_metrics_t *out);

/* Overshoot percent -> minimum damping ratio. Requires 0 < mp < 100. */
int clib_time_zeta_from_mp(double mp_percent, double *zeta);

/* Canonical plant s^2 + (a + K tau) s + K: (K, a, zeta) -> (tau, wn). */
int clib_time_canonical(double gain, double a, double zeta, double *tau,
                        double *wn);

/* Dominant pole -sigma +- jw -> (zeta, wn). */
int clib_time_from_pole(double pole_re, double pole_im, double *zeta,
                        double *wn);

/* Characteristic s^2 + a2 s + wn^2 (a1 carried for display) ->
 * full metric set, zeta = a2 / (2 wn). */
int clib_time_full(double a1, double a2, double wn2,
                   clib_time_metrics_t *out);

/* ------------------------------------------------------------------ */
/* Category 2: steady-state errors                                     */
/* ------------------------------------------------------------------ */

/* Error constants of the loop transmission L = Ng Dh / (Dg Dh):
 * finite/infinite tracked with a per-constant flag (0 finite, 1 inf). */
typedef struct {
    int system_type;      /* #free integrators of L                  */
    double kp;            /* position error constant Kp              */
    double kv;            /* velocity error constant Kv              */
    double ka;            /* acceleration error constant Ka          */
    int kp_infinite, kv_infinite, ka_infinite;
    /* K of order = system type: ratio of the lowest-order nonzero
     * coefficients of L (the VM "kp" output slot, e.g. Kv for a
     * type-1 loop).  Infinite when L has a pure differentiator. */
    double k_type;
    int k_type_infinite;
} clib_error_constants_t;

typedef struct {
    clib_error_constants_t constants;
    double ess;           /* total steady-state error                */
    double ess_step;      /* step component (composite inputs)       */
    double ess_ramp;      /* ramp component                          */
    double ess_parabola;  /* parabolic component                     */
    int component_infinite; /* any component diverged               */
} clib_steady_result_t;

/* Standard unity-feedback G = num/den (ascending), test signal
 * q = 0 (step), 1 (ramp), 2 (parabola), amplitude amp.
 * Final value theorem on E/R = D/(D+N). */
int clib_steady_typical(const double *num, int num_deg, const double *den,
                        int den_deg, int q, double amp,
                        clib_steady_result_t *out);

/* Composite input r(t) = a0 + a1 t + a2 t^2. */
int clib_steady_composite(const double *num, int num_deg, const double *den,
                          int den_deg, double a0, double a1, double a2,
                          clib_steady_result_t *out);

/* General loop G = Ng/Dg, H = Nh/Dh with reference input.
 * error_def 0: tracking error E = R - Y (numerator DgDh+NgNh-NgDh);
 * error_def 1: comparator error E = R - H*Y (numerator DgDh).
 * Legacy constants describe G alone, not G*H; use the explicit error ratio
 * for non-unity feedback. The worked-solution UI checks stability first. */
int clib_steady_reference(const double *g_num, int g_num_deg,
                          const double *g_den, int g_den_deg,
                          const double *h_num, int h_num_deg,
                          const double *h_den, int h_den_deg,
                          int error_def, int q, double amp,
                          clib_steady_result_t *out);

/* Disturbance rejection. disturb_pos 0: at the plant input
 * (numerator -NgDh / -NgNh), disturb_pos 1: at the plant output
 * (numerator -DgDh / -DgNh), selected by error_def. Step input. */
int clib_steady_disturbance(const double *g_num, int g_num_deg,
                            const double *g_den, int g_den_deg,
                            const double *h_num, int h_num_deg,
                            const double *h_den, int h_den_deg,
                            int error_def, int disturb_pos, double amp,
                            clib_steady_result_t *out);

/* Type-1 design: ess = a/(b c), then required input e/(a/(b c)). */
int clib_steady_type_one_design(double a, double b, double c, double e,
                                double *ess, double *required_input);

/* ------------------------------------------------------------------ */
/* Category 3: root locus                                              */
/* ------------------------------------------------------------------ */

typedef struct {
    int pole_count, zero_count;
    double pole_sum_re, zero_sum_re;   /* Σp, Σz (imaginary cancels)   */
    int asymptote_count;               /* n - m                        */
    double centroid;                   /* (Σp - Σz)/(n - m)            */
    double angles_deg[CLIB_MAX_ASYMPTOTES]; /* (2k+1)180/(n-m)         */
    int segment_count;                 /* real-axis locus segments     */
    double segment_lo[CLIB_MAX_SEGMENTS];
    double segment_hi[CLIB_MAX_SEGMENTS];
} clib_root_asymptotes_t;

int clib_root_asymptotes(const clib_cplx_t *poles, int pole_count,
                         const clib_cplx_t *zeros, int zero_count,
                         clib_root_asymptotes_t *out);

typedef struct {
    double d;        /* breakaway point from dK/ds = 0               */
    double k;        /* K = -N(d)/D(d)                               */
    double dkds;     /* residual of Σ1/(s-p) - Σ1/(s-z) (~0)         */
} clib_root_breakaway_t;

/* Bisection of Σ1/(s-p) - Σ1/(s-z) over the real bracket [lo, hi]. */
int clib_root_breakaway(const clib_cplx_t *poles, int pole_count,
                        const clib_cplx_t *zeros, int zero_count,
                        double lo, double hi, clib_root_breakaway_t *out);

typedef struct {
    double omega;    /* crossing frequency                           */
    double k;        /* K = -Re(N(jw)/D(jw)) at the crossing         */
    double ratio_re, ratio_im; /* N(jw)/D(jw) components             */
} clib_root_crossing_t;

/* Imaginary-axis crossing: bisection of Im(N(jw)/D(jw)) over [lo, hi]. */
int clib_root_crossing(const clib_cplx_t *poles, int pole_count,
                       const clib_cplx_t *zeros, int zero_count,
                       double lo, double hi, clib_root_crossing_t *out);

typedef struct {
    double angle_deg;   /* wrapped to (-180, 180]                    */
    double base;        /* 180 (formula base term)                   */
    double zero_angles[CLIB_MAX_PZ]; /* Σ∠(p - z) contributions      */
    double pole_angles[CLIB_MAX_PZ]; /* Σ∠(p - q) contributions      */
    int zero_angle_count, pole_angle_count;
} clib_root_angle_t;

/* Departure angle from poles[selected] (kind 0) or arrival angle at
 * zeros[selected] (kind 1). */
int clib_root_angle(const clib_cplx_t *poles, int pole_count,
                    const clib_cplx_t *zeros, int zero_count, int selected,
                    int kind, clib_root_angle_t *out);

/* Three real poles s(s+a)(s+b): closed-form breakaway pair and K. */
typedef struct {
    double d1, d2;    /* (-(a+b) ± sqrt(a^2-ab+b^2))/3               */
    double k;         /* -d1 (d1+a) (d1+b)                           */
} clib_root_three_real_t;

int clib_root_three_real(double a, double b, clib_root_three_real_t *out);

/* ------------------------------------------------------------------ */
/* Category 4: gain / phase margins                                    */
/* ------------------------------------------------------------------ */

/* Loop gain L(jw) = gain * Π(s - z) / Π(s - p), s = jw. */
clib_cplx_t clib_margin_loop_gain(const clib_cplx_t *poles, int pole_count,
                                  const clib_cplx_t *zeros, int zero_count,
                                  double omega, double gain);

typedef struct {
    double omega_pc;      /* phase crossing frequency                */
    double l_re, l_im;    /* K·L(jω_pc)                              */
    double gm_ratio;      /* 1 / |Re L|                              */
    double gm_db;         /* 20 log10 GM                             */
} clib_margin_gain_t;

/* Gain margin: bisect Im L(jw, gain=1) over [lo, hi]. */
int clib_margin_gain(const clib_cplx_t *poles, int pole_count,
                     const clib_cplx_t *zeros, int zero_count, double gain,
                     double lo, double hi, clib_margin_gain_t *out);

typedef struct {
    double omega_gc;      /* gain crossing frequency                 */
    double l_re, l_im;    /* K·L(jω_gc)                              */
    double phase_deg;     /* wrapped to (-360, 0]                    */
    double pm_deg;        /* 180 + phase                             */
} clib_margin_phase_t;

/* Phase margin: bisect |K·L| - 1 over [lo, hi]. */
int clib_margin_phase(const clib_cplx_t *poles, int pole_count,
                      const clib_cplx_t *zeros, int zero_count, double gain,
                      double lo, double hi, clib_margin_phase_t *out);

typedef struct {
    double omega;     /* frequency where the target PM is attained   */
    double k_max;     /* 1 / |L1(jω)|                               */
    double target_pm_deg;
    double l1_re, l1_im;
} clib_margin_kmax_t;

/* Maximum gain for a target phase margin: bisect
 * Im(L1 e^{j(PM-180)}) = 0 over [lo, hi]. */
int clib_margin_kmax(const clib_cplx_t *poles, int pole_count,
                     double target_pm_deg, double lo, double hi,
                     clib_margin_kmax_t *out);

/* Integrator + lag network peak design. */
typedef struct {
    double x;          /* sqrt((sqrt(T^4+4w^2)-T^2)/2)              */
    double phi_deg;    /* atan2(x, T) in degrees                    */
    double phase_deg;  /* 90 - phi_deg                              */
} clib_margin_int_lag_t;

int clib_margin_integrator_lag(double omega_in, double t,
                               clib_margin_int_lag_t *out);

/* Lead compensator (alpha, T). */
typedef struct {
    double omega_m;    /* 1 / (T sqrt(alpha))                       */
    double phi_m_deg;  /* atan2(alpha-1, 2 sqrt(alpha)) in degrees  */
} clib_margin_lead_t;

int clib_margin_lead(double alpha, double t, clib_margin_lead_t *out);

/* ------------------------------------------------------------------ */
/* Category 5: Mason's gain rule                                       */
/* ------------------------------------------------------------------ */

typedef struct {
    int from, to;
    double gain;
} clib_edge_t;

typedef struct {
    double gain;
    int node_count;
    int nodes[CLIB_MAX_NODES];       /* ordered visit list            */
    int edge_count;
    int edges[CLIB_MAX_NODES];       /* edge indices along the path   */
    uint32_t node_mask;
    double delta_k;                  /* cofactor of this path         */
} clib_mason_path_t;

typedef struct {
    double gain;
    int node_count;
    int nodes[CLIB_MAX_NODES];       /* canonical (minimal-node) cycle*/
    uint32_t node_mask;
} clib_mason_loop_t;

typedef struct {
    int order;                                    /* k loops in set  */
    int loop_idx[CLIB_MAX_NT_ORDER];
    double product;                               /* Π L_i           */
} clib_mason_term_t;

typedef struct {
    int path_count;
    clib_mason_path_t paths[CLIB_MAX_PATHS];
    int loop_count;
    clib_mason_loop_t loops[CLIB_MAX_LOOPS];
    int term_count;                  /* non-touching subsets, all k   */
    clib_mason_term_t terms[CLIB_MAX_TERMS];
    double delta;                    /* 1 - ΣL + ΣLL - ...            */
    double numerator;                /* Σ Pk Δk                       */
    double transfer;                 /* numerator / delta             */
    int has_transfer;                /* 0 when delta == 0             */
} clib_mason_result_t;

int clib_mason(int node_count, int source, int sink, const clib_edge_t *edges,
               int edge_count, clib_mason_result_t *out);

/* Historical numeric expression retained for ABI/baseline compatibility;
 * not a closed-loop reduction. The UI uses clib_feedback_nested.
 * Gains G1,G2,G3 / H1,H2,H3:
 * outputs o1 = G1 H1, inner = H2 + H1 H3, o2 = G2 + inner,
 * o3 = G2 inner + G3 G1 H1. */
typedef struct {
    double inner;
    double o1, o2, o3;
} clib_mason_nested_t;

int clib_mason_nested(double g1, double g2, double h1, double h2, double g3,
                      double h3, clib_mason_nested_t *out);

/* ------------------------------------------------------------------ */
/* Category 6: state space                                             */
/* ------------------------------------------------------------------ */

/* Controllability Q = [B AB ... A^{n-1}B] (column k = A^k B),
 * row-major storage, plus Gaussian-elimination rank. */
typedef struct {
    int order;
    double q[CLIB_MAX_N * CLIB_MAX_N];
    int rank;
    int controllable;
} clib_ctrl_result_t;

int clib_controllability(const double *a_row_major, int order,
                         const double *b, clib_ctrl_result_t *out);

/* Observability Q = [C; CA; ... CA^{n-1}] (row k = C A^k). */
typedef struct {
    int order;
    double q[CLIB_MAX_N * CLIB_MAX_N];
    int rank;
    int observable;
} clib_obs_result_t;

int clib_observability(const double *a_row_major, int order,
                       const double *c, clib_obs_result_t *out);

/* Transfer function G(s) = C (sI - A)^-1 B + D via Faddeev-LeVerrier. */
typedef struct {
    int order;
    double den_desc[CLIB_MAX_N + 1]; /* monic char. poly, descending  */
    double num_desc[CLIB_MAX_N + 1]; /* descending, aligned to den    */
} clib_transfer_result_t;

int clib_transfer_function(const double *a_row_major, int order,
                           const double *b, const double *c, double d,
                           clib_transfer_result_t *out);

/* Eigenvalues (Faddeev-LeVerrier char. poly + Durand-Kerner, exactly
 * the VM pipeline) and eigenvectors (complex columnwise-pivoted
 * elimination on A - λI, normalized to unit norm). */
typedef struct {
    int order;
    double char_poly_desc[CLIB_MAX_N + 1];
    double eig_re[CLIB_MAX_N], eig_im[CLIB_MAX_N];
    /* eigenvector k occupies rows [k*order, k*order+order),
     * i.e. V[row][k] = component row of vector k (VM layout). */
    double vec_re[CLIB_MAX_N * CLIB_MAX_N];
    double vec_im[CLIB_MAX_N * CLIB_MAX_N];
} clib_eigen_result_t;

int clib_eigen(const double *a_row_major, int order,
               clib_eigen_result_t *out);

/* Course tools. Polynomial arrays use ascending powers, capacity 13.
 * model(): question 2..17, variant 1-based; params follow the course wizard.
 * sizes[0/1] receive numerator/denominator degree. No numerical answers are
 * stored in the model catalogue: responses are computed by generic kernels. */
int clib_course_model(int question, int variant, const double *params, int count,
    double *num, double *den, int *sizes);
int clib_course_frequency(const double *num, int nd, const double *den, int dd,
    double omega, clib_cplx_t *value, double *amplitude, double *phase_deg);
/* Lightweight curve sampling: no phase/amplitude libm work. */
int clib_course_sample(const double *num, int nd, const double *den, int dd,
    double omega, clib_cplx_t *value);
/* Real finite Nyquist limits at zero and infinity (NaN for infinite limits). */
void clib_course_axis_limits(const double *num, int nd, const double *den, int dd,
    double limits[2]);
/* Resolve a sampled sign change, excluding discontinuities and whole intervals
 * that lie on the real axis. Returns the real coordinate and crossing frequency. */
int clib_course_axis_intersection(const double *num, int nd, const double *den, int dd,
    double lo, double hi, double imag_lo, double imag_hi, double point[2]);
/* Logarithmic plot grid. Caller provides count doubles. Same per-point
 * arithmetic as exp(log(lo)+(log(hi)-log(lo))*i/(total-1)); logs shared. */
int clib_plot_log_grid(double lo, double hi, int first, int count, int total,
    double *output);
/* Closed-loop characteristic D+N, no unstable pole/zero cancellation assumed.
 * OK = strictly stable, DIVERGED = not strictly stable. Caller owns scratch. */
int clib_course_stability(const double *num, int nd, const double *den, int dd,
    clib_routh_result_t *scratch);
/* a2*s²+a1*s+a0, underdamped: wn,zeta,wd,Mp%,tr(0..100%),tp,
 * ts5=3/(zeta*wn),ts2=4/(zeta*wn),N5,N2. Settling times approximate. */
int clib_course_second_order(double a2, double a1, double a0, double *values);
/* Positive K multiplying the constant term of cubic/quartic characteristic.
 * coeff includes zero constant; output is the exact open interval (0, upper). */
int clib_course_k_range(const double *coeff_desc, int degree, double scale,
    double *upper);
int clib_course_design(int kind, double a, double b, double target, double *gain);

#ifdef __cplusplus
}
#endif

#endif /* CONTROL_LIB_H */
