#!/usr/bin/env python3
"""Build a valid D991PRG1 package containing a video resource stream."""

from __future__ import annotations

import argparse
import struct
import zlib
from pathlib import Path


HEADER = 64
MAX_NAME = 32
PERMISSION_RESOURCE_READ = 0x0008
PERMISSION_DRAW = 0x0002
PERMISSION_INPUT = 0x0004
PERMISSION_CLOCK = 0x0040
VIDEO_MAGIC = b"D991VID1"
VIDEO_WIDTH = 192
VIDEO_HEIGHT = 63
VIDEO_FRAME_BYTES = (VIDEO_WIDTH * VIDEO_HEIGHT + 7) // 8
VIDEO_HEADER_SIZE = 32


def crc32(data: bytes) -> int:
    crc = 0xffffffff
    for value in data:
        crc ^= value
        for _ in range(8):
            crc = (crc >> 1) ^ (0xedb88320 if crc & 1 else 0)
    return (~crc) & 0xffffffff


def put16(buf: bytearray, offset: int, value: int) -> None:
    struct.pack_into("<H", buf, offset, value)


def put32(buf: bytearray, offset: int, value: int) -> None:
    struct.pack_into("<I", buf, offset, value)


def validate_resource(resource: bytes) -> None:
    if len(resource) < VIDEO_HEADER_SIZE or resource[:8] != VIDEO_MAGIC:
        raise ValueError("resource header is not D991VID1")
    width, height, fps, frame_count, encoded_bytes, raw_bytes, expected_crc = \
        struct.unpack_from("<HHIIIII", resource, 8)
    index_end = VIDEO_HEADER_SIZE + frame_count * 4
    if (width != VIDEO_WIDTH or height != VIDEO_HEIGHT or fps == 0 or
            frame_count == 0 or raw_bytes != frame_count * VIDEO_FRAME_BYTES or
            encoded_bytes != len(resource) - index_end or index_end > len(resource) or
            zlib.crc32(resource[index_end:]) & 0xffffffff != expected_crc):
        raise ValueError("resource header bounds or CRC are invalid")
    for index in range(frame_count):
        offset = struct.unpack_from("<I", resource, VIDEO_HEADER_SIZE + index * 4)[0]
        if offset + 2 > encoded_bytes:
            raise ValueError(f"frame {index} offset is out of range")
        length = struct.unpack_from("<H", resource, index_end + offset)[0]
        if length > 4094 or offset + 2 + length > encoded_bytes:
            raise ValueError(f"frame {index} RLE record is out of range")
        cursor = index_end + offset + 2
        end = cursor + length
        output = 0
        while cursor < end:
            count = resource[cursor]
            if count == 0 or cursor + 2 > end or output + count > VIDEO_FRAME_BYTES:
                raise ValueError(f"frame {index} RLE data is invalid")
            output += count
            cursor += 2
        if cursor != end or output != VIDEO_FRAME_BYTES:
            raise ValueError(f"frame {index} does not expand to one frame")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("resource", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    resource = args.resource.read_bytes()
    validate_resource(resource)
    name = "Video Player".encode("utf-8")
    # Valid ABI-1 program body. Native video playback syscall will replace
    # this entry point when the firmware-side video service is added.
    code = bytes((0x00,))
    name_offset = HEADER + len(code)
    resource_offset = name_offset + len(name)
    total = resource_offset + len(resource)
    package = bytearray(total)
    package[:8] = b"D991PRG1"
    put16(package, 8, 1)
    put16(package, 10, HEADER)
    put32(package, 12, total)
    put32(package, 16, 0x56494430)  # VID0
    put16(package, 20, 1)
    put16(package, 22, PERMISSION_RESOURCE_READ | PERMISSION_DRAW |
          PERMISSION_INPUT | PERMISSION_CLOCK)
    put32(package, 24, HEADER)
    put32(package, 28, len(code))
    put32(package, 32, name_offset)
    put16(package, 36, len(name))
    put16(package, 38, 0xffff)
    put32(package, 40, resource_offset)
    put32(package, 44, len(resource))
    put32(package, 52, 4096)
    put16(package, 56, 128)
    put16(package, 58, 32)
    package[HEADER:HEADER + len(code)] = code
    package[name_offset:resource_offset] = name
    package[resource_offset:] = resource
    put32(package, 48, crc32(package[HEADER:]))
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(package)
    print(f"output={args.output} bytes={len(package)} resource={len(resource)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
