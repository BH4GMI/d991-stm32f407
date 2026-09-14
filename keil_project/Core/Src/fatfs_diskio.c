#include "d991_sd_spi.h"
#include "diskio.h"
#include "fatfs_diskio.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/*
 * Disk I/O layer for a card with multiple MBR partitions.
 *
 * The target card may contain unrelated Linux/Windows partitions. This layer
 * walks the MBR + EBR chain, reads only the first sector of each partition to
 * check whether it is a FAT32 boot sector, and selects a FAT32 partition.
 *
 * It prefers the original data partition (index 9) when that one is FAT32;
 * otherwise it uses the first FAT32 partition found. Non-FAT32 partitions are
 * never written and are completely ignored. The selected partition is then
 * presented to FatFs as a single disk whose sector 0 is the first sector of
 * that partition.
 *
 * Note: FatFs is built with FAT12/16/32 support only (exFAT disabled), so the
 * selected partition must be FAT32 (or FAT12/16 for small cards) to be usable.
 */

#define D991_TF_PARTITION_INDEX 9u
#define D991_MAX_EBR_PARTITIONS 128u

extern d991_sd_spi_t d991_tf_card;

static uint32_t partition_start;
static uint32_t partition_size;
static uint32_t fat_reserved_sectors;
static uint32_t fat_size_sectors;
static bool fat_mirror_fallback;
static bool disk_format_mode;

void fatfs_diskio_set_format_mode(bool enabled)
{
    disk_format_mode = enabled;
}

/* Debug counters/state for TF partition selection diagnosis. */
uint32_t d991_debug_candidate_count;
uint32_t d991_debug_last_start;
uint32_t d991_debug_last_size;
uint32_t d991_debug_last_boot_sig;
uint32_t d991_debug_last_bps;
uint32_t d991_debug_last_spc;
uint32_t d991_debug_last_rsvd;
uint32_t d991_debug_last_fats;
uint32_t d991_debug_last_fat16;
uint32_t d991_debug_last_fat32;
uint32_t d991_debug_last_total32;
uint32_t d991_debug_fat32_count;
uint32_t d991_debug_preferred_valid;
uint32_t d991_debug_first_valid;
uint32_t d991_debug_mbr_sig;
uint32_t d991_debug_mbr_part_type[4];
uint32_t d991_debug_mbr_part_start[4];
uint32_t d991_debug_mbr_part_size[4];
uint32_t d991_debug_extended_start;
uint32_t d991_debug_disk_read_calls;
uint32_t d991_debug_disk_read_fail_calls;
uint32_t d991_debug_disk_read_fail_sector;
uint32_t d991_debug_disk_read_fail_count;
uint32_t d991_debug_disk_read_io_error;
uint32_t d991_debug_disk_read_io_sector;
uint32_t d991_debug_disk_last_sector;
uint32_t d991_debug_disk_last_count;
uint32_t d991_debug_disk_sequence_index;
uint32_t d991_debug_disk_sequence_sector[32];
uint32_t d991_debug_disk_sequence_count[32];
uint32_t d991_debug_fat_last_sector;
uint8_t d991_debug_fat_sector[512];
uint32_t d991_debug_fat2_last_sector;
uint8_t d991_debug_fat2_sector[512];
uint32_t d991_debug_fat_first_valid;
uint32_t d991_debug_fat_second_valid;
uint32_t d991_debug_fat_mirror_fallback;
uint8_t d991_debug_last_boot_sector[512];

typedef struct {
    uint32_t start;
    uint32_t size;
    bool valid;
} partition_candidate_t;

static uint32_t read_le32(const uint8_t *data)
{
    return (uint32_t)data[0] |
           ((uint32_t)data[1] << 8u) |
           ((uint32_t)data[2] << 16u) |
           ((uint32_t)data[3] << 24u);
}

static uint16_t read_le16(const uint8_t *data)
{
    return (uint16_t)data[0] | ((uint16_t)data[1] << 8u);
}

static bool fat32_header_valid(const uint8_t *sector)
{
    uint32_t first;
    uint32_t second;
    if (sector == NULL) return false;
    first = read_le32(sector);
    second = read_le32(sector + 4u);
    return (first & 0x0ffffff8u) == 0x0ffffff8u &&
           (second & 0x0fffffffu) == 0x0fffffffu;
}

static uint32_t map_fat_sector(uint32_t sector, UINT count)
{
    uint32_t fat_start = fat_reserved_sectors;
    uint32_t fat_size = fat_size_sectors;
    if (!fat_mirror_fallback || fat_start == 0u || fat_size == 0u ||
        sector < fat_start || sector - fat_start >= fat_size ||
        count > fat_size - (sector - fat_start)) {
        return sector;
    }
    return sector + fat_size;
}

static bool is_extended_type(uint8_t type)
{
    return type == 0x05u || type == 0x0fu || type == 0x85u;
}

static bool is_fat32_boot(const uint8_t *sector)
{
    uint16_t bytes_per_sector;
    uint8_t sectors_per_cluster;
    uint16_t reserved_sectors;
    uint8_t fat_count;
    uint16_t fat16_size;
    uint32_t fat32_size;
    uint32_t total_sectors32;

    if (sector == NULL || sector[510] != 0x55u || sector[511] != 0xaau) {
        return false;
    }
    bytes_per_sector = read_le16(sector + 11u);
    if (bytes_per_sector != 512u) return false;

    sectors_per_cluster = sector[13u];
    if (sectors_per_cluster == 0u ||
        (sectors_per_cluster & (sectors_per_cluster - 1u)) != 0u) {
        return false;
    }

    reserved_sectors = read_le16(sector + 14u);
    fat_count = sector[16u];
    fat16_size = read_le16(sector + 22u);
    fat32_size = read_le32(sector + 36u);
    total_sectors32 = read_le32(sector + 32u);

    if (reserved_sectors == 0u || fat_count == 0u || fat16_size != 0u ||
        fat32_size == 0u) {
        return false;
    }
    if (total_sectors32 == 0u && read_le16(sector + 19u) == 0u) {
        return false;
    }
    return true;
}

static bool consider_partition(uint32_t start, uint32_t size,
                               uint32_t partition_index,
                               partition_candidate_t *first_fat32,
                               partition_candidate_t *preferred_fat32)
{
    uint8_t boot[512];
    uint32_t card_sectors = d991_sd_spi_sector_count(&d991_tf_card);
    if (size == 0u || start == 0u || card_sectors == 0u ||
        start >= card_sectors || size > card_sectors - start) return false;
    if (d991_sd_spi_read(&d991_tf_card, start, boot, 1u) != D991_SD_OK) {
        return false;
    }
    memcpy(d991_debug_last_boot_sector, boot,
           sizeof(d991_debug_last_boot_sector));
    ++d991_debug_candidate_count;
    d991_debug_last_start = start;
    d991_debug_last_size = size;
    d991_debug_last_boot_sig =
        ((uint32_t)boot[511] << 8u) | boot[510u];
    d991_debug_last_bps = read_le16(boot + 11u);
    d991_debug_last_spc = boot[13u];
    d991_debug_last_rsvd = read_le16(boot + 14u);
    d991_debug_last_fats = boot[16u];
    d991_debug_last_fat16 = read_le16(boot + 22u);
    d991_debug_last_fat32 = read_le32(boot + 36u);
    d991_debug_last_total32 = read_le32(boot + 32u);
    if (!is_fat32_boot(boot)) return false;
    ++d991_debug_fat32_count;
    if (!first_fat32->valid) {
        first_fat32->start = start;
        first_fat32->size = size;
        first_fat32->valid = true;
        d991_debug_first_valid = 1u;
    }
    if (partition_index == D991_TF_PARTITION_INDEX) {
        preferred_fat32->start = start;
        preferred_fat32->size = size;
        preferred_fat32->valid = true;
        d991_debug_preferred_valid = 1u;
    }
    return true;
}

static uint64_t read_le64(const uint8_t *data)
{
    return (uint64_t)read_le32(data) |
           ((uint64_t)read_le32(data + 4u) << 32u);
}

static bool guid_is_zero(const uint8_t *guid)
{
    uint8_t index;
    for (index = 0u; index < 16u; ++index) {
        if (guid[index] != 0u) return false;
    }
    return true;
}

static bool parse_gpt_partitions(partition_candidate_t *first_fat32,
                                 partition_candidate_t *preferred_fat32)
{
    static const uint8_t signature[8] = {'E', 'F', 'I', ' ',
                                         'P', 'A', 'R', 'T'};
    uint8_t header[512];
    uint64_t entry_lba;
    uint32_t entry_count;
    uint32_t entry_size;
    uint32_t index;
    if (d991_sd_spi_read(&d991_tf_card, 1u, header, 1u) != D991_SD_OK) {
        return false;
    }
    if (memcmp(header, signature, sizeof(signature)) != 0u) {
        return false;
    }
    entry_lba = read_le64(header + 72u);
    entry_count = read_le32(header + 80u);
    entry_size = read_le32(header + 84u);
    if (entry_lba == 0u || entry_lba > 0xffffffffu ||
        entry_count == 0u || entry_count > 256u ||
        entry_size < 128u || entry_size > 512u) {
        return false;
    }
    for (index = 0u; index < entry_count; ++index) {
        uint64_t byte_offset = entry_lba * 512u +
                               (uint64_t)index * entry_size;
        uint32_t sector = (uint32_t)(byte_offset / 512u);
        uint32_t offset = (uint32_t)(byte_offset % 512u);
        uint8_t entries[512];
        const uint8_t *entry;
        uint64_t first_lba;
        uint64_t last_lba;
        uint64_t partition_size64;
        if (offset + entry_size > sizeof(entries)) continue;
        if (d991_sd_spi_read(&d991_tf_card, sector, entries, 1u) != D991_SD_OK) {
            continue;
        }
        entry = entries + offset;
        if (guid_is_zero(entry)) continue;
        first_lba = read_le64(entry + 32u);
        last_lba = read_le64(entry + 40u);
        if (first_lba == 0u || last_lba < first_lba) continue;
        partition_size64 = last_lba - first_lba + 1u;
        if (first_lba > 0xffffffffu || partition_size64 > 0xffffffffu) {
            continue;
        }
        (void)consider_partition((uint32_t)first_lba,
                                 (uint32_t)partition_size64,
                                 index,
                                 first_fat32, preferred_fat32);
    }
    return first_fat32->valid || preferred_fat32->valid;
}

static bool sector_range_ok(DWORD sector, UINT count)
{
    uint32_t mapped;
    if (partition_size == 0u || (uint64_t)sector + count > partition_size) {
        return false;
    }
    mapped = map_fat_sector(sector, count);
    return (uint64_t)mapped + count <= partition_size;
}

static bool select_partition(void)
{
    uint8_t mbr[512];
    uint8_t ebr[512];
    const uint8_t *entry;
    const uint8_t *next_entry;
    uint32_t extended_start = 0u;
    uint32_t partition_index = 0u;
    uint8_t type;
    uint8_t next_type;
    uint32_t start;
    uint32_t next_start;
    uint32_t size;
    uint32_t ebr_count;
    int index;
    partition_candidate_t first_fat32 = {0u, 0u, false};
    partition_candidate_t preferred_fat32 = {0u, 0u, false};

    d991_debug_candidate_count = 0u;
    d991_debug_fat32_count = 0u;
    d991_debug_preferred_valid = 0u;
    d991_debug_first_valid = 0u;

    if (d991_sd_spi_read(&d991_tf_card, 0u, mbr, 1u) != D991_SD_OK) {
        return false;
    }

    d991_debug_mbr_sig = ((uint32_t)mbr[511] << 8u) | mbr[510u];
    d991_debug_extended_start = 0u;
    for (index = 0; index < 4; ++index) {
        entry = mbr + 446u + (size_t)index * 16u;
        d991_debug_mbr_part_type[index] = entry[4];
        d991_debug_mbr_part_start[index] = read_le32(entry + 8u);
        d991_debug_mbr_part_size[index] = read_le32(entry + 12u);
    }

    /* Try GPT first when the MBR is a protective MBR (0xEE entry). */
    for (index = 0; index < 4; ++index) {
        if (d991_debug_mbr_part_type[index] == 0xeeu) {
            if (parse_gpt_partitions(&first_fat32, &preferred_fat32)) {
                goto have_partition;
            }
            break;
        }
    }

    /* Count primary partitions first (Windows numbering order). */
    for (index = 0; index < 4; ++index) {
        entry = mbr + 446u + (size_t)index * 16u;
        type = entry[4];
        start = read_le32(entry + 8u);
        size = read_le32(entry + 12u);
        if (type == 0u || start == 0u || size == 0u) continue;
        if (is_extended_type(type) || type == 0xeeu) {
            if (is_extended_type(type)) extended_start = start;
            continue;
        }
        (void)consider_partition(start, size, partition_index,
                                 &first_fat32, &preferred_fat32);
        ++partition_index;
    }

    /* Walk the EBR chain for logical partitions. */
    if (extended_start != 0u) {
        ebr_count = 0u;
        for (;;) {
            if (ebr_count++ >= D991_MAX_EBR_PARTITIONS) break;
            if (d991_sd_spi_read(&d991_tf_card, extended_start, ebr, 1u) !=
                D991_SD_OK) {
                break;
            }
            entry = ebr + 446u;
            next_entry = ebr + 462u;
            type = entry[4];
            start = read_le32(entry + 8u);
            size = read_le32(entry + 12u);
            next_type = next_entry[4];
            next_start = read_le32(next_entry + 8u);

            if (type != 0u && start != 0u && size != 0u &&
                start <= 0xffffffffu - extended_start &&
                size <= 0xffffffffu - (extended_start + start)) {
                /* EBR logical partition start is relative to this EBR. */
                (void)consider_partition(extended_start + start, size,
                                         partition_index,
                                         &first_fat32, &preferred_fat32);
                ++partition_index;
            }

            if (!is_extended_type(next_type) || next_start == 0u ||
                next_start > 0xffffffffu - extended_start) break;
            extended_start += next_start;
        }
    }

have_partition:
    if (preferred_fat32.valid) {
        partition_start = preferred_fat32.start;
        partition_size = preferred_fat32.size;
        return true;
    }
    if (first_fat32.valid) {
        partition_start = first_fat32.start;
        partition_size = first_fat32.size;
        return true;
    }
    return false;
}

DSTATUS disk_initialize(BYTE pdrv)
{
    uint8_t boot[512];
    uint8_t fat1[512];
    uint8_t fat2[512];
    bool first_valid = false;
    bool second_valid = false;
    if (pdrv != 0u) return STA_NOINIT;
    /* Fast remount path: while the card stays initialized, one boot-sector
     * read is enough to re-validate the cached FAT32 partition. This skips
     * the card init (CMD0/ACMD41 timeouts at the low command clock) and the
     * whole MBR/EBR/GPT walk on every rescan. Any mismatch (card swapped,
     * power-cycled or damaged) falls through to the full self-healing path
     * below. The FAT mirror decision of the previous mount stays valid for
     * the same card, so fat_mirror_fallback is intentionally not re-derived. */
    if (!disk_format_mode && d991_tf_card.initialized && partition_size != 0u &&
        d991_sd_spi_read(&d991_tf_card, partition_start, boot, 1u) ==
            D991_SD_OK &&
        is_fat32_boot(boot)) {
        uint32_t reserved = read_le16(boot + 14u);
        uint32_t fat_size = read_le32(boot + 36u);
        memcpy(d991_debug_last_boot_sector, boot,
               sizeof(d991_debug_last_boot_sector));
        if (reserved != 0u && fat_size != 0u &&
            (uint64_t)reserved + (uint64_t)fat_size * 2u <= partition_size) {
            fat_reserved_sectors = reserved;
            fat_size_sectors = fat_size;
            return 0u;
        }
    }
    d991_debug_disk_sequence_index = 0u;
    d991_debug_fat_last_sector = 0u;
    d991_debug_fat2_last_sector = 0u;
    d991_debug_fat_first_valid = 0u;
    d991_debug_fat_second_valid = 0u;
    d991_debug_fat_mirror_fallback = 0u;
    fat_reserved_sectors = 0u;
    fat_size_sectors = 0u;
    fat_mirror_fallback = false;
    memset(d991_debug_fat_sector, 0, sizeof(d991_debug_fat_sector));
    memset(d991_debug_fat2_sector, 0, sizeof(d991_debug_fat2_sector));
    memset(d991_debug_last_boot_sector, 0,
           sizeof(d991_debug_last_boot_sector));
    if (d991_sd_spi_mount(&d991_tf_card) != D991_SD_OK) return STA_NOINIT;
    partition_start = 0u;
    partition_size = 0u;
    if (!select_partition()) return STA_NOINIT;
    if (d991_sd_spi_read(&d991_tf_card, partition_start, boot, 1u) !=
            D991_SD_OK || !is_fat32_boot(boot)) {
        if (disk_format_mode) {
            /* The selected partition is still bounded by the MBR/GPT scan;
             * allow f_mkfs() to replace a damaged boot sector only during the
             * explicit format transaction. */
            fat_reserved_sectors = 0u;
            fat_size_sectors = 0u;
            fat_mirror_fallback = false;
            return 0u;
        }
        return STA_NOINIT;
    }
    fat_reserved_sectors = read_le16(boot + 14u);
    fat_size_sectors = read_le32(boot + 36u);
    if (fat_reserved_sectors == 0u || fat_size_sectors == 0u ||
        (uint64_t)fat_reserved_sectors +
                (uint64_t)fat_size_sectors * 2u > partition_size) {
        if (!disk_format_mode) return STA_NOINIT;
        fat_reserved_sectors = 0u;
        fat_size_sectors = 0u;
        fat_mirror_fallback = false;
        return 0u;
    }
    {
        bool first_read =
            d991_sd_spi_read(&d991_tf_card,
                             partition_start + fat_reserved_sectors,
                             fat1, 1u) == D991_SD_OK;
        bool second_read =
            d991_sd_spi_read(&d991_tf_card,
                             partition_start + fat_reserved_sectors +
                                 fat_size_sectors,
                             fat2, 1u) == D991_SD_OK;
        if (first_read) {
            first_valid = fat32_header_valid(fat1);
            d991_debug_fat_first_valid = first_valid ? 1u : 0u;
            memcpy(d991_debug_fat_sector, fat1,
                   sizeof(d991_debug_fat_sector));
            d991_debug_fat_last_sector = fat_reserved_sectors;
        }
        if (second_read) {
            second_valid = fat32_header_valid(fat2);
            d991_debug_fat_second_valid = second_valid ? 1u : 0u;
            d991_debug_fat2_last_sector =
                fat_reserved_sectors + fat_size_sectors;
            memcpy(d991_debug_fat2_sector, fat2,
                   sizeof(d991_debug_fat2_sector));
        }
        fat_mirror_fallback = !disk_format_mode && !first_valid && second_valid;
        d991_debug_fat_mirror_fallback = fat_mirror_fallback ? 1u : 0u;
        if (!first_valid && !second_valid && !disk_format_mode) return STA_NOINIT;
    }
    return 0u;
}

DSTATUS disk_status(BYTE pdrv)
{
    if (pdrv != 0u) return STA_NOINIT;
    if (!d991_sd_spi_present(&d991_tf_card)) return STA_NOINIT | STA_NODISK;
    return d991_tf_card.initialized && partition_size != 0u ? 0u : STA_NOINIT;
}

DRESULT disk_read(BYTE pdrv, BYTE *buffer, DWORD sector, UINT count)
{
    uint32_t sequence_slot = d991_debug_disk_sequence_index++ & 31u;
    d991_debug_disk_last_sector = sector;
    d991_debug_disk_last_count = count;
    d991_debug_disk_sequence_sector[sequence_slot] = sector;
    d991_debug_disk_sequence_count[sequence_slot] = count;
    ++d991_debug_disk_read_calls;
    if (pdrv != 0u || buffer == NULL || count == 0u ||
        !sector_range_ok(sector, count)) {
        ++d991_debug_disk_read_fail_calls;
        d991_debug_disk_read_fail_sector = sector;
        d991_debug_disk_read_fail_count = count;
        return RES_PARERR;
    }
    if (d991_sd_spi_read(&d991_tf_card,
                         partition_start + map_fat_sector(sector, count),
                         buffer, count) != D991_SD_OK) {
        ++d991_debug_disk_read_io_error;
        d991_debug_disk_read_io_sector = sector;
        return RES_ERROR;
    }
    if (count == 1u && fat_reserved_sectors != 0u &&
        sector >= fat_reserved_sectors &&
        sector < fat_reserved_sectors + fat_size_sectors) {
        d991_debug_fat_last_sector = sector;
        memcpy(d991_debug_fat_sector, buffer, sizeof(d991_debug_fat_sector));
    } else if (count == 1u && fat_reserved_sectors != 0u &&
               sector >= fat_reserved_sectors + fat_size_sectors &&
               sector < fat_reserved_sectors + fat_size_sectors * 2u) {
        d991_debug_fat2_last_sector = sector;
        memcpy(d991_debug_fat2_sector, buffer,
               sizeof(d991_debug_fat2_sector));
    }
    return RES_OK;
}

DRESULT disk_write(BYTE pdrv, const BYTE *buffer, DWORD sector, UINT count)
{
    if (pdrv != 0u || buffer == NULL || count == 0u ||
        !sector_range_ok(sector, count)) {
        return RES_PARERR;
    }
    return d991_sd_spi_write(
               &d991_tf_card,
               partition_start + map_fat_sector(sector, count), buffer, count) ==
               D991_SD_OK ? RES_OK : RES_ERROR;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE command, void *buffer)
{
    if (pdrv != 0u) return RES_PARERR;
    if (command == CTRL_SYNC) return RES_OK;
    if (command == GET_SECTOR_SIZE && buffer != NULL) {
        *(WORD *)buffer = 512u;
        return RES_OK;
    }
    if (command == GET_SECTOR_COUNT && buffer != NULL &&
        partition_size != 0u) {
        *(DWORD *)buffer = partition_size;
        return RES_OK;
    }
    if (command == GET_BLOCK_SIZE && buffer != NULL) {
        *(DWORD *)buffer = 1u;
        return RES_OK;
    }
    return RES_PARERR;
}

DWORD get_fattime(void)
{
    return 0u;
}
