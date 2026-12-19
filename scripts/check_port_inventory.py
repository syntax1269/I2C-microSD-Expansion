#!/usr/bin/env python3
"""Check that every manifest port is listed in the port inventories."""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DISPLAY = {
    "arduino": "Arduino",
    "circuitpython": "CircuitPython",
    "qwiic_py": "Qwiic",
    "micropython": "MicroPython",
    "esp_idf": "ESP-IDF",
    "zephyr": "Zephyr",
    "esphome": "ESPHome",
}
VALIDATORS = {
    "arduino": "validate-arduino",
    "circuitpython": "validate-circuitpython",
    "qwiic_py": "validate-qwiic",
    "micropython": "validate-micropython",
    "esp_idf": "validate-esp-idf",
    "zephyr": "validate-zephyr",
    "esphome": "validate-esphome",
}
DOCUMENTS = ("README.md", "docs/index.md", "docs/compatibility.md", "protocol/conformance.md")


def check_inventory(root: Path) -> list[str]:
    import json

    try:
        manifest = json.loads((root / "ports.json").read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        return [f"ports.json: cannot read manifest: {exc}"]
    ports = manifest.get("ports")
    if not isinstance(ports, dict) or not ports:
        return ["ports.json: no ports object"]
    errors: list[str] = []
    doc_texts = {}
    for name in DOCUMENTS:
        path = root / name
        if not path.is_file():
            errors.append(f"{name}: file missing")
            continue
        doc_texts[name] = path.read_text(encoding="utf-8")
    for key, info in ports.items():
        directory = str(info.get("directory", ""))
        display = DISPLAY.get(key, key)
        for name, text in doc_texts.items():
            if directory and directory in text:
                continue
            if re.search(rf"\b{re.escape(display)}\b", text):
                continue
            errors.append(f"{name}: port {key} ({display}/{directory}) is not listed")
    workflow = root / ".github" / "workflows" / "publish-port.yml"
    if not workflow.is_file():
        errors.append(".github/workflows/publish-port.yml: file missing")
    else:
        text = workflow.read_text(encoding="utf-8")
        for key in ports:
            job = VALIDATORS.get(key)
            if job and not re.search(rf"(?m)^  {re.escape(job)}:\s*$", text):
                errors.append(f"publish-port.yml: validation job {job} is missing for {key}")
            if key not in text:
                errors.append(f"publish-port.yml: port key {key} is missing")
    return errors


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", default=str(ROOT), help="public repository root")
    args = parser.parse_args(argv)
    errors = check_inventory(Path(args.root).resolve())
    for error in errors:
        print(f"::error::{error}", file=sys.stderr)
    if errors:
        return 1
    print("port inventory check passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
