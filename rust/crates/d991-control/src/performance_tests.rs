//! Opt-in host timing; excludes UI, drawing, allocation and device I/O.
extern crate std;

use crate::{margin::clib_margin_kmax, state_space::clib_transfer_function, types::*};
use core::hint::black_box;
use std::time::Instant;

#[test]
#[ignore = "host benchmark: run with --release --ignored --nocapture"]
fn plot_grid_benchmark() {
    use crate::{cmath::*, course::clib_plot_log_grid};
    let mut output=[0.0;32];
    let started=Instant::now();
    for _ in 0..100000 {
        for i in 0..32 {
            let lo=black_box(0.001);let hi=black_box(1000.0);
            output[i]=c_exp(c_log(lo)+(c_log(hi)-c_log(lo))*(i+64) as f64/256.0);
        }
        black_box(&output);
    }
    std::println!("plot grid legacy 100000 x32: {:?}",started.elapsed());
    let started=Instant::now();
    for _ in 0..100000 {
        assert_eq!(unsafe {clib_plot_log_grid(black_box(0.001),black_box(1000.0),64,32,257,output.as_mut_ptr())},CLIB_STATUS_OK);
        black_box(&output);
    }
    std::println!("plot grid shared logs 100000 x32: {:?}",started.elapsed());
}

#[test]
#[ignore = "host benchmark: run with --release --ignored --nocapture"]
fn numerical_kernel_benchmark() {
    let poles = [ClbCplx::new(0.0, 0.0), ClbCplx::new(-1.0, 0.0), ClbCplx::new(-2.0, 0.0)];
    let mut margin: ClbMarginKmax = unsafe { core::mem::zeroed() };
    let start = Instant::now();
    for _ in 0..10000 {
        assert_eq!(unsafe { clib_margin_kmax(black_box(poles.as_ptr()), 3,
            black_box(45.0), 0.01, 10.0, &mut margin) }, CLIB_STATUS_OK);
        black_box(&margin);
    }
    std::println!("kmax 10000: {:?}; omega={:.17} k={:.17}", start.elapsed(), margin.omega, margin.k_max);
    let mut a = [0.0; CLIB_MAX_N * CLIB_MAX_N];
    let b = [1.0; CLIB_MAX_N];
    let c = [0.5; CLIB_MAX_N];
    for i in 0..CLIB_MAX_N {
        a[i * CLIB_MAX_N + i] = -(i as f64 + 1.0);
        if i + 1 < CLIB_MAX_N { a[i * CLIB_MAX_N + i + 1] = 0.25; }
    }
    let mut transfer: ClbTransferResult = unsafe { core::mem::zeroed() };
    let start = Instant::now();
    for _ in 0..10000 {
        assert_eq!(unsafe { clib_transfer_function(black_box(a.as_ptr()), CLIB_MAX_N as _,
            b.as_ptr(), c.as_ptr(), 0.0, &mut transfer) }, CLIB_STATUS_OK);
        black_box(&transfer);
    }
    std::println!("transfer order 8 x10000: {:?}; constant={:.17}", start.elapsed(), transfer.den_desc[CLIB_MAX_N]);
}
