/* Runs all 152 independent baseline cases against the C control_lib
 * (same baselines and 1e-6 relative tolerance as tools/vm_verify.c,
 * which drives the identical numbers through the VM bytecode). */

#include "control_lib.h"

#include "control_baselines.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>

static int g_failures = 0;
static int g_cases = 0;
static const char *g_current = "";

static void fail(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "FAIL [%s]: ", g_current);
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
    ++g_failures;
}

static int close_enough(double actual, double expected)
{
    return fabs(actual - expected) <= 1e-6 * fmax(1.0, fabs(expected));
}

static void check_f64(const char *what, double actual, double expected)
{
    if (!close_enough(actual, expected)) {
        fail("%s actual=%.12g expected=%.12g", what, actual, expected);
    }
}

static void to_pz(const double *flat, int count, clib_cplx_t *out)
{
    int i;
    for (i = 0; i < count; ++i) {
        out[i].re = flat[2 * i];
        out[i].im = flat[2 * i + 1];
    }
}

static void run_time(const baseline_case_t *bc)
{
    int st;
    if (bc->subtype == 0) {
        clib_time_metrics_t m;
        st = clib_time_from_zeta_wn(bc->inputs[0], bc->inputs[1], &m);
        if (st == CLIB_STATUS_OK) {
            check_f64("mp", m.mp_percent, bc->outputs[0]);
            check_f64("ts", m.ts, bc->outputs[1]);
        }
    } else if (bc->subtype == 1) {
        double zeta = -1.0;
        st = clib_time_zeta_from_mp(bc->inputs[0], &zeta);
        if (st == CLIB_STATUS_OK) {
            check_f64("zeta", zeta, bc->outputs[0]);
        }
    } else if (bc->subtype == 2) {
        double tau = 0.0, wn = 0.0;
        st = clib_time_canonical(bc->inputs[0], bc->inputs[1],
                                 bc->inputs[2], &tau, &wn);
        if (st == CLIB_STATUS_OK) {
            check_f64("tau", tau, bc->outputs[0]);
            check_f64("wn", wn, bc->outputs[1]);
        }
    } else if (bc->subtype == 3) {
        double zeta = 0.0, wn = 0.0;
        st = clib_time_from_pole(bc->inputs[0], bc->inputs[1], &zeta, &wn);
        if (st == CLIB_STATUS_OK) {
            check_f64("zeta", zeta, bc->outputs[0]);
            check_f64("wn", wn, bc->outputs[1]);
        }
    } else {
        clib_time_metrics_t m;
        st = clib_time_full(bc->inputs[0], bc->inputs[1], bc->inputs[2],
                            &m);
        if (st == CLIB_STATUS_OK) {
            check_f64("zeta", m.zeta, bc->outputs[0]);
            check_f64("wn", m.wn, bc->outputs[1]);
            check_f64("mp", m.mp_percent, bc->outputs[2]);
            check_f64("tp", m.tp, bc->outputs[3]);
            check_f64("ts", m.ts, bc->outputs[4]);
        }
    }
    if (st != bc->expect_status) {
        fail("status actual=%d expected=%d", st, bc->expect_status);
    }
}

static void run_steady(const baseline_case_t *bc)
{
    clib_steady_result_t r;
    int st = CLIB_STATUS_INVALID;
    if (bc->subtype == 0) {
        st = clib_steady_typical(bc->num, bc->num_deg, bc->den,
                                 bc->den_deg, bc->signal_type,
                                 bc->inputs[0], &r);
    } else if (bc->subtype == 1) {
        st = clib_steady_composite(bc->num, bc->num_deg, bc->den,
                                   bc->den_deg, bc->inputs[0],
                                   bc->inputs[1], bc->inputs[2], &r);
    } else if (bc->subtype == 2) {
        st = clib_steady_disturbance(bc->num, bc->num_deg, bc->den,
                                     bc->den_deg, bc->hnum, bc->hnum_deg,
                                     bc->hden, bc->hden_deg, bc->error_def,
                                     bc->disturb_pos, bc->inputs[0], &r);
    } else if (bc->subtype == 3) {
        st = clib_steady_reference(bc->num, bc->num_deg, bc->den,
                                   bc->den_deg, bc->hnum, bc->hnum_deg,
                                   bc->hden, bc->hden_deg, bc->error_def,
                                   bc->signal_type, bc->inputs[0], &r);
    } else {
        double ess = 0.0, req = 0.0;
        st = clib_steady_type_one_design(bc->inputs[0], bc->inputs[1],
                                         bc->inputs[2], bc->inputs[4],
                                         &ess, &req);
        if (st == bc->expect_status && st == CLIB_STATUS_OK) {
            check_f64("v1", ess, bc->outputs[0]);
            check_f64("e/v1", req, bc->outputs[1]);
        }
        if (st != bc->expect_status) {
            fail("status actual=%d expected=%d", st, bc->expect_status);
        }
        return;
    }
    if (st != bc->expect_status) {
        fail("status actual=%d expected=%d", st, bc->expect_status);
        return;
    }
    if (st != CLIB_STATUS_OK) {
        return;
    }
    check_f64("ess", r.ess, bc->outputs[0]);
    if (bc->output2_count > 0) {
        check_f64("k_type", r.constants.k_type, bc->outputs2[0]);
    }
    if (bc->expect_type != -999) {
        if (r.constants.system_type != bc->expect_type) {
            fail("system type actual=%d expected=%d",
                 r.constants.system_type, bc->expect_type);
        }
    }
}

static void run_root(const baseline_case_t *bc)
{
    clib_cplx_t poles[BC_MAX_PZ], zeros[BC_MAX_PZ];
    int st = CLIB_STATUS_INVALID;
    to_pz(bc->poles, bc->pole_count, poles);
    to_pz(bc->zeros, bc->zero_count, zeros);

    if (bc->subtype == 0) {
        clib_root_asymptotes_t r;
        st = clib_root_asymptotes(poles, bc->pole_count, zeros,
                                  bc->zero_count, &r);
        if (st == CLIB_STATUS_OK) {
            int i;
            check_f64("centroid", r.centroid, bc->outputs[0]);
            if (r.asymptote_count != bc->angle_count) {
                fail("asymptote count actual=%d expected=%d",
                     r.asymptote_count, bc->angle_count);
            }
            for (i = 0; i < bc->angle_count && i < r.asymptote_count;
                 ++i) {
                char label[32];
                sprintf(label, "angle[%d]", i);
                check_f64(label, r.angles_deg[i], bc->angles[i]);
            }
            if (bc->expect_extra32 >= 0 &&
                r.asymptote_count != bc->expect_extra32) {
                fail("n-m actual=%d expected=%d", r.asymptote_count,
                     bc->expect_extra32);
            }
        }
    } else if (bc->subtype == 1) {
        clib_root_breakaway_t r;
        st = clib_root_breakaway(poles, bc->pole_count, zeros,
                                 bc->zero_count, bc->inputs[0],
                                 bc->inputs[1], &r);
        if (st == CLIB_STATUS_OK) {
            check_f64("d", r.d, bc->outputs[0]);
            check_f64("K", r.k, bc->outputs[1]);
        }
    } else if (bc->subtype == 2) {
        clib_root_crossing_t r;
        st = clib_root_crossing(poles, bc->pole_count, zeros,
                                bc->zero_count, bc->inputs[0],
                                bc->inputs[1], &r);
        if (st == CLIB_STATUS_OK) {
            check_f64("K", r.k, bc->outputs[0]);
            check_f64("w", r.omega, bc->outputs[1]);
        }
    } else if (bc->subtype == 3) {
        clib_root_angle_t r;
        st = clib_root_angle(poles, bc->pole_count, zeros,
                             bc->zero_count, bc->selected, bc->kind, &r);
        if (st == CLIB_STATUS_OK) {
            check_f64("angle", r.angle_deg, bc->outputs[1]);
        }
    } else {
        clib_root_three_real_t r;
        st = clib_root_three_real(bc->inputs[0], bc->inputs[1], &r);
        if (st == CLIB_STATUS_OK) {
            check_f64("d1", r.d1, bc->outputs[0]);
            check_f64("d2", r.d2, bc->outputs[1]);
            check_f64("d1 again", r.d1, bc->outputs[2]);
            check_f64("K", r.k, bc->outputs[3]);
        }
    }
    if (st != bc->expect_status) {
        fail("status actual=%d expected=%d", st, bc->expect_status);
    }
}

static void run_margin(const baseline_case_t *bc)
{
    clib_cplx_t poles[BC_MAX_PZ], zeros[BC_MAX_PZ];
    int st = CLIB_STATUS_INVALID;
    to_pz(bc->poles, bc->pole_count, poles);
    to_pz(bc->zeros, bc->zero_count, zeros);

    if (bc->subtype == 0) {
        clib_margin_gain_t r;
        st = clib_margin_gain(poles, bc->pole_count, zeros,
                              bc->zero_count, bc->inputs[0],
                              bc->inputs[1], bc->inputs[2], &r);
        if (st == CLIB_STATUS_OK) {
            check_f64("w_pc", r.omega_pc, bc->outputs[0]);
            check_f64("gm", r.gm_ratio, bc->outputs[1]);
            check_f64("gm_db", r.gm_db, bc->outputs[2]);
        }
    } else if (bc->subtype == 1) {
        clib_margin_phase_t r;
        st = clib_margin_phase(poles, bc->pole_count, zeros,
                               bc->zero_count, bc->inputs[0],
                               bc->inputs[1], bc->inputs[2], &r);
        if (st == CLIB_STATUS_OK) {
            check_f64("w_gc", r.omega_gc, bc->outputs[0]);
            check_f64("pm", r.pm_deg, bc->outputs[1]);
        }
    } else if (bc->subtype == 2) {
        clib_margin_kmax_t r;
        st = clib_margin_kmax(poles, bc->pole_count, bc->inputs[0],
                              bc->inputs[1], bc->inputs[2], &r);
        if (st == CLIB_STATUS_OK) {
            check_f64("K", r.k_max, bc->outputs[0]);
            check_f64("w", r.omega, bc->outputs[1]);
            check_f64("target", r.target_pm_deg, bc->outputs[2]);
        }
    } else if (bc->subtype == 3) {
        clib_margin_int_lag_t r;
        st = clib_margin_integrator_lag(bc->inputs[0], bc->inputs[1], &r);
        if (st == CLIB_STATUS_OK) {
            check_f64("x", r.x, bc->outputs[0]);
            check_f64("phase", r.phase_deg, bc->outputs[1]);
        }
    } else {
        clib_margin_lead_t r;
        st = clib_margin_lead(bc->inputs[0], bc->inputs[1], &r);
        if (st == CLIB_STATUS_OK) {
            check_f64("wm", r.omega_m, bc->outputs[0]);
            check_f64("phi_m", r.phi_m_deg, bc->outputs[1]);
        }
    }
    if (st != bc->expect_status) {
        fail("status actual=%d expected=%d", st, bc->expect_status);
    }
}

static void run_mason(const baseline_case_t *bc)
{
    if (bc->subtype == 3) {
        clib_mason_nested_t r;
        int st = clib_mason_nested(bc->inputs[0], bc->inputs[1],
                                   bc->inputs[2], bc->inputs[3],
                                   bc->inputs[4], bc->inputs[5], &r);
        if (st != bc->expect_status) {
            fail("status actual=%d expected=%d", st, bc->expect_status);
            return;
        }
        check_f64("o1", r.o1, bc->outputs[0]);
        check_f64("o2", r.o2, bc->outputs[1]);
        check_f64("o3", r.o3, bc->outputs[2]);
        return;
    }
    {
        clib_edge_t edges[BC_MAX_EDGES];
        clib_mason_result_t r;
        int st;
        int i;
        for (i = 0; i < bc->edge_count; ++i) {
            edges[i].from = bc->edges_from[i];
            edges[i].to = bc->edges_to[i];
            edges[i].gain = bc->edge_gain[i];
        }
        st = clib_mason(bc->node_count, bc->source, bc->sink, edges,
                        bc->edge_count, &r);
        if (st != bc->expect_status) {
            fail("status actual=%d expected=%d", st, bc->expect_status);
            return;
        }
        if (r.path_count != bc->expect_paths) {
            fail("paths actual=%d expected=%d", r.path_count,
                 bc->expect_paths);
        }
        if (r.loop_count != bc->expect_loops) {
            fail("loops actual=%d expected=%d", r.loop_count,
                 bc->expect_loops);
        }
        check_f64("delta", r.delta, bc->expect_delta);
        check_f64("numerator", r.numerator, bc->expect_numerator);
        if (bc->expect_transfer != 0.0) {
            check_f64("transfer", r.transfer, bc->expect_transfer);
        }
    }
}

static void run_matrix(const baseline_case_t *bc)
{
    int order = bc->matrix_count == 0
                    ? 0
                    : (int)(sqrt((double)bc->matrix_count) + 0.5);
    int st = CLIB_STATUS_INVALID;
    if (bc->subtype == 1 || bc->subtype == 2) {
        clib_ctrl_result_t cr;
        clib_obs_result_t or_;
        if (bc->subtype == 1) {
            st = clib_controllability(bc->matrix, order, bc->vector, &cr);
            if (st == bc->expect_status && st == CLIB_STATUS_OK) {
                int i;
                if (cr.rank != bc->expect_rank) {
                    fail("rank actual=%d expected=%d", cr.rank,
                         bc->expect_rank);
                }
                for (i = 0; i < order * order; ++i) {
                    char label[32];
                    sprintf(label, "Q[%d]", i);
                    check_f64(label, cr.q[i], bc->q_expected[i]);
                }
            }
        } else {
            st = clib_observability(bc->matrix, order, bc->vector, &or_);
            if (st == bc->expect_status && st == CLIB_STATUS_OK) {
                int i;
                if (or_.rank != bc->expect_rank) {
                    fail("rank actual=%d expected=%d", or_.rank,
                         bc->expect_rank);
                }
                for (i = 0; i < order * order; ++i) {
                    char label[32];
                    sprintf(label, "Q[%d]", i);
                    check_f64(label, or_.q[i], bc->q_expected[i]);
                }
            }
        }
        if (st != bc->expect_status) {
            fail("status actual=%d expected=%d", st, bc->expect_status);
        }
        return;
    }
    if (bc->subtype == 0) {
        clib_transfer_result_t r;
        st = clib_transfer_function(bc->matrix, order, bc->vector,
                                    bc->vector2, bc->direct, &r);
        if (st != bc->expect_status) {
            fail("status actual=%d expected=%d", st, bc->expect_status);
            return;
        }
        {
            int i;
            for (i = 0; i < bc->transfer_count; ++i) {
                char label[40];
                sprintf(label, "den[%d]", i);
                check_f64(label, r.den_desc[i], bc->den_expected[i]);
                sprintf(label, "num[%d]", i);
                check_f64(label, r.num_desc[i], bc->num_expected[i]);
            }
        }
        return;
    }
    /* eigen */
    {
        clib_eigen_result_t r;
        st = clib_eigen(bc->matrix, order, &r);
        if (st != bc->expect_status) {
            fail("status actual=%d expected=%d", st, bc->expect_status);
            return;
        }
        if (bc->eig_count == 0) {
            return;
        }
        {
            int i;
            for (i = 0; i < order; ++i) {
                double ar = r.eig_re[i];
                double ai = r.eig_im[i];
                int matched = 0;
                int j;
                for (j = 0; j < order; ++j) {
                    if (fabs(ar - bc->eig_real[j]) < 1e-6 &&
                        fabs(ai - bc->eig_imag[j]) < 1e-6) {
                        matched = 1;
                        break;
                    }
                }
                if (!matched) {
                    fail("eigenvalue[%d]=%.9g%+.9gi unmatched", i, ar,
                         ai);
                }
            }
            /* eigenvector self-consistency: A v = lambda v, ||v|| = 1 */
            for (i = 0; i < order; ++i) {
                double norm = 0.0;
                double res = 0.0;
                int row;
                for (row = 0; row < order; ++row) {
                    double vr = r.vec_re[row * order + i];
                    double vi = r.vec_im[row * order + i];
                    double avr = 0.0;
                    double avi = 0.0;
                    int col;
                    norm += vr * vr + vi * vi;
                    for (col = 0; col < order; ++col) {
                        double a = bc->matrix[row * order + col];
                        avr += a * r.vec_re[col * order + i];
                        avi += a * r.vec_im[col * order + i];
                    }
                    res = fmax(res,
                               fmax(fabs(avr - (r.eig_re[i] * vr -
                                                r.eig_im[i] * vi)),
                                    fabs(avi - (r.eig_im[i] * vr +
                                                r.eig_re[i] * vi))));
                }
                if (fabs(norm - 1.0) > 1e-6) {
                    fail("eigenvector[%d] norm=%.9g", i, norm);
                }
                if (res > 1e-6) {
                    fail("eigenvector[%d] residual=%.3g", i, res);
                }
            }
        }
    }
}

static void run_routh(const baseline_case_t *bc)
{
    double product = 0.0;
    int st = clib_routh_cubic_parameter(bc->inputs[0], bc->inputs[1],
                                        &product);
    if (st != bc->expect_status) {
        fail("status actual=%d expected=%d", st, bc->expect_status);
        return;
    }
    check_f64("a*b", product, bc->outputs[0]);
}

int main(void)
{
    int i;
    for (i = 0; i < K_BASELINE_COUNT; ++i) {
        const baseline_case_t *bc = &k_baselines[i];
        ++g_cases;
        g_current = bc->name;
        switch (bc->category) {
        case 0: run_routh(bc); break;
        case 1: run_time(bc); break;
        case 2: run_steady(bc); break;
        case 3: run_root(bc); break;
        case 4: run_margin(bc); break;
        case 5: run_mason(bc); break;
        default: run_matrix(bc); break;
        }
    }
    printf("%d/%d baseline cases passed\n", g_cases - g_failures, g_cases);
    if (g_failures != 0) {
        printf("FAILED: %d mismatches\n", g_failures);
        return 1;
    }
    printf("All independent control baselines verified against "
           "control_lib\n");
    return 0;
}
