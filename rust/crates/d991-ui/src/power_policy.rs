//! Short leases amortize PLL switches over typing bursts and plot slices.
//! The 1 kHz keyboard interrupt and WFI remain independent of this policy.
#[no_mangle]
pub extern "C" fn d991_ui_power_target(
    interactive_mhz: u32, compute_mhz: u32, quiet_mhz: u32,
    activity_age_ms: u32, compute_age_ms: u32, job_active: u8,
) -> u32 {
    if job_active != 0 || compute_age_ms < 40 {
        compute_mhz
    } else if activity_age_ms < 250 {
        interactive_mhz
    } else {
        quiet_mhz
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn leases_preserve_work_and_user_settings() {
        assert_eq!(d991_ui_power_target(100,160,4,0,u32::MAX,0),100);
        assert_eq!(d991_ui_power_target(100,160,4,249,40,0),100);
        assert_eq!(d991_ui_power_target(100,160,4,250,250,0),4);
        assert_eq!(d991_ui_power_target(100,160,4,20,39,0),160);
        assert_eq!(d991_ui_power_target(100,160,4,5000,5000,1),160);
        assert_eq!(d991_ui_power_target(16,16,4,0,u32::MAX,0),16);
        assert_eq!(d991_ui_power_target(24,17,4,0,0,0),17);
        assert_eq!(d991_ui_power_target(24,17,4,40,40,0),24);
        // Caller uses wrapping subtraction across the HAL tick rollover.
        assert_eq!(d991_ui_power_target(100,160,4,5u32.wrapping_sub(u32::MAX-10),u32::MAX,0),100);
    }
}
