#!/usr/bin/env python3
"""Check repository URLs against the manifest's canonical slugs."""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
UMBRELLA = "syntax1269/I2C-microSD-Expansion"
METADATA_FILES = {
    "arduino": ("ports/Arduino/library.properties", "url"),
    "circuitpython": ("ports/CircuitPython/pyproject.toml", "urls"),
    "qwiic_py": ("ports/qwiic_Py/setup.py", "project_urls"),
    "micropython": ("ports/MicroPython/setup.py", "project_urls"),
    "esp_idf": ("ports/ESP-IDF/i2c_microsd_expansion/idf_component.yml", "url"),
    "zephyr": ("ports/Zephyr/README.md", "source"),
    "esphome": ("ports/ESPHome/README.md", "external_components"),
}
STALE_RE = re.compile(r"syntax1269/(I2C[-_]microSD[-_]Expansion[A-Za-z0-9_-]*)")


def check_urls(root: Path) -> list[str]:
    try:
        manifest = json.loads((root / "ports.json").read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        return [f"ports.json: cannot read manifest: {exc}"]
    ports = manifest.get("ports")
    if not isinstance(ports, dict) or not ports:
        return ["ports.json: no ports object"]
    errors: list[str] = []
    canonical = {str(info.get("repository", "")) for info in ports.values()} | {UMBRELLA}

    readme = root / "README.md"
    index = root / "docs" / "index.md"
    for name, path in (("README.md", readme), ("docs/index.md", index)):
        text = path.read_text(encoding="utf-8") if path.is_file() else ""
        for key, info in ports.items():
            repo = str(info.get("repository", ""))
            if f"https://github.com/{repo}" not in text:
                errors.append(f"{name}: missing repository link for {key} ({repo})")
        if f"https://github.com/{UMBRELLA}" not in text:
            errors.append(f"{name}: missing umbrella repository link ({UMBRELLA})")

    for key, info in ports.items():
        repo = str(info.get("repository", ""))
        relpath, kind = METADATA_FILES.get(key, ("", ""))
        path = root / relpath
        if not relpath:
            continue
        if not path.is_file():
            errors.append(f"{relpath}: package metadata file missing")
            continue
        text = path.read_text(encoding="utf-8")
        if repo not in text:
            errors.append(f"{relpath}: missing canonical repository URL for {key} ({repo})")
        if key in ("arduino", "qwiic_py", "micropython", "circuitpython"):
            if UMBRELLA not in text:
                errors.append(f"{relpath}: missing umbrella project URL ({UMBRELLA})")

    export = root / "scripts" / "export_port.py"
    if not export.is_file():
        errors.append("scripts/export_port.py: file missing")
    else:
        text = export.read_text(encoding="utf-8")
        if 'port["repository"]' not in text:
            errors.append("scripts/export_port.py: target repository is not read from ports.json")
    workflow = root / ".github" / "workflows" / "publish-port.yml"
    if not workflow.is_file():
        errors.append(".github/workflows/publish-port.yml: file missing")
    else:
        text = workflow.read_text(encoding="utf-8")
        if "ports.json" not in text or "port['repository']" not in text:
            errors.append("publish-port.yml: repository is not resolved from ports.json")

    scan_roots = [root / "README.md", root / "docs", root / "protocol"]
    scan_roots += [
        p for p in (root / "ports").glob("*/README.md") if p.is_file()
    ] + [
        p for p in (root / "ports").glob("*/docs") if p.is_dir()
    ]
    for base in scan_roots:
        paths = [base] if base.is_file() else [
            p for p in base.rglob("*")
            if p.is_file() and p.suffix.lower() in {".md", ".rst", ".toml", ".py", ".yml", ".yaml", ".properties", ".txt"}
            and p.name != "CHANGELOG.md"
        ]
        for path in paths:
            try:
                text = path.read_text(encoding="utf-8")
            except (OSError, UnicodeDecodeError):
                continue
            for match in STALE_RE.finditer(text):
                slug = match.group(1)
                full = f"syntax1269/{slug}"
                if full not in canonical:
                    errors.append(f"{path.relative_to(root).as_posix()}: stale repository slug {full}")
    return sorted(dict.fromkeys(errors))


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", default=str(ROOT), help="public repository root")
    args = parser.parse_args(argv)
    errors = check_urls(Path(args.root).resolve())
    for error in errors:
        print(f"::error::{error}", file=sys.stderr)
    if errors:
        return 1
    print("repository URL check passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
