"""Reject firmware HEX images that overlap the reserved F407 state sectors."""
from pathlib import Path
import struct
import sys

FLASH_START = 0x08000000
SECTOR0_END = 0x08004000
USER_FLASH_START = 0x08004000
USER_FLASH_END = 0x0800C000
APP_START = 0x0800C000
FLASH_END = 0x08100000


def verify_load_ranges(path: Path, ranges: list[tuple[int, int]]) -> None:
    saw_vectors = False
    saw_application = False
    for start, end in ranges:
        if start < FLASH_END and end > FLASH_START:
            if start < USER_FLASH_END and end > USER_FLASH_START:
                raise SystemExit(
                    f"firmware load range 0x{start:08X}-0x{end - 1:08X} "
                    "overlaps reserved user-data sectors 1/2"
                )
            if start < FLASH_START or end > FLASH_END:
                raise SystemExit(f"firmware load range outside 1 MiB Flash: {path}")
            saw_vectors |= start < SECTOR0_END and end > FLASH_START
            saw_application |= end > APP_START
        elif start < FLASH_START or end > FLASH_END:
            raise SystemExit(f"non-Flash load record is unexpected: {path}")
    if not saw_vectors or not saw_application:
        raise SystemExit("firmware is missing sector-0 vectors or the sector-3 application")


def ranges_from_elf(path: Path) -> list[tuple[int, int]]:
    data = path.read_bytes()
    if len(data) < 52 or data[:4] != b"\x7fELF" or data[4] != 1 or data[5] != 1:
        raise SystemExit(f"{path}: expected a 32-bit little-endian ELF")
    if struct.unpack_from("<H", data, 18)[0] != 40:
        raise SystemExit(f"{path}: expected an ARM ELF image")
    phoff = struct.unpack_from("<I", data, 28)[0]
    phentsize, phnum = struct.unpack_from("<HH", data, 42)
    if phentsize < 32 or phoff + phentsize * phnum > len(data):
        raise SystemExit(f"{path}: malformed ELF program-header table")
    result = []
    for index in range(phnum):
        offset = phoff + index * phentsize
        p_type, _, vaddr, paddr, filesz, _, _, _ = struct.unpack_from("<IIIIIIII", data, offset)
        if p_type == 1 and filesz:
            address = paddr if paddr else vaddr
            result.append((address, address + filesz))
    return result


def ranges_from_hex(path: Path) -> list[tuple[int, int]]:
    upper = 0
    ranges = []
    for line_number, line in enumerate(path.read_text(encoding="ascii").splitlines(), 1):
        if not line.startswith(":"):
            raise SystemExit(f"{path}:{line_number}: invalid Intel HEX record")
        raw = bytes.fromhex(line[1:])
        if len(raw) < 5 or sum(raw) & 0xff:
            raise SystemExit(f"{path}:{line_number}: malformed Intel HEX record")
        count = raw[0]
        if len(raw) != count + 5:
            raise SystemExit(f"{path}:{line_number}: byte count mismatch")
        record_address = (raw[1] << 8) | raw[2]
        kind = raw[3]
        if kind == 0x04:
            if count != 2:
                raise SystemExit(f"{path}:{line_number}: malformed extended address")
            upper = int.from_bytes(raw[4:6], "big") << 16
        elif kind == 0x00 and count:
            start = upper + record_address
            end = start + count
            ranges.append((start, end))
    return ranges


def main() -> None:
    if len(sys.argv) != 2:
        raise SystemExit("usage: check_flash_layout.py <firmware.elf|firmware.hex>")
    path = Path(sys.argv[1])
    ranges = ranges_from_elf(path) if path.suffix.lower() == ".elf" else ranges_from_hex(path)
    verify_load_ranges(path, ranges)
    print("Flash layout verified: vectors in sector 0, sectors 1/2 reserved, firmware from sector 3.")


if __name__ == "__main__":
    main()
