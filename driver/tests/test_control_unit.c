/* Unit tests for control_lib process-output structs, invalid inputs
 * and capacity boundaries.  Routh table expectations are the
 * known-good tables from extension_sdk/examples/ControlHomework/
 * test_control_core.c (VM-verified). */

#include "control_lib.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond)                                                        \
    do {                                                                   \
        ++g_checks;                                                        \
        if (!(cond)) {                                                     \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);\
            ++g_failures;                                                  \
        }                                                                  \
    } while (0)

static int check_close_i;
static void check_close(double actual, double expected, double tol)
{
    if (!(fabs(actual - expected) <= tol * fmax(1.0, fabs(expected)))) {
        fprintf(stderr, "  MISMATCH #%d actual=%.12g expected=%.12g\n",
                check_close_i, actual, expected);
    }
    CHECK(fabs(actual - expected) <= tol * fmax(1.0, fabs(expected)));
    ++check_close_i;
}

/* ----------------------------- Routh ------------------------------ */
static void test_routh_tables(void)
{
    clib_routh_result_t r;

    /* s^3+4s^2+5s+2: stable, classic table */
    {
        static const double coeff[4] = {1.0, 4.0, 5.0, 2.0};
        static const double table[4][2] = {{1.0, 5.0}, {4.0, 2.0},
                                           {4.5, 0.0}, {2.0, 0.0}};
        int i, j;
        CHECK(clib_routh_table(coeff, 3, &r) == CLIB_STATUS_OK);
        CHECK(r.row_count == 4 && r.col_count == 2);
        CHECK(r.stable == 1 && r.sign_changes == 0 && r.zero_row == 0);
        for (i = 0; i < 4; ++i) {
            for (j = 0; j < 2; ++j) {
                check_close(r.table[i][j], table[i][j], 1e-8);
            }
        }
        /* process output: first column preserved */
        check_close(r.first_column[0], 1.0, 1e-12);
        check_close(r.first_column[2], 4.5, 1e-8);
    }
    /* s^3+2s^2+s+2: all-zero row (auxiliary polynomial) */
    {
        static const double coeff[4] = {1.0, 2.0, 1.0, 2.0};
        static const double table[4][2] = {{1.0, 1.0}, {2.0, 2.0},
                                           {4.0, 0.0}, {2.0, 0.0}};
        int i, j;
        CHECK(clib_routh_table(coeff, 3, &r) == CLIB_STATUS_OK);
        CHECK(r.stable == 0);
        CHECK(r.zero_row == 1 && r.zero_row_index == 2);
        CHECK(r.sign_changes == 0);
        for (i = 0; i < 4; ++i) {
            for (j = 0; j < 2; ++j) {
                check_close(r.table[i][j], table[i][j], 1e-8);
            }
        }
    }
    /* unstable: two sign changes -> 2 RHP roots */
    {
        static const double coeff[4] = {1.0, -2.0, 3.0, 4.0};
        static const double table[4][2] = {{1.0, 3.0}, {-2.0, 4.0},
                                           {5.0, 0.0}, {4.0, 0.0}};
        int i, j;
        CHECK(clib_routh_table(coeff, 3, &r) == CLIB_STATUS_OK);
        CHECK(r.stable == 0 && r.sign_changes == 2 && r.zero_row == 0);
        for (i = 0; i < 4; ++i) {
            for (j = 0; j < 2; ++j) {
                check_close(r.table[i][j], table[i][j], 1e-8);
            }
        }
    }
    /* epsilon rule: s^3+0s^2+2s+1 -> first-column 0 replaced by 1e-10 */
    {
        static const double coeff[4] = {1.0, 0.0, 2.0, 1.0};
        CHECK(clib_routh_table(coeff, 3, &r) == CLIB_STATUS_OK);
        CHECK(r.epsilon_substituted == 1 && r.epsilon_row == 1);
        check_close(r.table[1][0], 1e-10, 1e-6);
        check_close(r.table[2][0], -9999999998.0, 1e-12);
        CHECK(r.stable == 0 && r.sign_changes == 2);
    }
}

static void test_routh_parameter_and_critical(void)
{
    /* s^3 + 6s^2 + 8s + K over [-10, 100], 512 samples:
     * stable for 0 < K < 48 (VM-verified interval). */
    static const double offsets[4] = {1.0, 6.0, 8.0, 0.0};
    static const double slopes[4] = {0.0, 0.0, 0.0, 1.0};
    clib_routh_intervals_t iv;
    clib_routh_critical_t crit;
    clib_routh_result_t r;
    static const double coeff[4] = {1.0, 6.0, 8.0, 48.0};

    CHECK(clib_routh_parameter_sweep(offsets, slopes, 3, -10.0, 100.0,
                                      512, &iv) == CLIB_STATUS_OK);
    CHECK(iv.interval_count == 1);
    CHECK(fabs(iv.lo[0]) < 1e-7);
    CHECK(fabs(iv.hi[0] - 48.0) < 1e-7);

    CHECK(clib_routh_critical(offsets, slopes, 3, 1.0, 60.0, 2.0, 4.0,
                              &crit) == CLIB_STATUS_OK);
    CHECK(fabs(crit.k_critical - 48.0) < 1e-7);
    CHECK(fabs(crit.omega - sqrt(8.0)) < 1e-7);

    /* at K = 48 the marginal table has a zero row */
    CHECK(clib_routh_table(coeff, 3, &r) == CLIB_STATUS_OK);
    CHECK(r.zero_row == 1 && r.stable == 0);
}

static void test_routh_invalid(void)
{
    static const double coeff[4] = {1.0, 2.0, 3.0, 4.0};
    clib_routh_result_t r;
    clib_routh_intervals_t iv;
    clib_routh_critical_t crit;
    double p = 0.0;

    CHECK(clib_routh_table(NULL, 3, &r) == CLIB_STATUS_INVALID);
    CHECK(clib_routh_table(coeff, 0, &r) == CLIB_STATUS_INVALID);
    CHECK(clib_routh_table(coeff, 13, &r) == CLIB_STATUS_INVALID);
    CHECK(clib_routh_table(coeff, 3, NULL) == CLIB_STATUS_INVALID);
    CHECK(clib_routh_parameter_sweep(coeff, coeff, 3, 5.0, 1.0, 512,
                                     &iv) == CLIB_STATUS_INVALID);
    CHECK(clib_routh_parameter_sweep(coeff, coeff, 3, -10.0, 10.0, 8,
                                     &iv) == CLIB_STATUS_INVALID);
    /* no transition inside the K bracket */
    CHECK(clib_routh_critical(coeff, coeff, 3, 1.0, 2.0, 2.0, 4.0,
                              &crit) == CLIB_STATUS_INVALID);
    CHECK(clib_routh_cubic_parameter(3.0, 2.0, NULL) ==
          CLIB_STATUS_INVALID);
    CHECK(clib_routh_cubic_parameter(3.0, 2.0, &p) == CLIB_STATUS_OK);
    CHECK(p == 6.0);
    CHECK(clib_routh_cubic_parameter(-2, -3, &p) == CLIB_STATUS_INVALID);
    CHECK(clib_routh_cubic_parameter(0, 3, &p) == CLIB_STATUS_INVALID);
    {
        /* 2s^3+4s^2+2s+K has a marginal pair at K=4, w=1.
           The frequency calculation must retain the leading factor 2. */
        const double offset[] = {2, 4, 2, 0};
        const double slope[] = {0, 0, 0, 1};
        clib_routh_critical_t critical;
        CHECK(clib_routh_critical(offset, slope, 3, 1, 8, 0.1, 2, &critical) == CLIB_STATUS_OK);
        check_close(critical.k_critical, 4, 1e-6);
        check_close(critical.omega, 1, 1e-6);
    }
}

/* --------------------------- steady state ------------------------- */
static void test_steady_process(void)
{
    clib_steady_result_t r;
    /* G = 10/(2s+1): type 0, Kp = 10, ess_step = 1/11 */
    static const double num[1] = {10.0};
    static const double den[2] = {1.0, 2.0};

    CHECK(clib_steady_typical(num, 0, den, 1, 0, 1.0, &r) ==
          CLIB_STATUS_OK);
    CHECK(r.constants.system_type == 0);
    check_close(r.constants.kp, 10.0, 1e-12);
    CHECK(r.constants.kp_infinite == 0);
    check_close(r.ess, 1.0 / 11.0, 1e-12);
    /* ramp: infinite */
    CHECK(clib_steady_typical(num, 0, den, 1, 1, 1.0, &r) ==
          CLIB_STATUS_INFINITE);
    /* type 1: G = 5/(s^2+2s) = 5/(s(s+2)): Kp = inf, Kv = 5/2,
     * ess_ramp = 1/Kv = 0.4, parabolic error infinite */
    {
        static const double n2[1] = {5.0};
        static const double d2[3] = {0.0, 2.0, 1.0};
        CHECK(clib_steady_typical(n2, 0, d2, 2, 1, 1.0, &r) ==
              CLIB_STATUS_OK);
        CHECK(r.constants.system_type == 1);
        CHECK(r.constants.kp_infinite == 1);
        check_close(r.constants.kv, 2.5, 1e-12);
        check_close(r.ess, 0.4, 1e-12);
        CHECK(clib_steady_typical(n2, 0, d2, 2, 2, 1.0, &r) ==
              CLIB_STATUS_INFINITE);
    }
    /* composite: step+ramp on the same type-1 loop */
    {
        static const double n2[1] = {5.0};
        static const double d2[3] = {0.0, 2.0, 1.0};
        CHECK(clib_steady_composite(n2, 0, d2, 2, 1.0, 2.0, 0.0, &r) ==
              CLIB_STATUS_OK);
        check_close(r.ess_step, 0.0, 1e-12);
        check_close(r.ess_ramp, 0.8, 1e-12);
        check_close(r.ess, 0.8, 1e-12);
    }
    /* invalid: zero closed-loop denominator (G = -1) */
    {
        static const double n3[1] = {-1.0};
        static const double d3[1] = {1.0};
        CHECK(clib_steady_typical(n3, 0, d3, 0, 0, 1.0, &r) ==
              CLIB_STATUS_INVALID);
    }
    CHECK(clib_steady_typical(NULL, 0, den, 1, 0, 1.0, &r) ==
          CLIB_STATUS_INVALID);
    CHECK(clib_steady_typical(num, 0, den, 1, 3, 1.0, &r) ==
          CLIB_STATUS_INVALID);
}

/* ----------------------------- Mason ------------------------------ */
static void test_mason_process(void)
{
    /* classic hand-verified graph: P = {6, 20}, L = {0.1, 0.2}
     * non-touching, Δ = 0.72, Σ PkΔk = 22.8, T = 22.8/0.72 */
    clib_edge_t edges[6] = {{0, 1, 2.0}, {1, 3, 3.0}, {0, 2, 4.0},
                            {2, 3, 5.0}, {1, 1, 0.1}, {2, 2, 0.2}};
    clib_mason_result_t r;
    CHECK(clib_mason(4, 0, 3, edges, 6, &r) == CLIB_STATUS_OK);
    CHECK(r.path_count == 2);
    CHECK(r.loop_count == 2);
    check_close(r.paths[0].gain, 6.0, 1e-12);
    check_close(r.paths[1].gain, 20.0, 1e-12);
    check_close(r.loops[0].gain, 0.1, 1e-12);
    check_close(r.loops[1].gain, 0.2, 1e-12);
    /* process output: exactly one order-2 non-touching term */
    {
        int k, order2 = 0;
        for (k = 0; k < r.term_count; ++k) {
            if (r.terms[k].order == 2) {
                ++order2;
                check_close(r.terms[k].product, 0.02, 1e-12);
            }
        }
        CHECK(order2 == 1);
        CHECK(r.term_count == 3); /* two L terms + one LL term */
    }
    check_close(r.delta, 0.72, 1e-12);
    check_close(r.numerator, 22.8, 1e-12);
    check_close(r.transfer, 22.8 / 0.72, 1e-12);
    CHECK(r.has_transfer == 1);
    /* each path touches exactly the loop on its own middle node:
     * Δk = 1 - (other loop) = 0.8 and 0.9 (Σ PkΔk = 22.8) */
    check_close(r.paths[0].delta_k, 0.8, 1e-12);
    check_close(r.paths[1].delta_k, 0.9, 1e-12);

    /* invalid graphs */
    CHECK(clib_mason(4, 0, 3, NULL, 6, &r) == CLIB_STATUS_INVALID);
    CHECK(clib_mason(1, 0, 0, edges, 6, &r) == CLIB_STATUS_INVALID);
    CHECK(clib_mason(4, 0, 0, edges, 6, &r) == CLIB_STATUS_INVALID);
    CHECK(clib_mason(4, 0, 3, edges, 0, &r) == CLIB_STATUS_INVALID);
    {
        clib_edge_t bad[1] = {{0, 9, 1.0}};
        CHECK(clib_mason(4, 0, 3, bad, 1, &r) == CLIB_STATUS_INVALID);
    }
    /* no path from source to sink: T = 0, still valid */
    {
        clib_edge_t none[1] = {{0, 1, 2.0}};
        CHECK(clib_mason(3, 0, 2, none, 1, &r) == CLIB_STATUS_OK);
        CHECK(r.path_count == 0);
        check_close(r.numerator, 0.0, 1e-12);
    }
}

/* ---------------------------- formatting -------------------------- */
static void test_format(void)
{
    char buf[64];

    CHECK(strcmp(clib_fmt_double(buf, sizeof(buf), 4.0), "4") == 0);
    CHECK(strcmp(clib_fmt_double(buf, sizeof(buf), 0.5), "0.5") == 0);
    CHECK(strcmp(clib_fmt_double(buf, sizeof(buf), -9.47802), "-9.47802") == 0);
    CHECK(strcmp(clib_fmt_double(buf, sizeof(buf), 0.0), "0") == 0);
    CHECK(strcmp(clib_fmt_double(buf, sizeof(buf), 123456.0), "123456") == 0);
    CHECK(strcmp(clib_fmt_double(buf, sizeof(buf), 1234560.0), "1.23456e+06") == 0);
    CHECK(strcmp(clib_fmt_double(buf, sizeof(buf), 0.00001), "1e-05") == 0);
    CHECK(strcmp(clib_fmt_complex(buf, sizeof(buf), 1.5, -2.0), "1.5-2i") == 0);
    CHECK(strcmp(clib_fmt_complex(buf, sizeof(buf), -1.0, 0.5), "-1+0.5i") == 0);

    {
        static const double asc[3] = {1.0, 2.0, 1.0};
        CHECK(strcmp(clib_fmt_poly_asc(buf, sizeof(buf), asc, 2),
                     "1+2s+s^2") == 0);
        CHECK(strcmp(clib_fmt_poly_desc(buf, sizeof(buf), asc, 2),
                     "s^2+2s+1") == 0);
    }
    {
        static const double asc[2] = {0.0, 3.0};
        CHECK(strcmp(clib_fmt_poly_asc(buf, sizeof(buf), asc, 1), "3s") == 0);
    }
    {
        static const double asc[1] = {0.0};
        CHECK(strcmp(clib_fmt_poly_asc(buf, sizeof(buf), asc, 0), "0") == 0);
    }
}

/* --------------------------- state space -------------------------- */
static void test_state_space_process(void)
{
    /* A = [[0,1],[-2,-3]], b = [0,1], c = [1,0] */
    static const double a[4] = {0.0, 1.0, -2.0, -3.0};
    static const double b[2] = {0.0, 1.0};
    static const double c[2] = {1.0, 0.0};
    clib_ctrl_result_t cr;
    clib_obs_result_t or_;
    clib_transfer_result_t tr;
    clib_eigen_result_t er;

    CHECK(clib_controllability(a, 2, b, &cr) == CLIB_STATUS_OK);
    CHECK(cr.rank == 2 && cr.controllable == 1);
    check_close(cr.q[0], 0.0, 1e-12); /* column 0 = b = [0,1] */
    check_close(cr.q[1], 1.0, 1e-12);
    check_close(cr.q[2], 1.0, 1e-12); /* column 1 = Ab = [1,-3] */
    check_close(cr.q[3], -3.0, 1e-12);

    CHECK(clib_observability(a, 2, c, &or_) == CLIB_STATUS_OK);
    CHECK(or_.rank == 2 && or_.observable == 1);
    check_close(or_.q[0], 1.0, 1e-12);
    check_close(or_.q[1], 0.0, 1e-12);
    check_close(or_.q[2], 0.0, 1e-12);
    check_close(or_.q[3], 1.0, 1e-12);

    CHECK(clib_transfer_function(a, 2, b, c, 0.0, &tr) == CLIB_STATUS_OK);
    /* G(s) = 1/(s^2+3s+2) */
    check_close(tr.den_desc[0], 1.0, 1e-12);
    check_close(tr.den_desc[1], 3.0, 1e-12);
    check_close(tr.den_desc[2], 2.0, 1e-12);
    check_close(tr.num_desc[2], 1.0, 1e-12);
    check_close(tr.num_desc[0], 0.0, 1e-12);

    CHECK(clib_eigen(a, 2, &er) == CLIB_STATUS_OK);
    /* eigenvalues {−1, −2} in some order */
    {
        int has1 = 0, has2 = 0;
        int i;
        for (i = 0; i < 2; ++i) {
            if (fabs(er.eig_re[i] + 1.0) < 1e-6) has1 = 1;
            if (fabs(er.eig_re[i] + 2.0) < 1e-6) has2 = 1;
            CHECK(fabs(er.eig_im[i]) < 1e-6);
        }
        CHECK(has1 && has2);
        /* char poly s^2+3s+2 exposed as process output */
        check_close(er.char_poly_desc[1], 3.0, 1e-9);
        check_close(er.char_poly_desc[2], 2.0, 1e-9);
    }

    /* defective Jordan block must fail with CLIB_STATUS_SINGULAR */
    {
        static const double j[4] = {1.0, 1.0, 0.0, 1.0};
        CHECK(clib_eigen(j, 2, &er) == CLIB_STATUS_SINGULAR);
    }
    /* invalid inputs */
    CHECK(clib_eigen(NULL, 2, &er) == CLIB_STATUS_INVALID);
    CHECK(clib_eigen(a, 0, &er) == CLIB_STATUS_INVALID);
    CHECK(clib_eigen(a, 9, &er) == CLIB_STATUS_INVALID);
    CHECK(clib_controllability(a, 2, NULL, &cr) == CLIB_STATUS_INVALID);
    CHECK(clib_transfer_function(a, 2, b, NULL, 0.0, &tr) ==
          CLIB_STATUS_INVALID);
}

/* ------------------------- boundaries ----------------------------- */
static void test_boundaries(void)
{
    /* order-8 eigen: diagonal matrix, distinct eigenvalues */
    {
        static const double a[64] = {
            1, 0, 0, 0, 0, 0, 0, 0,
            0, 2, 0, 0, 0, 0, 0, 0,
            0, 0, 3, 0, 0, 0, 0, 0,
            0, 0, 0, 4, 0, 0, 0, 0,
            0, 0, 0, 0, 5, 0, 0, 0,
            0, 0, 0, 0, 0, 6, 0, 0,
            0, 0, 0, 0, 0, 0, 7, 0,
            0, 0, 0, 0, 0, 0, 0, 8};
        clib_eigen_result_t er;
        int i, seen = 0;
        CHECK(clib_eigen(a, 8, &er) == CLIB_STATUS_OK);
        for (i = 0; i < 8; ++i) {
            int k;
            for (k = 1; k <= 8; ++k) {
                if (fabs(er.eig_re[i] - (double)k) < 1e-6) {
                    ++seen;
                    break;
                }
            }
            CHECK(fabs(er.eig_im[i]) < 1e-6);
        }
        CHECK(seen == 8);
    }
    /* time domain invalid boundaries */
    {
        clib_time_metrics_t m;
        double z = 0.0;
        CHECK(clib_time_from_zeta_wn(1.0, 2.0, &m) == CLIB_STATUS_INVALID);
        CHECK(clib_time_from_zeta_wn(-0.1, 2.0, &m) == CLIB_STATUS_INVALID);
        CHECK(clib_time_from_zeta_wn(0.5, 0.0, &m) == CLIB_STATUS_INVALID);
        CHECK(clib_time_from_zeta_wn(0.5, -2.0, &m) == CLIB_STATUS_INVALID);
        CHECK(clib_time_zeta_from_mp(0.0, &z) == CLIB_STATUS_INVALID);
        CHECK(clib_time_zeta_from_mp(100.0, &z) == CLIB_STATUS_INVALID);
        CHECK(clib_time_zeta_from_mp(150.0, &z) == CLIB_STATUS_INVALID);
        CHECK(clib_time_from_pole(1.0, 1.0, &z, &z) ==
              CLIB_STATUS_INVALID); /* RHP pole */
        CHECK(clib_time_full(1.0, 2.0, 0.0, &m) == CLIB_STATUS_INVALID);
        /* boundary: zeta -> 1^- is still valid */
        CHECK(clib_time_from_zeta_wn(0.9999, 2.0, &m) == CLIB_STATUS_OK);
        const double peak = m.tp;
        CHECK(clib_time_from_zeta_wn(0.5, DBL_MIN, &m) == CLIB_STATUS_OVERFLOW);
        CHECK(m.tp == peak);
        CHECK(clib_time_zeta_from_mp(DBL_TRUE_MIN, &z) == CLIB_STATUS_OK);
        CHECK(isfinite(z) && z > 0.99 && z < 1.0);
        CHECK(clib_time_from_pole(-DBL_MAX, DBL_MAX, &z, &m.wn) == CLIB_STATUS_OVERFLOW);
        CHECK(clib_time_canonical(DBL_MIN, DBL_MAX, 1.0, &z, &m.wn) == CLIB_STATUS_OVERFLOW);
        CHECK(clib_time_from_zeta_wn(0.0, 2.0, &m) == CLIB_STATUS_OK && isinf(m.ts));
    }
    {
        const double one = 1.0, large = 1e200, tiny = 1e-200;
        clib_cplx_t point;
        CHECK(clib_course_sample(&one, 0, &large, 0, 1.0, &point) == CLIB_STATUS_OK);
        CHECK(fabs(point.re * large - 1.0) < 1e-14 && point.im == 0.0);
        CHECK(clib_course_sample(&tiny, 0, &tiny, 0, 1.0, &point) == CLIB_STATUS_OK);
        CHECK(point.re == 1.0 && point.im == 0.0);
        const double numerator[] = {DBL_MAX, DBL_MAX};
        double magnitude = 7.0, phase = 8.0;
        CHECK(clib_course_frequency(numerator, 1, &one, 0, 1.0, &point,
              &magnitude, &phase) == CLIB_STATUS_OVERFLOW);
        CHECK(point.re == 1.0 && point.im == 0.0 && magnitude == 7.0 && phase == 8.0);
    }
    /* margins invalid */
    {
        clib_cplx_t poles[3] = {{0, 0}, {-1, 0}, {-2, 0}};
        clib_margin_gain_t g;
        clib_margin_phase_t p;
        clib_margin_lead_t l;
        clib_margin_int_lag_t il;
        CHECK(clib_margin_gain(poles, 3, NULL, 0, 1.0, 2.0, 1.0, &g) ==
              CLIB_STATUS_INVALID); /* reversed bracket */
        CHECK(clib_margin_gain(NULL, 3, NULL, 0, 1.0, 1.0, 2.0, &g) ==
              CLIB_STATUS_INVALID);
        CHECK(clib_margin_phase(poles, 0, NULL, 0, 1.0, 0.1, 1.0, &p) ==
              CLIB_STATUS_INVALID);
        CHECK(clib_margin_lead(1.0, 0.1, &l) == CLIB_STATUS_INVALID);
        CHECK(clib_margin_lead(4.0, 0.0, &l) == CLIB_STATUS_INVALID);
        CHECK(clib_margin_integrator_lag(0.0, 1.0, &il) ==
              CLIB_STATUS_INVALID);
    }
    /* root locus invalid: zeros >= poles */
    {
        clib_cplx_t poles[2] = {{-1, 0}, {-2, 0}};
        clib_cplx_t zeros[3] = {{-1, 0}, {-2, 0}, {-3, 0}};
        clib_root_asymptotes_t ra;
        CHECK(clib_root_asymptotes(poles, 2, zeros, 3, &ra) ==
              CLIB_STATUS_INVALID);
        /* n == m is invalid, but n > m with no zeros is fine */
        CHECK(clib_root_asymptotes(poles, 2, NULL, 0, &ra) ==
              CLIB_STATUS_OK);
        CHECK(ra.asymptote_count == 2);
        CHECK(clib_root_asymptotes(NULL, 0, NULL, 0, &ra) ==
              CLIB_STATUS_INVALID);
    }
}

int main(void)
{
    /* Independently derived audit counterexamples, not legacy VM outputs. */
    {
        clib_routh_intervals_t iv;clib_routh_result_t rt;
        clib_root_asymptotes_t asym;clib_root_breakaway_t br;
        clib_cplx_t poles[]={{0,0},{-1,0},{-2,0}};
        const double offset[]={1,1,1e-7,0},slope[]={0,0,1,2};
        const double qoffset[]={1,3,3,1,0},qslope[]={0,0,0,0,1};
        const double oscillator[]={1,0,1},origin[]={1,0};
        const double tiny[]={1e-30,2e-30,1e-30};
        const double one[]={1},bad_den[]={-1,1};
        double p[6]={1,1,1,1,1,1},v[3];
        {
            const double args[8][3]={{2,3,11},{16.303353482158,0,0},
                {0.5,1.8137993642342178,0},{0.5,4,0},{2,10,0},{4,0,0},{2,8,0},{2,4,8}};
            const double expected[]={4,0.5,2,2,5,0.25,2,0.5};int method;
            for(method=0;method<8;++method){double x=0;
                CHECK(clib_parameter_solve(method,args[method],&x)==CLIB_STATUS_OK);
                check_close(x,expected[method],1e-10);
            }
            {double invalid[]={0,0,1},x=123;
                CHECK(clib_parameter_solve(0,invalid,&x)==CLIB_STATUS_INVALID&&x==123);
                invalid[0]=NAN;CHECK(clib_parameter_solve(7,invalid,&x)==CLIB_STATUS_INVALID);
            }
        }
        CHECK(clib_routh_parameter_exact(offset,slope,3,0,100,&iv)==CLIB_STATUS_OK);
        CHECK(iv.interval_count==1);check_close(iv.lo[0],0,1e-12);check_close(iv.hi[0],1e-7,1e-12);
        {const double narrow[]={1,1,1e-12,0};
            CHECK(clib_routh_parameter_exact(narrow,slope,3,0,100,&iv)==CLIB_STATUS_OK);
            CHECK(iv.interval_count==1&&iv.hi[0]>0&&fabs(iv.hi[0]-1e-12)<1e-24);
        }
        CHECK(clib_routh_parameter_exact(qoffset,qslope,4,0,2,&iv)==CLIB_STATUS_OK);
        CHECK(iv.interval_count==1);check_close(iv.hi[0],8.0/9.0,1e-10);
        CHECK(clib_routh_table(oscillator,2,&rt)==CLIB_STATUS_OK && rt.stable==0);
        CHECK(clib_routh_table(origin,1,&rt)==CLIB_STATUS_OK && rt.stable==0);
        CHECK(clib_routh_table(tiny,2,&rt)==CLIB_STATUS_OK && rt.stable==1);
        CHECK(clib_feedback_stability(one,0,bad_den,1,one,0,one,0,&rt)==CLIB_STATUS_DIVERGED);
        CHECK(clib_root_asymptotes(poles,3,NULL,0,&asym)==CLIB_STATUS_OK);
        CHECK(asym.segment_count==2);
        CHECK(asym.segment_lo[0]==-1 && asym.segment_hi[0]==0);
        CHECK(isinf(asym.segment_lo[1])&&asym.segment_hi[1]==-2);
        CHECK(clib_root_breakaway(poles,3,NULL,0,-0.9,-0.1,&br)==CLIB_STATUS_OK);
        check_close(br.d,(-3+sqrt(3.0))/3,1e-9);
        CHECK(clib_root_breakaway(poles,3,NULL,0,1,2,&br)==CLIB_STATUS_DIVERGED);
        CHECK(clib_feedback_nested(p,v)==CLIB_STATUS_OK);
        check_close(v[0],0.5,1e-12);check_close(v[1],1.0/3,1e-12);check_close(v[2],0.25,1e-12);
        p[5]=-1;CHECK(clib_feedback_nested(p,v)==CLIB_STATUS_SINGULAR);
        {
            clib_cplx_t poles5[]={{-1,0},{-1,0},{-1,0},{-1,0},{-1,0}};
            clib_margin_phase_t pm;
            CHECK(clib_margin_phase(poles5,5,NULL,0,pow(101,2.5),1,100,&pm)==CLIB_STATUS_OK);
            check_close(pm.omega_gc,10,1e-8);
            check_close(pm.pm_deg,180-5*atan(10)*180/3.141592653589793,1e-8);
            CHECK(pm.pm_deg<0);
        }
        {
            const double a[]={-1,1,0,-1},b[]={0,1},c[]={1,0};
            clib_transfer_result_t tf;
            CHECK(clib_transfer_function(a,2,b,c,0,&tf)==CLIB_STATUS_OK);
            check_close(tf.den_desc[0],1,1e-12);check_close(tf.den_desc[1],2,1e-12);
            check_close(tf.den_desc[2],1,1e-12);check_close(tf.num_desc[2],1,1e-12);
        }
    }
    /* Independent counterexamples: no crossover must not become an endpoint
       margin; positive-real crossings are not phase crossovers. */
    {
        const clib_cplx_t p[] = {{-1, 0}};
        const clib_cplx_t origin[] = {{0, 0}};
        clib_margin_gain_t gm;
        clib_margin_phase_t pm;
        clib_margin_lead_t lead;
        clib_time_metrics_t tm;
        CHECK(clib_margin_gain(p, 1, NULL, 0, 1, 0.01, 100, &gm) == CLIB_STATUS_DIVERGED);
        CHECK(clib_margin_phase(p, 1, NULL, 0, 0.5, 0.01, 100, &pm) == CLIB_STATUS_DIVERGED);
        CHECK(clib_margin_gain(p, 1, p, 1, 1, 0.01, 100, &gm) == CLIB_STATUS_DIVERGED);
        CHECK(clib_margin_phase(origin, 1, NULL, 0, 1, 0.1, 10, &pm) == CLIB_STATUS_OK);
        check_close(pm.omega_gc, 1, 1e-8);
        check_close(pm.pm_deg, 90, 1e-8);
        CHECK(clib_margin_lead(4, 0.1, &lead) == CLIB_STATUS_OK);
        check_close(lead.omega_m, 5, 1e-8);
        CHECK(clib_margin_lead(INFINITY, 1, &lead) == CLIB_STATUS_INVALID);
        CHECK(clib_time_from_zeta_wn(NAN, 1, &tm) == CLIB_STATUS_INVALID);
        CHECK(clib_time_from_zeta_wn(0.5, INFINITY, &tm) == CLIB_STATUS_INVALID);
    }
    test_routh_tables();
    test_routh_parameter_and_critical();
    test_routh_invalid();
    test_steady_process();
    test_mason_process();
    test_format();
    test_state_space_process();
    test_boundaries();
    printf("%d checks, %d failures\n", g_checks, g_failures);
    return (g_failures == 0) ? 0 : 1;
}
