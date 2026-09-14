#ifndef D991_TF_FORMAT_H
#define D991_TF_FORMAT_H

#include <stdint.h>

/* Run one explicit FAT32 format transaction against the already selected TF
 * partition. The return value is a FatFs FRESULT value (0 == FR_OK). */
uint32_t d991_tf_format_run(void);

extern uint32_t d991_debug_tf_format_stage;
extern uint32_t d991_debug_tf_format_result;
extern uint32_t d991_debug_tf_format_mount_result;
extern uint32_t d991_debug_tf_format_directory_result;

#endif
