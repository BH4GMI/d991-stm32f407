#!/usr/bin/env python3
"""Inject one ABI-compatible matrix key event through SWD.

This is a diagnostic tool only. It writes the same queue entry produced by
keypad_event(), so it can distinguish UI input handling from the physical
matrix scan without changing the firmware input contract.

The event goes into `d991_input_queue_t` (the ring consumed by the Legacy
step). There is no separate extension input ring any more: the TF extension VM
was deleted in 2026-11, and the ROM-resident built-in extension receives its
events through `d991_native_task_post_event` once it is running, driven by the
same matrix events this queue feeds.
"""

from __future__ import annotations

import argparse
import pathlib
import struct
import time

from swd_target import (default_arg_values, open_session, read_elf_symbols,
                        resume_target)


QUEUE_CAPACITY = 64
EVENT_SIZE = 8
# ui (input_queue, see keypad_event in main.c):
#            (row << 16) | (column << 8) | pressed
# d991_input_queue_t layout: items[64] (8 bytes each), then u16 head,
# u16 tail, u32 dropped. Indices are monotonic; the slot is head % 64.
UI_HEAD_OFFSET = QUEUE_CAPACITY * EVENT_SIZE
UI_TAIL_OFFSET = UI_HEAD_OFFSET + 2


def main() -> int:
    uid, target_name, frequency, default_elf = default_arg_values()
    parser = argparse.ArgumentParser()
    parser.add_argument("row", type=int)
    parser.add_argument("column", type=int)
    parser.add_argument("--release", action="store_true",
                        help="inject a release event instead of a press")
    parser.add_argument("--elf", type=pathlib.Path, default=default_elf)
    parser.add_argument("--uid", default=uid)
    parser.add_argument("--frequency", type=int, default=frequency)
    args = parser.parse_args()
    if not 0 <= args.row < 9 or not 0 <= args.column < 6:
        raise SystemExit("row must be 0..8 and column must be 0..5")

    symbols = read_elf_symbols(args.elf)
    timestamp = int(time.monotonic() * 1000) & 0xFFFFFFFF
    code = (args.row << 16) | (args.column << 8) | (0 if args.release else 1)
    payload = struct.pack("<II", code, timestamp)

    session, target = open_session(args.uid, args.frequency, target_name)
    try:
        target.halt()
        if "input_queue" not in symbols:
            raise SystemExit("ELF does not expose input_queue")
        base = symbols["input_queue"]
        head = target.read16(base + UI_HEAD_OFFSET)
        tail = target.read16(base + UI_TAIL_OFFSET)
        if (head - tail) & 0xFFFF >= QUEUE_CAPACITY:
            raise SystemExit("ui input queue is full")
        slot = head % QUEUE_CAPACITY
        target.write_memory_block8(base + slot * EVENT_SIZE, payload)
        target.write16(base + UI_HEAD_OFFSET, (head + 1) & 0xFFFF)
        print(f"queued {'release' if args.release else 'press'} "
              f"row={args.row} column={args.column} code=0x{code:05X} "
              f"head={head}->{(head + 1) & 0xFFFF} tail={tail} (ui)")
    finally:
        resume_target(target)
        session.close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())