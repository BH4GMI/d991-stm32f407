// Compile the exact production geometry module without pulling in the C font
// bindings used by the complete rendering crate. No duplicated geometry/stubs.
#[path = "../src/arena.rs"]
#[allow(dead_code)]
mod arena;
use arena::{Array, MAX_ROWS};

#[test]
fn tall_array_geometry_does_not_wrap_before_capacity_check() {
    let mut a: Array = unsafe { core::mem::zeroed() };
    a.rows = MAX_ROWS as u8;
    a.row_heights.fill(10000);
    a.row_rules = (1 << (MAX_ROWS + 1)) - 1;
    assert_eq!(a.height(), 130042);
    assert!(a.height() > u32::from(u16::MAX));
}

#[test]
fn horizontal_rules_have_their_own_space_without_adding_rows() {
    let mut a: Array = unsafe { core::mem::zeroed() };
    a.rows = 3;
    a.row_heights[..3].copy_from_slice(&[10, 12, 8]);
    assert_eq!(a.height(), 30);
    a.row_rules = (1 << 0) | (1 << 2) | (1 << 3);
    assert_eq!(a.row_start(0), 3);
    assert_eq!(a.row_start(1), 13);
    assert_eq!(a.row_start(2), 28);
    assert_eq!(a.height(), 39);
}
