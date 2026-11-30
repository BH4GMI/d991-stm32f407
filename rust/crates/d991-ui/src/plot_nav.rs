//! Two explicit viewing modes share calculator keys without chord timing.
#[no_mangle]
pub extern "C" fn d991_ui_plot_sample_index(completed:u32,samples:u32)->u32 {
    let intervals=samples.saturating_sub(1);
    if completed>=samples || !intervals.is_power_of_two() || samples<3 {return completed;}
    match completed {
        0=>0,
        1=>intervals,
        _=>(completed-1).reverse_bits() >> (32-intervals.trailing_zeros()),
    }
}
#[no_mangle]
pub extern "C" fn d991_ui_plot_action(key:u8,character:u8,pan:u8)->u8 {
    match key {
        0=>if pan!=0 {7} else {1}, 1=>if pan!=0 {8} else {2},
        2=>if pan!=0 {5} else {3}, 3=>if pan!=0 {6} else {4},
        4=>9, 5=>12, 6=>10, 7=>13,
        8=>match character {b'+'=>1,b'-'=>2,b'0'=>11,_=>0}, _=>0,
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn root_preview_covers_range_without_losing_or_duplicating_samples() {
        for samples in [257,513,1025] {
            let mut seen=[false;1025];
            for i in 0..samples {
                let index=d991_ui_plot_sample_index(i,samples) as usize;
                assert!(index<samples as usize && !seen[index]);seen[index]=true;
            }
            let n=samples-1;
            assert_eq!([0,1,2,3,4].map(|i|d991_ui_plot_sample_index(i,samples)),[0,n,n/2,n/4,3*n/4]);
            assert!(seen[..samples as usize].iter().all(|&v|v));
        }
        assert_eq!(d991_ui_plot_sample_index(4,100),4);
    }
    #[test]
    fn keys_have_one_action_and_no_chord_or_repeat_state() {
        assert_eq!((d991_ui_plot_action(2,0,0),d991_ui_plot_action(2,0,1)),(3,5));
        assert_eq!((d991_ui_plot_action(0,0,0),d991_ui_plot_action(0,0,1)),(1,7));
        for pan in [0,1] {
            assert_eq!(d991_ui_plot_action(8,b'+',pan),1);
            assert_eq!(d991_ui_plot_action(8,b'-',pan),2);
            assert_eq!(d991_ui_plot_action(4,0,pan),9);
            assert_eq!(d991_ui_plot_action(5,0,pan),12);
            assert_eq!(d991_ui_plot_action(8,b'9',pan),0);
        }
    }
}
