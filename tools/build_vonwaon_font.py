#!/usr/bin/env python3
"""Build the fixed-record D991 font file from Vonwaon Bitmap 12px."""

import argparse
import struct
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont


def cmap_codepoints(data: bytes) -> set[int]:
    num_tables = struct.unpack_from(">H", data, 4)[0]
    cmap_offset = None
    for index in range(num_tables):
        offset = 12 + index * 16
        tag, _, table_offset, _ = struct.unpack_from(">4sIII", data, offset)
        if tag == b"cmap":
            cmap_offset = table_offset
            break
    if cmap_offset is None:
        raise ValueError("font has no cmap table")

    count = struct.unpack_from(">H", data, cmap_offset + 2)[0]
    points: set[int] = set()
    seen: set[int] = set()
    for index in range(count):
        record = cmap_offset + 4 + index * 8
        sub_offset = cmap_offset + struct.unpack_from(">I", data, record + 4)[0]
        if sub_offset in seen:
            continue
        seen.add(sub_offset)
        fmt = struct.unpack_from(">H", data, sub_offset)[0]
        if fmt == 4:
            seg_count = struct.unpack_from(">H", data, sub_offset + 6)[0] // 2
            end_base = sub_offset + 14
            start_base = end_base + seg_count * 2 + 2
            delta_base = start_base + seg_count * 2
            range_base = delta_base + seg_count * 2
            for seg in range(seg_count):
                end = struct.unpack_from(">H", data, end_base + seg * 2)[0]
                start = struct.unpack_from(">H", data, start_base + seg * 2)[0]
                delta = struct.unpack_from(">h", data, delta_base + seg * 2)[0]
                range_offset = struct.unpack_from(">H", data, range_base + seg * 2)[0]
                for codepoint in range(start, min(end, 0xFFFE) + 1):
                    if range_offset == 0:
                        glyph = (codepoint + delta) & 0xFFFF
                    else:
                        glyph_offset = range_base + seg * 2 + range_offset + (codepoint - start) * 2
                        glyph = struct.unpack_from(">H", data, glyph_offset)[0]
                        if glyph:
                            glyph = (glyph + delta) & 0xFFFF
                    if glyph:
                        points.add(codepoint)
        elif fmt == 12:
            groups = struct.unpack_from(">I", data, sub_offset + 12)[0]
            for group in range(groups):
                start, end, glyph = struct.unpack_from(">III", data, sub_offset + 16 + group * 12)
                if glyph:
                    points.update(range(start, min(end, 0x10FFFF) + 1))
    return points


def render(font: ImageFont.FreeTypeFont, codepoint: int) -> bytes:
    image = Image.new("1", (12, 12), 0)
    ImageDraw.Draw(image).text((0, 0), chr(codepoint), font=font, fill=1, anchor="lt")
    packed = bytearray()
    for y in range(12):
        row = 0
        for x in range(12):
            if image.getpixel((x, y)):
                row |= 0x8000 >> x
        packed.extend(struct.pack(">H", row))
    return bytes(packed)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("input", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()

    data = args.input.read_bytes()
    points = sorted(cp for cp in cmap_codepoints(data) if cp <= 0x10FFFF)
    font = ImageFont.truetype(str(args.input), 12)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("wb") as output:
        output.write(struct.pack("<4sHBBHHI", b"VWF1", 1, 12, 12, 28, 0, len(points)))
        for codepoint in points:
            output.write(struct.pack("<I", codepoint))
            output.write(render(font, codepoint))
    print(f"wrote {len(points)} glyphs to {args.output}")


if __name__ == "__main__":
    main()
