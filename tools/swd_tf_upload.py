#!/usr/bin/env python3
"""Upload a file to the mounted TF card through the firmware SWD bridge."""
from __future__ import annotations

import argparse
import pathlib
import struct
import time
import threading
import os

from swd_target import (default_arg_values, open_session, read_elf_symbols,
                        reset_target)

MAGIC = 0x44395357
COMMAND_WRITE = 1
BUSY, DONE, ERROR = 1, 2, 3
DATA_SIZE = 1024
PATH_SIZE = 96
CONTROL_SIZE = 28 + PATH_SIZE + DATA_SIZE

def main() -> int:
    uid, target_name, frequency, default_elf = default_arg_values()
    parser = argparse.ArgumentParser()
    parser.add_argument("input", type=pathlib.Path)
    parser.add_argument("remote", help="FatFs path under 0:/D991/, e.g. 0:/D991/FONTS/VonwaonBitmap12.vwf")
    parser.add_argument("--elf", type=pathlib.Path, default=default_elf)
    parser.add_argument("--uid", default=uid)
    parser.add_argument("--frequency", type=int, default=frequency)
    parser.add_argument("--offset", type=int, default=0,
                        help="resume at this byte offset without truncating the remote file")
    parser.add_argument("--timeout", type=float, default=10.0,
                        help="seconds to wait for each 1024-byte bridge block")
    parser.add_argument("--no-reset", action="store_true",
                        help="leave target running after upload for diagnostics")
    parser.add_argument("--stall-timeout", type=float, default=15.0,
                        help="abort when no progress is made for this many seconds")
    args = parser.parse_args()
    watchdog_stop = threading.Event()
    watchdog_state = {"offset": args.offset, "last": time.monotonic()}
    def watchdog():
        while not watchdog_stop.wait(0.25):
            if time.monotonic() - watchdog_state["last"] > args.stall_timeout:
                print("upload stalled; unplug/replug DAPLink and retry with --offset %d" % watchdog_state["offset"], flush=True)
                os._exit(2)
    threading.Thread(target=watchdog, daemon=True).start()
    data = args.input.read_bytes()
    if args.offset < 0 or args.offset > len(data):
        raise SystemExit("offset must be within the input file")
    if args.offset % DATA_SIZE != 0 and args.offset != len(data):
        raise SystemExit("offset must be aligned to 1024 bytes")
    if args.timeout <= 0:
        raise SystemExit("timeout must be positive")
    path = args.remote.encode("ascii")
    if len(path) >= PATH_SIZE: raise SystemExit("remote path is too long")
    if not args.remote.startswith("0:/D991/"):
        raise SystemExit("refusing to write outside 0:/D991/")
    sym = read_elf_symbols(args.elf)
    if "d991_swd_bridge" not in sym: raise SystemExit("ELF has no SWD bridge symbol")
    session, target = open_session(args.uid, args.frequency, target_name)
    try:
        address = sym["d991_swd_bridge"]
        for offset in range(args.offset, len(data) or 1, DATA_SIZE):
            watchdog_state["offset"] = offset
            watchdog_state["last"] = time.monotonic()
            chunk = data[offset:offset + DATA_SIZE]
            block = bytearray(CONTROL_SIZE)
            struct.pack_into("<7I", block, 0, MAGIC, COMMAND_WRITE, BUSY, 0,
                             offset, len(chunk), len(data))
            block[28:28 + len(path)] = path
            block[28 + PATH_SIZE:28 + PATH_SIZE + len(chunk)] = chunk
            target.halt()
            target.write_memory_block8(address, block)
            target.resume()
            watchdog_state["last"] = time.monotonic()
            deadline = time.monotonic() + args.timeout
            last_poll = time.monotonic()
            while time.monotonic() < deadline:
                try:
                    target.halt()
                    status = target.read32(address + 8)
                    if status in (DONE, ERROR): break
                    target.resume()
                    watchdog_state["last"] = time.monotonic()
                except OSError as exc:
                    raise SystemExit("SWD communication stopped; unplug/replug DAPLink and retry with --offset %d" % offset) from exc
                if time.monotonic() - last_poll > args.stall_timeout:
                    raise SystemExit("upload stalled; unplug/replug DAPLink and retry with --offset %d" % offset)
                time.sleep(0.02)
            else: raise SystemExit(f"upload stalled at offset {offset}; unplug/replug DAPLink and retry with --offset {offset}")
            error = target.read32(address + 12)
            if status != DONE: raise SystemExit(f"FatFs bridge error {error} at offset {offset}")
            target.resume()
            print(f"{min(offset + len(chunk), len(data))}/{len(data)}", flush=True)
            watchdog_state["last"] = time.monotonic()
    finally:
        watchdog_stop.set()
        if not args.no_reset:
            try: reset_target(target)
            except OSError: pass
        else:
            try: target.resume()
            except OSError: pass
        session.close()
    return 0

if __name__ == "__main__": raise SystemExit(main())
