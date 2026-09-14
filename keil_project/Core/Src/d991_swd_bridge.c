#include "d991_swd_bridge.h"

#include "d991_program_loader.h"
#include "d991_tf_format.h"
#include "ff.h"

#include <string.h>

/* The bridge is intentionally a public symbol: the SWD uploader resolves it
 * from the exact ELF that is programmed. */
d991_swd_bridge_t d991_swd_bridge;
uint32_t d991_debug_bridge_data0;
uint32_t d991_debug_bridge_data1;
uint32_t d991_debug_bridge_write_status;
uint32_t d991_debug_bridge_written;

bool d991_swd_bridge_process(bool filesystem_mounted, bool extension_active)
{
    FIL file;
    FRESULT result;
    UINT written = 0u;
    char path[D991_SWD_BRIDGE_PATH_SIZE];
    uint32_t length;
    uint32_t index;

    if (d991_swd_bridge.magic != D991_SWD_BRIDGE_MAGIC ||
        d991_swd_bridge.status != D991_SWD_BRIDGE_STATUS_BUSY) {
        return false;
    }
    if (d991_swd_bridge.command == D991_SWD_BRIDGE_COMMAND_FORMAT) {
        /* Never format while an extension owns a code stream. If the normal
         * loader has mounted the card, release its FatFs objects first; the
         * command is explicit and destructive, so this is the only path that
         * may tear down a live volume before f_mkfs(). */
        if (extension_active) {
            d991_swd_bridge.error = 0x100u;
            d991_swd_bridge.status = D991_SWD_BRIDGE_STATUS_ERROR;
            return true;
        }
        if (filesystem_mounted) d991_program_loader_unmount();
        d991_swd_bridge.error = d991_tf_format_run();
        d991_swd_bridge.status = d991_swd_bridge.error == 0u ?
                                  D991_SWD_BRIDGE_STATUS_DONE :
                                  D991_SWD_BRIDGE_STATUS_ERROR;
        return true;
    }
    if (d991_swd_bridge.command != D991_SWD_BRIDGE_COMMAND_WRITE) {
        d991_swd_bridge.error = 0x103u;
        d991_swd_bridge.status = D991_SWD_BRIDGE_STATUS_ERROR;
        return true;
    }
    if (extension_active || !filesystem_mounted ||
        d991_swd_bridge.length > D991_SWD_BRIDGE_DATA_SIZE ||
        d991_swd_bridge.offset > d991_swd_bridge.total ||
        d991_swd_bridge.length > d991_swd_bridge.total - d991_swd_bridge.offset) {
        d991_swd_bridge.error = extension_active ? 0x100u : 0x101u;
        d991_swd_bridge.status = D991_SWD_BRIDGE_STATUS_ERROR;
        return true;
    }
    length = d991_swd_bridge.length;
    if (d991_swd_bridge.offset == 0u && length >= 8u) {
        memcpy(&d991_debug_bridge_data0, (const void *)d991_swd_bridge.data, 4u);
        memcpy(&d991_debug_bridge_data1, (const void *)(d991_swd_bridge.data + 4u), 4u);
    }
    for (index = 0u; index < D991_SWD_BRIDGE_PATH_SIZE; ++index) {
        path[index] = d991_swd_bridge.path[index];
        if (path[index] == '\0') break;
    }
    /* Never permit bridge writes to the volume root or arbitrary paths. This
     * prevents a failed CREATE_ALWAYS on a damaged FAT root directory from
     * destroying the extension entries. */
    if (index == D991_SWD_BRIDGE_PATH_SIZE || path[0] == '\0' ||
        strncmp(path, "0:/D991/", 8u) != 0) {
        d991_swd_bridge.error = 0x102u;
        d991_swd_bridge.status = D991_SWD_BRIDGE_STATUS_ERROR;
        return true;
    }
    result = f_open(&file, path, d991_swd_bridge.offset == 0u ?
                    (FA_WRITE | FA_CREATE_ALWAYS) : (FA_WRITE | FA_OPEN_EXISTING));
    if (result == FR_OK) result = f_lseek(&file, d991_swd_bridge.offset);
    if (result == FR_OK) result = f_write(&file, (const void *)d991_swd_bridge.data,
                                           (UINT)length, &written);
    d991_debug_bridge_write_status = (uint32_t)result;
    d991_debug_bridge_written = (uint32_t)written;
    if (result == FR_OK && written != (UINT)length) result = FR_DISK_ERR;
    if (result == FR_OK) result = f_sync(&file);
    if (result == FR_OK) result = f_close(&file);
    else (void)f_close(&file);
    d991_swd_bridge.error = (uint32_t)result;
    d991_swd_bridge.status = result == FR_OK ? D991_SWD_BRIDGE_STATUS_DONE :
                                               D991_SWD_BRIDGE_STATUS_ERROR;
    return true;
}
