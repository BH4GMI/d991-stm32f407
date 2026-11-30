//! Reusable undergraduate analysis: explicit parameter equations and responses.
use crate::{cmath::*, types::*};
use core::ffi::c_int;

type Poly = [f64; 5];

#[no_mangle]
pub unsafe extern "C" fn clib_feedback_nested(args: *const f64, out: *mut f64) -> c_int {
    if args.is_null() || out.is_null() {
        return CLIB_STATUS_INVALID;
    }
    let p = core::slice::from_raw_parts(args, 6);
    if p.iter().any(|v| !v.is_finite()) {
        return CLIB_STATUS_INVALID;
    }
    let result = core::slice::from_raw_parts_mut(out, 3);
    let mut forward = p[4];
    for (i, (g, h)) in [(1.0, p[5]), (p[1], p[3]), (p[0], p[2])].iter().enumerate() {
        forward *= g;
        let d = 1.0 + forward * h;
        if d.abs() <= 1e-12 * (1.0 + (forward * h).abs()) {
            return CLIB_STATUS_SINGULAR;
        }
        forward /= d;
        if !forward.is_finite() {
            return CLIB_STATUS_OVERFLOW;
        }
        result[i] = forward;
    }
    CLIB_STATUS_OK
}

#[no_mangle]
pub unsafe extern "C" fn clib_pz_polynomial(
    roots: *const ClbCplx,
    count: c_int,
    coeff: *mut f64,
) -> c_int {
    if coeff.is_null() || !(0..=12).contains(&count) || (count > 0 && roots.is_null()) {
        return CLIB_STATUS_INVALID;
    }
    let roots = crate::core::cplx_slice(roots, count as usize);
    let mut a = [ClbCplx::new(0.0, 0.0); 13];
    a[0].re = 1.0;
    for (n, &root) in roots.iter().enumerate() {
        if !root.re.is_finite() || !root.im.is_finite() {
            return CLIB_STATUS_INVALID;
        }
        for j in (0..=n + 1).rev() {
            let prev = if j > 0 {
                a[j - 1]
            } else {
                ClbCplx::new(0.0, 0.0)
            };
            a[j] = crate::core::csub(prev, crate::core::cmul(root, a[j]));
        }
    }
    for i in 0..=count as usize {
        if !a[i].re.is_finite() || a[i].im.abs() > 1e-8 * a[i].re.abs().max(1.0) {
            return CLIB_STATUS_INVALID;
        }
        *coeff.add(i) = a[i].re;
    }
    CLIB_STATUS_OK
}

/// Unit-circle starting directions for one degree. A caller may keep this
/// workspace across gain samples, even when the coefficients and radius change.
#[repr(C)]
pub struct ClbRootWorkspace {
    directions: [ClbCplx; 12],
    degree: c_int,
}

fn root_direction(i: usize, n: usize) -> ClbCplx {
    let t = 2.0 * M_PI * (i as f64 + 0.17) / n as f64;
    ClbCplx::new(c_cos(t), c_sin(t))
}

/// Roots of an ascending real polynomial. Every returned root passes a scaled residual.
#[no_mangle]
pub unsafe extern "C" fn clib_polynomial_roots(
    coeff: *const f64,
    degree: c_int,
    roots: *mut ClbCplx,
) -> c_int {
    clib_polynomial_roots_cached(coeff, degree, roots, core::ptr::null_mut())
}

#[no_mangle]
pub unsafe extern "C" fn clib_polynomial_roots_cached(
    coeff: *const f64,
    degree: c_int,
    roots: *mut ClbCplx,
    workspace: *mut ClbRootWorkspace,
) -> c_int {
    if coeff.is_null() || roots.is_null() || !(1..=12).contains(&degree) {
        return CLIB_STATUS_INVALID;
    }
    let n = degree as usize;
    let c = core::slice::from_raw_parts(coeff, n + 1);
    if c.iter().any(|v| !v.is_finite()) || c[n] == 0.0 {
        return CLIB_STATUS_INVALID;
    }
    let out = core::slice::from_raw_parts_mut(roots, n);
    // Fujiwara bound avoids enormous initial radius from a large constant term.
    let mut radius = 1.0f64;
    for i in 0..n {
        radius = radius.max(2.0 * c_pow((c[i] / c[n]).abs(), 1.0 / (n - i) as f64));
    }
    let workspace = workspace.as_mut();
    if let Some(workspace) = workspace {
        if workspace.degree != degree {
            for (i, dir) in workspace.directions[..n].iter_mut().enumerate() {
                *dir = root_direction(i, n);
            }
            workspace.degree = degree;
        }
        for (root, dir) in out.iter_mut().zip(&workspace.directions) {
            *root = ClbCplx::new(radius * dir.re, radius * dir.im);
        }
    } else {
        for (i, root) in out.iter_mut().enumerate() {
            let dir = root_direction(i, n);
            *root = ClbCplx::new(radius * dir.re, radius * dir.im);
        }
    }
    for _ in 0..128 {
        let mut delta = 0.0f64;
        for i in 0..n {
            let v = crate::core::poly_eval_asc(c, out[i]);
            let mut den = ClbCplx::new(c[n], 0.0);
            for j in 0..n {
                if j != i {
                    den = crate::core::cmul(den, crate::core::csub(out[i], out[j]));
                }
            }
            if crate::core::cabs(den) < 1e-280 {
                return CLIB_STATUS_DIVERGED;
            }
            let d = crate::core::cdiv(v, den);
            delta = delta.max(crate::core::cabs(d) / (1.0 + crate::core::cabs(out[i])));
            out[i] = crate::core::csub(out[i], d);
        }
        if delta < 1e-10 {
            for &r in out.iter() {
                let mag = crate::core::cabs(r);
                let mut scale = c[n].abs();
                for i in (0..n).rev() {
                    scale = scale * mag + c[i].abs();
                }
                let residual = crate::core::cabs(crate::core::poly_eval_asc(c, r));
                if !mag.is_finite() || !scale.is_finite() || !residual.is_finite()
                    || residual > 1e-7 * scale.max(1e-300)
                {
                    return CLIB_STATUS_DIVERGED;
                }
            }
            return CLIB_STATUS_OK;
        }
    }
    CLIB_STATUS_DIVERGED
}

#[no_mangle]
pub unsafe extern "C" fn clib_feedback_stability(
    ng: *const f64,
    nd: c_int,
    dg: *const f64,
    dd: c_int,
    nh: *const f64,
    hn: c_int,
    dh: *const f64,
    hd: c_int,
    scratch: *mut ClbRouthResult,
) -> c_int {
    if scratch.is_null()
        || [ng, dg, nh, dh].iter().any(|p| p.is_null())
        || [nd, dd, hn, hd].iter().any(|n| !(0..=12).contains(n))
    {
        return CLIB_STATUS_INVALID;
    }
    let ng = core::slice::from_raw_parts(ng, nd as usize + 1);
    let dg = core::slice::from_raw_parts(dg, dd as usize + 1);
    let nh = core::slice::from_raw_parts(nh, hn as usize + 1);
    let dh = core::slice::from_raw_parts(dh, hd as usize + 1);
    if ng
        .iter()
        .chain(dg)
        .chain(nh)
        .chain(dh)
        .any(|v| !v.is_finite())
        || dg.iter().all(|v| *v == 0.0)
        || dh.iter().all(|v| *v == 0.0)
    {
        return CLIB_STATUS_INVALID;
    }
    let mut a = [0.0; 25];
    let mut b = [0.0; 25];
    let mut d = [0.0; 25];
    let na = crate::core::poly_mul_asc(dg, dh, &mut a);
    let nb = crate::core::poly_mul_asc(ng, nh, &mut b);
    let mut size = crate::core::poly_add_asc(&a[..na], &b[..nb], &mut d);
    if d[..size].iter().any(|v| !v.is_finite()) {
        return CLIB_STATUS_OVERFLOW;
    }
    while size > 1 && d[size - 1] == 0.0 {
        size -= 1;
    }
    if size == 1 {
        return if d[0] != 0.0 {
            CLIB_STATUS_OK
        } else {
            CLIB_STATUS_INVALID
        };
    }
    if size > 13 {
        return CLIB_STATUS_OVERFLOW;
    }
    let mut desc = [0.0; 13];
    for i in 0..size {
        desc[i] = d[size - 1 - i];
    }
    let status = crate::routh::clib_routh_table(desc.as_ptr(), (size - 1) as c_int, scratch);
    if status != CLIB_STATUS_OK {
        return status;
    }
    if (*scratch).stable == 1 {
        CLIB_STATUS_OK
    } else {
        CLIB_STATUS_DIVERGED
    }
}
fn mul(a: Poly, b: Poly) -> Poly {
    let mut p = [0.0; 5];
    for i in 0..5 {
        for j in 0..5 - i {
            p[i + j] += a[i] * b[j];
        }
    }
    p
}
fn sub(a: Poly, b: Poly) -> Poly {
    let mut p = a;
    for i in 0..5 {
        p[i] -= b[i];
    }
    p
}
fn eval(a: &Poly, n: usize, x: f64) -> f64 {
    let mut v = a[n];
    for i in (0..n).rev() {
        v = v * x + a[i];
    }
    v
}
fn insert(roots: &mut [f64; 32], count: &mut usize, x: f64) {
    if x.is_finite()
        && *count < 32
        && !roots[..*count].iter().any(|r| {
            (r - x).abs() <= 8.0 * f64::EPSILON * r.abs().max(x.abs()).max(f64::MIN_POSITIVE)
        })
    {
        roots[*count] = x;
        *count += 1;
    }
}
// Derivative partitioning isolates every real root, including even multiplicity.
fn roots_in(p: &Poly, degree: usize, lo: f64, hi: f64, out: &mut [f64; 32], count: &mut usize) {
    let mut n = degree;
    while n > 0 && p[n] == 0.0 {
        n -= 1;
    }
    if n == 0 {
        return;
    }
    if n == 1 {
        let x = -p[0] / p[1];
        if x > lo && x < hi {
            insert(out, count, x);
        }
        return;
    }
    let mut d = [0.0; 5];
    for i in 1..=n {
        d[i - 1] = i as f64 * p[i];
    }
    let mut critical = [0.0; 32];
    let mut nc = 0;
    roots_in(&d, n - 1, lo, hi, &mut critical, &mut nc);
    critical[..nc].sort_unstable_by(|a, b| a.partial_cmp(b).unwrap());
    let mut left = lo;
    for i in 0..=nc {
        let right = if i == nc { hi } else { critical[i] };
        let fl = eval(p, n, left);
        let fr = eval(p, n, right);
        if fl == 0.0 {
            insert(out, count, left);
        }
        if fr == 0.0 {
            insert(out, count, right);
        }
        if fl.is_sign_negative() != fr.is_sign_negative() && fl != 0.0 && fr != 0.0 {
            let root = crate::core::bisect(|x| eval(p, n, x), left, right);
            insert(out, count, root);
        }
        // Roundoff at a stationary repeated root.
        if i < nc {
            let mut scale = 0.0;
            let mut power = 1.0;
            for &a in p.iter().take(n + 1) {
                scale += a.abs() * power;
                power *= right.abs();
            }
            if fr.abs() <= 1e-12 * scale.max(1e-300) {
                insert(out, count, right);
            }
        }
        left = right;
    }
}

/// Exhaustive Hurwitz boundary isolation for affine coefficients, orders 1..4.
/// Boundaries are numerical roots of exact determinant polynomials, not a K grid.
/// 文案与数值算法共同消费的条件多项式，避免在解答层重算另一套判据。
pub struct HurwitzConditions {
    pub coefficients: [Poly; 5],
    pub delta2: Poly,
    pub delta3: Poly,
    pub order: usize,
}

impl HurwitzConditions {
    pub fn new(a: &[f64], b: &[f64], n: usize) -> Result<Self, c_int> {
        if !(1..=4).contains(&n)
            || a.len() <= n
            || b.len() <= n
            || a[..=n].iter().chain(&b[..=n]).any(|v| !v.is_finite())
        {
            return Err(CLIB_STATUS_INVALID);
        }
        let mut p = [[0.0; 5]; 5];
        for i in 0..=n {
            p[i][0] = a[i];
            p[i][1] = b[i];
        }
        let h2 = if n >= 3 {
            sub(mul(p[1], p[2]), mul(p[0], p[3]))
        } else {
            [0.0; 5]
        };
        let h3 = if n == 4 {
            sub(mul(p[3], h2), mul(mul(p[1], p[1]), p[4]))
        } else {
            [0.0; 5]
        };
        if h2.iter().chain(&h3).any(|v| !v.is_finite()) {
            return Err(CLIB_STATUS_OVERFLOW);
        }
        Ok(Self {
            coefficients: p,
            delta2: h2,
            delta3: h3,
            order: n,
        })
    }

    pub fn boundaries(&self, lo: f64, hi: f64, roots: &mut [f64; 32]) -> usize {
        let mut count = 0;
        insert(roots, &mut count, lo);
        insert(roots, &mut count, hi);
        for p in &self.coefficients[..=self.order] {
            roots_in(p, 1, lo, hi, roots, &mut count);
        }
        if self.order >= 3 {
            roots_in(&self.delta2, 2, lo, hi, roots, &mut count);
        }
        if self.order == 4 {
            roots_in(&self.delta3, 3, lo, hi, roots, &mut count);
        }
        roots[..count].sort_unstable_by(|a, b| a.partial_cmp(b).unwrap());
        count
    }

    /// A finite radius strictly beyond every real root of the nonconstant
    /// Hurwitz condition polynomials. The outer intervals extend to infinity.
    pub fn boundary_radius(&self) -> Option<f64> {
        let mut ratio = 1.0_f64;
        for p in self.coefficients[..=self.order]
            .iter().chain([&self.delta2, &self.delta3])
        {
            if let Some(n) = p.iter().rposition(|&coefficient| coefficient != 0.0) {
                for &coefficient in &p[..n] {
                    ratio = ratio.max((coefficient / p[n]).abs());
                }
            }
        }
        let radius = 2.0 * ratio + 1.0;
        if radius.is_finite() { Some(radius) } else { None }
    }
}

#[no_mangle]
pub unsafe extern "C" fn clib_routh_parameter_exact(
    offset: *const f64,
    slope: *const f64,
    order: c_int,
    lo: f64,
    hi: f64,
    out: *mut ClbRouthIntervals,
) -> c_int {
    if offset.is_null()
        || slope.is_null()
        || out.is_null()
        || !(1..=4).contains(&order)
        || !lo.is_finite()
        || !hi.is_finite()
        || lo >= hi
    {
        return CLIB_STATUS_INVALID;
    }
    let n = order as usize;
    let a = core::slice::from_raw_parts(offset, n + 1);
    let b = core::slice::from_raw_parts(slope, n + 1);
    if a.iter().chain(b.iter()).any(|x| !x.is_finite()) {
        return CLIB_STATUS_INVALID;
    }
    let conditions = match HurwitzConditions::new(a, b, n) {
        Ok(c) => c,
        Err(s) => return s,
    };
    let mut roots = [0.0; 32];
    let nr = conditions.boundaries(lo, hi, &mut roots);
    let r = &mut *out;
    r.interval_count = 0;
    r.sample_count = 0;
    for i in 0..nr - 1 {
        let k = roots[i] + (roots[i + 1] - roots[i]) * 0.5;
        let leading = a[0] + b[0] * k;
        if !leading.is_finite() {
            return CLIB_STATUS_OVERFLOW;
        }
        if leading == 0.0 {
            continue;
        }
        let mut c = [0.0; 5];
        for j in 0..=n {
            c[j] = (a[j] + b[j] * k) / leading;
        }
        if c[..=n].iter().any(|v| !v.is_finite()) {
            return CLIB_STATUS_OVERFLOW;
        }
        let stable = c[..=n].iter().all(|v| v.is_finite() && *v > 0.0)
            && (n < 3 || c[1] * c[2] > c[3])
            && (n < 4 || c[1] * c[2] * c[3] > c[3] * c[3] + c[1] * c[1] * c[4]);
        if stable {
            let j = r.interval_count as usize;
            if j >= CLIB_MAX_INTERVALS {
                return CLIB_STATUS_OVERFLOW;
            }
            r.lo[j] = roots[i];
            r.hi[j] = roots[i + 1];
            r.interval_count += 1;
        }
    }
    CLIB_STATUS_OK
}

#[no_mangle]
pub unsafe extern "C" fn clib_parameter_solve(
    method: c_int,
    args: *const f64,
    value: *mut f64,
) -> c_int {
    if args.is_null() || value.is_null() {
        return CLIB_STATUS_INVALID;
    }
    let p = core::slice::from_raw_parts(args, 3);
    if p.iter().any(|v| !v.is_finite()) {
        return CLIB_STATUS_INVALID;
    }
    let x = match method {
        0 if p[0] != 0.0 => (p[2] - p[1]) / p[0], // a*x+b=c
        1 if p[0] > 0.0 && p[0] < 100.0 => {
            let l = c_log(p[0] / 100.0);
            -l / c_hypot(M_PI, l) // overshoot -> damping
        }
        2 if p[0] > 0.0 && p[0] < 1.0 && p[1] > 0.0 => M_PI / (p[1] * c_sqrt(1.0 - p[0] * p[0])), // peak time -> wn
        3 if p[0] > 0.0 && p[0] < 1.0 && p[1] > 0.0 => 4.0 / (p[0] * p[1]), // textbook 2% ts -> wn (approximate)
        4 if p[0] != 0.0 => p[1] / p[0], // DC step experiment -> gain
        5 if p[0] > 0.0 => 1.0 / p[0],   // corner omega -> T
        6 if p[0] > 0.0 && p[1] >= 0.0 => c_sqrt(p[1] / p[0]), // mass/stiffness
        7 if p[0] > 0.0 && p[2] > 0.0 && p[1] >= 0.0 => p[1] / (2.0 * c_sqrt(p[0]) * c_sqrt(p[2])), // m,c,k -> damping
        _ => return CLIB_STATUS_INVALID,
    };
    if !x.is_finite() {
        return CLIB_STATUS_INVALID;
    }
    *value = x;
    CLIB_STATUS_OK
}

/// Coefficients shared by every time sample of one step response.
#[repr(C)]
pub struct ClbStepResponse {
    wn: f64,
    first: f64,
    second: f64,
    third: f64,
    regime: c_int,
}

impl ClbStepResponse {
    fn new(zeta: f64, wn: f64) -> Option<Self> {
        if !zeta.is_finite() || !wn.is_finite() || zeta < 0.0 || wn <= 0.0 {
            return None;
        }
        let (regime, first, second, third) = if (zeta - 1.0).abs() < 1e-7 {
            (1, 0.0, 0.0, 0.0)
        } else if zeta < 1.0 {
            let d = c_sqrt(1.0 - zeta * zeta);
            (2, zeta, d, zeta / d)
        } else {
            let d = c_sqrt(zeta * zeta - 1.0);
            let slow = -1.0 / (zeta + d);
            let fast = -(zeta + d);
            (3, slow, fast, slow - fast)
        };
        Some(Self { wn, first, second, third, regime })
    }

    fn value_at(&self, t: f64) -> f64 {
        let u = self.wn * t;
        match self.regime {
            1 => 1.0 - (1.0 + u) * c_exp(-u),
            2 => {
                let angle = self.second * u;
                1.0 - c_exp(-self.first * u) * (c_cos(angle) + self.third * c_sin(angle))
            }
            3 => {
                let (slow, fast) = (self.first, self.second);
                1.0 + (fast * c_exp(slow * u) - slow * c_exp(fast * u)) / self.third
            }
            _ => f64::NAN,
        }
    }
}

#[no_mangle]
pub unsafe extern "C" fn clib_step_response_prepare(
    zeta: f64,
    wn: f64,
    response: *mut ClbStepResponse,
) -> c_int {
    if response.is_null() {
        return CLIB_STATUS_INVALID;
    }
    let Some(prepared) = ClbStepResponse::new(zeta, wn) else {
        return CLIB_STATUS_INVALID;
    };
    response.write(prepared);
    CLIB_STATUS_OK
}

#[no_mangle]
pub unsafe extern "C" fn clib_step_response_value(
    response: *const ClbStepResponse,
    t: f64,
    value: *mut f64,
) -> c_int {
    if response.is_null() || value.is_null() || !t.is_finite() || t < 0.0 {
        return CLIB_STATUS_INVALID;
    }
    if (*response).regime == 0 {
        return CLIB_STATUS_INVALID;
    }
    let y = (*response).value_at(t);
    if !y.is_finite() {
        return CLIB_STATUS_DIVERGED;
    }
    *value = y;
    CLIB_STATUS_OK
}

/// Unit DC gain, no zeros, zero initial conditions, unit step; all stable damping regimes.
#[no_mangle]
pub unsafe extern "C" fn clib_second_order_response(
    zeta: f64,
    wn: f64,
    t: f64,
    value: *mut f64,
) -> c_int {
    if value.is_null()
        || !t.is_finite()
        || t < 0.0
    {
        return CLIB_STATUS_INVALID;
    }
    let Some(response) = ClbStepResponse::new(zeta, wn) else {
        return CLIB_STATUS_INVALID;
    };
    clib_step_response_value(&response, t, value)
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn independent_parameter_and_response_values() {
        unsafe {
            let mut v = 0.0;
            assert_eq!(
                clib_parameter_solve(0, [2.0, 3.0, 11.0].as_ptr(), &mut v),
                1
            );
            assert!((v - 4.0).abs() < 1e-12);
            assert_eq!(
                clib_parameter_solve(0, [0.0, 3.0, 11.0].as_ptr(), &mut v),
                -1
            );
            assert_eq!(
                clib_parameter_solve(1, [100.0, 0.0, 0.0].as_ptr(), &mut v),
                -1
            );
            assert_eq!(clib_parameter_solve(7, [2.0, 4.0, 8.0].as_ptr(), &mut v), 1);
            assert!((v - 0.5).abs() < 1e-12);
            for z in [0.0, 0.5, 1.0, 2.0] {
                assert_eq!(clib_second_order_response(z, 2.0, 0.0, &mut v), 1);
                assert!(v.abs() < 1e-12);
            }
            clib_second_order_response(1.0, 2.0, 0.5, &mut v);
            assert!((v - (1.0 - 2.0 * c_exp(-1.0))).abs() < 1e-12);
            clib_second_order_response(0.0, 2.0, M_PI / 2.0, &mut v);
            assert!((v - 2.0).abs() < 1e-12);
        }
    }
}
