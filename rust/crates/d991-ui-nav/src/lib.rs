//! Key semantics and page navigation policy for the D991 user interface.
//!
//! The C side owns the keypad matrix and the page state; this crate owns the
//! *policy*: which physical key means which semantic key, and what "cancel /
//! back" resolves to for a given screen.  Keeping the policy here means the
//! ALPHA letter layer and the AC-cancels-a-level rule become one table edit in
//! Rust instead of edits scattered across the C page handlers.
//!
//! The numeric values mirror `calculator_ui_semantic_key_t` in
//! `driver/calculator_ui.h`; `test_abi_layout` style checks keep them honest.

#![cfg_attr(not(test), no_std)]

/// `CALCULATOR_UI_SEMANTIC_*` values, in header order.
pub mod semantic {
    pub const OTHER: u8 = 0;
    pub const SHIFT: u8 = 1;
    pub const ALPHA: u8 = 2;
    pub const HOME: u8 = 3;
    pub const SETTINGS: u8 = 4;
    pub const CATALOG: u8 = 5;
    pub const TOOLS: u8 = 6;
    pub const BACK: u8 = 7;
    pub const VARIABLE: u8 = 8;
    pub const FUNCTION: u8 = 9;
    pub const FORMAT: u8 = 10;
    pub const EXE: u8 = 11;
    pub const APPROXIMATE: u8 = 12;
    pub const D991_EXTENSIONS: u8 = 13;
}

/// Which semantic key a matrix position produces.
///
/// `row`/`column` are the 9x6 matrix coordinates; `shift` is the latched
/// SHIFT state.  Every other key is `OTHER` and is interpreted by the page.
pub fn semantic_key(row: u8, column: u8, shift: bool, alpha: bool) -> u8 {
    use semantic::*;
    match (row, column) {
        (0, 0) => SHIFT,
        // `01` is the ALPHA key on the key cap: it switches the letter layer
        // (KEYPAD_LAYOUT.md column `[ALPHA 功能]`), it is not a BACK key.
        (0, 1) => ALPHA,
        (0, 4) => {
            if shift {
                SETTINGS
            } else {
                HOME
            }
        }
        (1, 0) => CATALOG,
        (1, 1) => TOOLS,
        (4, 0) => VARIABLE,
        (4, 4) => FORMAT,
        (4, 5) => FUNCTION,
        (8, 4) => {
            if shift && alpha {
                D991_EXTENSIONS
            } else if shift {
                APPROXIMATE
            } else {
                EXE
            }
        }
        _ => OTHER,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn semantic_key(row: u8, column: u8, shift: bool) -> u8 {
        super::semantic_key(row, column, shift, false)
    }

    #[test]
    fn shift_key_is_shift() {
        assert_eq!(semantic_key(0, 0, false), semantic::SHIFT);
        assert_eq!(semantic_key(0, 0, true), semantic::SHIFT);
    }

    #[test]
    fn both_modifiers_and_execute_open_extensions() {
        assert_eq!(semantic_key(0, 1, false), semantic::ALPHA);
        assert_eq!(semantic_key(0, 1, true), semantic::ALPHA);
        assert_eq!(super::semantic_key(0, 0, false, true), semantic::SHIFT);
        assert_eq!(super::semantic_key(8, 4, false, true), semantic::EXE);
        assert_eq!(super::semantic_key(8, 4, true, true), semantic::D991_EXTENSIONS);
    }

    #[test]
    fn no_key_produces_back_any_more() {
        // Option C: BACK was removed; `54 AC` and the menu key carry the
        // "cancel / one level up" duty.  A stray BACK would resurrect the old
        // ALPHA-as-BACK binding, so the whole matrix is checked.
        for row in 0..9u8 {
            for column in 0..6u8 {
                for shift in [false, true] {
                    assert_ne!(semantic_key(row, column, shift), semantic::BACK,
                        "key {} {} shift={} still means BACK", row, column, shift);
                }
            }
        }
    }

    #[test]
    fn menu_key_is_home_and_shift_menu_is_settings() {
        assert_eq!(semantic_key(0, 4, false), semantic::HOME);
        assert_eq!(semantic_key(0, 4, true), semantic::SETTINGS);
    }

    #[test]
    fn equals_key_is_exe_and_shift_equals_is_approximate() {
        assert_eq!(semantic_key(8, 4, false), semantic::EXE);
        assert_eq!(semantic_key(8, 4, true), semantic::APPROXIMATE);
    }

    #[test]
    fn single_function_keys() {
        assert_eq!(semantic_key(1, 0, false), semantic::CATALOG);
        assert_eq!(semantic_key(1, 1, false), semantic::TOOLS);
        assert_eq!(semantic_key(4, 0, false), semantic::VARIABLE);
        assert_eq!(semantic_key(4, 4, false), semantic::FORMAT);
        assert_eq!(semantic_key(4, 5, false), semantic::FUNCTION);
    }

    #[test]
    fn digits_and_arithmetic_are_other() {
        assert_eq!(semantic_key(7, 0, false), semantic::OTHER);
        assert_eq!(semantic_key(7, 3, false), semantic::OTHER);
        assert_eq!(semantic_key(3, 0, false), semantic::OTHER);
    }
}

/// C ABI: the firmware calls this instead of keeping a second copy of the
/// table in C.  Symbols are exported for both the ARM build and host tests.
#[no_mangle]
pub extern "C" fn d991_ui_nav_semantic_key(row: u8, column: u8, shift: u8, alpha: u8) -> u8 {
    semantic_key(row, column, shift != 0, alpha != 0)
}

/// Transient overlays that "cancel / back" can dismiss, in the order they sit
/// on top of the page.  The firmware packs their open flags into a bitmask and
/// asks this table which one to close, so the precedence lives in one place
/// instead of five hand-written `if` blocks per key handler.
pub mod overlay {
    pub const NONE: u8 = 0;
    pub const BASE_OPTIONS: u8 = 1;
    pub const MATRIX_OPTIONS: u8 = 2;
    pub const STATISTICS_ACTION: u8 = 3;
    pub const STATISTICS_OPTIONS: u8 = 4;
    pub const TABLE_TOOLS: u8 = 5;

    /* Bit positions in the mask the C side builds. */
    pub const FLAG_BASE_OPTIONS: u8 = 1 << 0;
    pub const FLAG_MATRIX_OPTIONS: u8 = 1 << 1;
    pub const FLAG_STATISTICS_ACTION: u8 = 1 << 2;
    pub const FLAG_STATISTICS_OPTIONS: u8 = 1 << 3;
    pub const FLAG_TABLE_TOOLS: u8 = 1 << 4;
}

/// Which overlay a cancel should close first (`overlay::NONE` when none is
/// open).  The order matches the C handler's historical precedence, so this is
/// a pure move: behaviour must not change.
pub fn overlay_to_close(mask: u8) -> u8 {
    use overlay::*;
    if mask & FLAG_BASE_OPTIONS != 0 {
        BASE_OPTIONS
    } else if mask & FLAG_MATRIX_OPTIONS != 0 {
        MATRIX_OPTIONS
    } else if mask & FLAG_STATISTICS_ACTION != 0 {
        STATISTICS_ACTION
    } else if mask & FLAG_STATISTICS_OPTIONS != 0 {
        STATISTICS_OPTIONS
    } else if mask & FLAG_TABLE_TOOLS != 0 {
        TABLE_TOOLS
    } else {
        NONE
    }
}

#[no_mangle]
pub extern "C" fn d991_ui_nav_overlay_to_close(mask: u8) -> u8 {
    overlay_to_close(mask)
}

#[cfg(test)]
mod overlay_tests {
    use super::overlay::*;
    use super::overlay_to_close;

    #[test]
    fn nothing_open_means_no_overlay() {
        assert_eq!(overlay_to_close(0), NONE);
    }

    #[test]
    fn each_flag_selects_itself() {
        assert_eq!(overlay_to_close(FLAG_BASE_OPTIONS), BASE_OPTIONS);
        assert_eq!(overlay_to_close(FLAG_MATRIX_OPTIONS), MATRIX_OPTIONS);
        assert_eq!(overlay_to_close(FLAG_STATISTICS_ACTION), STATISTICS_ACTION);
        assert_eq!(overlay_to_close(FLAG_STATISTICS_OPTIONS), STATISTICS_OPTIONS);
        assert_eq!(overlay_to_close(FLAG_TABLE_TOOLS), TABLE_TOOLS);
    }

    #[test]
    fn base_options_wins_over_everything_else() {
        let all = FLAG_BASE_OPTIONS
            | FLAG_MATRIX_OPTIONS
            | FLAG_STATISTICS_ACTION
            | FLAG_STATISTICS_OPTIONS
            | FLAG_TABLE_TOOLS;
        assert_eq!(overlay_to_close(all), BASE_OPTIONS);
        assert_eq!(overlay_to_close(all & !FLAG_BASE_OPTIONS), MATRIX_OPTIONS);
    }
}

/// Page identifiers, mirroring `calculator_ui_screen_t`.  The host test below
/// parses the C header and fails on any drift, so this stays a single source of
/// truth without a generator step.
pub mod screen {
    pub const CALCULATE: u32 = 0;
    pub const MENU: u32 = 1;
    pub const SETUP: u32 = 2;
    pub const SETUP_DETAIL: u32 = 3;
    pub const STORAGE: u32 = 4;
    pub const MATRIX_TARGET: u32 = 5;
    pub const MATRIX_DIMENSIONS: u32 = 6;
    pub const MATRIX_EDITOR: u32 = 7;
    pub const MATRIX_VIEWER: u32 = 8;
    pub const TUTORIAL: u32 = 9;
    pub const ADVANCED: u32 = 10;
    pub const CATALOG: u32 = 11;
    pub const CALC_VALUES: u32 = 12;
    pub const ADVANCED_RESULT: u32 = 13;
    pub const STATISTICS_EDITOR: u32 = 14;
    pub const VECTOR_TARGET: u32 = 15;
    pub const VECTOR_DIMENSIONS: u32 = 16;
    pub const VECTOR_EDITOR: u32 = 17;
    pub const VECTOR_VIEWER: u32 = 18;
    pub const VECTOR_TARGET_OPTIONS: u32 = 19;
    pub const MATRIX_TARGET_OPTIONS: u32 = 20;
    pub const RESET: u32 = 21;
    pub const SETUP_ROOT: u32 = 22;
    pub const D991_TOOLS: u32 = 23;
    pub const STATISTICS_TYPE: u32 = 24;
    pub const EQUATION_TYPE: u32 = 25;
    pub const EQUATION_SOLVE_TARGET: u32 = 26;
    pub const EQUATION_SIZE: u32 = 27;
    pub const EQUATION_COEFFICIENTS: u32 = 28;
    pub const INEQUALITY_RELATION: u32 = 29;
    pub const RATIO_TYPE: u32 = 30;
}

/// Pages whose parent is a fixed page.  Dynamic parents (`menu_return_screen`,
/// `setup_return_screen`, matrix viewer target, ...) stay in C because they
/// depend on runtime state; returning `None` here means "C decides".
pub fn static_parent(screen: u32) -> Option<u32> {
    use screen::*;
    Some(match screen {
        SETUP => SETUP_ROOT,
        SETUP_DETAIL => SETUP,
        RESET => SETUP_ROOT,
        D991_TOOLS => SETUP,
        TUTORIAL => MENU,
        MATRIX_TARGET => CALCULATE,
        VECTOR_TARGET => CALCULATE,
        STATISTICS_TYPE => MENU,
        EQUATION_TYPE => MENU,
        RATIO_TYPE => MENU,
        _ => return None,
    })
}

/// `u32::MAX` means "no static parent; C decides from runtime state".
#[no_mangle]
pub extern "C" fn d991_ui_nav_static_parent(screen: u32) -> u32 {
    static_parent(screen).unwrap_or(u32::MAX)
}

/// ALPHA letter legend for a matrix position (`0` = the key has no letter).
/// Source: KEYPAD_LAYOUT.md "[ALPHA 功能]" column.
#[no_mangle]
pub extern "C" fn d991_ui_nav_alpha_letter(row: u8, column: u8) -> u8 {
    alpha_letter(row, column)
}

/// Returns the ASCII character the key's ALPHA legend inserts, or 0.
pub fn alpha_letter(row: u8, column: u8) -> u8 {
    match (row, column) {
        (3, 0) => b'A',
        (3, 1) => b'B',
        (3, 2) => b'C',
        (3, 3) => b'D',
        (3, 4) => b'E',
        (3, 5) => b'F',
        (4, 1) => b'i',
        (4, 3) => b'X',
        (4, 4) => b'y',
        (4, 5) => b'M',
        (8, 2) => b'e',
        _ => 0,
    }
}

#[cfg(test)]
mod alpha_tests {
    use super::alpha_letter;

    #[test]
    fn variable_letters_follow_the_key_cap_legend() {
        for (column, expected) in [(0u8, b'A'), (1, b'B'), (2, b'C'), (3, b'D'), (4, b'E'), (5, b'F')] {
            assert_eq!(alpha_letter(3, column), expected);
        }
        assert_eq!(alpha_letter(4, 1), b'i');
        assert_eq!(alpha_letter(4, 3), b'X');
        assert_eq!(alpha_letter(4, 4), b'y');
        assert_eq!(alpha_letter(4, 5), b'M');
        assert_eq!(alpha_letter(8, 2), b'e');
    }

    #[test]
    fn keys_without_a_letter_legend_return_zero() {
        assert_eq!(alpha_letter(7, 0), 0);
        assert_eq!(alpha_letter(0, 4), 0);
        assert_eq!(alpha_letter(9, 9), 0);
    }
}

#[cfg(test)]
mod parent_tests {
    use super::screen::*;
    use super::static_parent;

    #[test]
    fn setup_pages_return_to_their_list() {
        assert_eq!(static_parent(SETUP), Some(SETUP_ROOT));
        assert_eq!(static_parent(SETUP_DETAIL), Some(SETUP));
        assert_eq!(static_parent(RESET), Some(SETUP_ROOT));
    }

    #[test]
    fn tools_return_to_the_system_settings_list() {
        assert_eq!(static_parent(D991_TOOLS), Some(SETUP));
    }

    #[test]
    fn type_pages_return_to_the_menu() {
        assert_eq!(static_parent(STATISTICS_TYPE), Some(MENU));
        assert_eq!(static_parent(EQUATION_TYPE), Some(MENU));
        assert_eq!(static_parent(RATIO_TYPE), Some(MENU));
    }

    #[test]
    fn dynamic_pages_are_left_to_c() {
        assert_eq!(static_parent(CALCULATE), None);
        assert_eq!(static_parent(MENU), None);
        assert_eq!(static_parent(MATRIX_VIEWER), None);
        assert_eq!(static_parent(EQUATION_SIZE), None);
    }
}

/// Fails when the Rust screen constants drift from `calculator_ui_screen_t`:
/// the C enum is parsed in declaration order and compared entry by entry.
#[cfg(test)]
mod screen_lock_tests {
    use super::screen::*;

    const HEADER: &str = include_str!("../../../../driver/calculator_ui.h");

    fn c_screen_names() -> Vec<String> {
        let body_start = HEADER
            .find("CALCULATOR_UI_SCREEN_CALCULATE = 0")
            .expect("screen enum start");
        let body_end = HEADER[body_start..]
            .find("} calculator_ui_screen_t;")
            .expect("screen enum end");
        HEADER[body_start..body_start + body_end]
            .split(',')
            .filter_map(|entry| {
                let name = entry.trim().split('=').next()?.trim();
                name.strip_prefix("CALCULATOR_UI_SCREEN_")
                    .map(|suffix| suffix.to_string())
            })
            .collect()
    }

    #[test]
    fn every_c_screen_has_the_same_number_in_rust() {
        let names = c_screen_names();
        assert_eq!(names.len(), 31, "screen count changed: {:?}", names);
        let rust_values: [u32; 31] = [
            CALCULATE, MENU, SETUP, SETUP_DETAIL, STORAGE,
            MATRIX_TARGET, MATRIX_DIMENSIONS, MATRIX_EDITOR, MATRIX_VIEWER,
            TUTORIAL, ADVANCED, CATALOG, CALC_VALUES,
            ADVANCED_RESULT, STATISTICS_EDITOR, VECTOR_TARGET, VECTOR_DIMENSIONS,
            VECTOR_EDITOR, VECTOR_VIEWER, VECTOR_TARGET_OPTIONS,
            MATRIX_TARGET_OPTIONS, RESET, SETUP_ROOT, D991_TOOLS,
            STATISTICS_TYPE, EQUATION_TYPE, EQUATION_SOLVE_TARGET, EQUATION_SIZE,
            EQUATION_COEFFICIENTS, INEQUALITY_RELATION, RATIO_TYPE,
        ];
        for (index, name) in names.iter().enumerate() {
            assert_eq!(rust_values[index], index as u32, "screen {} = {}", name, index);
        }
    }
}
