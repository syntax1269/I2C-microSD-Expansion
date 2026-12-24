#!/usr/bin/env python3
"""Check port manifest features, documentation inventories and peer links."""

from __future__ import annotations

import argparse
import json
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
COMPAT_COLUMNS = {
    "arduino": "Arduino",
    "circuitpython": "CircuitPython",
    "qwiic_py": "Qwiic Python",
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
FEATURES = {
    "async_submit_poll": ("Async submit/poll", "Yes", "No", "Not exposed"),
    "vfs": ("VFS facade", "Yes", "No", "Not exposed"),
    "raw_block": ("Raw block access", "Yes", "No", "Not exposed"),
    "bitbang": ("Bit-bang/NeoPixel", "Yes", "No", "Not exposed"),
    "directory_listing": ("Directory listing", "Yes", "No", "Not exposed"),
    "positioning": ("Positioning (SEEK/TELL/OPEN_RDWR/FILE_SIZE64)", "Yes", "No", "Not exposed"),
    "capability_discovery": ("Capability discovery", "Yes", "No", "Not exposed"),
}
SUBMIT_POLL_MARKERS = {
    "arduino": ("pollOp()",),
    "circuitpython": ("AsyncOp", "poll_op"),
    "qwiic_py": ("AsyncOp", "poll_op"),
    "micropython": ("AsyncOp", "poll_op"),
    "esp_idf": ("pollOp",),
    "zephyr": ("microsdexp_poll_op",),
    "esphome": ("submit_write_file()", "operation_state()"),
}
ALLOWED_VALUES = {"yes": "Yes", "no": "No", "not_exposed": "Not exposed"}
DOCUMENTS = (
    "README.md",
    "docs/index.md",
    "docs/compatibility.md",
    "protocol/conformance.md",
    "docs/validation-evidence.md",
)


def _check_features(ports: dict) -> list[str]:
    errors: list[str] = []
    for key, info in ports.items():
        features = info.get("features")
        if not isinstance(features, dict):
            errors.append(f"ports.json: port {key} has no features object")
            continue
        for feature in FEATURES:
            if feature not in features:
                errors.append(f"ports.json: port {key} is missing feature {feature}")
        for feature, value in features.items():
            if feature not in FEATURES:
                errors.append(f"ports.json: port {key} has unknown feature {feature}")
            elif value not in ALLOWED_VALUES:
                errors.append(
                    f"ports.json: port {key} feature {feature} has invalid value {value!r}"
                )
    return errors


def _check_compatibility(root: Path, ports: dict) -> list[str]:
    path = root / "docs" / "compatibility.md"
    if not path.is_file():
        return ["docs/compatibility.md: file missing"]
    text = path.read_text(encoding="utf-8")
    rows: dict[str, list[str]] = {}
    header: list[str] | None = None
    for line in text.splitlines():
        stripped = line.strip()
        if not stripped.startswith("|") or not stripped.endswith("|"):
            continue
        cells = [cell.strip() for cell in stripped.strip("|").split("|")]
        if cells and cells[0] == "Feature":
            header = cells
            continue
        if header is None or cells[0].startswith("---") or not cells:
            continue
        if len(cells) == len(header):
            rows[cells[0]] = cells
    errors: list[str] = []
    if header is None:
        return ["docs/compatibility.md: feature matrix header missing"]
    column_index = {name: index for index, name in enumerate(header)}
    for key, info in ports.items():
        column = COMPAT_COLUMNS.get(key)
        if column is None or column not in column_index:
            errors.append(f"docs/compatibility.md: column for {key} is missing")
    for feature, (label, *_rest) in FEATURES.items():
        row = rows.get(label)
        if row is None:
            errors.append(f"docs/compatibility.md: feature row {label!r} is missing")
            continue
        for key, info in ports.items():
            column = COMPAT_COLUMNS.get(key)
            if column is None or column not in column_index:
                continue
            index = column_index[column]
            if index >= len(row):
                errors.append(
                    f"docs/compatibility.md: row {label!r} has no cell for {key}"
                )
                continue
            expected_value = info.get("features", {}).get(feature)
            expected = ALLOWED_VALUES.get(expected_value)
            if expected is None:
                errors.append(
                    f"ports.json: port {key} feature {feature} cannot be compared"
                )
            elif row[index] != expected:
                errors.append(
                    f"docs/compatibility.md: {label!r} for {key} is {row[index]!r}; "
                    f"manifest requires {expected!r}"
                )
    return errors


def _check_submit_poll_docs(root: Path, ports: dict) -> list[str]:
    path = root / "README.md"
    if not path.is_file():
        return ["README.md: file missing"]
    rows: dict[str, list[str]] = {}
    header: list[str] | None = None
    for line in path.read_text(encoding="utf-8").splitlines():
        stripped = line.strip()
        if not stripped.startswith("|") or not stripped.endswith("|"):
            if header is not None and rows:
                break
            continue
        cells = [cell.strip() for cell in stripped.strip("|").split("|")]
        if header is None:
            if cells and cells[0] == "Port" and "Non-blocking submit/poll" in cells:
                header = cells
            continue
        if cells[0].startswith("---"):
            continue
        if len(cells) == len(header):
            rows[cells[0]] = cells
    errors: list[str] = []
    if header is None:
        return ["README.md: call-completion table header missing"]
    column_index = {name: index for index, name in enumerate(header)}
    poll_index = column_index["Non-blocking submit/poll"]
    for key, info in ports.items():
        if info.get("features", {}).get("async_submit_poll") != "yes":
            continue
        label = COMPAT_COLUMNS.get(key)
        row = rows.get(label) if label else None
        if row is None or poll_index >= len(row):
            errors.append(f"README.md: non-blocking submit/poll row for {key} is missing")
            continue
        markers = SUBMIT_POLL_MARKERS.get(key)
        if not markers:
            errors.append(f"README.md: non-blocking submit/poll markers for {key} are missing")
            continue
        for marker in markers:
            if marker not in row[poll_index]:
                errors.append(
                    f"README.md: non-blocking submit/poll row for {key} is missing {marker!r}"
                )
    return errors


def check_inventory(root: Path) -> list[str]:
    try:
        manifest = json.loads((root / "ports.json").read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        return [f"ports.json: cannot read manifest: {exc}"]
    ports = manifest.get("ports")
    if not isinstance(ports, dict) or not ports:
        return ["ports.json: no ports object"]
    errors: list[str] = _check_features(ports)
    errors.extend(_check_compatibility(root, ports))
    errors.extend(_check_submit_poll_docs(root, ports))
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
        readme = root / "ports" / directory / "README.md"
        if not readme.is_file():
            errors.append(f"ports/{directory}/README.md: file missing")
            continue
        readme_text = readme.read_text(encoding="utf-8")
        for peer_key, peer_info in ports.items():
            if peer_key == key:
                continue
            repository = str(peer_info.get("repository", "")).strip()
            url = f"https://github.com/{repository}"
            if repository and url not in readme_text:
                errors.append(
                    f"ports/{directory}/README.md: missing peer link {url} "
                    f"for {peer_key}"
                )
        own_repository = str(info.get("repository", "")).strip()
        if own_repository:
            own_url = f"https://github.com/{own_repository}"
            if own_url not in readme_text:
                errors.append(
                    f"ports/{directory}/README.md: missing own docs link {own_url}"
                )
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
