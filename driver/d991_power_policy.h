#ifndef D991_POWER_POLICY_H
#define D991_POWER_POLICY_H
#include <stdint.h>
/* Ages are unsigned millisecond differences; UINT32_MAX means no compute lease.
 * Pure Rust policy, called only from the main context. */
uint32_t d991_ui_power_target(uint32_t interactive_mhz, uint32_t compute_mhz,
                              uint32_t quiet_mhz,
                              uint32_t activity_age_ms, uint32_t compute_age_ms,
                              uint8_t job_active);
/* Built-in control app signals actual work, never its idle polls. */
void d991_control_set_work_hook(void (*hook)(void));
#endif
