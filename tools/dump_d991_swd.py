#!/usr/bin/env python3
"""Dump the running D991 LCD framebuffer and diagnostic state over SWD.

The script uses the ELF symbol table, so it must be paired with the exact ELF
that was programmed. The target is halted only while memory is read, then
resumed (reset only as a fallback) so the UI state survives the dump.
"""

from __future__ import annotations

import argparse
import pathlib
import struct
import sys

from swd_target import (LCD_FRAMEBUFFER_OFFSET, LCD_FRAMEBUFFER_SIZE,
                        LCD_HEIGHT, LCD_WIDTH, default_arg_values,
                        open_session, read_elf_symbols, resume_target)


LCD_FB_SIZE = LCD_FRAMEBUFFER_SIZE
UI_BASE_NAME = "ui"
LCD_BASE_NAME = "lcd"
SCHED_DIAGNOSTICS_NAME = "d991_sched_diagnostics_snapshot"

# calculator_ui_t offsets for the current firmware ABI (verified 2026-11-16
# against D991_F407.elf after the TF removal). The firmware uses the
# arm-none-eabi default enum packing (1-byte enums, 4-byte aligned uint32_t).
# Regenerate with:
#   arm-none-eabi-gcc -mcpu=cortex-m4 -mthumb -fno-common -O1 -fshort-enums ^
#     -I driver -c tmp/ui_offsets_probe.c -o tmp/ui_offsets_probe.o
#   arm-none-eabi-nm -n tmp/ui_offsets_probe.o  (pair addresses with the
#     .rodata contents from arm-none-eabi-objdump -s -j .rodata)
UI_OFF = {
    "screen": (0, "B"), "app": (4, "I"), "pending_action": (8, "B"),
    "expression": (11, "192s"), "result": (2123, "192s"),
    "message": (2315, "192s"), "cursor": (2508, "H"),
    "error_cursor": (2510, "H"), "menu_index": (2512, "I"),
    "app_count": (2516, "I"), "extension_name_buffer": (2536, "32s"),
    "setup_index": (2568, "B"), "frequency_mhz": (2578, "B"),
    "idle_frequency_mhz": (2579, "B"),
    "compute_frequency_mhz": (2580, "B"),
    "frequency_field": (2581, "B"), "contrast": (2582, "B"),
    "shift": (2589, "B"), "result_valid": (2591, "B"),
    "error": (2593, "B"),
    "cursor_visible": (3677, "B"), "display_enabled": (3678, "B"),
    "storage_index": (3679, "B"), "storage_confirm": (3680, "B"),
}

DEBUG_NAMES = [
    "d991_debug_startup_scan_sysclk_mhz",
    "d991_debug_startup_stage", "d991_debug_startup_stage_count",
    "d991_debug_boot_first_frame_ms", "d991_debug_boot_ready_ms",
    "d991_debug_boot_restored_contrast_ms",
    "d991_debug_boot_from_standby",
    "d991_debug_candidate_count", "d991_debug_fat32_count",
    "d991_debug_preferred_valid", "d991_debug_first_valid",
    "d991_debug_mbr_sig", "d991_debug_extended_start",
    "d991_debug_last_boot_sig", "d991_debug_last_bps",
    "d991_debug_last_spc", "d991_debug_last_rsvd",
    "d991_debug_last_fats", "d991_debug_last_fat16",
    "d991_debug_last_fat32", "d991_debug_last_total32",
    "d991_debug_loader_mount_status",
    "d991_debug_loader_accepted_count", "d991_debug_loader_rejected_count",
    "d991_debug_loader_read_calls", "d991_debug_loader_read_fail_count",
    "d991_debug_loader_read_fail_offset", "d991_debug_loader_read_fail_length",
    "d991_debug_loader_read_fread_status", "d991_debug_loader_open_status",
    "d991_debug_tf_format_stage", "d991_debug_tf_format_result",
    "d991_debug_tf_format_mount_result", "d991_debug_tf_format_directory_result",
    "d991_debug_disk_read_calls", "d991_debug_disk_read_io_error",
    "d991_debug_disk_read_io_sector", "d991_debug_disk_read_fail_count",
    "d991_debug_disk_read_fail_sector", "d991_debug_disk_last_sector",
    "d991_debug_disk_last_count", "d991_debug_disk_sequence_index",
    "d991_debug_fat_mirror_fallback", "d991_debug_fat_first_valid",
    "d991_debug_fat_second_valid", "d991_debug_last_start", "d991_debug_last_size",
]
DEBUG_EXTRA_NAMES = [
    "d991_debug_mbr_part_type", "d991_debug_mbr_part_start",
    "d991_debug_mbr_part_size", "d991_debug_disk_sequence_sector",
    "d991_debug_disk_sequence_count",
    "d991_debug_loader_opendir_root", "d991_debug_loader_opendir_data",
    "d991_debug_loader_root_file_count", "d991_debug_loader_root_bin_count",
    "d991_debug_loader_root_has_program_dir", "d991_debug_loader_dir_opens",
    "d991_debug_tf_font_open_status", "d991_debug_tf_font_glyph_count",
    "d991_debug_tf_font_read_failures", "d991_debug_extension_key_events",
    "d991_debug_extension_key_last", "d991_debug_extension_queue_head",
    "d991_debug_extension_queue_tail",
    "d991_debug_matrix_events", "d991_debug_matrix_pressed_events",
    "d991_debug_matrix_last", "d991_debug_matrix_last_ms",
    "d991_debug_input_queue_depth_max", "d991_debug_input_queue_dropped",
    "d991_debug_input_event_latency_max_ms",
    "d991_debug_native_poll_max_ms",
    "d991_debug_control_plot_hud_count", "d991_debug_control_plot_badge_count",
    "d991_debug_extension_poll_events", "d991_debug_extension_poll_last",
    "d991_debug_extension_slice_ms", "d991_debug_extension_slice_max_ms",
    "d991_debug_extension_slice_count", "d991_debug_extension_present_count",
    "d991_debug_extension_present_ms", "d991_debug_extension_present_max_ms",
    "d991_debug_lcd_refresh_count", "d991_debug_lcd_refresh_last_cycles",
    "d991_debug_lcd_refresh_max_cycles", "d991_debug_lcd_refresh_last_us",
    "d991_debug_lcd_refresh_max_us", "d991_debug_lcd_full_count",
    "d991_debug_lcd_full_last_cycles", "d991_debug_lcd_full_max_cycles",
    "d991_debug_lcd_full_last_us", "d991_debug_lcd_full_max_us",
    "d991_debug_lcd_partial_count",
    "d991_debug_memory_pool_internal_used",
    "d991_debug_memory_pool_internal_high_water",
    "d991_debug_memory_pool_external_used",
    "d991_debug_memory_pool_external_high_water",
    "d991_debug_code_cache_hits", "d991_debug_code_cache_misses",
    "d991_debug_video_frame", "d991_debug_video_attempt",
    "d991_debug_video_stage", "d991_debug_video_read_calls",
    "d991_debug_video_last_offset", "d991_debug_video_last_length",
    "d991_debug_video_last_read_ok", "d991_debug_video_frame_offset",
    "d991_debug_video_encoded_length", "d991_debug_video_rle_position",
    "d991_debug_video_rle_output",
    "d991_debug_keypad_read_count", "d991_debug_keypad_idle_probe_count",
    "d991_debug_keypad_last_row",
    "d991_debug_keypad_last_columns", "d991_debug_keypad_last_idr",
    "d991_debug_stack_overflow",
]

STATE_NAMES = ["extension_active", "extension_service_faulted",
               "pending_program_valid", "pending_program"]

# The disk layer keeps the selected boot/FAT sectors in RAM while it decides
# whether the volume is usable. Include a short prefix in the dump so a mount
# failure can distinguish an invalid FAT header from a transport read error.
DEBUG_BYTE_ARRAYS = {
    "d991_debug_video_encoded_bytes": 16,
    "d991_debug_fat_sector": 512,
    "d991_debug_fat2_sector": 512,
    "d991_debug_last_boot_sector": 512,
}

DEBUG_STRINGS = {
    "d991_debug_stack_overflow_task": 12,
}

DEBUG_U32_ARRAYS = {
    # CN_PHASE_* order in control_native_internal.h: event, document, layout,
    # draw, blit, present, root_setup, samples. Nested phases are inclusive.
    "d991_debug_control_phase_last_ms": 8,
    "d991_debug_control_phase_max_ms": 8,
    "d991_debug_memory_pool_owner_internal": 6,
    "d991_debug_memory_pool_owner_external": 6,
    "d991_debug_memory_pool_owner_allocations": 6,
}


def c_string(data: bytes) -> str:
    return data.split(b"\0", 1)[0].decode("utf-8", errors="replace")


def write_bmp(path: pathlib.Path, framebuffer: bytes) -> None:
    # 1bpp BMP, top row first. LCD bytes are page-major, least-significant bit
    # at the top of each 8-pixel page.
    row_bytes = (LCD_WIDTH + 7) // 8
    stride = (row_bytes + 3) & ~3
    pixels = bytearray(stride * LCD_HEIGHT)
    for y in range(LCD_HEIGHT):
        out = (LCD_HEIGHT - 1 - y) * stride
        for x in range(LCD_WIDTH):
            if framebuffer[(y // 8) * LCD_WIDTH + x] & (1 << (y & 7)):
                pixels[out + x // 8] |= 0x80 >> (x & 7)
    palette = b"\xFF\xFF\xFF\x00" + b"\x00\x00\x00\x00"
    offset = 14 + 40 + len(palette)
    header = struct.pack("<2sIHHI", b"BM", offset + len(pixels), 0, 0, offset)
    dib = struct.pack("<IIIHHIIIIII", 40, LCD_WIDTH, LCD_HEIGHT, 1, 1,
                      0, len(pixels), 2835, 2835, 2, 0)
    path.write_bytes(header + dib + palette + pixels)


def read_u32(target, address: int) -> int:
    return struct.unpack("<I", bytes(target.read_memory_block8(address, 4)))[0]


def main() -> int:
    uid, target_name, frequency, default_elf = default_arg_values()
    parser = argparse.ArgumentParser()
    parser.add_argument("--elf", type=pathlib.Path, default=default_elf)
    parser.add_argument("--out", type=pathlib.Path,
                        default=pathlib.Path(__file__).parents[1] / "tmp/swd_dump")
    parser.add_argument("--uid", default=uid)
    parser.add_argument("--frequency", type=int, default=frequency,
                        help="SWD clock in Hz (default: 10000000)")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    sym = read_elf_symbols(args.elf)
    for required in (UI_BASE_NAME, LCD_BASE_NAME):
        if required not in sym:
            raise RuntimeError(f"missing ELF symbol: {required}")

    # Progress lines feed the PowerShell liveness watchdog: each step prints
    # within ~1 s of the previous one on a healthy session, so 2 s of
    # silence reliably means a wedged SWD/USB path.
    print(f"SWD: opening probe {args.uid} at {args.frequency} Hz", flush=True)
    session, target = open_session(args.uid, args.frequency, target_name)
    print("SWD: connected, halting target", flush=True)
    target.halt()
    print("SWD: halted, reading framebuffer", flush=True)
    try:
        ui_base = sym[UI_BASE_NAME]
        lcd_base = sym[LCD_BASE_NAME]
        framebuffer = bytes(target.read_memory_block8(
            lcd_base + LCD_FRAMEBUFFER_OFFSET, LCD_FB_SIZE))
        (args.out / "framebuffer.bin").write_bytes(framebuffer)
        write_bmp(args.out / "framebuffer.bmp", framebuffer)
        ui_raw = bytes(target.read_memory_block8(ui_base, 4960))
        values = {}
        for name, (offset, fmt) in UI_OFF.items():
            size = struct.calcsize("<" + fmt)
            values[name] = struct.unpack("<" + fmt, ui_raw[offset:offset + size])[0]
        if not 1 <= values.get("app_count", 0) <= 30:
            print("WARNING: ui.app_count out of range; the UI_OFF offset "
                  "table is likely stale for this firmware", file=sys.stderr)
        debug = {name: read_u32(target, sym[name]) for name in DEBUG_NAMES + DEBUG_EXTRA_NAMES if name in sym}
        sched = {}
        if SCHED_DIAGNOSTICS_NAME in sym:
            raw = bytes(target.read_memory_block8(sym[SCHED_DIAGNOSTICS_NAME], 28))
            fields = ("tick_count", "stack_free_words", "stack_reserved_words",
                      "stack_used_words", "loop_iterations",
                      "reserved", "scheduler_started")
            sched = dict(zip(fields, struct.unpack("<7I", raw)))
        debug_bytes = {
            name: bytes(target.read_memory_block8(sym[name], length))
            for name, length in DEBUG_BYTE_ARRAYS.items() if name in sym
        }
        debug_strings = {
            name: c_string(bytes(target.read_memory_block8(sym[name], length)))
            for name, length in DEBUG_STRINGS.items() if name in sym
        }
        debug_u32_arrays = {
            name: [read_u32(target, sym[name] + index * 4)
                   for index in range(count)]
            for name, count in DEBUG_U32_ARRAYS.items() if name in sym
        }
        keypad_debug = {}
        if "keypad" in sym:
            # The idle probe added a sixth word to the F407 keypad bus ABI.
            columns_offset = 24 if "d991_debug_keypad_idle_probe_count" in sym else 20
            column_rows = bytes(target.read_memory_block8(sym["keypad"] + columns_offset, 18))
            keypad_debug["stable_columns"] = list(column_rows[:9])
            keypad_debug["candidate_columns"] = list(column_rows[9:])
        print("SWD: state read, reading peripherals and registers", flush=True)
        if "d991_debug_keypad_sampled_rows" in sym:
            keypad_debug["sampled_rows"] = [
                read_u32(target, sym["d991_debug_keypad_sampled_rows"] + row * 4)
                for row in range(9)
            ]
        state = {}
        for name in STATE_NAMES:
            if name in sym:
                state[name] = target.read8(sym[name]) if name.endswith(("active", "faulted", "valid")) else read_u32(target, sym[name])
        if "program_loader" in sym:
            state["program_loader_mounted"] = target.read8(sym["program_loader"])
            state["program_loader_count"] = read_u32(target, sym["program_loader"] + 4)
            state["program_loader_rejected"] = read_u32(target, sym["program_loader"] + 8)
        if "d991_tf_card" in sym:
            state["tf_initialized"] = target.read8(sym["d991_tf_card"] + 24)
            state["tf_block_addressing"] = target.read8(sym["d991_tf_card"] + 25)
            state["tf_sector_count"] = read_u32(target, sym["d991_tf_card"] + 28)
        runtime_vm = read_u32(target, sym["program_runtime"] + 12) if "program_runtime" in sym else 0
        vm = {}
        if runtime_vm:
            for name, offset in {"pc": 372, "last_error": 380,
                                 "stack_count": 384, "call_count": 388}.items():
                vm[name] = read_u32(target, runtime_vm + offset)
            vm["running"] = target.read8(runtime_vm + 392)
        core = {name: target.read_core_register(name) for name in
                ("pc", "lr", "sp", "r0", "r1", "r2", "r3", "r4", "r5", "r6", "r7", "r8", "r9")}
        faults = {"cfsr": target.read32(0xE000ED28),
                  "hfsr": target.read32(0xE000ED2C),
                  "mmfar": target.read32(0xE000ED34),
                  "bfar": target.read32(0xE000ED38)}
        spi2 = {"cr1": target.read32(0x40003800),
                "cr2": target.read32(0x40003804),
                "sr": target.read32(0x40003808),
                "dr": target.read32(0x4000380C)}
        gpio = {"gpiob_moder": target.read32(0x40020400),
                "gpiob_idr": target.read32(0x40020410),
                "gpiob_odr": target.read32(0x40020414),
                "gpioc_moder": target.read32(0x40020800),
                "gpioc_idr": target.read32(0x40020810),
                "gpioc_odr": target.read32(0x40020814)}
        power = {"rcc_cr": target.read32(0x40023800),
                 "rcc_cfgr": target.read32(0x40023808),
                 "ahb1lpenr": target.read32(0x40023850),
                 "apb1lpenr": target.read32(0x40023860),
                 "systick_load": target.read32(0xE000E014),
                 "flash_optcr": target.read32(0x40023C14)}
        lines = [f"ELF={args.elf}", f"PC=0x{target.read_core_register('pc'):08X}",
                 f"ui=0x{ui_base:08X} lcd=0x{lcd_base:08X} framebuffer=0x{lcd_base + 44:08X}"]
        lines.extend(f"core.{name}=0x{value:08X}" for name, value in core.items())
        lines.extend(f"fault.{name}=0x{value:08X}" for name, value in faults.items())
        lines.extend(f"spi2.{name}=0x{value:08X}" for name, value in spi2.items())
        lines.extend(f"gpio.{name}=0x{value:08X}" for name, value in gpio.items())
        lines.extend(f"power.{name}=0x{value:08X}" for name, value in power.items())
        lines.append(f"power.standby_entry_enabled={(power['flash_optcr'] >> 7) & 1}")
        if "SystemCoreClock" in sym:
            lines.append(f"power.hclk_hz={read_u32(target, sym['SystemCoreClock'])}")
        for name, value in values.items():
            lines.append(f"ui.{name}={c_string(value) if isinstance(value, bytes) else value}")
        lines.append(f"framebuffer_on_pixels={sum(byte.bit_count() for byte in framebuffer)}")
        lines.extend(f"{name}={value}" for name, value in debug.items())
        lines.extend(f"{name}={value}" for name, value in debug_strings.items())
        lines.extend(f"{name}={value}" for name, value in debug_u32_arrays.items())
        for name, value in debug_bytes.items():
            (args.out / f"{name}.bin").write_bytes(value)
        lines.extend(f"{name}_prefix={value[:16].hex()}"
                     for name, value in debug_bytes.items())
        lines.extend(f"keypad.{name}={value}" for name, value in keypad_debug.items())
        lines.extend(f"state.{name}={value}" for name, value in state.items())
        lines.extend(f"sched.{name}={value}" for name, value in sched.items())
        lines.append(f"state.runtime_vm=0x{runtime_vm:08X}")
        lines.extend(f"vm.{name}={value}" for name, value in vm.items())
        (args.out / "diagnostic.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")
        print("\n".join(lines))
        print(f"BMP={args.out / 'framebuffer.bmp'}")
        print("SWD: dump complete, resuming target", flush=True)
    finally:
        # Resume keeps the calculator running with its UI state intact so a
        # dump no longer reboots it back to a blank input line. resume_target
        # still falls back to a controlled reset if the core stays stopped.
        resume_target(target)
        session.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
