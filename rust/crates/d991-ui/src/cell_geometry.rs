//! Numeric editing cells reserve space for a live caret before shortening text.
//! Fonts and pixels belong to the shared C provider; geometry has no heap or IO.

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct CellInput {
    pub width: u16,
    pub height: u16,
    pub text_advance: u16,
    pub ink_top: i16,
    pub ink_bottom: i16,
    pub caret_top: i16,
    pub caret_bottom: i16,
    pub editable: u8,
    pub align_right: u8,
}
#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct CellGeometry {
    pub text_x: i16,
    pub baseline: i16,
    pub text_width: u16,
    pub caret_x: i16,
    pub caret_y: i16,
    pub caret_height: u16,
    pub draw_caret: u8,
}

pub fn layout(i: CellInput) -> CellGeometry {
    let mut g = CellGeometry::default();
    let ink_height = i32::from(i.ink_bottom) - i32::from(i.ink_top) + 1;
    if i.width == 0
        || i.width > i16::MAX as u16
        || i.height > i16::MAX as u16
        || ink_height <= 0
        || ink_height > i32::from(i.height)
    {
        return g;
    }
    let baseline = (i32::from(i.height) - ink_height) / 2 - i32::from(i.ink_top);
    if !(i32::from(i16::MIN)..=i32::from(i16::MAX)).contains(&baseline) {
        return g;
    }
    g.baseline = baseline as i16;
    let reserve = if i.editable != 0 { 3 } else { 0 }; // one blank column and a 2px caret
    g.text_width = i.width.saturating_sub(reserve);
    let used = i.text_advance.min(g.text_width);
    if i.align_right != 0 {
        g.text_x = (g.text_width - used) as i16;
    }
    let caret_height = i32::from(i.caret_bottom) - i32::from(i.caret_top) + 1;
    let caret_y = i32::from(g.baseline) + i32::from(i.caret_top);
    if i.editable != 0
        && i.width >= 3
        && caret_height > 0
        && caret_y >= 0
        && caret_y + caret_height <= i32::from(i.height)
    {
        g.caret_x = g.text_x + used as i16 + 1;
        g.caret_y = caret_y as i16;
        g.caret_height = caret_height as u16;
        g.draw_caret = 1;
    }
    g
}

/// # Safety
/// Non-null arguments refer to valid, non-overlapping C ABI structures.
#[no_mangle]
pub unsafe extern "C" fn d991_ui_cell_geometry(input: *const CellInput, out: *mut CellGeometry) {
    if let (Some(i), Some(g)) = (input.as_ref(), out.as_mut()) {
        *g = layout(*i);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    fn input() -> CellInput {
        CellInput {
            width: 55,
            height: 11,
            text_advance: 24,
            ink_top: -7,
            ink_bottom: 0,
            caret_top: -7,
            caret_bottom: 0,
            editable: 1,
            align_right: 1,
        }
    }
    #[test]
    fn short_long_empty_and_blink_share_geometry() {
        let g = layout(input());
        assert_eq!(
            (g.text_x, g.baseline, g.caret_x, g.caret_y, g.caret_height),
            (28, 8, 53, 1, 8)
        );
        let long = layout(CellInput {
            text_advance: 600,
            ..input()
        });
        assert_eq!((long.text_x, long.text_width, long.caret_x), (0, 52, 53));
        let empty = layout(CellInput {
            text_advance: 0,
            align_right: 0,
            ..input()
        });
        assert_eq!((empty.caret_x, empty.caret_height), (1, 8));
        let plus = layout(CellInput {
            caret_top: -6,
            caret_bottom: -2,
            ..input()
        });
        assert_eq!((plus.caret_y, plus.caret_height), (2, 5));
    }
    #[test]
    fn all_cell_sizes_keep_caret_inside_and_outside_text() {
        for width in 3..193 {
            for height in 8..17 {
                for advance in [0, 6, 24, 186, 600] {
                    let g = layout(CellInput {
                        width,
                        height,
                        text_advance: advance,
                        ..input()
                    });
                    assert_eq!(g.draw_caret, 1);
                    assert!(g.caret_x >= g.text_x + advance.min(g.text_width) as i16 + 1);
                    assert!(i32::from(g.caret_x) + 2 <= i32::from(width));
                    assert!(g.caret_y >= 0 && g.caret_y as u16 + g.caret_height <= height);
                }
            }
        }
        assert_eq!(
            layout(CellInput {
                height: 7,
                ..input()
            })
            .draw_caret,
            0
        );
        assert_eq!(
            layout(CellInput {
                width: 2,
                ..input()
            })
            .draw_caret,
            0
        );
        assert_eq!(
            layout(CellInput {
                height: 32767,
                ink_top: i16::MIN,
                ink_bottom: i16::MIN,
                ..input()
            }),
            CellGeometry::default()
        );
        assert_eq!(core::mem::size_of::<CellInput>(), 16);
        assert_eq!(core::mem::size_of::<CellGeometry>(), 14);
    }
}
