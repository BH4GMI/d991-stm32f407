"""Check a CMSIS-DAP probe over USB without relying on pyOCD's timeouts.

pyOCD's hidapi backend calls read() with no timeout, so a probe whose firmware
stopped answering (interrupt pipes dead while the USB control stage still
answers descriptor requests) blocks `pyocd list` forever.  This checker sends
the same DAP_Info request with an explicit timeout and reports one of three
states per probe:

  ok       -- answers DAP_Info, safe to use
  wedged   -- enumerated, control transfers work, interrupt write fails or no
              reply: firmware hung, needs a physical USB replug
  none     -- nothing found

Usage:  python tools/check_daplink.py [--json]
Exit:   0 one or more usable probes, 1 no usable probe, 2 argument error.
"""

import json
import sys

# A CMSIS-DAP v1 probe is identified by its vendor-defined HID collection
# (usage page 0xFF00, usage 0x01), not by VID/PID: reflashed probes change
# identity (the dap42 port on this board reports 0x1209/0xDA42), and a fixed
# table silently ignores them.  KNOWN_IDS stays as a fallback for probes whose
# descriptors omit the usage page.
KNOWN_IDS = (
    (0xC251, 0xF001),
    (0x0D28, 0x0204),
    (0x1A86, 0x8012),
    (0x1209, 0x0001),
    (0x1209, 0xDA42),
)
CMSIS_DAP_USAGE_PAGE = 0xFF00
CMSIS_DAP_USAGE = 0x01
REPORT_SIZE = 64
READ_TIMEOUT_MS = 2000
DAP_INFO_VENDOR = 0x01


def is_cmsis_dap(device) -> bool:
    """True for a CMSIS-DAP v1 probe (capability plus CMSIS-DAP naming).

    The usage page alone is not enough: the Goodix fingerprint reader on this
    laptop also exposes a vendor-defined (0xFF00) collection and would be
    reported as a wedged probe.  A real probe always names itself CMSIS-DAP in
    its product or manufacturer string, including while its firmware is hung
    (those strings come from the USB control stage, which keeps answering).
    """
    if (device["vendor_id"], device["product_id"]) in KNOWN_IDS:
        return True
    usage_page = int(device.get("usage_page") or 0)
    usage = int(device.get("usage") or 0)
    if usage_page != CMSIS_DAP_USAGE_PAGE:
        return False
    if usage not in (CMSIS_DAP_USAGE, 0x00):
        return False
    product = (device.get("product_string") or "").upper()
    manufacturer = (device.get("manufacturer_string") or "").upper()
    return "CMSIS-DAP" in product or "CMSIS-DAP" in manufacturer


def probe_state(device) -> dict:
    import hid

    entry = {
        "vid": f"0x{device['vendor_id']:04X}",
        "pid": f"0x{device['product_id']:04X}",
        "serial": device.get("serial_number") or "",
        "path": device["path"].decode(errors="replace"),
        "state": "wedged",
        "detail": "",
    }
    handle = hid.device()
    try:
        handle.open_path(device["path"])
    except Exception as exc:  # noqa: BLE001
        entry["detail"] = f"open failed: {exc}"
        return entry
    try:
        # Control transfers still answer on a hung probe; they prove the device
        # is alive on USB and give the user something to identify it by.
        try:
            entry["manufacturer"] = handle.get_manufacturer_string() or ""
            entry["product"] = handle.get_product_string() or ""
        except Exception:  # noqa: BLE001
            entry["manufacturer"] = entry.get("manufacturer", "")
            entry["product"] = entry.get("product", "")
        packet = [0x00, 0x00, DAP_INFO_VENDOR] + [0x00] * (REPORT_SIZE - 3)
        written = handle.write(packet)
        if written < 0:
            entry["detail"] = "interrupt OUT write rejected (endpoint dead), needs USB replug"
            return entry
        reply = handle.read(REPORT_SIZE, READ_TIMEOUT_MS)
        if reply:
            entry["state"] = "ok"
            entry["detail"] = f"DAP_Info answered ({len(reply)} bytes)"
        else:
            entry["detail"] = f"no DAP_Info reply within {READ_TIMEOUT_MS} ms, needs USB replug"
        return entry
    except Exception as exc:  # noqa: BLE001
        entry["detail"] = f"error: {exc}"
        return entry
    finally:
        try:
            handle.close()
        except Exception:  # noqa: BLE001
            pass


def main() -> int:
    if len(sys.argv) > 1 and sys.argv[1] not in ("--json", "-"):
        print("usage: python tools/check_daplink.py [--json]", file=sys.stderr)
        return 2
    as_json = len(sys.argv) > 1

    try:
        import hid
    except Exception as exc:  # noqa: BLE001
        print(f"hidapi bindings missing: {exc}", file=sys.stderr)
        return 1

    candidates = [d for d in hid.enumerate() if is_cmsis_dap(d)]
    probes = [probe_state(d) for d in candidates]
    usable = [p for p in probes if p["state"] == "ok"]

    if as_json:
        print(json.dumps({"probes": probes, "usable": len(usable)}))
    else:
        if not probes:
            print("no CMSIS-DAP probe found on USB")
        for probe in probes:
            name = probe.get("product") or "?"
            serial = probe["serial"] or "?"
            print(f"{probe['state']:7s} {probe['vid']}:{probe['pid']} "
                  f"{name} serial={serial} - {probe['detail']}")
        if usable:
            print(f"usable probes: {len(usable)}")
        elif probes:
            print("all probes unusable: unplug the DAPLink USB cable, wait 2 s, "
                  "plug it back in (software cannot reset a hung probe)")
    return 0 if usable else 1


if __name__ == "__main__":
    sys.exit(main())
