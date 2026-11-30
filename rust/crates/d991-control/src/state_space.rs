//! 状态空间分析:可控/可观性、传递函数综合(Faddeev-LeVerrier)、
//! 特征值(单位首一特征多项式上的 Durand-Kerner)与特征向量
//! (A - λI 的复数消元),直译 control_core.asm 的 transfer_*/eigen_*/eigenvector_*。

use crate::cmath::*;
use crate::core::*;
use crate::types::*;

use core::ffi::c_int;

fn matrix_valid(a: *const f64, order: c_int) -> bool {
    !a.is_null() && (1..=CLIB_MAX_N as c_int).contains(&order)
}

#[no_mangle]
pub unsafe extern "C" fn clib_controllability(
    a_row_major: *const f64,
    order: c_int,
    b: *const f64,
    out: *mut ClbCtrlResult,
) -> c_int {
    if out.is_null() || !matrix_valid(a_row_major, order) || b.is_null() {
        return CLIB_STATUS_INVALID;
    }
    let order = order as usize;
    let a = core::slice::from_raw_parts(a_row_major, order * order);
    let b = core::slice::from_raw_parts(b, order);
    let out = &mut *out;
    if a.iter().chain(b).any(|v| !v.is_finite()) {
        return CLIB_STATUS_INVALID;
    }

    out.order = order as c_int;
    let mut col = [0.0f64; CLIB_MAX_N];
    let mut next = [0.0f64; CLIB_MAX_N];
    col[..order].copy_from_slice(b);
    for k in 0..order {
        for i in 0..order {
            out.q[i * order + k] = col[i]; /* 列 k = A^k B */
        }
        if k + 1 == order { break; } // A^order B is never consumed.
        for i in 0..order {
            let mut sum = 0.0;
            for j in 0..order {
                sum += a[i * order + j] * col[j];
            }
            next[i] = sum;
        }
        col[..order].copy_from_slice(&next[..order]);
    }
    let mut work = [0.0f64; CLIB_MAX_N * CLIB_MAX_N];
    work[..order * order].copy_from_slice(&out.q[..order * order]);
    out.rank = rank(&mut work, order, order) as c_int;
    out.controllable = c_int::from(out.rank as usize == order);
    if out.q[..order * order].iter().any(|v| !v.is_finite()) {
        return CLIB_STATUS_OVERFLOW;
    }
    CLIB_STATUS_OK
}

#[no_mangle]
pub unsafe extern "C" fn clib_observability(
    a_row_major: *const f64,
    order: c_int,
    c: *const f64,
    out: *mut ClbObsResult,
) -> c_int {
    if out.is_null() || !matrix_valid(a_row_major, order) || c.is_null() {
        return CLIB_STATUS_INVALID;
    }
    let order = order as usize;
    let a = core::slice::from_raw_parts(a_row_major, order * order);
    let c = core::slice::from_raw_parts(c, order);
    let out = &mut *out;
    if a.iter().chain(c).any(|v| !v.is_finite()) {
        return CLIB_STATUS_INVALID;
    }

    out.order = order as c_int;
    let mut row = [0.0f64; CLIB_MAX_N];
    let mut next = [0.0f64; CLIB_MAX_N];
    row[..order].copy_from_slice(c);
    for k in 0..order {
        for i in 0..order {
            out.q[k * order + i] = row[i]; /* 行 k = C A^k */
        }
        if k + 1 == order { break; } // C A^order is never consumed.
        for i in 0..order {
            let mut sum = 0.0;
            for j in 0..order {
                sum += row[j] * a[j * order + i];
            }
            next[i] = sum;
        }
        row[..order].copy_from_slice(&next[..order]);
    }
    let mut work = [0.0f64; CLIB_MAX_N * CLIB_MAX_N];
    work[..order * order].copy_from_slice(&out.q[..order * order]);
    out.rank = rank(&mut work, order, order) as c_int;
    out.observable = c_int::from(out.rank as usize == order);
    if out.q[..order * order].iter().any(|v| !v.is_finite()) {
        return CLIB_STATUS_OVERFLOW;
    }
    CLIB_STATUS_OK
}

/// Faddeev-LeVerrier:M_1 = I,c_k = -tr(A M_k)/k,M_{k+1} = A M_k + c_k I。
/// 特征多项式降幂 s^n + c_1 s^{n-1} + ... + c_n;可选输出 C M_k B。
fn faddeev(
    a: &[f64],
    order: usize,
    den_desc: &mut [f64],
    b: Option<&[f64]>,
    c: Option<&[f64]>,
    mut c_mb: Option<&mut [f64]>,
) {
    let mut m = [0.0f64; CLIB_MAX_N * CLIB_MAX_N];
    let mut am = [0.0f64; CLIB_MAX_N * CLIB_MAX_N];
    for v in m[..order * order].iter_mut() {
        *v = 0.0;
    }
    for i in 0..order {
        m[i * order + i] = 1.0;
    }
    den_desc[0] = 1.0;
    for k in 1..=order {
        let mut trace = 0.0;
        for i in 0..order {
            // The final recurrence only consumes tr(A M_n), not its off-diagonal entries.
            let columns = if k == order { i..i + 1 } else { 0..order };
            for j in columns {
                let mut sum = 0.0;
                for l in 0..order {
                    sum += a[i * order + l] * m[l * order + j];
                }
                am[i * order + j] = sum;
            }
            trace += am[i * order + i];
        }
        den_desc[k] = -trace / k as f64;
        if let (Some(b), Some(c)) = (b, c) {
            if let Some(c_mb) = c_mb.as_deref_mut() {
                /* C M_k B,M_k 取更新前的 m。 */
                let mut v = 0.0;
                for i in 0..order {
                    for j in 0..order {
                        v += c[i] * m[i * order + j] * b[j];
                    }
                }
                c_mb[k - 1] = v;
            }
        }
        if k < order {
            m[..order * order].copy_from_slice(&am[..order * order]);
            for i in 0..order {
                m[i * order + i] += den_desc[k];
            }
        }
    }
}

#[no_mangle]
pub unsafe extern "C" fn clib_transfer_function(
    a_row_major: *const f64,
    order: c_int,
    b: *const f64,
    c: *const f64,
    d: f64,
    out: *mut ClbTransferResult,
) -> c_int {
    if out.is_null() || !matrix_valid(a_row_major, order) || b.is_null() || c.is_null() {
        return CLIB_STATUS_INVALID;
    }
    let order = order as usize;
    let a = core::slice::from_raw_parts(a_row_major, order * order);
    let b = core::slice::from_raw_parts(b, order);
    let c = core::slice::from_raw_parts(c, order);
    let out = &mut *out;
    if !d.is_finite() || a.iter().chain(b).chain(c).any(|v| !v.is_finite()) {
        return CLIB_STATUS_INVALID;
    }

    out.order = order as c_int;
    let mut c_mb = [0.0f64; CLIB_MAX_N];
    faddeev(
        a,
        order,
        &mut out.den_desc,
        Some(b),
        Some(c),
        Some(&mut c_mb),
    );
    /* num_desc = [0, C M_1 B, ..., C M_n B] + d * den_desc */
    let mut part = [0.0f64; CLIB_MAX_N + 1];
    part[0] = 0.0;
    for k in 1..=order {
        part[k] = c_mb[k - 1];
    }
    for k in 0..=order {
        out.num_desc[k] = part[k] + d * out.den_desc[k];
    }
    if out.num_desc[..=order]
        .iter()
        .chain(&out.den_desc[..=order])
        .any(|v| !v.is_finite())
    {
        return CLIB_STATUS_OVERFLOW;
    }
    CLIB_STATUS_OK
}

/* --- Durand-Kerner 特征值 --- */
fn durand_kerner(den_desc: &[f64], order: usize, re: &mut [f64], im: &mut [f64]) -> c_int {
    let mut radius = 0.0f64;
    for &m in den_desc[1..=order].iter() {
        let m = c_fabs(m);
        if m > radius {
            radius = m;
        }
    }
    radius += 1.0;
    for i in 0..order {
        let angle = 2.0 * M_PI * i as f64 / order as f64 + 0.17320508075688773;
        re[i] = c_cos(angle) * radius;
        im[i] = c_sin(angle) * radius;
    }
    for _iter in 0..128 {
        let mut delta = 0.0f64;
        for i in 0..order {
            /* p(lambda_i):降幂复数 Horner。 */
            let mut pr = 1.0f64;
            let mut pi = 0.0f64;
            for j in 1..=order {
                let nr = pr * re[i] - pi * im[i] + den_desc[j];
                let ni = pr * im[i] + pi * re[i];
                pr = nr;
                pi = ni;
            }
            /* 分母:Π (λ_i - λ_j),j ≠ i。 */
            let mut dr = 1.0f64;
            let mut di = 0.0f64;
            for j in 0..order {
                if j == i {
                    continue;
                }
                let fr = re[i] - re[j];
                let fi = im[i] - im[j];
                let gr = dr * fr - di * fi;
                let gi = dr * fi + di * fr;
                dr = gr;
                di = gi;
            }
            let den = dr * dr + di * di;
            if den < 1e-24 {
                /* 分离重合的估计并重试。 */
                re[i] += (i + 1) as f64 * 1e-7;
                im[i] += (order - i) as f64 * 1e-7;
                delta = 1.0;
                continue;
            }
            /* delta_i = p / 分母 */
            let ur = (pr * dr + pi * di) / den;
            let ui = (pi * dr - pr * di) / den;
            {
                let mag = c_hypot(ur, ui);
                if mag > delta {
                    delta = mag;
                }
            }
            re[i] -= ur;
            im[i] -= ui;
        }
        if delta < 1e-10 {
            for v in im[..order].iter_mut() {
                if c_fabs(*v) < 1e-9 {
                    *v = 0.0;
                }
            }
            return CLIB_STATUS_OK;
        }
    }
    CLIB_STATUS_DIVERGED
}

#[no_mangle]
pub unsafe extern "C" fn clib_eigen(
    a_row_major: *const f64,
    order: c_int,
    out: *mut ClbEigenResult,
) -> c_int {
    if out.is_null() || !matrix_valid(a_row_major, order) {
        return CLIB_STATUS_INVALID;
    }
    let order = order as usize;
    let src = core::slice::from_raw_parts(a_row_major, order * order);
    if src.iter().any(|v| !v.is_finite()) {
        return CLIB_STATUS_INVALID;
    }
    let out = &mut *out;
    let mut a = [0.0f64; CLIB_MAX_N * CLIB_MAX_N];
    a[..order * order].copy_from_slice(src);
    faddeev(&a, order, &mut out.char_poly_desc, None, None, None);

    let mut vr = [0.0f64; CLIB_MAX_N];
    let mut vi = [0.0f64; CLIB_MAX_N];
    let triangular = (0..order).all(|r| (0..r).all(|c| a[r * order + c] == 0.0))
        || (0..order).all(|r| (r + 1..order).all(|c| a[r * order + c] == 0.0));
    let status = if triangular {
        for i in 0..order {
            vr[i] = a[i * order + i];
            vi[i] = 0.0;
        }
        CLIB_STATUS_OK
    } else {
        durand_kerner(&out.char_poly_desc, order, &mut vr, &mut vi)
    };
    if status != CLIB_STATUS_OK {
        return status;
    }
    for i in 0..order {
        out.eig_re[i] = vr[i];
        out.eig_im[i] = vi[i];
    }

    /* 特征向量:A - λI 的单位范数零空间向量,每根一个;
     * 重根依次取后续自由列;零空间维数低于根重数说明不可对角化。 */
    for i in 0..order {
        let mut m_re = [0.0f64; CLIB_MAX_N * CLIB_MAX_N];
        let mut m_im = [0.0f64; CLIB_MAX_N * CLIB_MAX_N];
        let mut pivot_col = [-1isize; CLIB_MAX_N];
        let mut pivot_row = 0usize;
        let mut rank_n = 0usize;
        let mut multiplicity = 0usize;
        let mut earlier = 0usize;
        let mut free_col: isize = -1;
        let mut free_seen = 0usize;

        for row in 0..order {
            for col in 0..order {
                m_re[row * order + col] = a[row * order + col];
                m_im[row * order + col] = if row == col { -vi[i] } else { 0.0 };
            }
            m_re[row * order + row] -= vr[i];
        }
        /* 列主元消元。 */
        let mut col = 0usize;
        while col < order && pivot_row < order {
            let mut best: isize = -1;
            let mut best_mag = 0.0f64;
            for row in pivot_row..order {
                let mag = m_re[row * order + col] * m_re[row * order + col]
                    + m_im[row * order + col] * m_im[row * order + col];
                if mag > best_mag {
                    best_mag = mag;
                    best = row as isize;
                }
            }
            if best < 0 || best_mag < 1e-14 {
                col += 1;
                continue;
            }
            let best = best as usize;
            for k in 0..order {
                m_re.swap(pivot_row * order + k, best * order + k);
                m_im.swap(pivot_row * order + k, best * order + k);
            }
            pivot_col[col] = pivot_row as isize;
            for row in pivot_row + 1..order {
                let den = m_re[pivot_row * order + col] * m_re[pivot_row * order + col]
                    + m_im[pivot_row * order + col] * m_im[pivot_row * order + col];
                let fr = (m_re[row * order + col] * m_re[pivot_row * order + col]
                    + m_im[row * order + col] * m_im[pivot_row * order + col])
                    / den;
                let fi = (m_im[row * order + col] * m_re[pivot_row * order + col]
                    - m_re[row * order + col] * m_im[pivot_row * order + col])
                    / den;
                for k in col..order {
                    let gr = m_re[pivot_row * order + k];
                    let gi = m_im[pivot_row * order + k];
                    let pr = fr * gr - fi * gi;
                    let pi = fr * gi + fi * gr;
                    m_re[row * order + k] -= pr;
                    m_im[row * order + k] -= pi;
                }
            }
            pivot_row += 1;
            rank_n += 1;
            col += 1;
        }
        /* 根的重数与之前的重合根。 */
        for k in 0..order {
            let d2 = (vr[i] - vr[k]) * (vr[i] - vr[k]) + (vi[i] - vi[k]) * (vi[i] - vi[k]);
            if d2 < 1e-12 {
                multiplicity += 1;
                if k < i {
                    earlier += 1;
                }
            }
        }
        if order - rank_n < multiplicity {
            return CLIB_STATUS_SINGULAR;
        }
        /* 选第 (earlier+1) 个自由列。 */
        for c in 0..order {
            if pivot_col[c] == -1 {
                if free_seen == earlier {
                    free_col = c as isize;
                    break;
                }
                free_seen += 1;
            }
        }
        if free_col < 0 {
            return CLIB_STATUS_SINGULAR;
        }
        let free_col = free_col as usize;
        for row in 0..order {
            out.vec_re[row * order + i] = 0.0;
            out.vec_im[row * order + i] = 0.0;
        }
        out.vec_re[free_col * order + i] = 1.0;
        for c in (0..order).rev() {
            let p = pivot_col[c];
            if p == -1 {
                continue;
            }
            let p = p as usize;
            let mut sr = 0.0f64;
            let mut si = 0.0f64;
            for k in c + 1..order {
                let gr = m_re[p * order + k];
                let gi = m_im[p * order + k];
                let vrk = out.vec_re[k * order + i];
                let vik = out.vec_im[k * order + i];
                sr += gr * vrk - gi * vik;
                si += gr * vik + gi * vrk;
            }
            let den = m_re[p * order + c] * m_re[p * order + c]
                + m_im[p * order + c] * m_im[p * order + c];
            out.vec_re[c * order + i] =
                -(sr * m_re[p * order + c] + si * m_im[p * order + c]) / den;
            out.vec_im[c * order + i] =
                -(si * m_re[p * order + c] - sr * m_im[p * order + c]) / den;
        }
        let mut norm = 0.0f64;
        for row in 0..order {
            norm += out.vec_re[row * order + i] * out.vec_re[row * order + i]
                + out.vec_im[row * order + i] * out.vec_im[row * order + i];
        }
        norm = c_sqrt(norm);
        if norm > 0.0 {
            for row in 0..order {
                out.vec_re[row * order + i] /= norm;
                out.vec_im[row * order + i] /= norm;
            }
        }
    }
    // An iteration stopping is insufficient: verify every Av=lambda*v.
    for k in 0..order {
        let mut scale = 0.0f64;
        let mut residual = 0.0f64;
        for r in 0..order {
            let mut v = ClbCplx::new(0.0, 0.0);
            for c in 0..order {
                let z = ClbCplx::new(out.vec_re[c * order + k], out.vec_im[c * order + k]);
                v = cadd(v, cmul(ClbCplx::new(a[r * order + c], 0.0), z));
                scale += a[r * order + c].abs() * cabs(z);
            }
            let lv = cmul(
                ClbCplx::new(vr[k], vi[k]),
                ClbCplx::new(out.vec_re[r * order + k], out.vec_im[r * order + k]),
            );
            residual = residual.max(cabs(csub(v, lv)));
        }
        if !residual.is_finite() || residual > 1e-7 * (1.0 + scale) {
            return CLIB_STATUS_DIVERGED;
        }
    }
    CLIB_STATUS_OK
}
