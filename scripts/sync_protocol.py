#!/usr/bin/env python3
"""Copy the protocol page into each port's wiki and llms text into docs/, or check drift."""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "ports.json"
SOURCE = ROOT / "protocol" / "Protocol-Reference.md"
TEXT_COPIES = ("llms.txt", "llms-full.txt")
TEXT_ROOT = ROOT
TEXT_DOCS = ROOT / "docs"


def sync_file(source: Path, destination: Path, label: str, check: bool,
              drifted: list[str]) -> None:
    if not source.is_file():
        raise SystemExit(f"missing documentation text: {source}")
    expected = source.read_bytes()
    current = destination.read_bytes() if destination.is_file() else None
    if current == expected:
        print(f"ok      {label}: {destination.relative_to(ROOT)}")
        return
    if check:
        drifted.append(label)
        print(f"drifted {label}: {destination.relative_to(ROOT)}")
        return
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_bytes(expected)
    print(f"updated {label}: {destination.relative_to(ROOT)}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--check",
        action="store_true",
        help="report drifted copies and exit 1 instead of writing them",
    )
    args = parser.parse_args()

    if not SOURCE.is_file():
        raise SystemExit(f"missing authoritative protocol: {SOURCE}")

    try:
        manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise SystemExit(f"cannot read {MANIFEST}: {exc}") from exc

    expected = SOURCE.read_bytes()
    drifted: list[str] = []

    for key, port in manifest["ports"].items():
        destination = ROOT / "ports" / port["directory"] / "wiki" / "Protocol-Reference.md"
        current = destination.read_bytes() if destination.is_file() else None
        if current == expected:
            print(f"ok      {key}: {destination.relative_to(ROOT)}")
            continue

        if args.check:
            drifted.append(key)
            print(f"drifted {key}: {destination.relative_to(ROOT)}")
            continue

        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_bytes(expected)
        print(f"updated {key}: {destination.relative_to(ROOT)}")

    for name in TEXT_COPIES:
        sync_file(TEXT_ROOT / name, TEXT_DOCS / name, name, args.check, drifted)

    if drifted:
        print(
            "protocol or docs text copies are stale; run python scripts/sync_protocol.py",
            file=sys.stderr,
        )
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
