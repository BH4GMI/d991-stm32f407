//! 一行文字:`$...$` 与中文混排的切分与合成。
//!
//! 对应 `driver/calculator_ui_math_text.c`。解答页每一行都可能是
//! `由 $D(s)=s^3+4s^2+5s+2$ 得` 这种形状:文字段与公式段共用同一条基线,
//! 行的宽度与墨迹上下界取各段的最值。

use crate::arena::Document;
use crate::capi::{self, FontProvider, TextFont};
use crate::measure;
use crate::parse::Parser;

/// 单段最大字节数(含结尾 NUL):与 C 的 `MATH_TEXT_RUN_MAX` 一致。
/// 超长的一段直接跳过 —— 半截 UTF-8 会画出问号,不如什么都不画。
const RUN_MAX: usize = 128;

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct LineMetrics {
    pub width: u16,
    /// 墨迹在基线上方的行数(负数或零)。
    pub top: i16,
    /// 墨迹在基线下方的行数(零或正数)。
    pub bottom: i16,
    /// 至少有一段 `$...$` 排版成功。
    pub has_math: bool,
}

struct Run {
    /// 段内容在整行中的范围。
    start: usize,
    end: usize,
    /// 下一个段的起点。
    next: usize,
    math: bool,
}

/// 切出下一段,返回其后的 `$` 分隔符也算在 `next` 里。
///
/// 开头是 `$` 时整段按公式处理,直到配对的 `$` 或行尾:文档模型一直允许
/// 省略收尾符,当成公式(而不是文字)才是能画出来的那个选择。
fn next_run(text: &[u8], cursor: usize) -> Run {
    if text[cursor] == b'$' {
        match text[cursor + 1..].iter().position(|&byte| byte == b'$') {
            Some(offset) => {
                let close = cursor + 1 + offset;
                Run {
                    start: cursor + 1,
                    end: close,
                    next: close + 1,
                    math: true,
                }
            }
            None => Run {
                start: cursor + 1,
                end: text.len(),
                next: text.len(),
                math: true,
            },
        }
    } else {
        let end = cursor
            + text[cursor..]
                .iter()
                .position(|&byte| byte == b'$')
                .unwrap_or(text.len() - cursor);
        Run {
            start: cursor,
            end,
            next: end,
            math: false,
        }
    }
}

/// 把一段字节复制成以 NUL 结尾的缓冲区;C 侧要的是 `const char *`。
fn copy_run(text: &[u8], start: usize, end: usize, buffer: &mut [u8; RUN_MAX]) -> bool {
    let length = end - start;
    if length + 1 > RUN_MAX {
        return false;
    }
    buffer[..length].copy_from_slice(&text[start..end]);
    buffer[length] = 0;
    true
}

/// 一段纯文字的推进量与墨迹上下界。判据与 C 的 `measure_text_run` 相同:
/// 度量失败就整段放弃;只有上下界失败时按 (0,0) 计入墨迹,而不是丢弃。
fn measure_text(
    buffer: &[u8; RUN_MAX],
    font: *const FontProvider,
    text_font: TextFont,
    han_spacing: bool,
    ink_bounds: bool,
) -> Option<(u16, i16, i16)> {
    let metrics = capi::text_measure(buffer.as_ptr(), font, text_font, han_spacing)?;
    let (top, bottom) =
        if ink_bounds { capi::text_vertical_bounds(buffer.as_ptr(), font, text_font).unwrap_or((0, 0)) }
        else { (0, 0) };
    Some((metrics.width, top, bottom))
}

pub fn measure_line(
    text: &[u8],
    font: *const FontProvider,
    text_font: TextFont,
    han_spacing: bool,
    scratch: &mut Document,
) -> LineMetrics {
    measure_line_impl(text,font,text_font,han_spacing,scratch,true)
}

pub fn line_width(text: &[u8], font: *const FontProvider, text_font: TextFont,
    han_spacing: bool, scratch: &mut Document) -> u16 {
    measure_line_impl(text,font,text_font,han_spacing,scratch,false).width
}

fn measure_line_impl(text: &[u8], font: *const FontProvider, text_font: TextFont,
    han_spacing: bool, scratch: &mut Document, ink_bounds: bool) -> LineMetrics {
    let mut metrics = LineMetrics::default();
    let mut width = 0u32;
    let mut top = 0i16;
    let mut bottom = 0i16;
    let mut ink = false;
    let mut buffer = [0u8; RUN_MAX];
    let mut cursor = 0usize;
    while cursor < text.len() {
        let run = next_run(text, cursor);
        if run.math {
            let mut measured = false;
            {
                // The parser consumes a slice, so math needs no temporary
                // C-string copy or 128-byte text-run limit (Q03's full table).
                let status = Parser::parse(scratch, &text[run.start..run.end]);
                if status == crate::arena::STATUS_OK {
                    let mut formula = crate::arena::Metrics::default();
                    if measure::measure(scratch, font, text_font, &mut formula)
                        == crate::arena::STATUS_OK
                    {
                        width += u32::from(formula.width);
                        metrics.has_math = true;
                        let run_top = -(formula.baseline as i16);
                        let run_bottom = formula.height as i16 - 1 - formula.baseline as i16;
                        if !ink || run_top < top {
                            top = run_top;
                        }
                        if !ink || run_bottom > bottom {
                            bottom = run_bottom;
                        }
                        ink = true;
                        measured = true;
                    }
                }
            }
            /* 公式排版失败时按原文画出来:公式里的笔误应当显示成 `$...$`,
               而不是留下一块空白。 */
            if !measured && copy_run(text, cursor, run.next, &mut buffer) {
                if let Some((run_width, run_top, run_bottom)) =
                    measure_text(&buffer, font, text_font, han_spacing, ink_bounds)
                {
                    width += u32::from(run_width);
                    if !ink || run_top < top {
                        top = run_top;
                    }
                    if !ink || run_bottom > bottom {
                        bottom = run_bottom;
                    }
                    ink = true;
                }
            }
        } else if run.end != run.start && copy_run(text, run.start, run.end, &mut buffer) {
            if let Some((run_width, run_top, run_bottom)) =
                measure_text(&buffer, font, text_font, han_spacing, ink_bounds)
            {
                width += u32::from(run_width);
                if !ink || run_top < top {
                    top = run_top;
                }
                if !ink || run_bottom > bottom {
                    bottom = run_bottom;
                }
                ink = true;
            }
        }
        if run.next == cursor {
            break;
        }
        cursor = run.next;
    }
    metrics.width = if width > u32::from(u16::MAX) {
        u16::MAX
    } else {
        width as u16
    };
    metrics.top = top;
    metrics.bottom = bottom;
    metrics
}

/// 一段独立的公式源码(劳斯表这类整块公式),不含 `$` 定界符。
pub fn measure_formula(
    source: &[u8],
    font: *const FontProvider,
    text_font: TextFont,
    scratch: &mut Document,
) -> (u8, crate::arena::Metrics) {
    let mut metrics = crate::arena::Metrics::default();
    if source.is_empty() {
        return (crate::arena::STATUS_SYNTAX, metrics);
    }
    let status = Parser::parse(scratch, source);
    if status != crate::arena::STATUS_OK {
        return (status, metrics);
    }
    let status = measure::measure(scratch, font, text_font, &mut metrics);
    (status, metrics)
}

/// 画一整行:`$...$` 段用公式引擎,文字段交给 C 的文字引擎,共用一条基线。
///
/// 公式的 `draw` 定位的是盒子底边,所以要先减去它自己的基线,才能让公式的
/// 基线落在 `baseline_y` 上 —— 分式、抬起的上标都不会把整行顶歪。
/// 解析失败的那一段按原文(含 `$`)画出来,与度量时的回退保持一致。
pub fn draw_line(
    context: &crate::draw::DrawContext,
    x: i16,
    baseline_y: i16,
    text: &[u8],
    font: *const FontProvider,
    text_font: TextFont,
    han_spacing: bool,
    scratch: &mut Document,
) {
    let black = context.black != 0;
    let mut buffer = [0u8; RUN_MAX];
    let mut pen = x;
    let mut cursor = 0usize;
    while cursor < text.len() {
        let run = next_run(text, cursor);
        let mut drawn = false;
        if run.math {
            if Parser::parse(scratch, &text[run.start..run.end]) == crate::arena::STATUS_OK {
                let mut formula = crate::arena::Metrics::default();
                if measure::measure(scratch, font, text_font, &mut formula)
                    == crate::arena::STATUS_OK
                {
                    let origin = baseline_y
                        .wrapping_add(formula.height as i16)
                        .wrapping_sub(1)
                        .wrapping_sub(formula.baseline as i16);
                    crate::draw::draw(context, pen, origin, scratch);
                    pen = pen.wrapping_add(formula.width as i16);
                    drawn = true;
                }
            }
        }
        if !drawn {
            if run.math {
                /* 回退:把带定界符的原文当文字画。 */
                if copy_run(text, cursor, run.next, &mut buffer) {
                    if let Some(metrics) =
                        capi::text_measure(buffer.as_ptr(), font, text_font, han_spacing)
                    {
                        capi::text_draw_clipped(
                            context.lcd,
                            pen,
                            baseline_y,
                            buffer.as_ptr(),
                            font,
                            text_font,
                            han_spacing,
                            black,
                        );
                        pen = pen.wrapping_add(metrics.width as i16);
                    }
                }
            } else if run.end != run.start && copy_run(text, run.start, run.end, &mut buffer) {
                if let Some(metrics) =
                    capi::text_measure(buffer.as_ptr(), font, text_font, han_spacing)
                {
                    capi::text_draw_clipped(
                        context.lcd,
                        pen,
                        baseline_y,
                        buffer.as_ptr(),
                        font,
                        text_font,
                        han_spacing,
                        black,
                    );
                    pen = pen.wrapping_add(metrics.width as i16);
                }
            }
        }
        if run.next == cursor {
            break;
        }
        cursor = run.next;
    }
}
