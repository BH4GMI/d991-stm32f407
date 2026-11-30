#!/usr/bin/env python3
"""Mirror the running D991 screen to a PC window over SWD.

The LCD panel is only a sink. The firmware keeps the 192 x 64 one-bit
framebuffer in RAM and the Display task pushes it over SPI, so a board with no
panel fitted (or a damaged one) still has a complete, current framebuffer. This
tool reads that RAM through SWD and shows it on the PC: no Flash write and no
firmware change.

Each frame halts the core for the transfer, then resumes it. That is not an
optimization choice: with the CMSIS-DAP probe on this bench, memory reads taken
while the core runs come back with corrupted words (verified against immutable
Flash content, and independent of SWD clock from 1 to 10 MHz), while halted
reads match the ELF bit for bit. The 1536-byte transfer takes about 40 ms, so
the core is stopped for roughly that long per frame; --interval-ms controls how
often that happens and hence how much CPU time the viewer costs.

The framebuffer address comes from the ELF symbol table, so the ELF must match
the programmed image (same rule as tools/dump_d991_swd.py). The d991_lcd_t
layout is re-checked at start-up through its `initialized` flag instead of
trusting the offset blindly.
"""

from __future__ import annotations

import argparse
import atexit
import pathlib
import queue
import signal
import sys
import threading
import time

import numpy as np
from PIL import Image
from pyocd.core.target import Target
from swd_target import (LCD_FRAMEBUFFER_OFFSET, LCD_FRAMEBUFFER_SIZE,
                        LCD_HEIGHT, LCD_INITIALIZED_OFFSET, LCD_WIDTH,
                        default_arg_values, open_session, read_elf_symbols,
                        resume_target)

LCD_BASE_NAME = "lcd"


def decode_frame(framebuffer: bytes) -> np.ndarray:
    """Expand the panel page-major 1bpp buffer to an 8-bit black/white image.

    A set bit is a dark pixel: the panel is white-background, and
    tools/dump_d991_swd.py writes the same polarity into its BMP palette.
    """
    pages = np.frombuffer(framebuffer, dtype=np.uint8).reshape(
        LCD_HEIGHT // 8, LCD_WIDTH)
    bits = np.unpackbits(pages, axis=1, bitorder="little")
    bits = bits.reshape(LCD_HEIGHT // 8, LCD_WIDTH, 8)
    # (page, bit-in-page, x) -> rows are page * 8 + bit, which is y.
    dark = bits.transpose(0, 2, 1).reshape(LCD_HEIGHT, LCD_WIDTH)
    return ((1 - dark) * 255).astype(np.uint8)


def read_coherent(target, address: int, size: int) -> bytes:
    """Read target memory with the core stopped; running reads are unreliable.

    The CMSIS-DAP probe on this bench returns corrupted words for memory
    accesses taken while the core executes, even from immutable Flash, at every
    SWD clock tried (1-10 MHz). Halted reads match the ELF exactly, so every
    read that feeds the mirror goes through here.
    """
    target.halt()
    deadline = time.monotonic() + 0.25
    while target.get_state() != Target.State.HALTED:
        if time.monotonic() > deadline:
            raise RuntimeError("target did not halt; SWD link is not responding")
        time.sleep(0.002)
    try:
        return bytes(target.read_memory_block8(address, size))
    finally:
        # Always hand the core back: "was it running before" is not a safe test,
        # because a WFI-idle core reports SLEEPING rather than RUNNING and the
        # mirror would leave the firmware halted after the first frame.
        resume_target(target)


def read_frame(target, address: int) -> bytes:
    return read_coherent(target, address, LCD_FRAMEBUFFER_SIZE)


class FramePump:
    """Read frames on a daemon thread so a wedged probe cannot freeze the UI.

    This CMSIS-DAP probe's HID endpoint occasionally stops answering in the
    middle of a transfer, and pyocd has no per-transfer timeout: a read issued
    on the GUI thread would block forever and the window would stop repainting
    (Windows then greys it out as "not responding"). Keeping the read off the
    GUI thread lets the window keep showing the last frame plus a link status,
    and lets the user close it.
    """

    def __init__(self, target, address: int, interval_ms: float) -> None:
        self._target = target
        self._address = address
        self._interval = max(0.0, interval_ms / 1000.0)
        self._results: queue.Queue = queue.Queue(maxsize=1)
        self._stop = threading.Event()
        self._thread = threading.Thread(target=self._run, name="swd-frame-pump",
                                        daemon=True)

    def start(self) -> "FramePump":
        self._thread.start()
        return self

    def stop(self) -> None:
        self._stop.set()

    def poll(self):
        """Return (ok, payload) for the newest completed read, else None."""
        try:
            return self._results.get_nowait()
        except queue.Empty:
            return None

    def _run(self) -> None:
        while not self._stop.is_set():
            started = time.perf_counter()
            try:
                payload = (True, read_frame(self._target, self._address))
            except Exception as exc:  # noqa: BLE001 - reported in the window
                payload = (False, exc)
            if self._stop.is_set():
                return
            result = (payload[0], payload[1],
                      (time.perf_counter() - started) * 1000.0)
            try:
                self._results.put_nowait(result)
            except queue.Full:
                try:
                    self._results.get_nowait()
                except queue.Empty:
                    pass
                self._results.put_nowait(result)
            self._stop.wait(self._interval)


def run_headless(target, address: int, frames: int, out: pathlib.Path,
                 interval_ms: float) -> int:
    out.mkdir(parents=True, exist_ok=True)
    started = time.perf_counter()
    for index in range(frames):
        image = Image.fromarray(decode_frame(read_frame(target, address)))
        image.save(out / f"frame_{index:04d}.png")
        if interval_ms > 0:
            time.sleep(interval_ms / 1000.0)
    elapsed = time.perf_counter() - started
    print(f"wrote {frames} frames to {out} ({frames / elapsed:.1f} fps)",
          flush=True)
    return 0


def run_window(target, address: int, scale: int, duration: float,
               interval_ms: float) -> int:
    import tkinter as tk
    from PIL import ImageTk

    root = tk.Tk()
    root.title("D991 SWD 实时屏幕")
    root.configure(bg="#202020")
    root.resizable(False, False)
    width, height = LCD_WIDTH * scale, LCD_HEIGHT * scale
    canvas = tk.Label(root, bd=0, bg="black", width=width, height=height)
    canvas.pack(padx=8, pady=8)
    status = tk.Label(root, anchor="w", fg="#b0b0b0", bg="#202020",
                      font=("Consolas", 9))
    status.pack(fill="x", padx=8, pady=(0, 8))
    held: dict[str, object] = {}
    deadline = time.monotonic() + duration if duration > 0 else None
    frames = 0
    window_start = time.perf_counter()
    last_frame_at = window_start
    pump = FramePump(target, address, interval_ms).start()

    def show_error(message: str) -> None:
        status.configure(text=message)

    def tick() -> None:
        nonlocal frames, last_frame_at
        result = pump.poll()
        if result is not None:
            ok, payload, stall_ms = result
            if ok:
                last_frame_at = time.monotonic()
                image = Image.fromarray(decode_frame(payload)).resize(
                    (width, height), Image.NEAREST)
                photo = ImageTk.PhotoImage(image)
                canvas.configure(image=photo)
                held["photo"] = photo  # keep the Tk image alive
                frames += 1
                elapsed = time.perf_counter() - window_start
                status.configure(
                    text=f"{frames / elapsed:5.1f} fps   {width}x{height} x{scale}"
                         f"   每帧 halt {stall_ms:.0f} ms   {address:#010x}")
            else:
                show_error(f"SWD 读取失败：{payload}")
        stale = time.monotonic() - last_frame_at
        if stale > 2.0:
            show_error(f"SWD 链路 {stale:.0f} 秒无响应（请拔插 DAPLink 后重开窗口）")
        if deadline is not None and time.monotonic() >= deadline:
            pump.stop()
            root.destroy()
            return
        root.after(30, tick)

    def close() -> None:
        pump.stop()
        root.destroy()

    root.protocol("WM_DELETE_WINDOW", close)
    root.after(1, tick)
    try:
        root.mainloop()
    finally:
        pump.stop()
    if frames:
        print(f"closed after {frames} frames "
              f"({frames / (time.perf_counter() - window_start):.1f} fps)",
              flush=True)
    return 0


def install_resume_guard(target, session):
    """Return a cleanup that resumes the core no matter how the viewer ends.

    A SWD halt outlives the process that requested it: if Python dies between
    halt and resume, the firmware stays frozen -- the screen keeps its last
    picture, the matrix scanner never runs and the keypad looks dead until the
    board is reset. Signal handlers plus atexit cover Ctrl+C, console close and
    a graceful taskkill; d991.ps1 live-screen adds a reset/go fallback for the
    cases where this process is killed outright.
    """
    done = {"flag": False}

    def restore() -> None:
        if done["flag"]:
            return
        done["flag"] = True
        try:
            resume_target(target)
        except Exception:
            pass
        try:
            session.close()
        except Exception:
            pass

    atexit.register(restore)
    for name in ("SIGINT", "SIGTERM", "SIGBREAK"):
        number = getattr(signal, name, None)
        if number is None:
            continue

        def handler(signum, frame):
            restore()
            raise SystemExit(1)

        try:
            signal.signal(number, handler)
        except (ValueError, OSError):
            pass
    return restore


def main() -> int:
    uid, target_name, frequency, default_elf = default_arg_values()
    parser = argparse.ArgumentParser(
        description="Live D991 screen mirror over SWD (no LCD panel needed)")
    parser.add_argument("--elf", type=pathlib.Path, default=default_elf)
    parser.add_argument("--uid", default=uid)
    parser.add_argument("--frequency", type=int, default=frequency,
                        help="SWD clock in Hz (default: 10000000)")
    parser.add_argument("--scale", type=int, default=4,
                        help="integer pixel scale (default: 4 -> 768x256)")
    parser.add_argument("--duration", type=float, default=0.0,
                        help="close the window after this many seconds")
    parser.add_argument("--interval-ms", type=float, default=50.0,
                        help="pause between frames; the core is halted only "
                             "for the transfer itself (default: 50)")
    parser.add_argument("--frames", type=int, default=0,
                        help="headless: save N frames instead of opening a window")
    parser.add_argument("--out", type=pathlib.Path,
                        default=pathlib.Path(__file__).parents[1] / "tmp/swd_live")
    args = parser.parse_args()
    if not 1 <= args.scale <= 8:
        parser.error("--scale must be within 1..8")
    if args.interval_ms < 0:
        parser.error("--interval-ms must not be negative")

    symbols = read_elf_symbols(args.elf)
    if LCD_BASE_NAME not in symbols:
        raise RuntimeError(f"missing ELF symbol: {LCD_BASE_NAME}")
    lcd_base = symbols[LCD_BASE_NAME]

    print(f"SWD: opening probe {args.uid} at {args.frequency} Hz", flush=True)
    session, target = open_session(args.uid, args.frequency, target_name)
    restore = install_resume_guard(target, session)
    try:
        # Verify the struct offset against the firmware's own state before
        # trusting it for pixel data: a drifted layout would silently produce
        # a plausible-looking but wrong image.
        initialized = read_coherent(
            target, lcd_base + LCD_INITIALIZED_OFFSET, 1)[0]
        if initialized != 1:
            print(f"WARNING: d991_lcd_t.initialized={initialized} at offset "
                  f"{LCD_INITIALIZED_OFFSET}; the ELF may not match the "
                  f"programmed image", file=sys.stderr)
        address = lcd_base + LCD_FRAMEBUFFER_OFFSET
        print(f"SWD: framebuffer {address:#010x}; each frame halts the core "
              f"for the transfer", flush=True)
        if args.frames > 0:
            return run_headless(target, address, args.frames, args.out,
                                args.interval_ms)
        return run_window(target, address, args.scale, args.duration,
                          args.interval_ms)
    finally:
        restore()


if __name__ == "__main__":
    raise SystemExit(main())
