//! 排版引擎用到的 C 侧契约(全部来自 `driver/*.h`,布局由 C 头文件锁定)。
//!
//! 只有三件事需要跨语言:字形提供者指针原样传递,"一段纯文字"的推进量与
//! 墨迹上下界,以及把那段文字画出来。后两者直接复用文字引擎,保证公式里的
//! 文字与正文完全同一套度量与字形选择,不必在本 crate 里重新实现。

use core::ffi::c_void;

/// `calculator_ui_glyph_t`(`driver/calculator_ui_font.h`)。
///
/// 本 crate 从不解释点阵,只在需要时把这个结构原样交给 C 的字形读取回调;
/// 声明完整是为了回调指针的类型正确(而不是退化成 `*mut c_void`)。
#[repr(C)]
pub struct Glyph {
    pub rows: [u16; 16],
    pub width: u8,
    pub height: u8,
    pub advance: u8,
    pub x_offset: i8,
    pub y_offset: i8,
}

/// `calculator_ui_font_provider_t`。
#[repr(C)]
pub struct FontProvider {
    pub context: *mut c_void,
    pub read_glyph: Option<unsafe extern "C" fn(*mut c_void, u32, *mut Glyph) -> bool>,
}

/// `calculator_ui_text_font_t`。
///
/// C 侧枚举宽度随目标变化:arm-none-eabi-gcc 打包为 1 字节,主机 mingw 为
/// int。`-fshort-enums` 差异见 `driver/tests/test_abi_layout.c`。
#[cfg_attr(target_arch = "arm", repr(u8))]
#[cfg_attr(not(target_arch = "arm"), repr(i32))]
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum TextFont {
    Auto = 0,
    CompactAscii = 1,
    Mixed = 2,
    Math = 3,
    Script = 4,
}

/// `calculator_ui_text_metrics_t`。
#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct TextMetrics {
    pub width: u16,
    pub advance: u16,
    pub height: u8,
}

extern "C" {
    fn calculator_ui_text_measure(
        text: *const u8,
        font: *const FontProvider,
        text_font: TextFont,
        han_spacing: bool,
        metrics: *mut TextMetrics,
    ) -> bool;

    fn calculator_ui_text_vertical_bounds(
        text: *const u8,
        font: *const FontProvider,
        text_font: TextFont,
        top: *mut i16,
        bottom: *mut i16,
    ) -> bool;

    fn calculator_ui_text_draw_clipped(
        lcd: *mut c_void,
        x: i16,
        baseline_y: i16,
        text: *const u8,
        font: *const FontProvider,
        text_font: TextFont,
        han_spacing: bool,
        black: bool,
    );
}

/// 一段以 NUL 结尾的文字的推进量与单元格高度。
pub fn text_measure(
    text: *const u8,
    font: *const FontProvider,
    text_font: TextFont,
    han_spacing: bool,
) -> Option<TextMetrics> {
    let mut metrics = TextMetrics::default();
    let ok = unsafe { calculator_ui_text_measure(text, font, text_font, han_spacing, &mut metrics) };
    if ok {
        Some(metrics)
    } else {
        None
    }
}

/// 一段以 NUL 结尾的文字相对基线的墨迹上/下界(上界为负或零)。
pub fn text_vertical_bounds(
    text: *const u8,
    font: *const FontProvider,
    text_font: TextFont,
) -> Option<(i16, i16)> {
    let mut top = 0i16;
    let mut bottom = 0i16;
    let ok = unsafe { calculator_ui_text_vertical_bounds(text, font, text_font, &mut top, &mut bottom) };
    if ok {
        Some((top, bottom))
    } else {
        None
    }
}

/// 按布局给定的原点画一段文字:不搬移、不丢字形,只裁剪。
///
/// `lcd` 是 `d991_lcd_t *`,排版层不知道它的内部结构,只是原样转交。
pub fn text_draw_clipped(
    lcd: *mut c_void,
    x: i16,
    baseline_y: i16,
    text: *const u8,
    font: *const FontProvider,
    text_font: TextFont,
    han_spacing: bool,
    black: bool,
) {
    unsafe {
        calculator_ui_text_draw_clipped(
            lcd,
            x,
            baseline_y,
            text,
            font,
            text_font,
            han_spacing,
            black,
        )
    }
}
/// `CALCULATOR_UI_TEXT_FONT_*` 的数值 → 枚举。
///
/// 跨语言只传数值:枚举在 arm 与主机上的宽度不同(见 `TextFont`),不能进
/// ABI 参数,也不能进 `#[repr(C)]` 结构体。转换只此一处。
pub fn text_font_from(value: u8) -> TextFont {
    match value {
        1 => TextFont::CompactAscii,
        2 => TextFont::Mixed,
        3 => TextFont::Math,
        4 => TextFont::Script,
        _ => TextFont::Auto,
    }
}
