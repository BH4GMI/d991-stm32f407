//! 度量:与 `driver/calculator_ui_latex.c` 的 `measure_node` 逐分支对应。
//!
//! 结果只有三个数(宽、高、基线),但滚动锚点、劳斯表高度、换行宽度全部由
//! 它决定,所以这里的整数运算刻意与 C 保持同一种截断/环绕语义。

use crate::arena::{
    Document, Metrics, NODE_ARRAY, NODE_FRACTION, NODE_ROOT, NODE_ROW, NODE_SCRIPT, NODE_TEXT, NODE_DOTS,
    NONE, STATUS_ARGUMENT, STATUS_CAPACITY, STATUS_GLYPH, STATUS_OK, STATUS_SYNTAX,
    STATUS_UNSUPPORTED,
};
use crate::capi::{self, FontProvider, TextFont};

/// 上下标共享基字基线与脚标列，所有子树递归使用脚标字形度量。
pub(crate) const SCRIPT_BOTH: u8 = 2;
pub(crate) const FRACTION_PADDING: u16 = 2;
pub(crate) const FRACTION_GAP: u16 = 1;
pub(crate) const ARRAY_COLUMN_GAP: u16 = 6;
pub(crate) const ARRAY_RULE_GAP: u16 = 4;

pub(crate) fn math_axis(style:TextFont)->u16 {if style==TextFont::Script {2} else {4}}
pub(crate) fn root_prefix(style:TextFont)->u16 {if style==TextFont::Script {5} else {7}}
pub(crate) fn script_top(baseline:i32,height:u16,upper:bool,style:TextFont)->i32 {
    if upper {baseline-i32::from(height)-i32::from(math_axis(style))} else {baseline-2}
}

/// 文本节点在 `document.text` 中的字节序列(到 NUL 为止)。
pub fn text_of<'a>(document: &'a Document, node: &crate::arena::Node) -> &'a [u8] {
    let start = node.text_offset as usize;
    let mut end = start;
    while end < document.text.len() && document.text[end] != 0 {
        end += 1;
    }
    &document.text[start..end]
}


fn measure_node(
    document: &mut Document,
    index: u16,
    font: *const FontProvider,
    text_font: TextFont,
) -> u8 {
    if index == NONE || index >= document.node_count {
        return STATUS_SYNTAX;
    }
    let node = *document.node(index);

    if node.node_type==NODE_DOTS {
        let status=measure_node(document,node.first,font,text_font);
        if status!=STATUS_OK {return status;}
        let base=document.node(node.first).metrics;
        document.node_mut(index).metrics=Metrics {
            width:base.width.max(u16::from(node.option)*2-1),
            height:base.height+2,baseline:base.baseline+2,
        };
        return STATUS_OK;
    }

    if node.node_type == NODE_TEXT {
        /* 文字节点交给 C 的文字引擎:公式里的文字必须和正文同一套字形选择
        与墨迹判定,否则行内公式会比周围的汉字低一个像素。 */
        let pointer = document
            .text
            .as_ptr()
            .wrapping_add(node.text_offset as usize);
        let Some(metrics) = capi::text_measure(pointer, font, text_font, false) else {
            return STATUS_GLYPH;
        };
        let Some((mut top, mut bottom)) = capi::text_vertical_bounds(pointer, font, text_font)
        else {
            return STATUS_GLYPH;
        };
        /* 墨迹可能整体落在基线一侧(全为下标或全为上标),补一个零行保证
        `height >= baseline + 1`,后面的 `height - baseline - 1` 才不会下溢。 */
        if top > 0 {
            top = 0;
        }
        if bottom < 0 {
            bottom = 0;
        }
        let result = Metrics {
            width: metrics.width,
            height: (bottom - top + 1) as u16,
            baseline: (-top) as u16,
        };
        document.node_mut(index).metrics = result;
        return STATUS_OK;
    }

    if node.node_type == NODE_ROW {
        let mut child = node.first;
        let mut above = 0u16;
        let mut below = 0u16;
        let mut width = 0u32;
        while child != NONE {
            let status = measure_node(document, child, font, text_font);
            if status != STATUS_OK {
                return status;
            }
            let child_node = *document.node(child);
            if child_node.metrics.baseline > above {
                above = child_node.metrics.baseline;
            }
            let child_below = child_node
                .metrics
                .height
                .wrapping_sub(child_node.metrics.baseline)
                .wrapping_sub(1);
            if child_below > below {
                below = child_below;
            }
            width += u32::from(child_node.metrics.width);
            if width > u32::from(u16::MAX) {
                return STATUS_CAPACITY;
            }
            child = child_node.next;
        }
        document.node_mut(index).metrics = Metrics {
            width: width as u16,
            height: above.wrapping_add(below).wrapping_add(1),
            baseline: above,
        };
        return STATUS_OK;
    }

    if node.node_type == NODE_SCRIPT {
        let status = measure_node(document, node.first, font, text_font);
        if status != STATUS_OK {
            return status;
        }
        let base = document.node(node.first).metrics;
        let mut top: i32 = 0;
        let mut bottom: i32 = i32::from(base.height) - 1;
        let mut width = 0u16;
        let count = if node.option == SCRIPT_BOTH { 2 } else { 1 };
        for slot in 0..count {
            let index = if slot == 1 {
                node.text_offset
            } else {
                node.second
            };
            let upper = slot == 0 && node.option != 0;
            let status=measure_node(document,index,font,TextFont::Script);
            if status!=STATUS_OK {return status;}
            let metrics=document.node(index).metrics;
            let (script_width,script_height)=(metrics.width,metrics.height);
            /* 挂在原基线,而不是另一个脚标的盒子上。下标向基字底下收两行:
            把 4x5 的脚标整个吊在 6 行正文下方,读起来就变成第二个字母。 */
            let y=script_top(i32::from(base.baseline),script_height,upper,text_font);
            if y < top {
                top = y;
            }
            if y + i32::from(script_height) - 1 > bottom {
                bottom = y + i32::from(script_height) - 1;
            }
            if script_width > width {
                width = script_width;
            }
        }
        document.node_mut(index).metrics = Metrics {
            width: base.width.wrapping_add(width).wrapping_add(1),
            height: (bottom - top + 1) as u16,
            baseline: (i32::from(base.baseline) - top) as u16,
        };
        return STATUS_OK;
    }

    if node.node_type == NODE_FRACTION {
        let status = measure_node(document, node.first, font, text_font);
        if status != STATUS_OK {
            return status;
        }
        let status = measure_node(document, node.second, font, text_font);
        if status != STATUS_OK {
            return status;
        }
        let numerator = document.node(node.first).metrics;
        let denominator = document.node(node.second).metrics;
        let widest = if numerator.width > denominator.width {
            numerator.width
        } else {
            denominator.width
        };
        let height = numerator
            .height
            .wrapping_add(denominator.height)
            .wrapping_add(2 * FRACTION_GAP)
            .wrapping_add(1);
        /* 分数线就是数学轴,在基线以上四行。 */
        let mut baseline = numerator.height.wrapping_add(FRACTION_GAP).wrapping_add(math_axis(text_font));
        if baseline >= height {
            baseline = height.wrapping_sub(1);
        }
        document.node_mut(index).metrics = Metrics {
            width: widest.wrapping_add(2 * FRACTION_PADDING),
            height,
            baseline,
        };
        return STATUS_OK;
    }

    if node.node_type == NODE_ROOT {
        let status = measure_node(document, node.first, font, text_font);
        if status != STATUS_OK {
            return status;
        }
        let radicand = document.node(node.first).metrics;
        document.node_mut(index).metrics = Metrics {
            width: radicand.width.wrapping_add(root_prefix(text_font)),
            height: radicand.height.wrapping_add(2),
            baseline: radicand.baseline.wrapping_add(2),
        };
        return STATUS_OK;
    }

    if node.node_type == NODE_ARRAY {
        /* 数组按值取出来度量再写回:子节点只改自己的 metrics,不会新增节点,
        所以复制进出是安全的,也不需要在度量过程中借两次 `&mut`。 */
        let mut array = document.arrays[node.option as usize];
        for row in 0..array.rows as usize {
            let mut above = 0u16;
            let mut below = 0u16;
            for column in 0..array.columns as usize {
                let cell = array.cells[row][column];
                if cell == NONE {
                    continue;
                }
                let status = measure_node(document, cell, font, text_font);
                if status != STATUS_OK {
                    return status;
                }
                let metrics = document.node(cell).metrics;
                if metrics.width > array.column_widths[column] {
                    array.column_widths[column] = metrics.width;
                }
                if metrics.baseline > above {
                    above = metrics.baseline;
                }
                let cell_below = metrics
                    .height
                    .wrapping_sub(metrics.baseline)
                    .wrapping_sub(1);
                if cell_below > below {
                    below = cell_below;
                }
            }
            array.row_baselines[row] = above;
            array.row_heights[row] = above.wrapping_add(below).wrapping_add(1);
        }
        let height = array.height();
        let mut width = 0u32;
        for column in 0..array.columns as usize {
            width += u32::from(array.column_widths[column]);
            if column + 1 < array.columns as usize {
                width += if array.rules_after & (1u8 << column) != 0 {
                    u32::from(2 * ARRAY_RULE_GAP + 1)
                } else {
                    u32::from(ARRAY_COLUMN_GAP)
                };
            }
        }
        if width > u32::from(u16::MAX) || height > u32::from(u16::MAX) {
            return STATUS_CAPACITY;
        }
        document.arrays[node.option as usize] = array;
        document.node_mut(index).metrics = Metrics {
            width: width as u16,
            height: height as u16,
            baseline: if height == 0 {
                0
            } else {
                (((height - 1) / 2) as u16+math_axis(text_font)).min(height as u16-1)
            },
        };
        return STATUS_OK;
    }

    STATUS_UNSUPPORTED
}

/// 度量一个已经解析好的公式。返回状态码,结果写入 `metrics`。
pub fn measure(
    document: &mut Document,
    font: *const FontProvider,
    text_font: TextFont,
    metrics: &mut Metrics,
) -> u8 {
    if document.node_count == 0 || document.root >= document.node_count {
        return STATUS_ARGUMENT;
    }
    let style=if text_font==TextFont::Script {text_font} else {TextFont::Math};
    let status = measure_node(document, document.root, font, style);
    if status == STATUS_OK {
        *metrics = document.node(document.root).metrics;
    }
    status
}
