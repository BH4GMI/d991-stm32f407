#!/usr/bin/env python3
"""Format the selected TF partition through the firmware SWD bridge.

The command is destructive but scoped to the FAT32 partition selected by the
STM32 disk layer. It does not erase MCU Flash or the card's other partitions.
"""

from __future__ import annotations

import argparse
import pathlib
import struct
import time

from swd_target import (default_arg_values, open_session, read_elf_symbols,
                        reset_target)


MAGIC = 0x44395357
COMMAND_FORMAT = 2
BUSY, DONE, ERROR = 1, 2, 3
CONTROL_SIZE = 28 + 96 + 512


def main() -> int:
    uid, target_name, frequency, default_elf = default_arg_values()
    parser = argparse.ArgumentParser()
    parser.add_argument("--elf", type=pathlib.Path, default=default_elf)
    parser.add_argument("--uid", default=uid)
    parser.add_argument("--frequency", type=int, default=frequency)
    parser.add_argument("--timeout", type=float, default=180.0,
                        help="format timeout in seconds")
    args = parser.parse_args()

    symbols = read_elf_symbols(args.elf)
    if "d991_swd_bridge" not in symbols:
        raise SystemExit("ELF has no d991_swd_bridge symbol")

    # Progress lines feed the PowerShell liveness watchdog (2 s stall).
    print(f"SWD: opening probe {args.uid} at {args.frequency} Hz", flush=True)
    session, target = open_session(args.uid, args.frequency, target_name)
    print("SWD: connected, issuing format command", flush=True)
    try:
        block = bytearray(CONTROL_SIZE)
        struct.pack_into("<7I", block, 0, MAGIC, COMMAND_FORMAT, BUSY, 0,
                         0, 0, 0)
        address = symbols["d991_swd_bridge"]
        target.halt()
        target.write_memory_block8(address, block)
        target.resume()

        started_at = time.monotonic()
        deadline = started_at + args.timeout
        status = BUSY
        error = 0
        printed_at = started_at
        while time.monotonic() < deadline:
            time.sleep(0.05)
            target.halt()
            status = target.read32(address + 8)
            error = target.read32(address + 12)
            if status in (DONE, ERROR):
                break
            target.resume()
            now = time.monotonic()
            if now - printed_at >= 1.0:
                print(f"SWD: formatting TF, {now - started_at:.0f}s elapsed",
                      flush=True)
                printed_at = now
        if status == BUSY:
            raise SystemExit("TF format timed out; card was left in firmware state")
        if status != DONE:
            raise SystemExit(f"TF format failed with FatFs result {error}")
        target.resume()
        print("TF format completed: selected FAT32 partition recreated")
    finally:
        reset_target(target)
        session.close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
