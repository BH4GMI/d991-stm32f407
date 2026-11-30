/* !!! 仅供参考,不参与任何构建 !!!
 * 本文件的现行实现是 Rust(rust/crates/d991-storage/src/flash_storage.rs),此 C 副本仅作行为参考。
 * 契约以 d991_flash_storage.h 头文件为准;布局由 driver/tests/test_abi_layout.c 锁定。
 * 详见 AGENTS.md「Rust 可移植核心」与 CONTROL_ENGINEERING_RUST_PLAN.md。
 */
#include "d991_flash_storage.h"

#include <string.h>

#define D991_FLASH_STORAGE_MAIN_RECORD_OFFSET \
    D991_FLASH_STORAGE_MAIN_OFFSET
#define D991_FLASH_STORAGE_MAIN_MAGIC 0x44393931u
#define D991_FLASH_STORAGE_STATS_MAGIC 0x53543137u

_Static_assert(CALC_STORAGE_STAT_EXTRA_RECORD_SIZE <=
               D991_FLASH_STORAGE_MAIN_OFFSET,
               "statistics journal overlaps the calculator record");
_Static_assert(D991_FLASH_STORAGE_MAIN_OFFSET + CALC_STORAGE_SLOT_SIZE <=
               D991_FLASH_STORAGE_SNAPSHOT_SIZE,
               "calculator record exceeds its Flash snapshot window");
_Static_assert(D991_FLASH_STORAGE_SNAPSHOT_SIZE *
               D991_FLASH_STORAGE_SNAPSHOTS_PER_SECTOR ==
               D991_FLASH_STORAGE_SECTOR_SIZE,
               "snapshot windows must exactly fill each reserved sector");

typedef struct {
    bool valid;
    bool has_statistics_extra;
    uint32_t generation;
    uint32_t physical_base;
} flash_snapshot_info_t;

static uint16_t read_u16(const uint8_t *bytes)
{
    return (uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8u);
}

static uint32_t read_u32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8u) |
           ((uint32_t)bytes[2] << 16u) | ((uint32_t)bytes[3] << 24u);
}

static uint32_t crc_update(uint32_t crc, const uint8_t *data, size_t length)
{
    for (size_t index = 0u; index < length; ++index) {
        crc ^= data[index];
        for (unsigned bit = 0u; bit < 8u; ++bit)
            crc = (crc >> 1u) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return crc;
}

static bool flash_crc_matches(d991_flash_storage_t *storage, uint32_t address,
                              size_t length, uint32_t expected)
{
    uint8_t chunk[128];
    uint32_t crc = 0xffffffffu;
    while (length != 0u) {
        size_t count = length < sizeof(chunk) ? length : sizeof(chunk);
        if (!storage->flash.read(storage->flash.context, address, chunk, count))
            return false;
        crc = crc_update(crc, chunk, count);
        address += (uint32_t)count;
        length -= count;
    }
    return ~crc == expected;
}

static bool statistics_extra_valid(d991_flash_storage_t *storage,
                                   uint32_t base, uint32_t generation)
{
    uint8_t header[CALC_STORAGE_HEADER_SIZE];
    if (!storage->flash.read(storage->flash.context, base, header, sizeof(header)) ||
        read_u32(&header[0]) != D991_FLASH_STORAGE_STATS_MAGIC ||
        read_u32(&header[4]) != generation ||
        read_u32(&header[8]) <= 128u || read_u32(&header[8]) > 160u) return false;
    return flash_crc_matches(storage, base + CALC_STORAGE_HEADER_SIZE,
        CALC_STORAGE_STAT_EXTRA_RECORD_SIZE - CALC_STORAGE_HEADER_SIZE,
        read_u32(&header[12]));
}

static flash_snapshot_info_t inspect_snapshot(d991_flash_storage_t *storage,
                                               uint8_t sector,
                                               uint8_t snapshot)
{
    flash_snapshot_info_t info = {false, false, 0u, 0u};
    uint8_t header[CALC_STORAGE_HEADER_SIZE];
    uint8_t payload_prefix[4];
    uint32_t base;
    uint32_t generation;
    uint32_t payload_length;
    uint16_t version;
    if (sector >= D991_FLASH_STORAGE_SECTOR_COUNT ||
        snapshot >= D991_FLASH_STORAGE_SNAPSHOTS_PER_SECTOR) return info;
    base = D991_FLASH_STORAGE_SLOT0_BASE +
        (uint32_t)sector * D991_FLASH_STORAGE_SECTOR_SIZE +
        (uint32_t)snapshot * D991_FLASH_STORAGE_SNAPSHOT_SIZE;
    if (!storage->flash.read(storage->flash.context,
            base + D991_FLASH_STORAGE_MAIN_RECORD_OFFSET, header, sizeof(header)) ||
        read_u32(&header[0]) != D991_FLASH_STORAGE_MAIN_MAGIC) return info;
    version = read_u16(&header[4]);
    payload_length = read_u16(&header[6]);
    generation = read_u32(&header[8]);
    if ((version != 1u && version != 2u && version != 3u &&
         version != CALC_STORAGE_FUNCTIONS_FORMAT_VERSION &&
         version != CALC_STORAGE_SETTINGS_FORMAT_VERSION &&
         version != CALC_STORAGE_DECIMAL_FORMAT_VERSION &&
         version != CALC_STORAGE_VECTOR_DECIMAL_FORMAT_VERSION &&
         version != CALC_STORAGE_FORMAT_VERSION) ||
        payload_length > CALC_STORAGE_PAYLOAD_CAPACITY || generation == 0u ||
        !flash_crc_matches(storage,
            base + D991_FLASH_STORAGE_MAIN_RECORD_OFFSET + CALC_STORAGE_HEADER_SIZE,
            payload_length, read_u32(&header[12]))) return info;
    if (payload_length < sizeof(payload_prefix) ||
        !storage->flash.read(storage->flash.context,
            base + D991_FLASH_STORAGE_MAIN_RECORD_OFFSET + CALC_STORAGE_HEADER_SIZE,
            payload_prefix, sizeof(payload_prefix))) return info;
    if (version == 1u) {
        info.has_statistics_extra = payload_prefix[1] != 0u;
    } else if (version == 2u) {
        info.has_statistics_extra = (payload_prefix[2] & 0x10u) != 0u;
    } else {
        info.has_statistics_extra = (payload_prefix[2] & 0x80u) != 0u;
    }
    if (info.has_statistics_extra &&
        !statistics_extra_valid(storage, base, generation)) return info;
    info.valid = true;
    info.generation = generation;
    info.physical_base = base;
    return info;
}

static bool generation_newer(uint32_t candidate, uint32_t current)
{
    return (int32_t)(candidate - current) > 0;
}

static bool newest_snapshot_for_parity(d991_flash_storage_t *storage,
                                       uint8_t parity,
                                       flash_snapshot_info_t *selected)
{
    bool found = false;
    for (uint8_t sector = 0u; sector < D991_FLASH_STORAGE_SECTOR_COUNT; ++sector) {
        for (uint8_t slot = 0u; slot < D991_FLASH_STORAGE_SNAPSHOTS_PER_SECTOR; ++slot) {
            flash_snapshot_info_t info = inspect_snapshot(storage, sector, slot);
            if (!info.valid || (info.generation & 1u) != parity) continue;
            if (!found || generation_newer(info.generation, selected->generation)) {
                *selected = info;
                found = true;
            }
        }
    }
    return found;
}

static bool bytes_erased(const uint8_t *data, size_t length)
{
    for (size_t index = 0u; index < length; ++index) {
        if (data[index] != 0xffu) return false;
    }
    return true;
}

static bool locate_main_record(uint32_t address, size_t length, uint8_t *slot)
{
    uint32_t selected;
    if (length != CALC_STORAGE_SLOT_SIZE || slot == NULL) return false;
    if (address == 0u) selected = 0u;
    else if (address == CALC_STORAGE_SLOT_SIZE) selected = 1u;
    else return false;
    *slot = (uint8_t)selected;
    return true;
}

static bool locate_statistics_record(uint32_t address, size_t length,
                                     uint8_t *slot)
{
    uint32_t offset;
    uint32_t selected;
    if (address < CALC_STORAGE_STAT_EXTRA_BASE || slot == NULL ||
        length != CALC_STORAGE_STAT_EXTRA_RECORD_SIZE) return false;
    offset = address - CALC_STORAGE_STAT_EXTRA_BASE;
    if (offset % CALC_STORAGE_STAT_EXTRA_RECORD_SIZE != 0u) return false;
    selected = offset / CALC_STORAGE_STAT_EXTRA_RECORD_SIZE;
    if (selected >= 2u) return false;
    *slot = (uint8_t)selected;
    return true;
}

static bool extension_range(uint32_t address, size_t length)
{
    return address >= CALC_STORAGE_EXTENSION_BASE &&
           address <= CALC_STORAGE_STAT_EXTRA_BASE &&
           length <= (size_t)(CALC_STORAGE_STAT_EXTRA_BASE - address);
}

static bool storage_read(void *context, uint32_t address, uint8_t *data,
                         size_t length)
{
    d991_flash_storage_t *storage = context;
    uint8_t slot;
    if (storage == NULL || data == NULL) return false;
    if (locate_main_record(address, length, &slot)) {
        flash_snapshot_info_t selected = {0};
        if (!newest_snapshot_for_parity(storage, slot, &selected)) {
            memset(data, 0xff, length);
            return true;
        }
        return storage->flash.read(storage->flash.context,
            selected.physical_base + D991_FLASH_STORAGE_MAIN_RECORD_OFFSET,
            data, length);
    }
    if (locate_statistics_record(address, length, &slot)) {
        flash_snapshot_info_t selected = {0};
        if (!newest_snapshot_for_parity(storage, slot, &selected) ||
            !selected.has_statistics_extra) {
            memset(data, 0xff, length);
            return true;
        }
        return storage->flash.read(storage->flash.context,
                                   selected.physical_base, data, length);
    }
    if (extension_range(address, length)) {
        if (!storage->extension_available || storage->extension_backend.read == NULL) {
            memset(data, 0xff, length);
            return true;
        }
        return storage->extension_backend.read(storage->extension_backend.context,
                                               address, data, length);
    }
    if (address >= CALC_STORAGE_STAT_EXTRA_BASE && address <= 32768u &&
        length <= (size_t)(32768u - address)) {
        memset(data, 0xff, length);
        return true;
    }
    return false;
}

static bool erase_calculator_records(d991_flash_storage_t *storage)
{
    if (!storage->flash.erase_slot(storage->flash.context, 0u)) return false;
    if (!storage->flash.erase_slot(storage->flash.context, 1u)) return false;
    storage->pending_sector = -1;
    storage->pending_snapshot = -1;
    storage->pending_generation = 0u;
    return true;
}

static bool snapshot_is_blank(d991_flash_storage_t *storage, uint32_t base)
{
    uint8_t bytes[128];
    for (uint32_t offset = 0u; offset < D991_FLASH_STORAGE_SNAPSHOT_SIZE;
         offset += sizeof(bytes)) {
        if (!storage->flash.read(storage->flash.context, base + offset,
                                 bytes, sizeof(bytes)) ||
            !bytes_erased(bytes, sizeof(bytes))) return false;
    }
    return true;
}

static uint32_t flash_snapshot_base(uint8_t sector, uint8_t snapshot)
{
    return D991_FLASH_STORAGE_SLOT0_BASE +
        (uint32_t)sector * D991_FLASH_STORAGE_SECTOR_SIZE +
        (uint32_t)snapshot * D991_FLASH_STORAGE_SNAPSHOT_SIZE;
}

static bool begin_snapshot_write(d991_flash_storage_t *storage,
                                 uint32_t generation,
                                 uint8_t *sector_out, uint8_t *snapshot_out,
                                 uint32_t *base_out)
{
    flash_snapshot_info_t latest = {0};
    bool found_latest = false;
    uint8_t latest_sector = 0u;
    uint8_t sector = 0u;
    uint8_t snapshot = 0u;
    uint32_t base = 0u;
    if (generation == 0u || sector_out == NULL || snapshot_out == NULL ||
        base_out == NULL) return false;
    if (storage->pending_generation == generation &&
        storage->pending_sector >= 0 && storage->pending_snapshot >= 0) {
        *sector_out = (uint8_t)storage->pending_sector;
        *snapshot_out = (uint8_t)storage->pending_snapshot;
        *base_out = flash_snapshot_base(*sector_out, *snapshot_out);
        return true;
    }

    /* Pack two successive snapshots per sector. When both are full, erase
     * the sector that does not contain the newest committed generation. */
    for (uint8_t candidate_sector = 0u;
         candidate_sector < D991_FLASH_STORAGE_SECTOR_COUNT; ++candidate_sector) {
        for (uint8_t candidate_snapshot = 0u;
             candidate_snapshot < D991_FLASH_STORAGE_SNAPSHOTS_PER_SECTOR;
             ++candidate_snapshot) {
            flash_snapshot_info_t info = inspect_snapshot(storage,
                candidate_sector, candidate_snapshot);
            if (!info.valid) continue;
            if (!found_latest || generation_newer(info.generation,
                                                   latest.generation)) {
                latest = info;
                latest_sector = candidate_sector;
                found_latest = true;
            }
        }
    }

    if (found_latest) {
        /* Continue the current sector's pair first, then append to the other. */
        for (uint8_t pass = 0u; pass < 2u; ++pass) {
            uint8_t candidate_sector = pass == 0u ? latest_sector :
                                       (uint8_t)(1u - latest_sector);
            for (uint8_t candidate_snapshot = 0u;
                 candidate_snapshot < D991_FLASH_STORAGE_SNAPSHOTS_PER_SECTOR;
                 ++candidate_snapshot) {
                uint32_t candidate_base = flash_snapshot_base(candidate_sector,
                                                               candidate_snapshot);
                if (snapshot_is_blank(storage, candidate_base)) {
                    sector = candidate_sector;
                    snapshot = candidate_snapshot;
                    base = candidate_base;
                    goto target_selected;
                }
            }
        }
        sector = (uint8_t)(1u - latest_sector);
        snapshot = 0u;
        if (!storage->flash.erase_slot(storage->flash.context, sector)) return false;
        base = flash_snapshot_base(sector, snapshot);
    } else {
        bool blank_found = false;
        for (uint8_t candidate_sector = 0u;
             candidate_sector < D991_FLASH_STORAGE_SECTOR_COUNT && !blank_found;
             ++candidate_sector) {
            for (uint8_t candidate_snapshot = 0u;
                 candidate_snapshot < D991_FLASH_STORAGE_SNAPSHOTS_PER_SECTOR;
                 ++candidate_snapshot) {
                uint32_t candidate_base = flash_snapshot_base(candidate_sector,
                                                               candidate_snapshot);
                if (snapshot_is_blank(storage, candidate_base)) {
                    sector = candidate_sector;
                    snapshot = candidate_snapshot;
                    base = candidate_base;
                    blank_found = true;
                    break;
                }
            }
        }
        if (!blank_found) {
            sector = 0u;
            snapshot = 0u;
            if (!storage->flash.erase_slot(storage->flash.context, sector)) return false;
            base = flash_snapshot_base(sector, snapshot);
        }
    }

target_selected:
    storage->pending_generation = generation;
    storage->pending_sector = (int8_t)sector;
    storage->pending_snapshot = (int8_t)snapshot;
    *sector_out = sector;
    *snapshot_out = snapshot;
    *base_out = base;
    return true;
}

static bool write_flash_record(d991_flash_storage_t *storage, uint8_t slot,
                               uint32_t offset, const uint8_t *data,
                               size_t length, bool main_record)
{
    uint8_t sector;
    uint8_t snapshot;
    uint32_t base;
    uint32_t generation;
    uint32_t physical;
    bool ok;
    generation = main_record ? read_u32(&data[8]) : read_u32(&data[4]);
    if ((generation & 1u) != slot) return false;
    if (!begin_snapshot_write(storage, generation, &sector, &snapshot, &base)) {
        storage->pending_generation = 0u;
        storage->pending_sector = -1;
        storage->pending_snapshot = -1;
        return false;
    }
    (void)sector;
    (void)snapshot;
    physical = base + offset;
    /* Program the commit-bearing magic last. A torn body is never a record. */
    ok = storage->flash.program(storage->flash.context, physical + 4u,
                                data + 4u, length - 4u) &&
         storage->flash.program(storage->flash.context, physical, data, 4u);
    if (main_record || !ok) {
        storage->pending_generation = 0u;
        storage->pending_sector = -1;
        storage->pending_snapshot = -1;
    }
    return ok;
}

static bool storage_write(void *context, uint32_t address,
                          const uint8_t *data, size_t length)
{
    d991_flash_storage_t *storage = context;
    uint8_t slot;
    if (storage == NULL || data == NULL || length == 0u) return false;
    if (extension_range(address, length)) {
        if (!storage->extension_available || storage->extension_backend.write == NULL) {
            return bytes_erased(data, length);
        }
        return storage->extension_backend.write(storage->extension_backend.context,
                                                address, data, length);
    }
    if (address == 0u && length == 64u && bytes_erased(data, length)) {
        return erase_calculator_records(storage);
    }
    if (locate_statistics_record(address, length, &slot)) {
        return write_flash_record(storage, slot, 0u, data, length, false);
    }
    if (locate_main_record(address, length, &slot)) {
        return write_flash_record(storage, slot,
            D991_FLASH_STORAGE_MAIN_RECORD_OFFSET, data, length, true);
    }
    if (address >= CALC_STORAGE_STAT_EXTRA_BASE && address <= 32768u &&
        length <= (size_t)(32768u - address) && bytes_erased(data, length)) {
        return true;
    }
    /* The remaining writes are calculator-erase chunks after the first one. */
    if (address < CALC_STORAGE_REQUIRED_BYTES && bytes_erased(data, length)) {
        return true;
    }
    return false;
}

bool d991_flash_storage_init(d991_flash_storage_t *storage,
                             const d991_flash_storage_ops_t *flash,
                             const calc_storage_backend_t *extensions,
                             calc_storage_backend_t *backend)
{
    if (storage == NULL || flash == NULL || backend == NULL ||
        flash->read == NULL || flash->erase_slot == NULL ||
        flash->program == NULL) return false;
    memset(storage, 0, sizeof(*storage));
    storage->flash = *flash;
    storage->pending_sector = -1;
    storage->pending_snapshot = -1;
    if (extensions != NULL && extensions->size >= CALC_STORAGE_STAT_EXTRA_BASE &&
        extensions->read != NULL && extensions->write != NULL) {
        storage->extension_backend = *extensions;
        storage->extension_available = true;
    }
    backend->context = storage;
    backend->size = 32768u;
    backend->read = storage_read;
    backend->write = storage_write;
    return true;
}
