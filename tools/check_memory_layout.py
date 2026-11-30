"""Enforce the F407 main-SRAM reserve from the linker map."""
from pathlib import Path
import re
import sys


def symbol_value(text: str, name: str) -> int:
    match = re.search(
        rf"^\s*0x([0-9a-fA-F]+)\s+{re.escape(name)}\s*=",
        text,
        re.MULTILINE,
    )
    if match is None:
        raise SystemExit(f"linker map is missing {name}")
    return int(match.group(1), 16)


def verify(path: Path, minimum_free: int = 8 * 1024) -> int:
    text = path.read_text(encoding="utf-8", errors="replace")
    stack = symbol_value(text, "_Min_Stack_Size")
    heap = symbol_value(text, "_Min_Heap_Size")
    bss_end = symbol_value(text, "_ebss")
    stack_top = symbol_value(text, "_estack")
    reserved_start = (bss_end + 7) & ~7
    available = stack_top - reserved_start - heap - stack
    if available < minimum_free:
        raise SystemExit(
            f"main SRAM reserve too small: {available} bytes free after "
            f"{stack} bytes reserved stack and {heap} bytes heap; "
            f"require at least {minimum_free} bytes"
        )
    print(
        f"Main SRAM verified: {available} bytes remain after "
        f"{stack} bytes reserved stack (minimum {minimum_free})."
    )
    ccm = re.search(
        r"^\s*\.ccm_noinit\s+0x([0-9a-fA-F]+)\s+0x([0-9a-fA-F]+)",
        text,
        re.MULTILINE,
    )
    if ccm is None:
        raise SystemExit("linker map is missing .ccm_noinit usage")
    ccm_start = int(ccm.group(1), 16)
    ccm_used = int(ccm.group(2), 16)
    ccm_capacity = 64 * 1024
    if ccm_start != 0x10000000 or ccm_used > ccm_capacity:
        raise SystemExit(
            f"CCM layout invalid: start=0x{ccm_start:08x}, "
            f"used={ccm_used}, capacity={ccm_capacity}"
        )
    ccm_free = ccm_capacity - ccm_used
    minimum_ccm_free = 4 * 1024
    if ccm_free < minimum_ccm_free:
        raise SystemExit(
            f"CCM workspace reserve too small: {ccm_free} bytes free; "
            f"require at least {minimum_ccm_free} bytes"
        )
    # 2026-11 退出 FreeRTOS 后固件只有一条主栈(_Min_Stack_Size)。仍然出现
    # 任务栈段就说明旧的任务栈又被链回来,主 SRAM/CCM 的预算结论不成立。
    for pattern, name in (
        (r"^\s*\.bss\.display_stack\.\d+", "Display task stack"),
        (r"^\s*\.ccm_noinit\.native_stack", "Native task stack"),
        (r"^\s*\.bss\.legacy_stack\.\d+", "Legacy task stack"),
    ):
        if re.search(pattern, text, re.MULTILINE) is not None:
            raise SystemExit(
                f"unexpected {name} section: the firmware runs a single "
                "stack now, remove the task stack from the build"
            )
    print(
        "Single-stack verified: no per-task stack sections; the reserved "
        f"{stack} bytes of main SRAM are the only stack."
    )
    print(
        f"CCM verified: {ccm_used} / {ccm_capacity} bytes used, "
        f"{ccm_free} bytes free (minimum workspace reserve "
        f"{minimum_ccm_free})."
    )
    return available


def main() -> int:
    if len(sys.argv) != 2:
        raise SystemExit("usage: check_memory_layout.py <firmware.map>")
    verify(Path(sys.argv[1]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
