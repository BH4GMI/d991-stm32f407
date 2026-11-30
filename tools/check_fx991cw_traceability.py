#!/usr/bin/env python3
"""Validate stable fx-991CN CW IDs and their source/test references."""

from __future__ import annotations

import re
import sys
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
LEDGER = ROOT / "docs" / "ui" / "FX991CW_FUNCTIONS.md"
PAGES = ROOT / "docs" / "ui" / "FX991CW_PAGE_REGISTRY.md"
UI_HEADER = ROOT / "driver" / "calculator_ui.h"
TEST_ROOT = ROOT / "driver" / "tests"

ID_PATTERN = re.compile(r"^\|\s*`([FPKNS]-[A-Z0-9-]+)`\s*\|")
TEST_PATTERN = re.compile(r"\b(test_[A-Za-z0-9_]+)\b")
ENUM_PATTERN = re.compile(r"CALCULATOR_UI_SCREEN_([A-Z0-9_]+)")
ERRORS: list[str] = []


def fail(message: str) -> None:
    ERRORS.append(message)
    print(f"CW traceability error: {message}", file=sys.stderr)


def rows_with_ids(path: Path) -> list[tuple[str, list[str], str]]:
    rows: list[tuple[str, list[str], str]] = []
    if not path.is_file():
        fail(f"missing registry: {path.relative_to(ROOT)}")
        return rows
    for line_number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        match = ID_PATTERN.match(line)
        if match:
            cells = [cell.strip() for cell in line.strip().strip("|").split("|")]
            rows.append((match.group(1), cells, f"{path.relative_to(ROOT)}:{line_number}"))
    return rows


def source_text(paths: list[Path]) -> str:
    chunks: list[str] = []
    for path in paths:
        try:
            chunks.append(path.read_text(encoding="utf-8", errors="replace"))
        except OSError as error:
            fail(f"cannot read {path.relative_to(ROOT)}: {error}")
    return "\n".join(chunks)


def main() -> int:
    ledger_rows = rows_with_ids(LEDGER)
    page_rows = rows_with_ids(PAGES)
    all_rows = ledger_rows + page_rows
    seen: dict[str, str] = {}

    for identifier, _, location in all_rows:
        previous = seen.get(identifier)
        if previous is not None:
            fail(f"duplicate ID {identifier}: {previous} and {location}")
        else:
            seen[identifier] = location

    ledger_ids = {identifier for identifier, _, _ in ledger_rows}
    page_ids = {identifier for identifier, _, _ in page_rows}
    required_apps = {
        "F-CALC", "F-STAT", "F-TABLE", "F-EQUATION", "F-INEQUALITY",
        "F-COMPLEX", "F-BASE-N", "F-MATRIX", "F-VECTOR", "F-RATIO",
    }
    missing_apps = sorted(required_apps - ledger_ids)
    if missing_apps:
        fail("missing application feature IDs: " + ", ".join(missing_apps))

    tests = list(TEST_ROOT.rglob("test_*.c"))
    tests.extend((ROOT / "rust" / "crates").rglob("*.rs"))
    test_sources = source_text(tests)
    for identifier, cells, location in ledger_rows:
        if not identifier.startswith("K-"):
            continue
        cell_text = " ".join(cells)
        references = sorted(set(TEST_PATTERN.findall(cell_text)))
        if not references:
            fail(f"{identifier} has no executable test reference ({location})")
            continue
        for reference in references:
            if reference not in test_sources:
                fail(f"{identifier} references missing test {reference} ({location})")

    enum_names = set(ENUM_PATTERN.findall(UI_HEADER.read_text(encoding="utf-8")))
    known_pages = {
        "CALCULATE", "MENU", "SETUP", "SETUP_DETAIL", "STORAGE",
        "STORAGE_PROGRAMS", "MATRIX_TARGET", "MATRIX_DIMENSIONS",
        "MATRIX_EDITOR", "MATRIX_VIEWER", "TUTORIAL", "ADVANCED",
        "VIDEO_FILES", "CATALOG", "CALC_VALUES", "ADVANCED_RESULT",
        "STATISTICS_EDITOR", "VECTOR_TARGET", "VECTOR_DIMENSIONS",
        "VECTOR_EDITOR", "VECTOR_VIEWER", "VECTOR_TARGET_OPTIONS",
        "MATRIX_TARGET_OPTIONS", "RESET", "SETUP_ROOT", "D991_EXTENSIONS",
        "D991_TOOLS", "STATISTICS_TYPE", "EQUATION_TYPE",
        "EQUATION_SOLVE_TARGET", "EQUATION_SIZE", "EQUATION_COEFFICIENTS",
        "INEQUALITY_RELATION", "RATIO_TYPE",
    }
    for identifier, cells, location in page_rows:
        if len(cells) < 3:
            fail(f"malformed page row {identifier} ({location})")
            continue
        mapping = cells[1]
        for candidate in re.findall(r"\b[A-Z][A-Z0-9_]*\b", mapping):
            if candidate in known_pages and candidate not in enum_names:
                fail(f"{identifier} maps to missing UI screen {candidate} ({location})")

    expected_page_count = 50
    if len(page_ids) < expected_page_count:
        fail(f"page registry has {len(page_ids)} IDs; expected at least {expected_page_count}")

    if len(seen) == 0:
        fail("no stable IDs found")

    # Keep diagnostics quiet on success; ID counts make accidental registry loss visible.
    counts = {prefix: sum(identifier.startswith(prefix + "-") for identifier in seen)
              for prefix in ("F", "P", "K", "N", "S")}
    if any(count == 0 for count in counts.values()):
        fail("one or more ID namespaces have no entries")
    if ERRORS:
        return 1
    print("CW traceability OK: " + ", ".join(
        f"{prefix}={counts[prefix]}" for prefix in ("F", "P", "K", "N", "S")))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
