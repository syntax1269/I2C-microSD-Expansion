#!/usr/bin/env python3
"""Export one port, or all ports, into clean standalone distribution trees.

The port source in ports/<Port>/ is authoritative. The exported tree contains
only that port, its license and the authoritative protocol page. Build caches,
bytecode, local output and git metadata are excluded.
"""

from __future__ import annotations

import argparse
import json
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "ports.json"
PROTOCOL = ROOT / "protocol" / "Protocol-Reference.md"

IGNORE = shutil.ignore_patterns(
    ".git",
    "__pycache__",
    "*.pyc",
    "*.pyo",
    ".pio",
    ".venv",
    "venv",
    "build",
    "_build",
    "dist",
    "*.egg-info",
)


def load_manifest() -> dict:
    try:
        with MANIFEST.open(encoding="utf-8") as handle:
            manifest = json.load(handle)
    except (OSError, json.JSONDecodeError) as exc:
        raise SystemExit(f"cannot read {MANIFEST}: {exc}") from exc

    ports = manifest.get("ports")
    if not isinstance(ports, dict) or not ports:
        raise SystemExit("ports.json has no ports")
    for key, port in ports.items():
        for field in ("directory", "repository", "version"):
            if not port.get(field):
                raise SystemExit(f"ports.json: {key} is missing {field}")
        if "/" not in port["repository"]:
            raise SystemExit(f"ports.json: {key} repository must be owner/name")
        if not (ROOT / "ports" / port["directory"]).is_dir():
            raise SystemExit(f"ports/{port['directory']} does not exist")
    return manifest


def target_name(port: dict) -> str:
    return port["repository"].split("/", 1)[1]


def export_port(key: str, port: dict, out_root: Path, force: bool) -> Path:
    source = ROOT / "ports" / port["directory"]
    target = out_root / target_name(port)

    if target.exists():
        if not force:
            raise SystemExit(
                f"{target} already exists; remove it or pass --force to rebuild"
            )
        shutil.rmtree(target)

    out_root.mkdir(parents=True, exist_ok=True)
    shutil.copytree(source, target, ignore=IGNORE)

    license_source = ROOT / "LICENSE"
    if license_source.is_file() and not (target / "LICENSE").exists():
        shutil.copy2(license_source, target / "LICENSE")

    wiki = target / "wiki"
    wiki.mkdir(exist_ok=True)
    shutil.copy2(PROTOCOL, wiki / "Protocol-Reference.md")

    files = sum(1 for path in target.rglob("*") if path.is_file())
    print(f"exported {key}: {target} ({files} files, {port['version']})")
    return target


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port", nargs="?", help="manifest key, for example arduino")
    parser.add_argument("--all", action="store_true", help="export every port")
    parser.add_argument("--out", default="dist", help="output directory (default: dist)")
    parser.add_argument("--force", action="store_true", help="replace an existing target")
    parser.add_argument("--list", action="store_true", help="list manifest ports")
    args = parser.parse_args()

    manifest = load_manifest()
    ports = manifest["ports"]

    if args.list:
        for key, port in ports.items():
            # tag_prefix is the manual umbrella tag from the release procedure §9
            # (ports/<Port>/v<version>); print it so the manifest field is read by
            # tooling instead of drifting.
            print(f"{key:14} {port['directory']:14} {port['version']:8} "
                  f"{port['tag_prefix'] + port['version']:22} {port['repository']}")
        return 0

    if args.all and args.port:
        parser.error("pass either a port or --all, not both")
    if not args.all and not args.port:
        parser.error("pass a port key or --all")

    if not PROTOCOL.is_file():
        raise SystemExit(f"missing authoritative protocol: {PROTOCOL}")

    out_root = (ROOT / args.out).resolve() if not Path(args.out).is_absolute() else Path(args.out)
    if args.all:
        for key, port in ports.items():
            export_port(key, port, out_root, args.force)
        return 0

    if args.port not in ports:
        parser.error(f"unknown port {args.port!r}; choose from {', '.join(ports)}")
    export_port(args.port, ports[args.port], out_root, args.force)
    return 0


if __name__ == "__main__":
    sys.exit(main())
