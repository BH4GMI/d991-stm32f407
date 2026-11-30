//! Frozen pre-optimization arithmetic, compiled only for regression tests.
use crate::{core::bisect, state_space::*, types::*};

#[test]
fn plot_grid_matches_each_legacy_sample_bit_for_bit() {
    use crate::{cmath::*, course::clib_plot_log_grid};
    for (lo,hi) in [(0.001,1000.0),(1e-200,1e200),(0.5,0.50001),(1.0,10.0)] {
        for total in [257,513,1025] {
            let mut first=0;
            while first<total {
                let count=(total-first).min(32);
                let mut out=[0.0;32];
                assert_eq!(unsafe {clib_plot_log_grid(lo,hi,first,count,total,out.as_mut_ptr())},CLIB_STATUS_OK);
                for j in 0..count as usize {
                    let old=c_exp(c_log(lo)+(c_log(hi)-c_log(lo))*(first as usize+j) as f64/(total-1) as f64);
                    assert_eq!(out[j].to_bits(),old.to_bits());
                }
                first+=count;
            }
        }
    }
    let mut out=[7.0;32];
    for args in [(0.0,1.0,0,32,257),(1.0,2.0,-1,1,257),(1.0,2.0,256,2,257)] {
        assert_eq!(unsafe {clib_plot_log_grid(args.0,args.1,args.2,args.3,args.4,out.as_mut_ptr())},CLIB_STATUS_INVALID);
        assert_eq!(out,[7.0;32]);
    }
}

fn legacy_bisect(mut f: impl FnMut(f64) -> f64, mut lo: f64, mut hi: f64) -> f64 {
    let mut flo = f(lo);
    for _ in 0..200 {
        let mid = 0.5 * (lo + hi);
        let fm = f(mid);
        if flo * fm <= 0.0 { hi = mid; } else { lo = mid; flo = fm; }
    }
    0.5 * (lo + hi)
}

#[test]
fn bisection_preserves_bits_and_eliminates_stagnant_evaluations() {
    let brackets = [(0.0, 2.0), (-2.0, 0.0), (-1.0, 1.0),
        (1e-200, 1e-100), (0.0, f64::from_bits(1)), (1e100, 2e100)];
    for (lo, hi) in brackets {
        for kind in 0..5 {
            let f = |x: f64| match kind {
                0 => x * x - 2.0,
                1 => x - lo,
                2 => x - hi,
                3 => x * x * x - x - 0.25,
                _ => x - 0.5 * (lo + hi),
            };
            assert_eq!(bisect(f, lo, hi).to_bits(), legacy_bisect(f, lo, hi).to_bits());
        }
    }
    let mut old_calls = 0;
    let old = legacy_bisect(|x| { old_calls += 1; x * x - 2.0 }, 0.0, 2.0);
    let mut calls = 0;
    let result = bisect(|x| { calls += 1; x * x - 2.0 }, 0.0, 2.0);
    assert_eq!(result.to_bits(), old.to_bits());
    assert_eq!(old_calls, 201);
    assert!(calls <= 56, "unexpected evaluations: {calls}");
}

#[test]
fn margin_kmax_preserves_preoptimization_result_bits() {
    use crate::{cmath::*, margin::*};
    let poles = [ClbCplx::new(0.0, 0.0), ClbCplx::new(-1.0, 0.0), ClbCplx::new(-2.0, 0.0)];
    for target in [-45.0, 0.0, 10.0, 45.0, 80.0] {
        let theta = target * (M_PI / 180.0) - M_PI;
        let gain = |w| unsafe { clib_margin_loop_gain(poles.as_ptr(), 3, core::ptr::null(), 0, w, 1.0) };
        let omega = legacy_bisect(|w| {
            let l = gain(w);
            l.im * c_cos(theta) - l.re * c_sin(theta)
        }, 0.0001, 10.0);
        let l = gain(omega);
        let mut out: ClbMarginKmax = unsafe { core::mem::zeroed() };
        assert_eq!(unsafe { clib_margin_kmax(poles.as_ptr(), 3, target, 0.0001, 10.0, &mut out) }, CLIB_STATUS_OK);
        assert_eq!(out.omega.to_bits(), omega.to_bits());
        assert_eq!(out.l1_re.to_bits(), l.re.to_bits());
        assert_eq!(out.l1_im.to_bits(), l.im.to_bits());
        assert_eq!(out.k_max.to_bits(), (1.0 / c_hypot(l.re, l.im)).to_bits());
    }
}

fn legacy_transfer(a: &[f64], b: &[f64], c: &[f64], d: f64, n: usize) -> ClbTransferResult {
    let mut out: ClbTransferResult = unsafe { core::mem::zeroed() };
    let mut m = [0.0; CLIB_MAX_N * CLIB_MAX_N];
    let mut am = m;
    let mut cmb = [0.0; CLIB_MAX_N];
    for i in 0..n { m[i * n + i] = 1.0; }
    out.den_desc[0] = 1.0;
    for k in 1..=n {
        let mut trace = 0.0;
        for i in 0..n {
            for j in 0..n {
                let mut sum = 0.0;
                for l in 0..n { sum += a[i * n + l] * m[l * n + j]; }
                am[i * n + j] = sum;
            }
            trace += am[i * n + i];
        }
        out.den_desc[k] = -trace / k as f64;
        let mut v = 0.0;
        for i in 0..n { for j in 0..n { v += c[i] * m[i * n + j] * b[j]; } }
        cmb[k - 1] = v;
        m[..n * n].copy_from_slice(&am[..n * n]);
        for i in 0..n { m[i * n + i] += out.den_desc[k]; }
    }
    for k in 0..=n {
        out.num_desc[k] = (if k == 0 { 0.0 } else { cmb[k - 1] }) + d * out.den_desc[k];
    }
    out
}

#[test]
fn state_space_preserves_bits_for_all_supported_orders() {
    let mut seed = 0x991407u32;
    for n in 1..=CLIB_MAX_N {
        for _ in 0..64 {
            let mut a = [0.0; CLIB_MAX_N * CLIB_MAX_N];
            let mut b = [0.0; CLIB_MAX_N];
            let mut c = b;
            for x in a[..n*n].iter_mut().chain(&mut b[..n]).chain(&mut c[..n]) {
                seed = seed.wrapping_mul(1664525).wrapping_add(1013904223);
                *x = (seed as i32 as f64) / 1073741824.0;
            }
            let old = legacy_transfer(&a, &b, &c, 0.125, n);
            let mut out: ClbTransferResult = unsafe { core::mem::zeroed() };
            assert_eq!(unsafe { clib_transfer_function(a.as_ptr(), n as _, b.as_ptr(), c.as_ptr(), 0.125, &mut out) }, CLIB_STATUS_OK);
            for k in 0..=n {
                assert_eq!(out.den_desc[k].to_bits(), old.den_desc[k].to_bits());
                assert_eq!(out.num_desc[k].to_bits(), old.num_desc[k].to_bits());
            }
            // Independent Krylov construction checks every published Q element.
            let mut ctrl: ClbCtrlResult = unsafe { core::mem::zeroed() };
            let mut obs: ClbObsResult = unsafe { core::mem::zeroed() };
            assert_eq!(unsafe { clib_controllability(a.as_ptr(), n as _, b.as_ptr(), &mut ctrl) }, CLIB_STATUS_OK);
            assert_eq!(unsafe { clib_observability(a.as_ptr(), n as _, c.as_ptr(), &mut obs) }, CLIB_STATUS_OK);
            let mut col = b;
            let mut row = c;
            for k in 0..n {
                let mut next_col = [0.0; CLIB_MAX_N];
                let mut next_row = next_col;
                for i in 0..n {
                    assert_eq!(ctrl.q[i*n+k].to_bits(), col[i].to_bits());
                    assert_eq!(obs.q[k*n+i].to_bits(), row[i].to_bits());
                    for j in 0..n {
                        next_col[i] += a[i*n+j] * col[j];
                        next_row[i] += row[j] * a[j*n+i];
                    }
                }
                col = next_col; row = next_row;
            }
        }
    }
}

#[test]
fn root_workspace_preserves_status_and_bits_across_gains_and_degrees() {
    use crate::analysis::{
        clib_polynomial_roots, clib_polynomial_roots_cached, ClbRootWorkspace,
    };

    let mut workspace: ClbRootWorkspace = unsafe { core::mem::zeroed() };
    let mut converged = 0;
    for degree in (1..=12).chain((1..=12).rev()) {
        for gain in [0.001, 0.1, 1.0, 10.0, 1000.0] {
            let mut coeff = [0.0; 13];
            coeff[0] = gain;
            coeff[1] = 2.0;
            coeff[degree as usize] = 1.0;
            let mut baseline = [ClbCplx::new(0.0, 0.0); 12];
            let mut cached = baseline;
            let (expected, actual) = unsafe {
                (
                    clib_polynomial_roots(coeff.as_ptr(), degree, baseline.as_mut_ptr()),
                    clib_polynomial_roots_cached(
                        coeff.as_ptr(), degree, cached.as_mut_ptr(), &mut workspace,
                    ),
                )
            };
            assert_eq!(expected, actual, "degree={degree}, gain={gain}");
            converged += (actual == CLIB_STATUS_OK) as usize;
            for (a, b) in baseline.iter().zip(&cached) {
                assert_eq!(a.re.to_bits(), b.re.to_bits());
                assert_eq!(a.im.to_bits(), b.im.to_bits());
            }
        }
    }
    assert!(converged > 0);
}

#[test]
fn prepared_step_preserves_the_previous_sample_arithmetic() {
    use crate::{
        analysis::{clib_step_response_prepare, clib_step_response_value},
        cmath::*,
    };
    for zeta in [0.0_f64, 0.5, 0.99999995, 1.0, 1.00000005, 1.25, 2.0] {
        let wn = 4.0;
        let mut prepared = core::mem::MaybeUninit::uninit();
        assert_eq!(
            unsafe { clib_step_response_prepare(zeta, wn, prepared.as_mut_ptr()) },
            CLIB_STATUS_OK,
        );
        let prepared = unsafe { prepared.assume_init() };
        for i in 0..=1024 {
            let t = 12.0 * i as f64 / 1024.0;
            let u = wn * t;
            let expected = if (zeta - 1.0).abs() < 1e-7 {
                1.0 - (1.0 + u) * c_exp(-u)
            } else if zeta < 1.0 {
                let d = c_sqrt(1.0 - zeta * zeta);
                1.0 - c_exp(-zeta * u) * (c_cos(d * u) + zeta / d * c_sin(d * u))
            } else {
                let d = c_sqrt(zeta * zeta - 1.0);
                let slow = -1.0 / (zeta + d);
                let fast = -(zeta + d);
                1.0 + (fast * c_exp(slow * u) - slow * c_exp(fast * u)) / (slow - fast)
            };
            let mut actual: f64 = -1.0;
            assert_eq!(
                unsafe { clib_step_response_value(&prepared, t, &mut actual) },
                CLIB_STATUS_OK,
            );
            assert_eq!(actual.to_bits(), expected.to_bits());
        }
    }
}
