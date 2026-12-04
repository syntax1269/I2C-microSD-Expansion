#!/usr/bin/env python3
"""Copy the authoritative protocol page into each port's wiki, or check drift."""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "ports.json"
SOURCE = ROOT / "protocol" / "Protocol-Reference.md"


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

    if drifted:
        print(
            "protocol copies are stale; run python scripts/sync_protocol.py",
            file=sys.stderr,
        )
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
