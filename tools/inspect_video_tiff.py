#!/usr/bin/env python3
"""Inspect the restricted TIFF frame format used by the video export."""

from __future__ import annotations

import pathlib
import struct
import sys


def read_value(data: bytes, typ: int, count: int, raw: bytes) -> object:
    formats = {1: ("B", 1), 2: ("s", 1), 3: ("H", 2), 4: ("I", 4)}
    if typ not in formats:
        return raw.hex()
    fmt, size = formats[typ]
    if count * size <= 4:
        payload = raw[:count * size]
    else:
        offset = struct.unpack_from("<I", raw)[0]
        payload = data[offset:offset + count * size]
    if typ == 2:
        return payload.rstrip(b"\0")
    values = struct.unpack("<" + fmt * count, payload)
    return values[0] if count == 1 else values


def inspect(path: pathlib.Path) -> None:
    data = path.read_bytes()
    if data[:4] != b"II*\0":
        raise ValueError("only little-endian TIFF is supported")
    ifd = struct.unpack_from("<I", data, 4)[0]
    count = struct.unpack_from("<H", data, ifd)[0]
    names = {0x100: "width", 0x101: "height", 0x102: "bits",
             0x103: "compression", 0x106: "photometric",
             0x111: "strip_offset", 0x115: "samples",
             0x116: "rows_per_strip", 0x117: "strip_bytes",
             0x11C: "planar"}
    print(f"file={path} bytes={len(data)} ifd={ifd} entries={count}")
    for index in range(count):
        entry = ifd + 2 + index * 12
        tag, typ, number = struct.unpack_from("<HHI", data, entry)
        value = read_value(data, typ, number, data[entry + 8:entry + 12])
        print(f"{names.get(tag, hex(tag))}={value!r}")
    print("tail=" + data[-32:].hex())
    try:
        from PIL import Image
        image = Image.open(path)
        image.load()
        print(f"decoded={image.size} mode={image.mode} extrema={image.getextrema()}")
    except ImportError:
        print("decoded=unavailable (Pillow is not installed)")


if __name__ == "__main__":
    inspect(pathlib.Path(sys.argv[1]))
