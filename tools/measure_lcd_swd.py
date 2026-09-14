#!/usr/bin/env python3
"""Measure repeated full LCD refreshes on the running instrumented firmware."""

from __future__ import annotations

import argparse
import pathlib
import time

from swd_target import (default_arg_values, open_session, read_elf_symbols,
                        reset_target, resume_target)


def main() -> int:
    uid, target_name, frequency, default_elf = default_arg_values()
    parser = argparse.ArgumentParser()
    parser.add_argument("--samples", type=int, default=20)
    parser.add_argument("--interval-ms", type=int, default=30)
    parser.add_argument("--elf", type=pathlib.Path, default=default_elf)
    parser.add_argument("--uid", default=uid)
    parser.add_argument("--frequency", type=int, default=frequency)
    args = parser.parse_args()
    if args.samples <= 0 or args.interval_ms < 1:
        raise SystemExit("samples must be positive and interval-ms must be >= 1")

    sym = read_elf_symbols(args.elf)
    required = ("lcd", "redraw", "d991_debug_lcd_full_last_us",
                "d991_debug_lcd_full_max_us", "d991_debug_lcd_full_count")
    missing = [name for name in required if name not in sym]
    if missing:
        raise SystemExit("ELF is missing measurement symbols: " + ", ".join(missing))

    # d991_lcd_t: bus (11 pointers), framebuffer, sent_framebuffer, valid byte.
    sent_valid = sym["lcd"] + 44 + 1536 + 1536
    # Progress lines feed the PowerShell liveness watchdog (2 s stall).
    print(f"SWD: opening probe {args.uid} at {args.frequency} Hz", flush=True)
    session, target = open_session(args.uid, args.frequency, target_name)
    print("SWD: connected", flush=True)
    samples: list[int] = []
    try:
        for index in range(args.samples):
            target.halt()
            before = target.read32(sym["d991_debug_lcd_full_count"])
            target.write8(sent_valid, 0)
            target.write8(sym["redraw"], 1)
            if not resume_target(target):
                raise RuntimeError("target did not resume")
            for _attempt in range(20):
                time.sleep(args.interval_ms / 1000.0)
                target.halt()
                after = target.read32(sym["d991_debug_lcd_full_count"])
                if after > before:
                    samples.append(target.read32(sym["d991_debug_lcd_full_last_us"]))
                    break
                if not resume_target(target):
                    raise RuntimeError("target did not resume while waiting")
            else:
                raise RuntimeError("full refresh did not complete")
            print(f"SWD: sample {index + 1}/{args.samples} done", flush=True)
        print("full_refresh_us=" + ",".join(str(value) for value in samples))
        print("full_refresh_min_us=" + str(min(samples)))
        print("full_refresh_max_us=" + str(max(samples)))
        print("full_refresh_fps_at_min_duration=" +
              f"{1000000.0 / min(samples):.3f}")
        print("full_refresh_fps_at_max_duration=" +
              f"{1000000.0 / max(samples):.3f}")
        print("firmware_full_count=" +
              str(target.read32(sym["d991_debug_lcd_full_count"])))
    finally:
        reset_target(target)
        session.close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
