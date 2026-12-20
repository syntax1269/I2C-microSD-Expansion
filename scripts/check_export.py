#!/usr/bin/env python3
"""Check a clean exported distribution tree before publication.

Verifies required product files exist and build, cache, log and repository
artifacts are absent. Exit status: 0 valid, 1 invalid.
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

REQUIRED_COMMON = ("LICENSE", "README.md", "CHANGELOG.md", "wiki/Protocol-Reference.md")
REQUIRED_BY_PORT = {
    "arduino": ("library.properties", "src"),
    "circuitpython": ("pyproject.toml", "i2c_microsd_module"),
    "qwiic_py": ("setup.py", "qwiic_sd_expansion_py.py"),
    "micropython": ("setup.py", "i2c_microsd.py"),
    "esp_idf": ("i2c_microsd_expansion",),
    "zephyr": ("zephyr/module.yml", "src"),
    "esphome": ("components/i2c_microsd_expansion/__init__.py",),
}
FORBIDDEN_DIRS = {
    ".git",
    "__pycache__",
    ".pio",
    ".venv",
    "venv",
    "build",
    "dist",
    "_build",
    "managed_components",
    ".esphome",
}
FORBIDDEN_SUFFIXES = {".pyc", ".pyo", ".log", ".bin", ".elf", ".hex", ".bak", ".orig", ".tmp"}
FORBIDDEN_NAMES = {"sdkconfig", "sdkconfig.old", "dependencies.lock"}


def check_export_tree(tree: Path, port_key: str, version: str) -> list[str]:
    errors: list[str] = []
    if not tree.is_dir():
        return [f"{tree}: exported tree is missing"]
    if port_key not in REQUIRED_BY_PORT:
        return [f"ports.json: unknown port {port_key!r}"]
    for relpath in REQUIRED_COMMON + REQUIRED_BY_PORT[port_key]:
        if not (tree / relpath).exists():
            errors.append(f"{relpath}: required exported path missing")
    for path in sorted(tree.rglob("*")):
        rel = path.relative_to(tree).as_posix()
        if path.is_dir() and path.name in FORBIDDEN_DIRS:
            errors.append(f"{rel}/: forbidden directory in exported tree")
            continue
        if not path.is_file():
            continue
        if path.name in FORBIDDEN_NAMES or (
            path.name.startswith("sdkconfig.") and not path.name.startswith("sdkconfig.defaults")
        ):
            errors.append(f"{rel}: forbidden build artifact in exported tree")
        elif path.suffix.lower() in FORBIDDEN_SUFFIXES:
            errors.append(f"{rel}: forbidden file type in exported tree")
        elif any(part in FORBIDDEN_DIRS for part in rel.split("/")):
            errors.append(f"{rel}: forbidden directory in exported tree")
    return errors


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tree", required=True, help="exported distribution directory")
    parser.add_argument("--port", required=True, help="manifest key")
    parser.add_argument("--version", required=True, help="expected version")
    args = parser.parse_args(argv)
    errors = check_export_tree(Path(args.tree), args.port, args.version)
    for error in errors:
        print(f"::error::{error}", file=sys.stderr)
    if errors:
        return 1
    print(f"export tree check passed for {args.port} {args.version}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
