"""Capture a reproducible fx-991CN CW source and F407 preflight baseline."""

from __future__ import annotations

import hashlib
import json
from datetime import datetime, timezone
from pathlib import Path
import subprocess
import sys


def run(root: Path, *command: str) -> subprocess.CompletedProcess[bytes]:
    return subprocess.run(command, cwd=root, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, check=False)


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def main() -> int:
    root = Path(__file__).resolve().parents[1]
    report_dir = root / "reports" / "fx991cw"
    report_dir.mkdir(parents=True, exist_ok=True)
    log_path = report_dir / "preflight.log"
    manifest_path = report_dir / "baseline.json"

    preflight = run(root, "powershell", "-NoProfile", "-ExecutionPolicy",
                    "Bypass", "-File", str(root / "tools" / "d991.ps1"),
                    "preflight")
    log_path.write_bytes(preflight.stdout)
    if preflight.returncode != 0:
        print(f"Preflight failed; see {log_path}", file=sys.stderr)
        return preflight.returncode

    listing = run(root, "git", "ls-files", "--cached", "--others",
                  "--exclude-standard", "-z")
    if listing.returncode != 0:
        print("Could not enumerate workspace sources", file=sys.stderr)
        return listing.returncode

    excluded_prefixes = (
        "build/", "dist/", "screen_images/", "ui_previews/", "tmp/",
        "rust/target/", "driver/tests/build", "keil_project/gcc_ninja",
        "keil_project/_cube_f4/", "third_party/", "reports/fx991cw/",
        # Runtime/session scratch can appear while Codex is working. It is not
        # source input and would otherwise make a baseline change every turn.
        ".mimosa/", ".codex/", ".agents/",
    )
    sources = []
    for raw_path in listing.stdout.split(b"\0"):
        if not raw_path:
            continue
        relative = raw_path.decode("utf-8", errors="replace").replace("\\", "/")
        if relative.startswith(excluded_prefixes):
            continue
        path = root / relative
        if path.is_file():
            sources.append({"path": relative, "size": path.stat().st_size,
                            "sha256": sha256(path)})

    revision = run(root, "git", "rev-parse", "HEAD")
    status = run(root, "git", "status", "--porcelain=v1")
    artifact_paths = [
        root / "keil_project" / "gcc_ninja_windows" / "D991_F407.elf",
        root / "keil_project" / "gcc_ninja_windows" / "D991_F407.hex",
    ]
    artifacts = []
    for path in artifact_paths:
        if path.is_file():
            artifacts.append({"path": path.relative_to(root).as_posix(),
                              "size": path.stat().st_size,
                              "sha256": sha256(path)})

    log_text = preflight.stdout.decode("utf-8", errors="replace")
    resource_lines = [line.strip() for line in log_text.splitlines()
                      if "SRAM verified:" in line or "CCM verified:" in line]
    manifest = {
        "captured_utc": datetime.now(timezone.utc).isoformat(),
        "git_head": revision.stdout.decode("ascii", errors="replace").strip(),
        "working_tree_status": status.stdout.decode("utf-8", errors="replace").splitlines(),
        "preflight": "passed",
        "resource_report": resource_lines,
        "sources": sources,
        "firmware_artifacts": artifacts,
        "preflight_log": log_path.relative_to(root).as_posix(),
    }
    temporary = manifest_path.with_suffix(".json.tmp")
    temporary.write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n",
                         encoding="utf-8")
    temporary.replace(manifest_path)
    print(f"CW baseline captured: {len(sources)} source files, {len(artifacts)} firmware artifacts")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
