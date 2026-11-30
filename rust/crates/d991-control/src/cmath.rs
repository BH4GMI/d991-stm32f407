//! libm 的 extern "C" 绑定(仅 control_lib 用到的子集)。
//!
//! 浮点函数全部经 extern "C" 调用与 C 实现相同的平台 libc/libm
//! (主机 mingw / 固件 newlib-nano),保证与 C 基线逐位一致。

macro_rules! extern_math {
    ($($alias:ident = $name:ident($($arg:ident: $ty:ty),*) -> $ret:ty;)*) => {
        extern "C" {
            $(fn $name($($arg: $ty),*) -> $ret;)*
        }
        $(
            #[inline]
            pub fn $alias($($arg: $ty),*) -> $ret {
                unsafe { $name($($arg),*) }
            }
        )*
    };
}

extern_math! {
    c_sin = sin(x: f64) -> f64;
    c_cos = cos(x: f64) -> f64;
    c_exp = exp(x: f64) -> f64;
    c_log = log(x: f64) -> f64;
    c_log10 = log10(x: f64) -> f64;
    c_pow = pow(x: f64, y: f64) -> f64;
    c_sqrt = sqrt(x: f64) -> f64;
    c_hypot = hypot(x: f64, y: f64) -> f64;
    c_floor = floor(x: f64) -> f64;
    c_fabs = fabs(x: f64) -> f64;
    c_atan2 = atan2(y: f64, x: f64) -> f64;
}

/// C `M_PI`。
pub(crate) const M_PI: f64 = 3.14159265358979323846_264338327950288;
