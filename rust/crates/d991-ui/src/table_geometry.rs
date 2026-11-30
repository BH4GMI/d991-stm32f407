//! Header, row labels and values share the same rule-defined cell geometry.
#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct Input {
    pub width: u16,
    pub height: u16,
    pub top: u16,
    pub pitch: u16,
    pub index_width: u16,
    pub columns: u16,
    pub row: u16,
    pub column: u16,
}
#[repr(C)]
#[derive(Clone, Copy, Default, Debug, PartialEq)]
pub struct Cell {
    pub x: u16,
    pub y: u16,
    pub width: u16,
    pub height: u16,
}
pub fn cell(i: Input) -> Cell {
    if i.columns == 0 || i.column > i.columns || i.index_width >= i.width || i.pitch < 2 {
        return Cell::default();
    }
    let end = u32::from(i.top) + (u32::from(i.row) + 1) * u32::from(i.pitch);
    if end > u32::from(i.height) {
        return Cell::default();
    }
    let width = u32::from(i.width - i.index_width);
    let edge = |c: u16| u32::from(i.index_width) + u32::from(c) * width / u32::from(i.columns);
    let (left, right) = if i.column == 0 {
        (0, u32::from(i.index_width))
    } else {
        (edge(i.column - 1), edge(i.column))
    };
    if right <= left + 1 {
        return Cell::default();
    }
    Cell {
        x: (left + 1) as u16,
        y: (end - u32::from(i.pitch) + 1) as u16,
        width: (right - left - 1) as u16,
        height: i.pitch - 1,
    }
}
/// # Safety
/// Non-null arguments point to valid, separate C ABI structures.
#[no_mangle]
pub unsafe extern "C" fn d991_ui_table_cell(input: *const Input, out: *mut Cell) {
    if let (Some(i), Some(o)) = (input.as_ref(), out.as_mut()) {
        *o = cell(*i);
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn header_and_values_share_columns_and_leave_rules_free() {
        for columns in 1..5 {
            for top in [14, 15] {
                let base = Input {width:192,height:63,top,pitch:12,index_width:24,columns,..Input::default()};
                for column in 0..=columns {
                    let head = cell(Input {column,..base});
                    assert!(head.width > 0);
                    for row in 1..4 {
                        let value = cell(Input {row,column,..base});
                        assert_eq!((head.x,head.width),(value.x,value.width));
                        assert_eq!(value.y,head.y + row * 12);
                        assert_eq!(value.height,11);
                        assert!(value.y + value.height <= 63);
                    }
                    if column < columns {
                        let next = cell(Input {column:column+1,..base});
                        assert_eq!(head.x+head.width+1,next.x);
                    }
                }
                assert_eq!(cell(Input {row:4,..base}),Cell::default());
            }
        }
        assert_eq!(core::mem::size_of::<Input>(),16);
        assert_eq!(core::mem::size_of::<Cell>(),8);
    }
}
