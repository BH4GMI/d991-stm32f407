"""Compare reviewed CW page images against the host renderer."""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys


# The page set is whatever the renderer writes: the frame list is the UI's own
# page inventory, so a newly added page is baselined the first time it renders
# instead of silently escaping the gate (the old hand-kept list had drifted).


def produced_pages(directory: Path) -> list[str]:
    return sorted(path.name for path in directory.glob("*.bmp"))


def frame_digest(path: Path) -> str:
    """Hash the pixels only, so a header field cannot fake a page change."""
    data = path.read_bytes()
    if data[:2] != b"BM":
        raise ValueError(f"{path} is not a BMP")
    pixel_offset = struct.unpack_from("<I", data, 10)[0]
    return hashlib.sha256(data[pixel_offset:]).hexdigest()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--renderer", type=Path, required=True)
    parser.add_argument("--output-directory", type=Path, required=True)
    parser.add_argument("--baseline", type=Path, required=True)
    parser.add_argument("--update-baseline", action="store_true",
                        help="write the hashes after the page set has been visually reviewed")
    args = parser.parse_args()
    args.output_directory.mkdir(parents=True, exist_ok=True)
    # Start from an empty directory: a stale frame left behind by an older
    # renderer must not satisfy a baseline, and a removed page must show up as
    # a missing baseline entry instead of lingering forever.
    for stale in args.output_directory.glob("*.bmp"):
        stale.unlink()
    subprocess.run([str(args.renderer.resolve())],
                   cwd=args.output_directory.resolve(), check=True)
    produced = produced_pages(args.output_directory)
    if not produced:
        print("renderer wrote no frames", file=sys.stderr)
        return 1
    actual = {name: frame_digest(args.output_directory / name) for name in produced}
    if args.update_baseline:
        args.baseline.write_text(json.dumps(actual, indent=2) + "\n", encoding="utf-8")
        return 0
    expected = json.loads(args.baseline.read_text(encoding="utf-8"))
    unseen = sorted(set(actual) - set(expected))
    absent = sorted(set(expected) - set(actual))
    mismatches = [name for name in actual if name in expected and expected[name] != actual[name]]
    for name in unseen:
        print(f"UI frame has no reviewed baseline: {name}", file=sys.stderr)
    for name in absent:
        print(f"UI frame baseline has no page: {name}", file=sys.stderr)
    for name in mismatches:
        print(f"UI frame differs: {name}", file=sys.stderr)
    if unseen or absent or mismatches:
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
