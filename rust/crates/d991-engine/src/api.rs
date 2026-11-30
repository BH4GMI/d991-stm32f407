//! calculator_engine.h 的 C ABI 导出层:符号名与签名逐一对应 C 实现。
#![allow(dead_code)]

use crate::algebra as alg;
use crate::cmath::*;
use crate::decimal::Decimal;
use crate::format as fmt;
use crate::linalg as la;
use crate::parser;
use crate::types::*;

use core::ffi::{c_char, c_void};
use core::ptr;

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_format_engineering_symbol(
    value: f64,
    text: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    fmt::format_engineering_symbol(value, text, capacity)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_apply_rounding(
    expression: *const c_char,
    format: u8,
    destination: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    crate::catalog::apply_rounding(expression, format, destination, capacity)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_divide_remainder(
    a: f64,
    b: f64,
    quotient: *mut f64,
    remainder: *mut f64,
    is_remainder: *mut bool,
) -> CalcStatus {
    if quotient.is_null() || remainder.is_null() || is_remainder.is_null() {
        return CalcStatus::ErrorArgument;
    }
    match crate::catalog::divide_remainder(a, b) {
        Ok((q, r, valid)) => {
            *quotient = q;
            *remainder = r;
            *is_remainder = valid;
            CalcStatus::Ok
        }
        Err(error) => error,
    }
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_expand_functions(
    expression: *const c_char,
    f: *const c_char,
    g: *const c_char,
    destination: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    crate::catalog::expand_functions(expression, f, g, destination, capacity)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_statistics_quantile(
    statistics: *const CalcStatistics,
    probability: f64,
    y_axis: bool,
    result: *mut f64,
) -> CalcStatus {
    if result.is_null() { return CalcStatus::ErrorArgument; }
    let mut staged = 0.0;
    let status = la::statistics_quantile(statistics, probability, y_axis, &mut staged);
    if status != CalcStatus::Ok { return status; }
    if !finite_number(staged) { return CalcStatus::ErrorOverflow; }
    *result = staged;
    CalcStatus::Ok
}

#[no_mangle]
pub unsafe extern "C" fn calculator_statistics_predict_x(
    regression: *const CalcRegression,
    kind: CalcRegressionType,
    y: f64,
    roots: *mut f64,
    count: *mut usize,
) -> CalcStatus {
    if regression.is_null() || roots.is_null() || count.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let mut staged = [0.0; 2];
    let mut staged_count = 0;
    let status = la::statistics_predict_x(regression, kind, y, staged.as_mut_ptr(), &mut staged_count);
    if status == CalcStatus::Ok {
        if staged_count > 2 || staged[..staged_count].iter().any(|value| !finite_number(*value)) {
            return CalcStatus::ErrorOverflow;
        }
        core::ptr::copy_nonoverlapping(staged.as_ptr(), roots, staged_count);
        *count = staged_count;
    }
    status
}

/// `calculator_engine_init`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_init(engine: *mut CalculatorEngine) {
    if engine.is_null() {
        return;
    }
    ptr::write_bytes(
        engine as *mut u8,
        0,
        core::mem::size_of::<CalculatorEngine>(),
    );
    (*engine).angle = CalcAngle::Deg;
    (*engine).random_state = 0x6D2B79F5;
    (*engine).decimal_valid_mask = 0x03ff;
    (*engine).display_settings = CalcDisplaySettings::default();
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_get_capabilities(
    capabilities: *mut CalcEngineCapabilities,
    capacity: usize,
    abi_version: u32,
) -> CalcStatus {
    if capabilities.is_null()
        || capacity < core::mem::size_of::<CalcEngineCapabilities>()
        || abi_version != CALC_ENGINE_CAPABILITIES_ABI_VERSION
    {
        return CalcStatus::ErrorArgument;
    }
    ptr::write(
        capabilities,
        CalcEngineCapabilities {
            abi_version: CALC_ENGINE_CAPABILITIES_ABI_VERSION,
            feature_flags: CALC_CAP_COMPLEX
                | CALC_CAP_EXACT_FORMAT
                | CALC_CAP_DECIMAL_REAL
                | CALC_CAP_CUSTOM_FUNCTIONS
                | CALC_CAP_STATISTICS
                | CALC_CAP_SOLVE_JOB
                | CALC_CAP_INTEGRATE_JOB
                | CALC_CAP_DERIVATIVE_JOB
                | CALC_CAP_CW_RANGE
                | CALC_CAP_RESULT_NODE
                | CALC_CAP_SUM_PRODUCT_JOB
                | CALC_CAP_DECIMAL_VECTOR | CALC_CAP_DECIMAL_MATRIX,
            max_expression_bytes: 191,
            max_statistics_rows: CALC_ENGINE_STAT_CAPACITY as u16,
            max_table_rows: CALC_ENGINE_TABLE_CAPACITY as u16,
            max_matrix_dimension: CALC_ENGINE_MAX_MATRIX_SIZE as u8,
            max_vector_dimension: 3,
            max_polynomial_degree: 4,
            numeric_job_state_count: 5,
            reserved: [0; 2],
        },
    );
    CalcStatus::Ok
}

/// Keep the decimal shadow of a legacy binary64 answer in sync after a C-side
/// algorithm writes directly to `ans`.
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_decimal_from_f64(
    value: f64,
    result: *mut crate::decimal::Decimal,
) -> CalcStatus {
    if result.is_null() || !finite_number(value) {
        return CalcStatus::ErrorArgument;
    }
    let Some(decimal) = crate::decimal::Decimal::from_f64(value) else {
        return CalcStatus::ErrorOverflow;
    };
    *result = decimal;
    CalcStatus::Ok
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_decimal_to_f64(
    value: *const Decimal,
    result: *mut f64,
) -> CalcStatus {
    if value.is_null() || result.is_null() || !(*value).is_valid() {
        return CalcStatus::ErrorArgument;
    }
    let binary = (*value).to_f64();
    if !binary.is_finite() {
        return CalcStatus::ErrorOverflow;
    }
    *result = binary;
    CalcStatus::Ok
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_decimal_to_roundtrip_text_v1(
    value: *const Decimal,
    output: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    if value.is_null() || output.is_null() || capacity < 2 || !(*value).is_valid() {
        return CalcStatus::ErrorArgument;
    }
    let buffer = core::slice::from_raw_parts_mut(output as *mut u8, capacity);
    let Some(length) = (*value).format_scientific(&mut buffer[..capacity - 1]) else {
        return CalcStatus::ErrorCapacity;
    };
    buffer[length] = 0;
    CalcStatus::Ok
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_sync_decimal_ans(
    engine: *mut CalculatorEngine,
    value: f64,
) -> CalcStatus {
    if engine.is_null() || !finite_number(value) {
        return CalcStatus::ErrorArgument;
    }
    crate::decimal::sync_engine_answer(&mut *engine, value);
    CalcStatus::Ok
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_sync_decimal_ans_v1(
    engine: *mut CalculatorEngine,
    value: *const Decimal,
) -> CalcStatus {
    if engine.is_null() || value.is_null() ||
        !(*value).is_valid() || !(*value).is_within_cw_range() {
        return CalcStatus::ErrorArgument;
    }
    crate::decimal::sync_engine_answer_decimal(&mut *engine, *value);
    CalcStatus::Ok
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_sync_vector_ans_decimal_v1(
    engine: *mut CalculatorEngine,
    dimension: u8,
    values: *const Decimal,
) -> CalcStatus {
    if engine.is_null() || values.is_null() || !(2..=3).contains(&dimension) {
        return CalcStatus::ErrorArgument;
    }
    let values = core::slice::from_raw_parts(values, dimension as usize);
    if values.iter().any(|value| !value.is_valid() || !value.is_within_cw_range()) {
        return CalcStatus::ErrorDomain;
    }
    let engine = &mut *engine;
    engine.vector_ans = CalcVector {
        dimension,
        value: [0.0; 3],
    };
    engine.decimal_vector_ans = [Decimal::ZERO; 3];
    for (index, value) in values.iter().copied().enumerate() {
        engine.vector_ans.value[index] = value.to_f64();
        engine.decimal_vector_ans[index] = value;
    }
    engine.decimal_vector_ans_valid = true;
    CalcStatus::Ok
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_sync_vector_decimal_cw_v1(
    engine: *mut CalculatorEngine,
    slot: u8,
    dimension: u8,
    values: *const Decimal,
) -> CalcStatus {
    if engine.is_null() || values.is_null() ||
        slot as usize >= CALC_ENGINE_VECTOR_SLOTS || !(2..=3).contains(&dimension) {
        return CalcStatus::ErrorArgument;
    }
    let values = core::slice::from_raw_parts(values, 3);
    let mut packed = [CalcDecimalCompact::ZERO; 3];
    let mut binary = [0.0; 3];
    for index in 0..3 {
        let value = values[index];
        if !value.is_valid() || !value.is_within_cw_range() {
            return CalcStatus::ErrorDomain;
        }
        let Some(compact) = value.to_compact() else { return CalcStatus::ErrorDomain; };
        packed[index] = compact;
        binary[index] = value.to_f64();
    }
    let engine = &mut *engine;
    let slot = slot as usize;
    engine.vector[slot].dimension = dimension;
    engine.vector[slot].value = binary;
    engine.decimal_vector[slot] = packed;
    engine.decimal_vector_valid_mask |= 1u8 << slot;
    CalcStatus::Ok
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_set_vector_component_decimal_cw_v1(
    engine: *mut CalculatorEngine,
    slot: u8,
    component: u8,
    value: *const Decimal,
) -> CalcStatus {
    if engine.is_null() || value.is_null() || slot as usize >= CALC_ENGINE_VECTOR_SLOTS {
        return CalcStatus::ErrorArgument;
    }
    let engine = &mut *engine;
    let slot = slot as usize;
    let component = component as usize;
    let dimension = engine.vector[slot].dimension as usize;
    if !(2..=3).contains(&dimension) || component >= dimension {
        return CalcStatus::ErrorDimension;
    }
    let value = *value;
    if !value.is_valid() || !value.is_within_cw_range() {
        return CalcStatus::ErrorDomain;
    }
    let mut values = [Decimal::ZERO; 3];
    let has_shadow = engine.decimal_vector_valid_mask & (1u8 << slot) != 0;
    for index in 0..3 {
        if has_shadow {
            let Some(decimal) = Decimal::from_compact(engine.decimal_vector[slot][index])
            else { return CalcStatus::ErrorDomain; };
            if decimal.to_f64() != engine.vector[slot].value[index] {
                return CalcStatus::ErrorDomain;
            }
            values[index] = decimal;
        } else {
            let Some(decimal) = Decimal::from_f64(engine.vector[slot].value[index])
            else { return CalcStatus::ErrorDomain; };
            values[index] = decimal;
        }
    }
    values[component] = value;
    let mut packed = [CalcDecimalCompact::ZERO; 3];
    let mut binary = [0.0; 3];
    for index in 0..3 {
        if !values[index].is_valid() || !values[index].is_within_cw_range() {
            return CalcStatus::ErrorDomain;
        }
        let Some(compact) = values[index].to_compact() else {
            return CalcStatus::ErrorDomain;
        };
        packed[index] = compact;
        binary[index] = values[index].to_f64();
    }
    engine.vector[slot].value = binary;
    engine.decimal_vector[slot] = packed;
    engine.decimal_vector_valid_mask |= 1u8 << slot;
    CalcStatus::Ok
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_get_vector_component_decimal_cw_v1(
    engine: *const CalculatorEngine,
    slot: u8,
    component: u8,
    result: *mut Decimal,
) -> CalcStatus {
    if engine.is_null() || result.is_null() || slot as usize >= CALC_ENGINE_VECTOR_SLOTS {
        return CalcStatus::ErrorArgument;
    }
    let engine = &*engine;
    let slot = slot as usize;
    let component = component as usize;
    let dimension = engine.vector[slot].dimension as usize;
    if !(2..=3).contains(&dimension) || component >= dimension {
        return CalcStatus::ErrorDimension;
    }
    let bit = 1u8 << slot;
    let value = if engine.decimal_vector_valid_mask & bit != 0 {
        let Some(value) = Decimal::from_compact(engine.decimal_vector[slot][component])
        else { return CalcStatus::ErrorDomain; };
        if value.to_f64() != engine.vector[slot].value[component] {
            return CalcStatus::ErrorDomain;
        }
        value
    } else {
        let Some(value) = Decimal::from_f64(engine.vector[slot].value[component])
        else { return CalcStatus::ErrorDomain; };
        value
    };
    if !value.is_within_cw_range() { return CalcStatus::ErrorDomain; }
    *result = value;
    CalcStatus::Ok
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_copy_vector_decimal_cw_v1(
    engine: *mut CalculatorEngine,
    destination: u8,
    source: u8,
) -> CalcStatus {
    if engine.is_null() || destination as usize >= CALC_ENGINE_VECTOR_SLOTS ||
        source as usize > CALC_ENGINE_VECTOR_SLOTS {
        return CalcStatus::ErrorArgument;
    }
    let engine = &mut *engine;
    let dimension = if source as usize == CALC_ENGINE_VECTOR_SLOTS {
        engine.vector_ans.dimension
    } else {
        engine.vector[source as usize].dimension
    };
    if !(2..=3).contains(&dimension) { return CalcStatus::ErrorDimension; }
    let source_decimal = source as usize == CALC_ENGINE_VECTOR_SLOTS ||
        engine.decimal_vector_valid_mask & (1u8 << source) != 0;
    let mut values = [Decimal::ZERO; 3];
    for index in 0..3 {
        let value = if source as usize == CALC_ENGINE_VECTOR_SLOTS {
            if engine.decimal_vector_ans_valid {
                engine.decimal_vector_ans[index]
            } else {
                match Decimal::from_f64(engine.vector_ans.value[index]) {
                    Some(value) => value,
                    None => return CalcStatus::ErrorDomain,
                }
            }
        } else if source_decimal {
            let value = match Decimal::from_compact(
                engine.decimal_vector[source as usize][index]) {
                Some(value) => value,
                None => return CalcStatus::ErrorDomain,
            };
            if value.to_f64() != engine.vector[source as usize].value[index] {
                return CalcStatus::ErrorDomain;
            }
            value
        } else {
            match Decimal::from_f64(engine.vector[source as usize].value[index]) {
                Some(value) => value,
                None => return CalcStatus::ErrorDomain,
            }
        };
        if !value.is_valid() || !value.is_within_cw_range() {
            return CalcStatus::ErrorDomain;
        }
        values[index] = value;
    }
    let mut packed = [CalcDecimalCompact::ZERO; 3];
    let mut binary = [0.0; 3];
    for index in 0..3 {
        let Some(compact) = values[index].to_compact() else {
            return CalcStatus::ErrorDomain;
        };
        packed[index] = compact;
        binary[index] = values[index].to_f64();
    }
    let destination = destination as usize;
    engine.vector[destination].dimension = dimension;
    engine.vector[destination].value = binary;
    engine.decimal_vector[destination] = packed;
    engine.decimal_vector_valid_mask |= 1u8 << destination;
    CalcStatus::Ok
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_clear_vector_decimal_cw_v1(
    engine: *mut CalculatorEngine,
    slot: u8,
) -> CalcStatus {
    if engine.is_null() || slot as usize >= CALC_ENGINE_VECTOR_SLOTS {
        return CalcStatus::ErrorArgument;
    }
    let engine = &mut *engine;
    let slot = slot as usize;
    engine.vector[slot] = core::mem::zeroed();
    engine.decimal_vector[slot] = [CalcDecimalCompact::ZERO; 3];
    engine.decimal_vector_valid_mask &= !(1u8 << slot);
    CalcStatus::Ok
}

#[inline]
fn extra_variable_index(name: u8) -> i32 {
    match name {
        b'X' | b'x' => 0,
        b'Y' | b'y' => 1,
        b'M' | b'Z' | b'z' => 2,
        _ => -1,
    }
}

/// `calculator_engine_set_variable`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_set_variable(
    engine: *mut CalculatorEngine,
    name: c_char,
    value: f64,
) -> CalcStatus {
    if engine.is_null() || !finite_number(value) {
        return CalcStatus::ErrorArgument;
    }
    let shadow = if value.to_bits() == (*engine).ans.to_bits()
        && (*engine).decimal_valid_mask & crate::decimal::DECIMAL_ANS_VALID != 0
    {
        Some((*engine).decimal_ans)
    } else {
        crate::decimal::Decimal::from_f64(value)
    };
    let name = name as u8;
    let extra = extra_variable_index(name);
    if extra >= 0 {
        let index = extra as usize;
        (*engine).extra_variable[index] = value;
        let mask = crate::decimal::DECIMAL_EXTRA_VALID_BASE << index;
        if let Some(decimal) = shadow {
            (*engine).decimal_extra_variable[index] = decimal;
            (*engine).decimal_valid_mask |= mask;
        } else {
            (*engine).decimal_valid_mask &= !mask;
        }
        return CalcStatus::Ok;
    }
    if name < b'A' || name > b'F' {
        return CalcStatus::ErrorArgument;
    }
    let index = (name - b'A') as usize;
    (*engine).variable[index] = value;
    let mask = crate::decimal::DECIMAL_VARIABLE_VALID_BASE << index;
    if let Some(decimal) = shadow {
        (*engine).decimal_variable[index] = decimal;
        (*engine).decimal_valid_mask |= mask;
    } else {
        (*engine).decimal_valid_mask &= !mask;
    }
    CalcStatus::Ok
}

/// Store an already-computed decimal value without reducing it through f64.
/// The binary64 mirror remains available to legacy callers, while CW decimal
/// evaluation continues to use the exact fixed-capacity shadow.
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_set_variable_decimal_v1(
    engine: *mut CalculatorEngine,
    name: c_char,
    value: *const Decimal,
) -> CalcStatus {
    if engine.is_null() || value.is_null() || !(*value).is_valid() {
        return CalcStatus::ErrorArgument;
    }
    let value = *value;
    if !crate::decimal::sync_engine_variable_decimal(&mut *engine, name as u8, value) {
        return CalcStatus::ErrorArgument;
    }
    CalcStatus::Ok
}

/// Read a variable's decimal shadow without converting it through binary64.
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_get_variable_decimal_v1(
    engine: *const CalculatorEngine,
    name: c_char,
    value: *mut Decimal,
) -> CalcStatus {
    if engine.is_null() || value.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let name = name as u8;
    let (source, mask) = match name {
        b'A'..=b'F' => {
            let index = (name - b'A') as usize;
            (&(*engine).decimal_variable[index],
             crate::decimal::DECIMAL_VARIABLE_VALID_BASE << index)
        }
        b'X' | b'x' => (&(*engine).decimal_extra_variable[0],
                        crate::decimal::DECIMAL_EXTRA_VALID_BASE),
        b'Y' | b'y' => (&(*engine).decimal_extra_variable[1],
                        crate::decimal::DECIMAL_EXTRA_VALID_BASE << 1),
        b'M' | b'Z' | b'z' => (&(*engine).decimal_extra_variable[2],
                               crate::decimal::DECIMAL_EXTRA_VALID_BASE << 2),
        _ => return CalcStatus::ErrorArgument,
    };
    if (*engine).decimal_valid_mask & mask == 0 || !source.is_valid() {
        return CalcStatus::ErrorUnsupported;
    }
    *value = *source;
    CalcStatus::Ok
}

/// `calculator_engine_get_variable`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_get_variable(
    engine: *const CalculatorEngine,
    name: c_char,
    value: *mut f64,
) -> CalcStatus {
    if engine.is_null() || value.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let name = name as u8;
    let extra = extra_variable_index(name);
    if extra >= 0 {
        *value = (*engine).extra_variable[extra as usize];
        return CalcStatus::Ok;
    }
    if name < b'A' || name > b'F' {
        return CalcStatus::ErrorArgument;
    }
    *value = (*engine).variable[(name - b'A') as usize];
    CalcStatus::Ok
}

/// `calculator_engine_status_text`
#[no_mangle]
pub extern "C" fn calculator_engine_status_text(status: CalcStatus) -> *const c_char {
    const TEXT: [&[u8]; 13] = [
        "OK\0".as_bytes(),
        "\u{53c2}\u{6570}\u{9519}\u{8bef}\u{0}".as_bytes(),
        "\u{8bed}\u{6cd5}\u{9519}\u{8bef}\u{0}".as_bytes(),
        "\u{6570}\u{5b66}\u{9519}\u{8bef}\u{0}".as_bytes(),
        "\u{9664}\u{6570}\u{4e3a}\u{96f6}\u{0}".as_bytes(),
        "\u{6570}\u{503c}\u{6ea2}\u{51fa}\u{0}".as_bytes(),
        "\u{77e9}\u{9635}\u{5947}\u{5f02}\u{0}".as_bytes(),
        "\u{65e0}\u{89e3}\u{0}".as_bytes(),
        "\u{672a}\u{6536}\u{655b}\u{0}".as_bytes(),
        "\u{5bb9}\u{91cf}\u{4e0d}\u{8db3}\u{0}".as_bytes(),
        "\u{7ef4}\u{6570}\u{9519}\u{8bef}\u{0}".as_bytes(),
        "\u{5df2}\u{53d6}\u{6d88}\u{0}".as_bytes(),
        "\u{4e0d}\u{652f}\u{6301}\u{6b64}\u{8fd0}\u{7b97}\u{0}".as_bytes(),
    ];
    let index = status as u32 as usize;
    if index < TEXT.len() {
        TEXT[index].as_ptr() as *const c_char
    } else {
        "\u{672a}\u{77e5}\u{9519}\u{8bef}\u{0}".as_ptr() as *const c_char
    }
}

/// `calculator_engine_format_real`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_format_real(
    value: f64,
    text: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    fmt::format_real(value, text, capacity)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_format_decimal_real(
    value: *const Decimal,
    number_format: u8,
    text: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    if value.is_null() {
        return CalcStatus::ErrorArgument;
    }
    fmt::format_decimal_real(&*value, number_format, text, capacity)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_format_norm(
    value: f64,
    norm2: bool,
    text: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    fmt::format_norm(value, norm2, text, capacity)
}

/// `calculator_engine_format_real_fixed`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_format_real_fixed(
    value: f64,
    precision: u32,
    text: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    fmt::format_real_fixed(value, precision, text, capacity)
}

/// `calculator_engine_format_real_sci`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_format_real_sci(
    value: f64,
    digits: u32,
    text: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    fmt::format_real_sci(value, digits, text, capacity)
}

/// `calculator_engine_format_fraction`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_format_fraction(
    value: f64,
    text: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    fmt::format_fraction(value, text, capacity)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_format_exact(
    expression: *const c_char,
    text: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    crate::exact::format(expression, text, capacity)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_format_standard(
    expression: *const c_char,
    angle: CalcAngle,
    text: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    crate::exact::format_angle(expression, angle, text, capacity)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_format_standard_mode(
    expression: *const c_char,
    angle: CalcAngle,
    simplify: bool,
    text: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    crate::exact::format_angle_mode(expression, angle, simplify, text, capacity)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_simplify_fraction(
    expression: *const c_char,
    angle: CalcAngle,
    divisor: i64,
    text: *mut c_char,
    capacity: usize,
    value: *mut f64,
    factor: *mut i64,
) -> CalcStatus {
    crate::exact::simplify_fraction(expression, angle, divisor, text, capacity, value, factor)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_format_special(
    value: f64,
    format: u32,
    text: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    fmt::format_special(value, format, text, capacity)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_is_dms_angle_sum(
    expression: *const c_char,
) -> bool {
    if expression.is_null() { return false; }
    let mut length = 0usize;
    while length <= 191 && *expression.add(length) != 0 { length += 1; }
    if length == 0 || length > 191 { return false; }
    crate::exact::is_dms_angle_sum(core::slice::from_raw_parts(
        expression as *const u8, length,
    ))
}

/// `calculator_engine_format_complex`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_format_complex(
    value: CalcComplex,
    angle: CalcAngle,
    polar: bool,
    text: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    fmt::format_complex(value, angle, polar, text, capacity)
}

/// `calculator_engine_eval_real`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_eval_real(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    has_x: bool,
    x: f64,
    result: *mut f64,
) -> CalcStatus {
    parser::eval_real(engine, expression, has_x, x, result)
}

/// `calculator_engine_eval_complex`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_eval_complex(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    result: *mut CalcComplex,
) -> CalcStatus {
    parser::eval_complex_detailed(engine, expression, result, ptr::null_mut())
}

/// `calculator_engine_eval_real_detailed`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_eval_real_detailed(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    has_x: bool,
    x: f64,
    result: *mut f64,
    error: *mut CalcErrorInfo,
) -> CalcStatus {
    parser::eval_real_detailed(engine, expression, has_x, x, result, error)
}

/// `calculator_engine_eval_real_cw_detailed`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_eval_real_cw_detailed(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    has_x: bool,
    x: f64,
    result: *mut f64,
    error: *mut CalcErrorInfo,
) -> CalcStatus {
    parser::eval_real_cw_detailed(engine, expression, has_x, x, result, error)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_eval_real_cw_result_node(
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    node_start: u16,
    node_end: u16,
    node_value: f64,
    result: *mut f64,
    error: *mut CalcErrorInfo,
) -> CalcStatus {
    if abi_version != CALC_RESULT_NODE_ABI_VERSION {
        return CalcStatus::ErrorArgument;
    }
    parser::eval_real_cw_result_node(engine, expression, node_start,
        node_end, node_value, result, error)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_eval_real_cw_result_nodes(
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    node_starts: *const u16,
    node_ends: *const u16,
    node_values: *const f64,
    node_count: u8,
    result: *mut f64,
    error: *mut CalcErrorInfo,
) -> CalcStatus {
    if abi_version != CALC_RESULT_NODE_ABI_VERSION {
        return CalcStatus::ErrorArgument;
    }
    parser::eval_real_cw_result_nodes(engine, expression, node_starts,
        node_ends, node_values, node_count, result, error)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_eval_real_cw_decimal_result_nodes(
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    node_starts: *const u16,
    node_ends: *const u16,
    node_values: *const crate::decimal::Decimal,
    node_count: u8,
    result: *mut f64,
    error: *mut CalcErrorInfo,
) -> CalcStatus {
    if abi_version != CALC_RESULT_NODE_ABI_VERSION {
        return CalcStatus::ErrorArgument;
    }
    parser::eval_real_cw_decimal_result_nodes(engine, expression, node_starts,
        node_ends, node_values, node_count, result, error)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_eval_simple_cw_decimal(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    result: *mut Decimal,
) -> CalcStatus {
    if engine.is_null() || expression.is_null() || result.is_null() ||
        *expression == 0 {
        return CalcStatus::ErrorArgument;
    }
    let input = core::slice::from_raw_parts(expression as *const u8,
                                            fmt::c_strlen(expression));
    match crate::decimal::evaluate_simple_cw(input, &*engine, false, 0.0) {
        crate::decimal::SimpleEvaluation::Value(value) => {
            *result = value;
            CalcStatus::Ok
        }
        crate::decimal::SimpleEvaluation::Error(status) => status,
        crate::decimal::SimpleEvaluation::Unsupported => CalcStatus::ErrorUnsupported,
    }
}

/// `calculator_engine_eval_complex_detailed`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_eval_complex_detailed(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    result: *mut CalcComplex,
    error: *mut CalcErrorInfo,
) -> CalcStatus {
    parser::eval_complex_detailed(engine, expression, result, error)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_eval_complex_cw_detailed(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    result: *mut CalcComplex,
    error: *mut CalcErrorInfo,
    polar_output: bool,
) -> CalcStatus {
    if engine.is_null() || expression.is_null() || result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let mut coordinates = parser::EvaluationSideEffects::new(engine);
    /* Complex mode accepts real formulas too. Evaluate that subset through
       the CW Decimal engine first so `1/3` and similar results keep their
       typed Ans shadow instead of being rounded by the complex f64 parser. */
    match crate::decimal::evaluate_simple_cw(
        core::slice::from_raw_parts(expression as *const u8,
            crate::format::c_strlen(expression)),
        &*engine,
        false,
        0.0,
    ) {
        crate::decimal::SimpleEvaluation::Value(decimal) => {
            let real = decimal.to_f64();
            if !finite_number(real) || c_fabs(real) > CW_MAX_COMPLEX_COMPONENT {
                if !error.is_null() {
                    (*error).status = CalcStatus::ErrorOverflow;
                    (*error).position = crate::format::c_strlen(expression);
                }
                return CalcStatus::ErrorOverflow;
            }
            let value = CalcComplex::new(real, 0.0);
            *result = value;
            crate::decimal::sync_engine_answer_decimal(&mut *engine, decimal);
            (*engine).complex_ans = value;
            coordinates.commit();
            if !error.is_null() {
                (*error).status = CalcStatus::Ok;
                (*error).position = 0;
            }
            return CalcStatus::Ok;
        }
        crate::decimal::SimpleEvaluation::Error(CalcStatus::ErrorCapacity) => {
            if !error.is_null() {
                (*error).status = CalcStatus::ErrorCapacity;
                (*error).position = 0;
            }
            return CalcStatus::ErrorCapacity;
        }
        crate::decimal::SimpleEvaluation::Error(_) |
        crate::decimal::SimpleEvaluation::Unsupported => {}
    }
    let mut value = CalcComplex::new(0.0, 0.0);
    let status = parser::evaluate_complex_cw_internal(engine, expression, &mut value, error);
    if status != CalcStatus::Ok {
        return status;
    }
    let max_component = CW_MAX_COMPLEX_COMPONENT * (1.0 + 2.0 * DBL_EPSILON);
    if c_fabs(value.real) > max_component
        || c_fabs(value.imag) > max_component
        || (polar_output && complex_abs_value(value) > max_component)
    {
        if !error.is_null() {
            (*error).status = CalcStatus::ErrorOverflow;
            (*error).position = crate::format::c_strlen(expression);
        }
        return CalcStatus::ErrorOverflow;
    }
    *result = value;
    (*engine).complex_ans = value;
    crate::decimal::sync_engine_answer(&mut *engine, value.real);
    coordinates.commit();
    CalcStatus::Ok
}

/// `calculator_engine_solve`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_solve(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    initial: f64,
    root: *mut f64,
) -> CalcStatus {
    alg::solve(engine, expression, initial, root)
}

/// Solve for a selected CW memory variable and return the left-minus-right residual.
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_solve_variable(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    variable: u8,
    initial: f64,
    root: *mut f64,
    residual: *mut f64,
) -> CalcStatus {
    alg::solve_variable(engine, expression, variable, initial, root, residual)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_solve_variable_cw(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    variable: u8,
    initial: f64,
    root: *mut f64,
    residual: *mut f64,
) -> CalcStatus {
    alg::solve_variable_cw(engine, expression, variable, initial, root, residual)
}

/// Return the storage requirements for the versioned, caller-owned Newton job.
#[no_mangle]
pub extern "C" fn calculator_engine_solve_job_size() -> usize {
    core::mem::size_of::<alg::CwSolveJob>()
}

#[no_mangle]
pub extern "C" fn calculator_engine_solve_job_alignment() -> usize {
    core::mem::align_of::<alg::CwSolveJob>()
}

fn numeric_job_base_size() -> usize {
    let solve = core::mem::size_of::<alg::CwSolveJob>();
    let integrate = core::mem::size_of::<alg::CwIntegrateJob>();
    let integrate_decimal = core::mem::size_of::<alg::CwIntegrateDecimalJobV1>();
    let derivative = core::mem::size_of::<alg::CwDerivativeJob>();
    let derivative_decimal = core::mem::size_of::<alg::CwDerivativeDecimalJobV1>();
    let sum_product = core::mem::size_of::<alg::CwSumProductJob>();
    solve.max(integrate).max(integrate_decimal).max(derivative)
        .max(derivative_decimal).max(sum_product)
}

fn numeric_job_base_alignment() -> usize {
    let solve = core::mem::align_of::<alg::CwSolveJob>();
    let integrate = core::mem::align_of::<alg::CwIntegrateJob>();
    let integrate_decimal = core::mem::align_of::<alg::CwIntegrateDecimalJobV1>();
    let derivative = core::mem::align_of::<alg::CwDerivativeJob>();
    let derivative_decimal = core::mem::align_of::<alg::CwDerivativeDecimalJobV1>();
    let sum_product = core::mem::align_of::<alg::CwSumProductJob>();
    solve.max(integrate).max(integrate_decimal).max(derivative)
        .max(derivative_decimal).max(sum_product)
}

#[no_mangle]
pub extern "C" fn calculator_engine_numeric_job_result_storage_offset() -> usize {
    let alignment = core::mem::align_of::<crate::decimal::Decimal>();
    (numeric_job_base_size() + alignment - 1) & !(alignment - 1)
}

#[no_mangle]
pub extern "C" fn calculator_engine_numeric_job_size() -> usize {
    calculator_engine_numeric_job_result_storage_offset()
        + CALC_NUMERIC_JOB_RESULT_NODE_CAPACITY *
            core::mem::size_of::<crate::decimal::Decimal>()
}

#[no_mangle]
pub extern "C" fn calculator_engine_numeric_job_alignment() -> usize {
    numeric_job_base_alignment().max(core::mem::align_of::<crate::decimal::Decimal>())
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_solve_job_init(
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    variable: u8,
    initial: f64,
) -> CalcStatus {
    alg::solve_job_init(
        context,
        context_size,
        abi_version,
        engine,
        expression,
        variable,
        initial,
    )
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_solve_job_init_cw(
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    variable: u8,
    initial: f64,
) -> CalcStatus {
    alg::solve_job_init_cw(context, context_size, abi_version,
                           engine, expression, variable, initial)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_solve_job_init_cw_decimal_v1(
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    variable: u8,
    initial: *const Decimal,
) -> CalcStatus {
    if initial.is_null() { return CalcStatus::ErrorArgument; }
    alg::solve_job_init_cw_decimal_v1(context, context_size, abi_version,
        engine, expression, variable, *initial)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_solve_job_step(
    context: *mut c_void,
    iteration_budget: u16,
    state: *mut u8,
) -> CalcStatus {
    alg::solve_job_step(context, iteration_budget, state)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_solve_job_cancel(context: *mut c_void) -> CalcStatus {
    alg::solve_job_cancel(context)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_solve_job_result(
    context: *mut c_void,
    state: *mut u8,
    iterations: *mut u16,
    status: *mut CalcStatus,
    root: *mut f64,
    residual: *mut f64,
) -> CalcStatus {
    alg::solve_job_result(context, state, iterations, status, root, residual)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_solve_job_decimal_result(
    context: *mut c_void,
    root: *mut Decimal,
    residual: *mut Decimal,
) -> CalcStatus {
    alg::solve_job_decimal_result(context, root, residual)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_solve_job_decimal_snapshot(
    context: *mut c_void,
    root: *mut Decimal,
    residual: *mut Decimal,
) -> CalcStatus {
    alg::solve_job_decimal_snapshot(context, root, residual)
}

#[no_mangle]
pub extern "C" fn calculator_engine_integrate_job_size() -> usize {
    core::mem::size_of::<alg::CwIntegrateJob>()
}

#[no_mangle]
pub extern "C" fn calculator_engine_integrate_job_alignment() -> usize {
    core::mem::align_of::<alg::CwIntegrateJob>()
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_integrate_job_init(
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    lower: f64,
    upper: f64,
    tolerance: f64,
) -> CalcStatus {
    alg::integrate_job_init(
        context,
        context_size,
        abi_version,
        engine,
        expression,
        lower,
        upper,
        tolerance,
    )
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_integrate_job_init_cw(
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    lower: f64,
    upper: f64,
    tolerance: f64,
) -> CalcStatus {
    alg::integrate_job_init_cw(context, context_size, abi_version,
        engine, expression, lower, upper, tolerance)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_integrate_job_init_cw_decimal(
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    lower: *const Decimal,
    upper: *const Decimal,
    tolerance: f64,
) -> CalcStatus {
    if lower.is_null() || upper.is_null() {
        return CalcStatus::ErrorArgument;
    }
    alg::integrate_job_init_cw_decimal(context, context_size, abi_version,
        engine, expression, *lower, *upper, tolerance)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_integrate_job_step(
    context: *mut c_void,
    panel_budget: u16,
    state: *mut u8,
) -> CalcStatus {
    alg::integrate_job_step(context, panel_budget, state)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_integrate_job_cancel(
    context: *mut c_void,
) -> CalcStatus {
    alg::integrate_job_cancel(context)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_integrate_job_result(
    context: *mut c_void,
    state: *mut u8,
    panels: *mut u16,
    status: *mut CalcStatus,
    value: *mut f64,
) -> CalcStatus {
    alg::integrate_job_result(context, state, panels, status, value)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_integrate_job_decimal_result(
    context: *mut c_void,
    value: *mut Decimal,
) -> CalcStatus {
    alg::integrate_job_decimal_result(context, value)
}

#[no_mangle]
pub extern "C" fn calculator_engine_integrate_job_decimal_v1_size() -> usize {
    core::mem::size_of::<alg::CwIntegrateDecimalJobV1>()
}

#[no_mangle]
pub extern "C" fn calculator_engine_integrate_job_decimal_v1_alignment() -> usize {
    core::mem::align_of::<alg::CwIntegrateDecimalJobV1>()
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_integrate_job_init_cw_decimal_v1(
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    lower: *const Decimal,
    upper: *const Decimal,
    tolerance: *const Decimal,
) -> CalcStatus {
    if lower.is_null() || upper.is_null() || tolerance.is_null() {
        return CalcStatus::ErrorArgument;
    }
    alg::integrate_job_init_cw_decimal_v1(context, context_size, abi_version,
        engine, expression, *lower, *upper, *tolerance)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_integrate_job_step_cw_decimal_v1(
    context: *mut c_void,
    panel_budget: u16,
    state: *mut u8,
) -> CalcStatus {
    alg::integrate_job_step_cw_decimal_v1(context, panel_budget, state)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_integrate_job_cancel_cw_decimal_v1(
    context: *mut c_void,
) -> CalcStatus {
    alg::integrate_job_cancel_cw_decimal_v1(context)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_integrate_job_result_cw_decimal_v1(
    context: *mut c_void,
    state: *mut u8,
    panels: *mut u16,
    status: *mut CalcStatus,
    value: *mut f64,
) -> CalcStatus {
    alg::integrate_job_result_cw_decimal_v1(context, state, panels, status, value)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_integrate_job_decimal_result_cw_v1(
    context: *mut c_void,
    value: *mut Decimal,
) -> CalcStatus {
    alg::integrate_job_decimal_result_cw_v1(context, value)
}

#[no_mangle]
pub extern "C" fn calculator_engine_derivative_job_size() -> usize {
    core::mem::size_of::<alg::CwDerivativeJob>()
}

#[no_mangle]
pub extern "C" fn calculator_engine_derivative_job_alignment() -> usize {
    core::mem::align_of::<alg::CwDerivativeJob>()
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_derivative_job_init(
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    x: f64,
    tolerance: f64,
) -> CalcStatus {
    alg::derivative_job_init(
        context,
        context_size,
        abi_version,
        engine,
        expression,
        x,
        tolerance,
    )
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_derivative_job_init_cw(
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    x: f64,
    tolerance: f64,
) -> CalcStatus {
    alg::derivative_job_init_cw(context, context_size, abi_version,
        engine, expression, x, tolerance)
}

#[no_mangle]
pub extern "C" fn calculator_engine_derivative_job_decimal_v1_size() -> usize {
    core::mem::size_of::<alg::CwDerivativeDecimalJobV1>()
}

#[no_mangle]
pub extern "C" fn calculator_engine_derivative_job_decimal_v1_alignment() -> usize {
    core::mem::align_of::<alg::CwDerivativeDecimalJobV1>()
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_derivative_job_init_cw_decimal_v1(
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    x: *const Decimal,
    tolerance: *const Decimal,
) -> CalcStatus {
    if x.is_null() || tolerance.is_null() { return CalcStatus::ErrorArgument; }
    alg::derivative_decimal_job_init_v1(context, context_size, abi_version,
        engine, expression, *x, *tolerance)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_derivative_job_step_decimal_v1(
    context: *mut c_void,
    refinement_budget: u8,
    state: *mut u8,
) -> CalcStatus {
    alg::derivative_decimal_job_step_v1(context, refinement_budget, state)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_derivative_job_cancel_decimal_v1(
    context: *mut c_void,
) -> CalcStatus {
    alg::derivative_decimal_job_cancel_v1(context)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_derivative_job_result_decimal_v1(
    context: *mut c_void,
    state: *mut u8,
    refinements: *mut u8,
    status: *mut CalcStatus,
    value: *mut f64,
) -> CalcStatus {
    alg::derivative_decimal_job_result_v1(context, state, refinements, status, value)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_derivative_job_decimal_result_v1(
    context: *mut c_void,
    value: *mut Decimal,
) -> CalcStatus {
    alg::derivative_decimal_job_decimal_result_v1(context, value)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_derivative_job_step(
    context: *mut c_void,
    refinement_budget: u8,
    state: *mut u8,
) -> CalcStatus {
    alg::derivative_job_step(context, refinement_budget, state)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_derivative_job_cancel(
    context: *mut c_void,
) -> CalcStatus {
    alg::derivative_job_cancel(context)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_derivative_job_result(
    context: *mut c_void,
    state: *mut u8,
    refinements: *mut u8,
    status: *mut CalcStatus,
    value: *mut f64,
) -> CalcStatus {
    alg::derivative_job_result(context, state, refinements, status, value)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_sum_product_job_init_cw(
    context: *mut c_void,
    context_size: usize,
    abi_version: u32,
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    lower: f64,
    upper: f64,
    product: bool,
) -> CalcStatus {
    alg::sum_product_job_init_cw(context, context_size, abi_version,
        engine, expression, lower, upper, product)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_sum_product_job_step(
    context: *mut c_void,
    term_budget: u16,
    state: *mut u8,
) -> CalcStatus {
    alg::sum_product_job_step(context, term_budget, state)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_sum_product_job_cancel(
    context: *mut c_void,
) -> CalcStatus {
    alg::sum_product_job_cancel(context)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_sum_product_job_result(
    context: *mut c_void,
    state: *mut u8,
    iterations: *mut u64,
    status: *mut CalcStatus,
    value: *mut f64,
) -> CalcStatus {
    alg::sum_product_job_result(context, state, iterations, status, value)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_engine_sum_product_job_decimal_result(
    context: *mut c_void,
    value: *mut crate::decimal::Decimal,
) -> CalcStatus {
    alg::sum_product_job_decimal_result(context, value)
}

/// `calculator_engine_solve_equation`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_solve_equation(
    engine: *mut CalculatorEngine,
    equation: *const c_char,
    initial: f64,
    solution: *mut CalcEquationSolution,
) -> CalcStatus {
    alg::solve_equation(engine, equation, initial, solution)
}

/// `calculator_engine_format_equation_solution`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_format_equation_solution(
    solution: *const CalcEquationSolution,
    angle: CalcAngle,
    text: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    if solution.is_null() {
        return CalcStatus::ErrorArgument;
    }
    fmt::format_equation_solution(&*solution, angle, text, capacity)
}

/// `calculator_engine_integrate`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_integrate(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    lower: f64,
    upper: f64,
    result: *mut f64,
) -> CalcStatus {
    alg::integrate(engine, expression, lower, upper, result)
}

/// `calculator_engine_integrate_tolerance`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_integrate_tolerance(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    lower: f64,
    upper: f64,
    tolerance: f64,
    result: *mut f64,
) -> CalcStatus {
    alg::integrate_with_tolerance(engine, expression, lower, upper, tolerance, result)
}

/// `calculator_engine_derivative`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_derivative(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    x: f64,
    result: *mut f64,
) -> CalcStatus {
    alg::derivative(engine, expression, x, result)
}

/// `calculator_engine_derivative_tolerance`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_derivative_tolerance(
    engine: *mut CalculatorEngine,
    expression: *const c_char,
    x: f64,
    tolerance: f64,
    result: *mut f64,
) -> CalcStatus {
    alg::derivative_with_tolerance(engine, expression, x, tolerance, result)
}

/// `calculator_engine_random`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_random(engine: *mut CalculatorEngine) -> f64 {
    if engine.is_null() {
        return 0.0;
    }
    alg::random(&mut *engine)
}

/// `calculator_engine_random_integer`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_random_integer(
    engine: *mut CalculatorEngine,
    lower: i32,
    upper: i32,
    result: *mut i32,
) -> CalcStatus {
    if engine.is_null() || result.is_null() || lower > upper {
        return CalcStatus::ErrorArgument;
    }
    let mut value = 0;
    let status = alg::random_integer(&mut *engine, lower, upper, &mut value);
    *result = value;
    status
}

/// `calculator_engine_permutation`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_permutation(
    n: u32,
    r: u32,
    result: *mut f64,
) -> CalcStatus {
    if result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let mut value = 0.0;
    let status = alg::permutation(n, r, &mut value);
    *result = value;
    status
}

/// `calculator_engine_combination`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_combination(
    n: u32,
    r: u32,
    result: *mut f64,
) -> CalcStatus {
    if result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let mut value = 0.0;
    let status = alg::combination(n, r, &mut value);
    *result = value;
    status
}

pub use alg::rect_to_polar;

/// `calculator_engine_rect_to_polar`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_rect_to_polar(
    value: CalcComplex,
    angle: CalcAngle,
    radius: *mut f64,
    theta: *mut f64,
) {
    alg::rect_to_polar(value, angle, radius, theta)
}

/// `calculator_engine_polar_to_rect`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_polar_to_rect(
    radius: f64,
    theta: f64,
    angle: CalcAngle,
) -> CalcComplex {
    alg::polar_to_rect(radius, theta, angle)
}

/// `calculator_statistics_clear`
#[no_mangle]
pub unsafe extern "C" fn calculator_statistics_clear(
    statistics: *mut CalcStatistics,
    paired: bool,
) {
    if !statistics.is_null() {
        la::statistics_clear(&mut *statistics, paired);
    }
}

/// `calculator_statistics_add`
#[no_mangle]
pub unsafe extern "C" fn calculator_statistics_add(
    statistics: *mut CalcStatistics,
    x: f64,
    y: f64,
) -> CalcStatus {
    if statistics.is_null() {
        return CalcStatus::ErrorCapacity;
    }
    la::statistics_add(statistics, x, y)
}

/// `calculator_statistics_set`
#[no_mangle]
pub unsafe extern "C" fn calculator_statistics_set(
    statistics: *mut CalcStatistics,
    index: usize,
    x: f64,
    y: f64,
) -> CalcStatus {
    if statistics.is_null() {
        return CalcStatus::ErrorArgument;
    }
    la::statistics_set(statistics, index, x, y)
}

/// `calculator_statistics_remove`
#[no_mangle]
pub unsafe extern "C" fn calculator_statistics_remove(
    statistics: *mut CalcStatistics,
    index: usize,
) -> CalcStatus {
    if statistics.is_null() {
        return CalcStatus::ErrorArgument;
    }
    la::statistics_remove(statistics, index)
}

/// `calculator_statistics_summarize`
#[no_mangle]
pub unsafe extern "C" fn calculator_statistics_summarize(
    statistics: *const CalcStatistics,
    summary: *mut CalcStatisticsSummary,
) -> CalcStatus {
    if statistics.is_null() || summary.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let mut staged = CalcStatisticsSummary::default();
    let status = la::statistics_summarize(statistics, &mut staged);
    if status != CalcStatus::Ok { return status; }
    if [staged.sum_x, staged.sum_x2, staged.mean_x, staged.population_variance_x,
        staged.population_stddev_x, staged.sample_variance_x, staged.sample_stddev_x,
        staged.sum_y, staged.sum_y2, staged.sum_xy, staged.mean_y,
        staged.population_variance_y, staged.population_stddev_y,
        staged.sample_variance_y, staged.sample_stddev_y].iter().any(|value| !finite_number(*value)) {
        return CalcStatus::ErrorOverflow;
    }
    *summary = staged;
    CalcStatus::Ok
}

/// `calculator_statistics_regression`
#[no_mangle]
pub unsafe extern "C" fn calculator_statistics_regression(
    statistics: *const CalcStatistics,
    regression_type: CalcRegressionType,
    result: *mut CalcRegression,
) -> CalcStatus {
    if statistics.is_null() || result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let mut staged = CalcRegression::default();
    let status = la::statistics_regression(statistics, regression_type, &mut staged);
    if status != CalcStatus::Ok { return status; }
    if [staged.a, staged.b, staged.c, staged.correlation].iter().any(|value| !finite_number(*value)) {
        return CalcStatus::ErrorOverflow;
    }
    *result = staged;
    CalcStatus::Ok
}

/// `calculator_statistics_predict_y`
#[no_mangle]
pub unsafe extern "C" fn calculator_statistics_predict_y(
    regression: *const CalcRegression,
    regression_type: CalcRegressionType,
    x: f64,
    y: *mut f64,
) -> CalcStatus {
    if regression.is_null() || y.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let mut staged = 0.0;
    let status = la::statistics_predict_y(regression, regression_type, x, &mut staged);
    if status == CalcStatus::Ok { *y = staged; }
    status
}

/// `calculator_base_parse`
#[no_mangle]
pub unsafe extern "C" fn calculator_base_parse(
    text: *const c_char,
    base: u32,
    value: *mut i32,
) -> CalcStatus {
    alg::base_parse(text, base, value)
}

/// `calculator_base_format`
#[no_mangle]
pub unsafe extern "C" fn calculator_base_format(
    value: i32,
    base: u32,
    text: *mut c_char,
    capacity: usize,
) -> CalcStatus {
    alg::base_format(value, base, text, capacity)
}

/// `calculator_base_evaluate`
#[no_mangle]
pub unsafe extern "C" fn calculator_base_evaluate(
    expression: *const c_char,
    base: u32,
    value: *mut i32,
) -> CalcStatus {
    alg::base_evaluate(expression, base, value)
}

/// `calculator_base_calculate`
#[no_mangle]
pub unsafe extern "C" fn calculator_base_calculate(
    left: i32,
    operation: CalcBaseOperation,
    right: i32,
    result: *mut i32,
) -> CalcStatus {
    if result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let mut value = 0;
    let status = alg::base_calculate(left, operation, right, &mut value);
    *result = value;
    status
}

/// `calculator_base_not`
#[no_mangle]
pub unsafe extern "C" fn calculator_base_not(value: i32) -> i32 {
    alg::base_not(value)
}

/// `calculator_base_neg`
#[no_mangle]
pub unsafe extern "C" fn calculator_base_neg(value: i32) -> i32 {
    alg::base_neg(value)
}

/// `calculator_solve_linear`
#[no_mangle]
pub unsafe extern "C" fn calculator_solve_linear(
    dimension: u8,
    coefficients: *const [f64; 4],
    constants: *const f64,
    solution: *mut f64,
) -> CalcStatus {
    if coefficients.is_null() || constants.is_null() || solution.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let coefficients = &*(coefficients as *const [[f64; 4]; 4]);
    let constants = &*(constants as *const [f64; 4]);
    let solution = &mut *(solution as *mut [f64; 4]);
    alg::solve_linear(dimension, coefficients, constants, solution)
}

/// `calculator_engine_solve_linear_system`
#[no_mangle]
pub unsafe extern "C" fn calculator_engine_solve_linear_system(
    engine: *mut CalculatorEngine,
    equations: *const *const c_char,
    variables: *const c_char,
    dimension: u8,
    solution: *mut f64,
) -> CalcStatus {
    if engine.is_null() || equations.is_null() || variables.is_null() || solution.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let mut equation_refs: [*const c_char; 4] = [ptr::null(); 4];
    for index in 0..4usize {
        equation_refs[index] = *equations.add(index);
    }
    let variables = &*(variables as *const [c_char; 4]);
    let solution = &mut *(solution as *mut [f64; 4]);
    alg::solve_linear_system(engine, &equation_refs, variables, dimension, solution)
}

/// `calculator_polynomial_roots`
#[no_mangle]
pub unsafe extern "C" fn calculator_polynomial_roots(
    degree: u8,
    coefficients: *const f64,
    roots: *mut CalcComplex,
) -> CalcStatus {
    if coefficients.is_null() || roots.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let coefficients = &*(coefficients as *const [f64; 5]);
    let roots = &mut *(roots as *mut [CalcComplex; CALC_ENGINE_MAX_ROOTS]);
    alg::polynomial_roots(degree, coefficients, roots)
}

macro_rules! matrix_ffi {
    ($name:ident, $inner:path) => {
        #[no_mangle]
        pub unsafe extern "C" fn $name(
            a: *const CalcMatrix,
            b: *const CalcMatrix,
            r: *mut CalcMatrix,
        ) -> CalcStatus {
            $inner(a, b, r)
        }
    };
}

matrix_ffi!(calculator_matrix_add, la::matrix_add);
matrix_ffi!(calculator_matrix_subtract, la::matrix_subtract);
matrix_ffi!(calculator_matrix_multiply, la::matrix_multiply);

/// `calculator_matrix_set`
#[no_mangle]
pub unsafe extern "C" fn calculator_matrix_set(
    matrix: *mut CalcMatrix,
    rows: u8,
    columns: u8,
    row_major_values: *const f64,
) -> CalcStatus {
    la::matrix_set(matrix, rows, columns, row_major_values)
}

/// `calculator_matrix_scale`
#[no_mangle]
pub unsafe extern "C" fn calculator_matrix_scale(
    matrix: *const CalcMatrix,
    scalar: f64,
    result: *mut CalcMatrix,
) -> CalcStatus {
    la::matrix_scale(matrix, scalar, result)
}

/// `calculator_matrix_transpose`
#[no_mangle]
pub unsafe extern "C" fn calculator_matrix_transpose(
    matrix: *const CalcMatrix,
    result: *mut CalcMatrix,
) -> CalcStatus {
    la::matrix_transpose(matrix, result)
}

/// `calculator_matrix_determinant`
#[no_mangle]
pub unsafe extern "C" fn calculator_matrix_determinant(
    matrix: *const CalcMatrix,
    determinant: *mut f64,
) -> CalcStatus {
    la::matrix_determinant(matrix, determinant)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_matrix_determinant_decimal_cw_v1(
    matrix: *const CalcMatrix,
    workspace: *mut Decimal,
    workspace_count: usize,
    determinant: *mut Decimal,
) -> CalcStatus {
    la::matrix_determinant_decimal_cw_v1(
        matrix, workspace, workspace_count, determinant)
}

/// `calculator_matrix_inverse`
#[no_mangle]
pub unsafe extern "C" fn calculator_matrix_inverse(
    matrix: *const CalcMatrix,
    result: *mut CalcMatrix,
) -> CalcStatus {
    la::matrix_inverse(matrix, result)
}

/// `calculator_matrix_identity`
#[no_mangle]
pub unsafe extern "C" fn calculator_matrix_identity(n: u8, result: *mut CalcMatrix) -> CalcStatus {
    la::matrix_identity(n, result)
}

/// `calculator_table_generate`
#[no_mangle]
pub unsafe extern "C" fn calculator_table_generate(
    engine: *mut CalculatorEngine,
    f_expression: *const c_char,
    g_expression: *const c_char,
    start: f64,
    end: f64,
    step: f64,
    rows: *mut CalcTableRow,
    capacity: usize,
    count: *mut usize,
) -> CalcStatus {
    la::table_generate(
        engine,
        f_expression,
        g_expression,
        start,
        end,
        step,
        rows,
        capacity,
        count,
    )
}

/// `calculator_vector_set`
#[no_mangle]
pub unsafe extern "C" fn calculator_vector_set(
    vector: *mut CalcVector,
    dimension: u8,
    values: *const f64,
) -> CalcStatus {
    la::vector_set(vector, dimension, values)
}

/// `calculator_vector_add`
#[no_mangle]
pub unsafe extern "C" fn calculator_vector_add(
    left: *const CalcVector,
    right: *const CalcVector,
    result: *mut CalcVector,
) -> CalcStatus {
    la::vector_add(left, right, result)
}

/// `calculator_vector_subtract`
#[no_mangle]
pub unsafe extern "C" fn calculator_vector_subtract(
    left: *const CalcVector,
    right: *const CalcVector,
    result: *mut CalcVector,
) -> CalcStatus {
    la::vector_subtract(left, right, result)
}

/// `calculator_vector_scale`
#[no_mangle]
pub unsafe extern "C" fn calculator_vector_scale(
    vector: *const CalcVector,
    scalar: f64,
    result: *mut CalcVector,
) -> CalcStatus {
    la::vector_scale(vector, scalar, result)
}

/// `calculator_vector_dot`
#[no_mangle]
pub unsafe extern "C" fn calculator_vector_dot(
    left: *const CalcVector,
    right: *const CalcVector,
    result: *mut f64,
) -> CalcStatus {
    la::vector_dot(left, right, result)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_vector_dot_decimal_cw_v1(
    left: *const CalcVector,
    right: *const CalcVector,
    left_decimal: *const Decimal,
    right_decimal: *const Decimal,
    workspace: *mut Decimal,
    workspace_count: usize,
    result: *mut Decimal,
) -> CalcStatus {
    la::vector_dot_decimal_cw_v1(
        left, right, left_decimal, right_decimal,
        workspace, workspace_count, result)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_vector_magnitude_decimal_cw_v1(
    vector: *const CalcVector,
    vector_decimal: *const Decimal,
    workspace: *mut Decimal,
    workspace_count: usize,
    result: *mut Decimal,
) -> CalcStatus {
    la::vector_magnitude_decimal_cw_v1(
        vector, vector_decimal, workspace, workspace_count, result)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_vector_add_subtract_decimal_cw_v1(
    left: *const CalcVector,
    right: *const CalcVector,
    left_decimal: *const crate::decimal::Decimal,
    right_decimal: *const crate::decimal::Decimal,
    operation: u8,
    workspace: *mut crate::decimal::Decimal,
    workspace_count: usize,
    result: *mut crate::decimal::Decimal,
) -> CalcStatus {
    la::vector_add_subtract_decimal_cw_v1(
        left, right, left_decimal, right_decimal, operation,
        workspace, workspace_count, result)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_vector_scale_decimal_cw_v1(
    vector: *const CalcVector,
    vector_decimal: *const crate::decimal::Decimal,
    scalar: *const crate::decimal::Decimal,
    workspace: *mut crate::decimal::Decimal,
    workspace_count: usize,
    result: *mut crate::decimal::Decimal,
) -> CalcStatus {
    la::vector_scale_decimal_cw_v1(
        vector, vector_decimal, scalar, workspace, workspace_count, result)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_vector_angle_decimal_cw_v1(
    left: *const CalcVector,
    right: *const CalcVector,
    left_decimal: *const crate::decimal::Decimal,
    right_decimal: *const crate::decimal::Decimal,
    angle: CalcAngle,
    workspace: *mut crate::decimal::Decimal,
    workspace_count: usize,
    result: *mut crate::decimal::Decimal,
) -> CalcStatus {
    la::vector_angle_decimal_cw_v1(
        left, right, left_decimal, right_decimal, angle,
        workspace, workspace_count, result)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_vector_cross_decimal_cw_v1(
    left: *const CalcVector,
    right: *const CalcVector,
    left_decimal: *const Decimal,
    right_decimal: *const Decimal,
    workspace: *mut Decimal,
    workspace_count: usize,
    result: *mut Decimal,
) -> CalcStatus {
    la::vector_cross_decimal_cw_v1(
        left, right, left_decimal, right_decimal,
        workspace, workspace_count, result)
}

#[no_mangle]
pub unsafe extern "C" fn calculator_vector_normalize_decimal_cw_v1(
    vector: *const CalcVector,
    vector_decimal: *const Decimal,
    workspace: *mut Decimal,
    workspace_count: usize,
    result: *mut Decimal,
) -> CalcStatus {
    la::vector_normalize_decimal_cw_v1(
        vector, vector_decimal, workspace, workspace_count, result)
}

/// `calculator_vector_cross`
#[no_mangle]
pub unsafe extern "C" fn calculator_vector_cross(
    left: *const CalcVector,
    right: *const CalcVector,
    result: *mut CalcVector,
) -> CalcStatus {
    la::vector_cross(left, right, result)
}

/// `calculator_vector_magnitude`
#[no_mangle]
pub unsafe extern "C" fn calculator_vector_magnitude(
    vector: *const CalcVector,
    result: *mut f64,
) -> CalcStatus {
    la::vector_magnitude(vector, result)
}

/// `calculator_vector_normalize`
#[no_mangle]
pub unsafe extern "C" fn calculator_vector_normalize(
    vector: *const CalcVector,
    result: *mut CalcVector,
) -> CalcStatus {
    la::vector_normalize(vector, result)
}

/// `calculator_vector_angle`
#[no_mangle]
pub unsafe extern "C" fn calculator_vector_angle(
    left: *const CalcVector,
    right: *const CalcVector,
    angle: CalcAngle,
    result: *mut f64,
) -> CalcStatus {
    la::vector_angle(left, right, angle, result)
}

/// `calculator_solve_inequality`
#[no_mangle]
pub unsafe extern "C" fn calculator_solve_inequality(
    degree: u8,
    coefficients: *const f64,
    relation: CalcRelation,
    solution: *mut CalcInequalitySolution,
) -> CalcStatus {
    if solution.is_null() {
        return CalcStatus::ErrorArgument;
    }
    if coefficients.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let coefficients = &*(coefficients as *const [f64; 5]);
    let solution = &mut *solution;
    alg::solve_inequality(degree, coefficients, relation, solution)
}

/// Typed CW ratio service; legacy double APIs below retain their own policy.
#[no_mangle]
pub unsafe extern "C" fn calculator_ratio_solve_decimal_cw_v1(
    form: u8, a: *const Decimal, b: *const Decimal,
    known: *const Decimal, result: *mut Decimal,
) -> CalcStatus {
    if form > 1 || a.is_null() || b.is_null() || known.is_null() || result.is_null() {
        return CalcStatus::ErrorArgument;
    }
    match alg::ratio_solve_decimal_cw_v1(form, *a, *b, *known) {
        Ok(value) => { *result = value; CalcStatus::Ok }
        Err(status) => status,
    }
}

/// `calculator_ratio_solve_x_over_d`
#[no_mangle]
pub unsafe extern "C" fn calculator_ratio_solve_x_over_d(
    a: f64,
    b: f64,
    d: f64,
    x: *mut f64,
) -> CalcStatus {
    if x.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let mut value = 0.0;
    let status = alg::ratio_solve_x_over_d(a, b, d, &mut value);
    *x = value;
    status
}

/// `calculator_ratio_solve_c_over_x`
#[no_mangle]
pub unsafe extern "C" fn calculator_ratio_solve_c_over_x(
    a: f64,
    b: f64,
    c: f64,
    x: *mut f64,
) -> CalcStatus {
    if x.is_null() {
        return CalcStatus::ErrorArgument;
    }
    let mut value = 0.0;
    let status = alg::ratio_solve_c_over_x(a, b, c, &mut value);
    *x = value;
    status
}
