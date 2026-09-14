#!/usr/bin/env python3
"""Count on-pixels of D991 framebuffer dumps and fit the contrast/volume map.

The IST3020 DDRAM stores 1 bit per pixel (1 = on/black, 0 = off/white).
Framebuffer layout is column-major per page:

    byte index = (y >> 3) * 192 + x      (x in [0,192), y in [0,64))
    bit        = 1 << (y & 7)

so the on-pixel count of a 1536-byte dump is simply the popcount of every
byte.  Given two calibration points (dark-count -> target volume) the tool
fits the linear map

    V(D) = V_calc + k * (D - D_calc),    k = (V_menu - V_calc) / (D_menu - D_calc)

and reports "k" as the influence of one additional on-pixel in volume steps.
"""

import argparse
import sys

WIDTH = 192
PAGES = 8
SIZE = WIDTH * PAGES  # 1536
TOTAL_PIXELS = WIDTH * PAGES * 8  # 12288


def on_pixel_count(data):
    if len(data) != SIZE:
        raise SystemExit(
            f"framebuffer dump must be {SIZE} bytes, got {len(data)}")
    return sum(b.bit_count() for b in data)


def histogram(data):
    """Count of on-pixels per page (8-pixel horizontal band) and per column."""
    pages = [0] * PAGES
    cols = [0] * WIDTH
    for page in range(PAGES):
        for col in range(WIDTH):
            b = data[page * WIDTH + col]
            n = b.bit_count()
            pages[page] += n
            cols[col] += n
    return pages, cols


def describe(path, data):
    total = on_pixel_count(data)
    pages, cols = histogram(data)
    print(f"  {path}:")
    print(f"    on-pixels      = {total} / {TOTAL_PIXELS}")
    print(f"    dark ratio     = {100.0 * total / TOTAL_PIXELS:.3f}%")
    print(f"    per-page       = " +
          " ".join(f"{n:5d}" for n in pages))
    print(f"    column min/max = {min(cols)} / {max(cols)}")
    return total


def fit(d_calc, v_calc, d_menu, v_menu):
    if d_menu == d_calc:
        raise SystemExit("the two pages have identical on-pixel counts; "
                         "cannot fit a per-pixel influence")
    k = (v_menu - v_calc) / (d_menu - d_calc)
    intercept = v_calc - k * d_calc  # V(D) = intercept + k * D
    return k, intercept


def main(argv=None):
    ap = argparse.ArgumentParser(
        description="Count on-pixels and fit the D991 contrast/volume map.")
    ap.add_argument("dump", nargs="+",
                    help="one or more 1536-byte framebuffer dump files")
    ap.add_argument("--volumes", metavar="V", nargs="+", type=int,
                    help="target volume (0..63) for each dump, in the same "
                         "order; with exactly two dumps the per-pixel "
                         "influence is fitted")
    args = ap.parse_args(argv)

    data = []
    for path in args.dump:
        with open(path, "rb") as f:
            data.append(f.read())

    print("== on-pixel census ==")
    counts = [describe(p, d) for p, d in zip(args.dump, data)]

    if args.volumes:
        if len(args.volumes) != len(data):
            raise SystemExit("--volumes needs one value per dump")
        print("== calibration ==")
        for p, d, v in zip(args.dump, counts, args.volumes):
            print(f"  {p}: D={d} -> V={v}")
        if len(data) == 2:
            d_calc, d_menu = counts
            v_calc, v_menu = args.volumes
            k, intercept = fit(d_calc, v_calc, d_menu, v_menu)
            print()
            print("== fitted linear model V(D) = intercept + k*D ==")
            print(f"  per-pixel influence k = {k:+.6f} volume steps / on-pixel")
            print(f"  intercept             = {intercept:+.6f}")
            print(f"  V(D) = {v_calc} + {k:.6f} * (D - {d_calc})")
            print(f"  D range covered by calibration: "
                  f"{min(d_calc, d_menu)} .. {max(d_calc, d_menu)}")
            # A few reference rows for sanity.
            print("  reference (D -> clamped V):")
            for D in (0, d_calc, (d_calc + d_menu) // 2, d_menu, TOTAL_PIXELS):
                V = intercept + k * D
                Vc = max(0, min(63, round(V)))
                print(f"    D={D:6d} -> V={V:7.3f} -> {Vc}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
