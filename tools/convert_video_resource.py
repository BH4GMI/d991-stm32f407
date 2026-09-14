#!/usr/bin/env python3
"""Convert MP4 frames to a compact 192x63 1-bit RLE resource stream."""

from __future__ import annotations

import argparse
import struct
import subprocess
import zlib
from pathlib import Path


WIDTH, HEIGHT = 192, 63
FRAME_BYTES = WIDTH * HEIGHT // 8 + 1


def encode_frame(raw: bytes) -> bytes:
    out = bytearray()
    index = 0
    while index < len(raw):
        value = raw[index]
        run = 1
        while index + run < len(raw) and raw[index + run] == value and run < 255:
            run += 1
        out.extend((run, value))
        index += run
    return bytes(out)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("input", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--ffmpeg", required=True, type=Path)
    parser.add_argument("--threshold", type=int, default=128)
    parser.add_argument("--crop-x", type=int, default=0,
                        help="horizontal crop origin in source pixels")
    parser.add_argument("--crop-width", type=int, default=0,
                        help="horizontal crop width in source pixels; 0 keeps full width")
    parser.add_argument("--frames", type=int, default=0,
                        help="keep only the first N frames; 0 keeps all")
    parser.add_argument("--fps", type=int, default=30)
    parser.add_argument("--start", type=float, default=0.0)
    parser.add_argument("--end", type=float, default=0.0)
    parser.add_argument("--vf", default="", help="override complete scale/crop filter")
    args = parser.parse_args()
    if args.crop_x < 0 or args.crop_width < 0:
        parser.error("crop-x and crop-width must be non-negative")
    if args.crop_width == 0 and args.crop_x != 0:
        parser.error("crop-x requires crop-width")
    source_width = "iw" if args.crop_width == 0 else str(args.crop_width)
    source_height = f"round({source_width}*{HEIGHT}/{WIDTH})"
    # Crop to a centered 192:63 aspect window, optionally removing fixed
    # horizontal source borders, then emit packed 1-bit row-major frames.
    vf = (f"crop={source_width}:{source_height}:{args.crop_x}:"
          f"(ih-{source_height})/2,"
          f"scale={WIDTH}:{HEIGHT}:flags=lanczos,format=gray,"
          f"lut=y='if(gte(val,{args.threshold}),255,0)',format=gray")
    if args.vf:
        vf = args.vf + ",format=gray,lut=y='if(gte(val," + str(args.threshold) + "),255,0)',format=gray"
    command = [str(args.ffmpeg), "-v", "error"]
    if args.start:
        command += ["-ss", str(args.start)]
    command += ["-i", str(args.input)]
    if args.end:
        command += ["-t", str(args.end - args.start)]
    command += ["-vf", vf, "-r", str(args.fps), "-f", "rawvideo", "-pix_fmt", "gray", "-"]
    process = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    frames = bytearray()
    offsets = []
    raw_size = 0
    frame_size = WIDTH * HEIGHT
    while True:
        raw_parts = []
        while sum(len(part) for part in raw_parts) < frame_size:
            part = process.stdout.read(frame_size - sum(len(p) for p in raw_parts))
            if not part:
                break
            raw_parts.append(part)
        raw = b"".join(raw_parts)
        if not raw or (args.frames and len(offsets) >= args.frames):
            break
        if len(raw) != frame_size:
            raise RuntimeError(f"short frame: {len(raw)}")
        packed = bytearray((WIDTH * HEIGHT + 7) // 8)
        for pixel, value in enumerate(raw):
            if value >= args.threshold:
                packed[pixel >> 3] |= 0x80 >> (pixel & 7)
        encoded = encode_frame(bytes(packed))
        offsets.append(len(frames))
        frames.extend(struct.pack("<H", len(encoded)))
        frames.extend(encoded)
        raw_size += len(packed)
    if args.frames and len(offsets) >= args.frames:
        process.terminate()
    stderr = process.stderr.read().decode(errors="replace")
    exit_code = process.wait()
    if exit_code != 0 and not (args.frames and len(offsets) >= args.frames):
        raise RuntimeError(stderr)
    header = struct.pack("<8sHHIIIII", b"D991VID1", WIDTH, HEIGHT,
                         args.fps, len(offsets), len(frames), raw_size,
                         zlib.crc32(frames) & 0xffffffff)
    index = b"".join(struct.pack("<I", value) for value in offsets)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(header + index + frames)
    print(f"frames={len(offsets)} raw_bytes={raw_size} resource_bytes={len(frames)} "
          f"total_bytes={len(header)+len(index)+len(frames)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
