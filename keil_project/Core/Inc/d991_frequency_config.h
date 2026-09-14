#ifndef D991_FREQUENCY_CONFIG_H
#define D991_FREQUENCY_CONFIG_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Persistent system-clock configuration, stored on the TF card.
 *
 * The STM32 board boots at 160 MHz for faster startup and switches to the
 * saved frequencies once the TF card is mounted. The file stores separate
 * idle and compute values as `idle=100` and `compute=160`. A legacy single
 * decimal value is still accepted as the idle value and keeps the compute
 * default at 160 MHz. Valid range: 16 (HSI direct) and 48..168 (PLL).
 */

#define D991_FREQUENCY_CONFIG_PATH "0:/Data/FREQ.CFG"
#define D991_FREQUENCY_MIN_MHZ 16u
#define D991_FREQUENCY_MAX_MHZ 168u

bool d991_frequency_config_load(uint32_t *idle_mhz, uint32_t *compute_mhz);
bool d991_frequency_config_save(uint32_t idle_mhz, uint32_t compute_mhz);

#endif
