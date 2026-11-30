//! 绘制:与 `driver/calculator_ui_latex.c` 的 `draw_node` 逐分支对应。
//!
//! 引擎自己写帧缓冲,不逐像素回调 C:`pixel`/`line` 与
//! `calculator_ui_surface_pixel`/`_line` 的算法相同(含 `origin_y` 的图形区
//! 第 0 行偏移和裁剪矩形),规则线(分数线、根号横线、数组竖线)也在这里画。
//!
//! 只有"一段文字"仍交给 C 的 `calculator_ui_text_draw_region`:它牵扯字形
//! 选择、汉字间距和裁剪,是文字引擎的职责,不是排版的。一次文字节点一个
//! 跨语言调用,不是一次像素一个。

use core::ffi::c_void;

use crate::arena::{
    Document, NODE_ARRAY, NODE_FRACTION, NODE_ROOT, NODE_ROW, NODE_SCRIPT, NODE_TEXT, NODE_DOTS, NONE,
};
use crate::capi::{FontProvider, Glyph, TextFont};
use crate::measure::{
    ARRAY_COLUMN_GAP, ARRAY_RULE_GAP, FRACTION_GAP, SCRIPT_BOTH, script_top, root_prefix,
};

/// `calculator_ui_rect_t`。
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Rect {
    pub x: i16,
    pub y: i16,
    pub width: u16,
    pub height: u16,
}

/// `calculator_ui_surface_t`:帧缓冲 + 裁剪矩形。
#[repr(C)]
pub struct Surface {
    pub pixels: *mut u8,
    pub width: u16,
    pub height: u16,
    pub stride: u16,
    pub origin_y: u8,
    pub clip: Rect,
}

/// `d991_ts_draw_context_t`:画到哪、文字怎么画。
///
/// `text_font` 用 `uint8_t` 而不是 `TextFont`:这里是跨语言结构体布局,
/// 枚举宽度随目标变化(见 `capi::TextFont` 的注释)。
#[repr(C)]
pub struct DrawContext {
    pub surface: Surface,
    pub lcd: *mut c_void,
    pub font: *const FontProvider,
    pub text_font: u8,
    pub black: u8,
}


extern "C" {
    fn calculator_ui_text_draw_region(
        lcd: *mut c_void,
        x: i16,
        baseline_y: i16,
        text: *const u8,
        font: *const FontProvider,
        text_font: TextFont,
        han_spacing: bool,
        black: bool,
        clip_x: i16,
        clip_y: i16,
        clip_width: u16,
        clip_height: u16,
    );
    fn calculator_ui_math_glyph_read(codepoint: u32, script:bool,glyph: *mut Glyph) -> bool;
}

fn pixel(surface: &Surface, x: i32, y: i32, black: bool) {
    if surface.pixels.is_null() {
        return;
    }
    if x < 0 || y < 0 || x >= i32::from(surface.width) || y >= i32::from(surface.height) {
        return;
    }
    let clip = surface.clip;
    if x < i32::from(clip.x)
        || y < i32::from(clip.y)
        || x >= i32::from(clip.x) + i32::from(clip.width)
        || y >= i32::from(clip.y) + i32::from(clip.height)
    {
        return;
    }
    let raw = (y + i32::from(surface.origin_y)) as u32;
    let at = (raw as usize / 8) * usize::from(surface.stride) + x as usize;
    let mask = 1u8 << (raw % 8);
    unsafe {
        let target = surface.pixels.add(at);
        if black {
            *target |= mask;
        } else {
            *target &= !mask;
        }
    }
}

/// 与 `calculator_ui_surface_line` 相同的 Bresenham,含长度上限。
fn line(surface: &Surface, x: i32, y: i32, u: i32, v: i32, black: bool) {
    let dx = (u - x).abs();
    let sx = if x < u { 1 } else { -1 };
    let dy = -(v - y).abs();
    let sy = if y < v { 1 } else { -1 };
    let mut error = dx + dy;
    if dx > 4096 || -dy > 4096 {
        return;
    }
    let (mut x, mut y) = (x, y);
    loop {
        pixel(surface, x, y, black);
        if x == u && y == v {
            break;
        }
        let doubled = 2 * error;
        if doubled >= dy {
            error += dy;
            x += sx;
        }
        if doubled <= dx {
            error += dx;
            y += sy;
        }
    }
}


fn draw_node(
    context: &DrawContext,
    x: i16,
    top: i16,
    document: &Document,
    index: u16,
    text_font: TextFont,
) {
    let node = *document.node(index);
    let black = context.black != 0;
    let surface = &context.surface;

    if node.node_type==NODE_DOTS {
        let base=document.node(node.first).metrics;
        let dots_width=i32::from(node.option)*2-1;
        let left=i32::from(x)+(i32::from(node.metrics.width)-dots_width)/2;
        for dot in 0..node.option {pixel(surface,left+i32::from(dot)*2,i32::from(top),black);}
        draw_node(context,x+((node.metrics.width-base.width)/2) as i16,top+2,
            document,node.first,text_font);
        return;
    }

    if node.node_type == NODE_TEXT {
        unsafe {
            calculator_ui_text_draw_region(
                context.lcd,
                x,
                top.wrapping_add(node.metrics.baseline as i16),
                document
                    .text
                    .as_ptr()
                    .wrapping_add(node.text_offset as usize),
                context.font,
                text_font,
                false,
                black,
                surface.clip.x,
                surface.clip.y,
                surface.clip.width,
                surface.clip.height,
            );
        }
        return;
    }

    if node.node_type == NODE_ROW {
        let mut child = node.first;
        let mut pen = x;
        while child != NONE {
            let child_node = *document.node(child);
            draw_node(
                context,
                pen,
                top.wrapping_add(node.metrics.baseline as i16)
                    .wrapping_sub(child_node.metrics.baseline as i16),
                document,
                child,
                text_font,
            );
            pen = pen.wrapping_add(child_node.metrics.width as i16);
            child = child_node.next;
        }
        return;
    }

    if node.node_type == NODE_SCRIPT {
        let base = *document.node(node.first);
        let baseline = top.wrapping_add(node.metrics.baseline as i16);
        let count = if node.option == SCRIPT_BOTH { 2 } else { 1 };
        draw_node(
            context,
            x,
            baseline.wrapping_sub(base.metrics.baseline as i16),
            document,
            node.first,
            text_font,
        );
        for slot in 0..count {
            let index = if slot == 1 {
                node.text_offset
            } else {
                node.second
            };
            if index == NONE {
                continue;
            }
            let upper = slot == 0 && node.option != 0;
            let height=document.node(index).metrics.height;
            let y=script_top(i32::from(baseline),height,upper,text_font) as i16;
            let script_x = x.wrapping_add(base.metrics.width as i16);
                draw_node(
                    context,
                    script_x,
                    y,
                    document,
                    index,
                    TextFont::Script,
                );
        }
        return;
    }

    if node.node_type == NODE_FRACTION {
        let numerator = *document.node(node.first);
        let denominator = *document.node(node.second);
        let line_y = top
            .wrapping_add(numerator.metrics.height as i16)
            .wrapping_add(FRACTION_GAP as i16);
        draw_node(
            context,
            x.wrapping_add(
                ((i32::from(node.metrics.width) - i32::from(numerator.metrics.width)) / 2) as i16,
            ),
            top,
            document,
            node.first,
            text_font,
        );
        line(
            surface,
            i32::from(x),
            i32::from(line_y),
            i32::from(x) + i32::from(node.metrics.width) - 1,
            i32::from(line_y),
            black,
        );
        draw_node(
            context,
            x.wrapping_add(
                ((i32::from(node.metrics.width) - i32::from(denominator.metrics.width)) / 2) as i16,
            ),
            line_y.wrapping_add(FRACTION_GAP as i16).wrapping_add(1),
            document,
            node.second,
            text_font,
        );
        return;
    }

    if node.node_type == NODE_ROOT {
        let radicand = *document.node(node.first);
        /* 根号本身是字库里的字形,只有那条可伸展的横线是排版规则。 */
        let mut sign:Glyph=unsafe{core::mem::zeroed()};
        if unsafe {calculator_ui_math_glyph_read(0x221a,text_font==TextFont::Script,&mut sign)} {
            let height = i32::from(node.metrics.height);
            let sign_height = i32::from(sign.height);
            for row in 0..height {
                if sign_height == 0 || height == 0 {
                    break;
                }
                let source = (row * sign_height / height) as usize;
                let rows = sign.rows[source.min(9)];
                for column in 0..i32::from(sign.width) {
                    let mask = 0x8000u16 >> column;
                    if rows & mask != 0 {
                        pixel(surface, i32::from(x) + column, i32::from(top) + row, black);
                    }
                }
            }
        }
        line(
            surface,
            i32::from(x) + i32::from(root_prefix(text_font)) - 3,
            i32::from(top),
            i32::from(x) + i32::from(root_prefix(text_font)) - 1 + i32::from(radicand.metrics.width),
            i32::from(top),
            black,
        );
        draw_node(
            context,
            x.wrapping_add(root_prefix(text_font) as i16),
            top.wrapping_add(2),
            document,
            node.first,
            text_font,
        );
        return;
    }

    if node.node_type == NODE_ARRAY {
        let array = document.arrays[node.option as usize];
        for row in 0..array.rows as usize {
            let row_top = array.row_start(row);
            let mut column_left = 0u16;
            for column in 0..array.columns as usize {
                let cell = array.cells[row][column];
                if cell != NONE {
                    let cell_node = *document.node(cell);
                    let mut offset = 0u16;
                    if array.alignment[column] == b'c' {
                        offset =
                            (array.column_widths[column].wrapping_sub(cell_node.metrics.width)) / 2;
                    } else if array.alignment[column] == b'r' {
                        offset = array.column_widths[column].wrapping_sub(cell_node.metrics.width);
                    }
                    draw_node(
                        context,
                        x.wrapping_add(column_left as i16)
                            .wrapping_add(offset as i16),
                        top.wrapping_add(row_top as i16)
                            .wrapping_add(array.row_baselines[row] as i16)
                            .wrapping_sub(cell_node.metrics.baseline as i16),
                        document,
                        cell,
                        text_font,
                    );
                }
                column_left = column_left.wrapping_add(array.column_widths[column]);
                if column + 1 < array.columns as usize {
                    if array.rules_after & (1u8 << column) != 0 {
                        let rule_x =
                            i32::from(x) + i32::from(column_left) + i32::from(ARRAY_RULE_GAP);
                        line(
                            surface,
                            rule_x,
                            i32::from(top),
                            rule_x,
                            i32::from(top) + i32::from(node.metrics.height) - 1,
                            black,
                        );
                        column_left = column_left.wrapping_add(2 * ARRAY_RULE_GAP + 1);
                    } else {
                        column_left = column_left.wrapping_add(ARRAY_COLUMN_GAP);
                    }
                }
            }
        }
        for boundary in 0..=array.rows as usize {
            if array.rule_before(boundary) {
                let rule_y = i32::from(top) + array.row_start(boundary) as i32 - 2;
                line(
                    surface,
                    i32::from(x),
                    rule_y,
                    i32::from(x) + i32::from(node.metrics.width) - 1,
                    rule_y,
                    black,
                );
            }
        }
    }
}


/// 绘制一个已经解析并度量好的公式。`lower_left_y` 是盒子左下角。
pub fn draw(context: &DrawContext, x: i16, lower_left_y: i16, document: &Document) {
    if document.root == NONE || document.root >= document.node_count {
        return;
    }
    let root = *document.node(document.root);
    let top = lower_left_y
        .wrapping_sub(root.metrics.height as i16)
        .wrapping_add(1);
    draw_node(context, x, top, document, document.root, text_font(context));
}

fn text_font(context: &DrawContext) -> TextFont {
    if context.text_font==TextFont::Script as u8 {TextFont::Script} else {TextFont::Math}
}
