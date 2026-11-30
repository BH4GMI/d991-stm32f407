"""Shared SWD target lifecycle helpers."""

from __future__ import annotations

import json
import pathlib
import subprocess
import sys
import time

from pyocd.core.helpers import ConnectHelper
from pyocd.core.target import Target


# A target is "handed back running" when it executes code; a sleeping core
# (WFI idle) counts, a halted or locked-up one does not.
_RUNNING_STATES = (Target.State.RUNNING, Target.State.SLEEPING)


# LCD geometry and the d991_lcd_t layout every SWD reader depends on. The C
# side locks the struct in driver/tests/test_abi_layout.c, so these offsets are
# a contract, not a guess: the bus block is 11 pointers (44 bytes) and is
# followed by two inline framebuffers.
LCD_WIDTH = 192
LCD_HEIGHT = 64
LCD_FRAMEBUFFER_SIZE = LCD_WIDTH * LCD_HEIGHT // 8
LCD_FRAMEBUFFER_OFFSET = 44
# sent_framebuffer_valid, selected, initialized follow the two framebuffers.
LCD_INITIALIZED_OFFSET = LCD_FRAMEBUFFER_OFFSET + 2 * LCD_FRAMEBUFFER_SIZE + 2


# Fallback values, also mirrored in tools/d991_config.json. Paths are
# relative to the workspace root (parent of tools/).
DEFAULT_CONFIG = {
    "uid": "",
    "target": "stm32f407vgtx",
    "frequency_hz": 10000000,
    "elf": "keil_project/gcc_ninja_windows/D991_F407.elf",
}


def load_config() -> dict:
    """Read tools/d991_config.json, falling back to DEFAULT_CONFIG."""
    config = dict(DEFAULT_CONFIG)
    path = pathlib.Path(__file__).with_name("d991_config.json")
    try:
        with path.open("r", encoding="utf-8") as fp:
            data = json.load(fp)
    except (OSError, ValueError):
        return config
    if isinstance(data, dict):
        for key in DEFAULT_CONFIG:
            if data.get(key) is not None:
                config[key] = data[key]
    return config


def default_arg_values() -> tuple[str, str, int, pathlib.Path]:
    """Return (uid, target, frequency_hz, elf_path) for argparse defaults."""
    config = load_config()
    workspace_root = pathlib.Path(__file__).resolve().parents[1]
    return (config["uid"], config["target"], int(config["frequency_hz"]),
            workspace_root / config["elf"])


def read_elf_symbols(elf_path) -> dict[str, int]:
    """Parse `arm-none-eabi-nm -n` output into a name -> address mapping."""
    output = subprocess.run(["arm-none-eabi-nm", "-n", str(elf_path)],
                            check=True, capture_output=True, text=True).stdout
    result: dict[str, int] = {}
    for line in output.splitlines():
        fields = line.split()
        if len(fields) != 3:
            continue
        try:
            result[fields[2]] = int(fields[0], 16)
        except ValueError:
            continue
    return result


def open_session(uid, frequency_hz, target):
    """Attach to the chosen probe and return (session, target)."""
    session = ConnectHelper.session_with_chosen_probe(
        unique_id=uid, target_override=target,
        options={"frequency": frequency_hz, "connect_mode": "attach"})
    session.open()
    return session, session.board.target


def resume_target(target, timeout: float = 0.25) -> bool:
    """Release a temporary halt and recover if the core stayed stopped.

    A core sitting in WFI is asleep, not stopped. pyocd reports that as
    Target.State.SLEEPING and `is_running()` returns False for it, so treating
    it as a failed resume reset a healthy target on nearly every SWD read --
    the calculator rebooted, the keypad appeared dead and the last frame
    vanished. Only a core that is still halted (or locked up) needs the reset
    fallback.
    """
    target.resume()
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if target.get_state() in _RUNNING_STATES:
            return True
        time.sleep(0.01)
    # A failed resume is indistinguishable from a stale halt or a halt-on-fault
    # to the caller. A controlled reset/run is the same recovery as RESET+GO,
    # without requiring the user to press the physical reset button.
    target.reset()
    running = target.get_state() in _RUNNING_STATES
    if not running:
        print("WARNING: SWD target did not enter RUNNING state", file=sys.stderr)
    return running


def reset_target(target) -> bool:
    """Reset the MCU and leave it running after a SWD operation."""
    target.reset()
    running = target.get_state() in _RUNNING_STATES
    if not running:
        # Some probes preserve the halt-on-reset state when the previous SWD
        # poll stopped on a terminal status. Explicitly resume before handing
        # the target back to the user.
        target.resume()
        running = target.get_state() in _RUNNING_STATES
    if not running:
        print("WARNING: SWD target did not enter RUNNING state after reset",
              file=sys.stderr)
    return running
