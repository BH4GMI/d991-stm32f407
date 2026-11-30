//! Fixed-size, allocation-free dirty-page planning. Hardware writes stay in C.
const WIDTH: usize = 192;
const PAGES: usize = 8;
const FRAME_BYTES: usize = WIDTH * PAGES;

#[repr(C)]
#[derive(Clone, Copy, Default, Debug, PartialEq)]
pub struct Span {
    pub first: u16,
    pub end: u16,
}
#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct Plan {
    pub pages: [Span; PAGES],
}

/* Search inwards from both ends. Each byte is compared at most once; a
   dense changed page needs only its two endpoints instead of 192 compares.
   Keep this shared so LLVM does not expand eight copies into Flash. */
#[inline(never)]
fn page_span(current: &[u8], sent: &[u8]) -> Span {
    let Some(first)=current.iter().zip(sent).position(|(a,b)| a!=b) else {
        return Span::default();
    };
    let end=(first+1..current.len()).rev().find(|&x| current[x]!=sent[x])
        .map_or(first+1,|last| last+1);
    Span {first:first as u16,end:end as u16}
}

pub fn plan(current: &[u8; FRAME_BYTES], sent: &[u8; FRAME_BYTES]) -> Plan {
    let mut result = Plan::default();
    for (page,(a,b)) in current.chunks_exact(WIDTH).zip(sent.chunks_exact(WIDTH)).enumerate() {
        result.pages[page]=page_span(a,b);
    }
    result
}

/// # Safety
/// Input frames contain 1536 readable bytes; output is writable and separate.
#[no_mangle]
pub unsafe extern "C" fn d991_ui_lcd_diff(current: *const u8, sent: *const u8, out: *mut Plan) {
    if current.is_null() || sent.is_null() || out.is_null() {
        return;
    }
    *out = plan(
        &*(current.cast::<[u8; FRAME_BYTES]>()),
        &*(sent.cast::<[u8; FRAME_BYTES]>()),
    );
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn byte_blit_equals_pixel_or_and_keeps_stride_padding() {
        let mut source=[0u8;FRAME_BYTES];
        for (i,v) in source.iter_mut().enumerate() {*v=(i.wrapping_mul(113)) as u8;}
        for stride in [192,200,256] {
            let mut actual=[0xa5u8;2048];let mut expected=actual;
            for y in 0..64 {for x in 0..192 {
                if source[(y/8)*192+x] & (1<<(y%8))!=0 {
                    expected[(y/8)*stride+x] |= 1<<(y%8);
                }
            }}
            unsafe {d991_ui_lcd_or(actual.as_mut_ptr(),stride as u16,source.as_ptr());}
            assert_eq!(actual,expected);
        }
    }
    #[test]
    fn sparse_corners_do_not_expand_into_full_screen() {
        let mut frame = [0; FRAME_BYTES];
        let sent = [0; FRAME_BYTES];
        frame[0] = 1;
        frame[FRAME_BYTES - 1] = 0x80;
        let p = plan(&frame, &sent);
        assert_eq!(p.pages[0], Span { first: 0, end: 1 });
        assert_eq!(
            p.pages[7],
            Span {
                first: 191,
                end: 192
            }
        );
        assert!(p.pages[1..7].iter().all(|s| *s == Span::default()));
        assert_eq!(core::mem::size_of::<Plan>(), 32);
    }
    #[test]
    fn every_dirty_byte_is_covered_and_endpoints_are_minimal() {
        let mut current = [0; FRAME_BYTES];
        let mut sent = [0; FRAME_BYTES];
        let mut seed = 31u32;
        for _ in 0..128 {
            for i in 0..FRAME_BYTES {
                seed = seed.wrapping_mul(1664525).wrapping_add(1013904223);
                if seed & 31 == 0 {
                    current[i] ^= (seed >> 16) as u8;
                }
            }
            let p = plan(&current, &sent);
            for page in 0..PAGES {
                let s = p.pages[page];
                for x in 0..WIDTH {
                    if current[page * WIDTH + x] != sent[page * WIDTH + x] {
                        assert!(x >= s.first as usize && x < (s.end as usize));
                    }
                }
                if s.first < s.end {
                    assert_ne!(
                        current[page * WIDTH + s.first as usize],
                        sent[page * WIDTH + s.first as usize]
                    );
                    assert_ne!(
                        current[page * WIDTH + s.end as usize - 1],
                        sent[page * WIDTH + s.end as usize - 1]
                    );
                }
            }
            sent = current;
            assert!(plan(&current, &sent)
                .pages
                .iter()
                .all(|s| *s == Span::default()));
        }
    }
}

/// # Safety
/// Source contains 1536 readable bytes, destination contains 7*stride+192
/// writable bytes. Source and destination do not overlap.
#[no_mangle]
pub unsafe extern "C" fn d991_ui_lcd_or(destination:*mut u8,stride:u16,source:*const u8) {
    if destination.is_null() || source.is_null() || (stride as usize)<WIDTH {return;}
    for page in 0..PAGES {for x in 0..WIDTH {
        let dst=destination.add(page*stride as usize+x);
        *dst |= *source.add(page*WIDTH+x);
    }}
}
