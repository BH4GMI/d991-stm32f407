#ifndef D991_SWD_BRIDGE_H
#define D991_SWD_BRIDGE_H

#include <stdbool.h>
#include <stdint.h>

#define D991_SWD_BRIDGE_MAGIC 0x44395357u
#define D991_SWD_BRIDGE_COMMAND_WRITE 1u
#define D991_SWD_BRIDGE_COMMAND_FORMAT 2u
#define D991_SWD_BRIDGE_STATUS_IDLE 0u
#define D991_SWD_BRIDGE_STATUS_BUSY 1u
#define D991_SWD_BRIDGE_STATUS_DONE 2u
#define D991_SWD_BRIDGE_STATUS_ERROR 3u
#define D991_SWD_BRIDGE_PATH_SIZE 96u
#define D991_SWD_BRIDGE_DATA_SIZE 1024u

typedef struct {
    volatile uint32_t magic;
    volatile uint32_t command;
    volatile uint32_t status;
    volatile uint32_t error;
    volatile uint32_t offset;
    volatile uint32_t length;
    volatile uint32_t total;
    volatile char path[D991_SWD_BRIDGE_PATH_SIZE];
    volatile uint8_t data[D991_SWD_BRIDGE_DATA_SIZE];
} d991_swd_bridge_t;

extern d991_swd_bridge_t d991_swd_bridge;
bool d991_swd_bridge_process(bool filesystem_mounted, bool extension_active);

#endif
