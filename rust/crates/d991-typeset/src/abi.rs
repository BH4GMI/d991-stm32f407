//! C ABI:C 头文件 `driver/d991_typeset.h` 的 Rust 一侧。
//!
//! 约定与其它 crate 相同:结构体 `#[repr(C)]`、函数 `#[no_mangle]`,
//! 枚举宽度不跨越本边界(公开函数的 `text_font` 参数是 `uint8_t`,内部才
//! 转成 `TextFont`),因此主机与 ARM 的枚举宽度差异不会影响调用约定。
//!
//! 错误码是 `uint8_t`(`D991_TS_ERROR_*`),不用 C 枚举类型,避免
//! `-fshort-enums` 造成的返回值宽度漂移。

use core::ffi::c_void;
use core::mem::{align_of, size_of};
use core::slice;

use crate::arena::{
    Document, Node, Array, MAX_ARRAYS, MAX_COLUMNS, MAX_INPUT, MAX_NODES, MAX_ROWS, MAX_TEXT,
    STATUS_ARGUMENT,
};
use crate::capi::{text_font_from, FontProvider};
use crate::draw::DrawContext;
use crate::line;

/// `d991_ts_line_metrics_t`。
#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct TsLineMetrics {
    pub width: u16,
    pub top: i16,
    pub bottom: i16,
    pub has_math: u8,
    pub status: u8,
}

/// `d991_ts_latex_metrics_t`。
#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct TsLatexMetrics {
    pub width: u16,
    pub height: u16,
    pub baseline: u16,
    pub status: u8,
}

unsafe fn cstr_bytes<'a>(pointer: *const u8) -> &'a [u8] {
    let mut length = 0usize;
    while *pointer.add(length) != 0 {
        length += 1;
    }
    slice::from_raw_parts(pointer, length)
}

unsafe fn scratch_from<'a>(pointer: *mut c_void) -> Option<&'a mut Document> {
    if pointer.is_null() || (pointer as usize) % align_of::<Document>() != 0 {
        return None;
    }
    Some(&mut *(pointer as *mut Document))
}

/// 解析结果需要的字节数:`calculator_ui_latex_t` 必须不小于它。
#[no_mangle]
pub extern "C" fn d991_ts_scratch_bytes() -> u32 {
    size_of::<Document>() as u32
}

/// 一整行(中文与 `$...$` 混排)的宽度与墨迹上下界。
///
/// 返回状态码;`out->status` 同时写入,方便调用方在失败时也能读到部分结果。
/// 单段超过 127 字节时该段被跳过(与 C 基线一致),不视为错误。
#[no_mangle]
pub unsafe extern "C" fn d991_ts_measure_line(
    text: *const u8,
    font: *const FontProvider,
    text_font: u8,
    han_spacing: u8,
    scratch: *mut c_void,
    out: *mut TsLineMetrics,
) -> u8 {
    if text.is_null() || out.is_null() {
        return STATUS_ARGUMENT;
    }
    let Some(document) = scratch_from(scratch) else {
        return STATUS_ARGUMENT;
    };
    let metrics = line::measure_line(
        cstr_bytes(text),
        font,
        text_font_from(text_font),
        han_spacing != 0,
        document,
    );
    *out = TsLineMetrics {
        width: metrics.width,
        top: metrics.top,
        bottom: metrics.bottom,
        has_math: u8::from(metrics.has_math),
        status: crate::arena::STATUS_OK,
    };
    crate::arena::STATUS_OK
}

/// 一整块公式源码(不含 `$`)的度量,用于劳斯表这类按需生成的数组。
#[no_mangle]
pub unsafe extern "C" fn d991_ts_line_width(text:*const u8,font:*const FontProvider,
    text_font:u8,han_spacing:u8,scratch:*mut c_void)->u16 {
    if text.is_null() {return 0;}
    let Some(document)=scratch_from(scratch) else {return 0;};
    line::line_width(cstr_bytes(text),font,text_font_from(text_font),han_spacing!=0,document)
}

#[no_mangle]
pub unsafe extern "C" fn d991_ts_fragment_line(text:*const u8,font:*const FontProvider,
    text_font:u8,han_spacing:u8,scratch:*mut c_void,output:*mut u8,capacity:usize,width:u16)->usize {
    if text.is_null() || output.is_null() || capacity==0 {return 0;}
    let Some(document)=scratch_from(scratch) else {*output=0;return 0;};
    crate::fragment::fragment(cstr_bytes(text),font,text_font_from(text_font),han_spacing!=0,
        document,slice::from_raw_parts_mut(output,capacity),width)
}

#[no_mangle]
pub unsafe extern "C" fn d991_ts_measure_latex(
    source: *const u8,
    font: *const FontProvider,
    text_font: u8,
    scratch: *mut c_void,
    out: *mut TsLatexMetrics,
) -> u8 {
    if source.is_null() || out.is_null() {
        return STATUS_ARGUMENT;
    }
    let Some(document) = scratch_from(scratch) else {
        return STATUS_ARGUMENT;
    };
    let (status, metrics) = line::measure_formula(
        cstr_bytes(source),
        font,
        text_font_from(text_font),
        document,
    );
    *out = TsLatexMetrics {
        width: metrics.width,
        height: metrics.height,
        baseline: metrics.baseline,
        status,
    };
    status
}

/// 就地解析:结果直接写进调用方的 `calculator_ui_latex_t`。
///
/// 两者布局相同(节点 16 字节、数组 290 字节、对齐 2、总大小 9 360 字节,
/// 由 `typeset_parity_tests` 的探针锁死),所以排版工作区就是现有的静态区,
/// 接入时不增加一个字节的 RAM。
#[no_mangle]
pub unsafe extern "C" fn d991_ts_parse(
    document: *mut c_void,
    source: *const u8,
    error_offset: *mut u16,
) -> u8 {
    if source.is_null() {
        return STATUS_ARGUMENT;
    }
    let Some(document) = scratch_from(document) else {
        return STATUS_ARGUMENT;
    };
    let (status, offset) = crate::parse::Parser::parse_detailed(document, cstr_bytes(source));
    if !error_offset.is_null() {
        *error_offset = offset;
    }
    status
}

/// 就地度量:填充每个节点的 `metrics`,并回填根节点的整体度量。
#[no_mangle]
pub unsafe extern "C" fn d991_ts_measure(
    document: *mut c_void,
    font: *const FontProvider,
    text_font: u8,
    out: *mut TsLatexMetrics,
) -> u8 {
    if out.is_null() {
        return STATUS_ARGUMENT;
    }
    let Some(document) = scratch_from(document) else {
        return STATUS_ARGUMENT;
    };
    let mut metrics = crate::arena::Metrics::default();
    let status = crate::measure::measure(
        document,
        font,
        text_font_from(text_font),
        &mut metrics,
    );
    *out = TsLatexMetrics {
        width: metrics.width,
        height: metrics.height,
        baseline: metrics.baseline,
        status,
    };
    status
}

/// 绘制一个已解析、已度量的公式。
///
/// 直接写帧缓冲(`context->surface`),不逐像素回调 C;一行里的文字段仍由
/// `calculator_ui_text_draw_region` 画,保证字库与汉字间距只有一份实现。
#[no_mangle]
pub unsafe extern "C" fn d991_ts_draw(
    context: *const DrawContext,
    x: i16,
    lower_left_y: i16,
    document: *const c_void,
) -> u8 {
    if context.is_null() || document.is_null() {
        return STATUS_ARGUMENT;
    }
    let Some(document) = scratch_from(document as *mut c_void) else {
        return STATUS_ARGUMENT;
    };
    crate::draw::draw(&*context, x, lower_left_y, document);
    crate::arena::STATUS_OK
}

/// 画一整行中文与 `$...$` 混排:公式段自己排版,文字段交给 C 的文字引擎。
///
/// `baseline_y` 是整行共用的基线;`han_spacing` 非零表示相邻汉字加一个像素。
#[no_mangle]
pub unsafe extern "C" fn d991_ts_draw_line(
    context: *const DrawContext,
    x: i16,
    baseline_y: i16,
    text: *const u8,
    font: *const FontProvider,
    text_font: u8,
    han_spacing: u8,
    scratch: *mut c_void,
) -> u8 {
    if context.is_null() || text.is_null() {
        return STATUS_ARGUMENT;
    }
    let Some(document) = scratch_from(scratch) else {
        return STATUS_ARGUMENT;
    };
    line::draw_line(
        &*context,
        x,
        baseline_y,
        cstr_bytes(text),
        font,
        text_font_from(text_font),
        han_spacing != 0,
        document,
    );
    crate::arena::STATUS_OK
}

/// ABI 常量探针:容量、结构体尺寸与对齐。
///
/// 顺序固定,`driver/tests/test_abi_layout.c` 按同一顺序比对 C 侧
/// `CALCULATOR_UI_LATEX_MAX_*` 与 `sizeof`。返回写入的字数。
pub unsafe extern "C" fn ts_abi_probe_fill(out: *mut u32) -> u32 {    let values: [u32; 10] = [
        MAX_NODES as u32,
        MAX_TEXT as u32,
        MAX_ARRAYS as u32,
        MAX_ROWS as u32,
        MAX_COLUMNS as u32,
        MAX_INPUT as u32,
        size_of::<Document>() as u32,
        size_of::<Node>() as u32,
        size_of::<Array>() as u32,
        align_of::<Document>() as u32,
    ];
    for (index, value) in values.iter().enumerate() {
        *out.add(index) = *value;
    }
    values.len() as u32
}

#[no_mangle]
pub unsafe extern "C" fn d991_ts_abi_probe(out: *mut u32) -> u32 {
    if out.is_null() {
        return 0;
    }
    ts_abi_probe_fill(out)
}
