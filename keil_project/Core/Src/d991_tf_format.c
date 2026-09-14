#include "d991_tf_format.h"

#include "d991_sd_spi.h"
#include "fatfs_diskio.h"
#include "ff.h"
#include "stm32_board.h"

#include <string.h>

#define D991_TF_FORMAT_WORK_SIZE 4096u

extern d991_sd_spi_t d991_tf_card;

static uint8_t format_work[D991_TF_FORMAT_WORK_SIZE]
    __attribute__((aligned(4)));

uint32_t d991_debug_tf_format_stage;
uint32_t d991_debug_tf_format_result;
uint32_t d991_debug_tf_format_mount_result;
uint32_t d991_debug_tf_format_directory_result;

uint32_t d991_tf_format_run(void)
{
    static const char *const directories[] = {
        "0:/D991",
        "0:/D991/PROGRAMS",
        "0:/D991/FONTS",
        "0:/Data"
    };
    FATFS filesystem = {0};
    FRESULT result;
    size_t index;

    d991_debug_tf_format_stage = 1u;
    d991_debug_tf_format_result = FR_NOT_READY;
    d991_debug_tf_format_mount_result = FR_NOT_READY;
    d991_debug_tf_format_directory_result = FR_NOT_READY;

    /* Startup releases SPI2 after a failed read. Restore the pins/peripheral
     * before asking FatFs to initialize the card for formatting. */
    if (!stm32_board_sd_reinit()) {
        d991_debug_tf_format_stage = 0xffu;
        return d991_debug_tf_format_result;
    }
    d991_sd_spi_unmount(&d991_tf_card);

    /* The old FAT may be invalid. This override is scoped to f_mkfs() and is
     * cleared before any normal mount or bridge write is attempted. */
    fatfs_diskio_set_format_mode(true);
    d991_debug_tf_format_stage = 2u;
    result = f_mkfs("0:", (BYTE)(FM_FAT32 | FM_SFD), 0u,
                    format_work, sizeof(format_work));
    fatfs_diskio_set_format_mode(false);
    d991_debug_tf_format_result = (uint32_t)result;
    if (result != FR_OK) {
        d991_debug_tf_format_stage = 0xfeu;
        return (uint32_t)result;
    }

    /* Create the bridge's fixed directory roots before the host uploads any
     * files. Formatting only recreates the selected partition; no other MBR
     * partition is touched. */
    d991_debug_tf_format_stage = 3u;
    result = f_mount(&filesystem, "0:", 1u);
    d991_debug_tf_format_mount_result = (uint32_t)result;
    if (result == FR_OK) {
        for (index = 0u; index < sizeof(directories) / sizeof(directories[0]);
             ++index) {
            result = f_mkdir(directories[index]);
            if (result == FR_EXIST) result = FR_OK;
            if (result != FR_OK) break;
        }
        d991_debug_tf_format_directory_result = (uint32_t)result;
        (void)f_mount(NULL, "0:", 0u);
    }
    d991_debug_tf_format_stage = result == FR_OK ? 4u : 0xfdu;
    d991_debug_tf_format_result = (uint32_t)result;
    return (uint32_t)result;
}
