//! Ink-based alignment, independent of glyph cell dimensions and font choice.
#[repr(C)]
#[derive(Clone,Copy,Default)]
pub struct Input {
    pub width:u16,pub height:u16,
    pub left:i16,pub top:i16,pub right:i16,pub bottom:i16,
    pub horizontal:u8,pub vertical:u8,
}
#[repr(C)]
#[derive(Clone,Copy,Default,Debug)]
pub struct Layout {pub x:i16,pub baseline:i16,pub fits:u8}
pub fn align(i:Input)->Layout {
    let w=i32::from(i.right)-i32::from(i.left)+1;
    let h=i32::from(i.bottom)-i32::from(i.top)+1;
    let (bw,bh)=(i32::from(i.width),i32::from(i.height));
    if w<=0||h<=0||w>bw||h>bh||i.horizontal>2||i.vertical>2 {return Layout::default();}
    let pad=|space:i32,alignment:u8|match alignment {0=>0,1=>space/2,_=>space};
    let x=pad(bw-w,i.horizontal)-i32::from(i.left);
    let baseline=pad(bh-h,i.vertical)-i32::from(i.top);
    if !(i16::MIN as i32..=i16::MAX as i32).contains(&x)||
       !(i16::MIN as i32..=i16::MAX as i32).contains(&baseline) {return Layout::default();}
    Layout{x:x as i16,baseline:baseline as i16,fits:1}
}
/// # Safety
/// Arguments are separate, valid C ABI structures, when non-null.
#[no_mangle]
pub unsafe extern "C" fn d991_ui_align_ink(input:*const Input,out:*mut Layout) {
    if let (Some(i),Some(o))=(input.as_ref(),out.as_mut()){*o=align(*i);}
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn actual_bounds_not_cell_size_determine_center() {
        for width in 3..193 {for height in 5..33 {for (left,top,right,bottom) in
            [(1,-7,3,0),(6,-11,17,0),(-2,-9,19,3),(0,-4,2,0)] {
            let i=Input{width,height,left,top,right,bottom,horizontal:1,vertical:1};let o=align(i);
            let (w,h)=(i32::from(right-left+1),i32::from(bottom-top+1));
            if w>i32::from(width)||h>i32::from(height){assert_eq!(o.fits,0);continue;}
            assert_eq!(o.fits,1);
            let l=i32::from(o.x)+i32::from(left);let r=i32::from(width)-1-i32::from(o.x)-i32::from(right);
            let t=i32::from(o.baseline)+i32::from(top);let b=i32::from(height)-1-i32::from(o.baseline)-i32::from(bottom);
            assert!(l>=0&&r>=0&&t>=0&&b>=0);
            assert!((l-r).abs()<=1&&(t-b).abs()<=1);
        }}}
        assert_eq!(core::mem::size_of::<Input>(),14);
        assert_eq!(core::mem::size_of::<Layout>(),6);
    }
}
