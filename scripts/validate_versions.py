#!/usr/bin/env python3
"""Validate release versions against ports.json and exported trees.

ports.json is the authoritative version manifest. This script checks every
documented version location in the source tree and can validate a clean
exported distribution tree before publication.

Exit status: 0 valid, 1 mismatch or malformed input.
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

try:
    import tomllib
except ModuleNotFoundError:  # pragma: no cover - Python < 3.11
    tomllib = None

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "ports.json"

# key -> (relative metadata path, regex with one version group)
METADATA = {
    "arduino": ("library.properties", r"(?m)^version\s*=\s*(\S+)\s*$"),
    "circuitpython": ("pyproject.toml", None),
    "qwiic_py": ("setup.py", r"(?m)^\s*version\s*=\s*['\"]([^'\"]+)['\"]"),
    "micropython": ("setup.py", r"(?m)^\s*version\s*=\s*['\"]([^'\"]+)['\"]"),
    "esp_idf": (
        "i2c_microsd_expansion/idf_component.yml",
        r'(?m)^version\s*:\s*"?([0-9][^"\s]*)"?',
    ),
}

RUNTIME = {
    "circuitpython": ("i2c_microsd_module/__init__.py", r'__version__\s*=\s*"([^"]+)"'),
    "qwiic_py": ("qwiic_sd_expansion_py.py", r'__version__\s*=\s*["\']([^"\']+)'),
    "micropython": ("i2c_microsd.py", r'__version__\s*=\s*["\']([^"\']+)'),
}

DOC_LABELS = {
    "arduino": "arduino",
    "circuitpython": "circuitpython",
    "qwiic python": "qwiic_py",
    "micropython": "micropython",
    "esp-idf": "esp_idf",
    "zephyr": "zephyr",
    "esphome": "esphome",
}

EVIDENCE_COLUMNS = (
    "Latest physically tested version",
    "Current manifest version",
    "Gap/status",
)
REQUIRED_MANIFEST_FIELDS = ("directory", "repository", "version", "tag_prefix")
CHANGELOG_HEADING = re.compile(r"(?m)^##\s*\[?v?(\d+\.\d+\.\d+)")
IDF_WORKFLOW_TAG = re.compile(r"espressif/idf:v([0-9]+(?:\.[0-9]+)*)")
IDF_VERSION = re.compile(r"[0-9]+(?:\.[0-9]+)*")
IDF_TESTED_MARKER = re.compile(
    r"(?:tested on|Tested version:)\s+ESP-IDF\s+([0-9]+(?:\.[0-9]+)*)", re.I
)
IDF_HOST_README_MARKER = re.compile(
    r"release\s+workflow with ESP-IDF\s+([0-9]+(?:\.[0-9]+)*)"
)
IDF_LLMS_MARKER = re.compile(
    r"tested on\s+(?:ESP-IDF\s+)?([0-9]+(?:\.[0-9]+)*)", re.I
)


def load_manifest(root: Path) -> dict:
    path = root / "ports.json"
    try:
        manifest = json.loads(path.read_text(encoding="utf-8"))
    except OSError as exc:
        raise SystemExit(f"cannot read {path}: {exc}") from exc
    except json.JSONDecodeError as exc:
        raise SystemExit(f"{path} is not valid JSON: {exc}") from exc
    ports = manifest.get("ports")
    if not isinstance(ports, dict) or not ports:
        raise SystemExit(f"{path} has no ports object")
    return manifest


def _toml_version(path: Path) -> tuple[str | None, str | None]:
    if tomllib is None:
        return None, "tomllib is unavailable"
    try:
        data = tomllib.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as exc:
        return None, str(exc)
    project = data.get("project")
    if not isinstance(project, dict):
        return None, "missing [project] table"
    value = project.get("version")
    return (value if isinstance(value, str) else None), None if isinstance(value, str) else "missing project.version"


def _first_match(path: Path, regex: str) -> str | None:
    try:
        text = path.read_text(encoding="utf-8")
    except OSError:
        return None
    match = re.search(regex, text)
    return match.group(1).strip() if match else None


def _all_matches(path: Path, regex: re.Pattern) -> tuple[list[str], str | None]:
    try:
        text = path.read_text(encoding="utf-8")
    except OSError:
        return [], "file missing"
    return [match.group(1) for match in regex.finditer(text)], None


def _marker_errors(
    root: Path, relpath: str, regex: re.Pattern, expected: str
) -> list[str]:
    values, problem = _all_matches(root / relpath, regex)
    if problem or not values:
        return [f"{relpath}: ESP-IDF version marker missing (expected {expected})"]
    return [
        f"{relpath}: ESP-IDF version says {value}, expected {expected}"
        for value in values
        if value != expected
    ]


def _esp_idf_version_errors(root: Path, expected: str) -> list[str]:
    errors: list[str] = []
    checks = (
        (".github/workflows/publish-port.yml", IDF_WORKFLOW_TAG),
        ("ports/ESP-IDF/README.md", IDF_TESTED_MARKER),
        ("ports/ESP-IDF/docs/index.rst", IDF_TESTED_MARKER),
        ("ports/ESP-IDF/tests/host/README.md", IDF_HOST_README_MARKER),
        ("llms.txt", IDF_LLMS_MARKER),
        ("llms-full.txt", IDF_LLMS_MARKER),
    )
    for relpath, regex in checks:
        errors.extend(_marker_errors(root, relpath, regex, expected))
    return errors


def _version_from_metadata(path: Path, key: str) -> tuple[str | None, str | None]:
    if not path.is_file():
        return None, "file missing"
    if key == "circuitpython":
        return _toml_version(path)
    regex = METADATA[key][1]
    assert regex is not None
    value = _first_match(path, regex)
    return (value, None) if value else (None, "field missing")


def _doc_versions(text: str) -> dict[str, str]:
    found: dict[str, str] = {}
    for line in text.splitlines():
        stripped = line.strip()
        if not stripped.startswith("|"):
            continue
        cells = [cell.strip() for cell in stripped.strip("|").split("|")]
        if len(cells) < 3:
            continue
        key = DOC_LABELS.get(cells[0].lower())
        if not key:
            continue
        match = re.fullmatch(r"v?(\d+\.\d+\.\d+)", cells[2])
        if match:
            found[key] = match.group(1)
    return found


def _evidence_rows(text: str) -> tuple[dict[str, dict[str, str]], list[str]]:
    rows: dict[str, dict[str, str]] = {}
    problems: list[str] = []
    header: list[str] | None = None
    in_table = False
    for line in text.splitlines():
        stripped = line.strip()
        if not stripped.startswith("|") or not stripped.endswith("|"):
            if in_table:
                break
            continue
        cells = [cell.strip() for cell in stripped.strip("|").split("|")]
        if header is None:
            if cells and cells[0] == "Port" and "Current manifest version" in cells:
                header = cells
                in_table = True
            continue
        if cells[0].startswith("---"):
            continue
        key = DOC_LABELS.get(cells[0].lower()) if cells else None
        if key is None:
            continue
        if key in rows:
            problems.append(f"duplicate row for {key}")
            continue
        if len(cells) != len(header):
            problems.append(
                f"row for {key} has {len(cells)} cells, expected {len(header)}"
            )
            continue
        rows[key] = dict(zip(header, cells))
    if header is None:
        problems.append("version table header missing")
        return {}, problems
    for column in EVIDENCE_COLUMNS:
        if column not in header:
            problems.append(f"version table column {column!r} is missing")
    return rows, problems


def _validate_manifest_shape(manifest: dict) -> list[str]:
    errors: list[str] = []
    seen_dirs: dict[str, str] = {}
    seen_repos: dict[str, str] = {}
    for key, port in manifest.get("ports", {}).items():
        if not isinstance(port, dict):
            errors.append(f"ports.json: {key} is not an object")
            continue
        for field in REQUIRED_MANIFEST_FIELDS:
            if not port.get(field):
                errors.append(f"ports.json: {key} is missing {field}")
        if key == "esp_idf":
            idf_version = port.get("idf_version")
            if idf_version is None or idf_version == "":
                errors.append("ports.json: esp_idf is missing idf_version")
            elif not isinstance(idf_version, str) or not IDF_VERSION.fullmatch(idf_version):
                errors.append(
                    "ports.json: esp_idf idf_version must be a dotted numeric string"
                )
        directory = port.get("directory")
        repository = port.get("repository")
        if directory:
            if directory in seen_dirs:
                errors.append(
                    f"ports.json: {key} directory duplicates {seen_dirs[directory]} ({directory})"
                )
            seen_dirs[directory] = key
        if repository:
            if repository in seen_repos:
                errors.append(
                    f"ports.json: {key} repository duplicates {seen_repos[repository]} ({repository})"
                )
            seen_repos[repository] = key
        if repository and "/" not in str(repository):
            errors.append(f"ports.json: {key} repository must be owner/name")
        registry = port.get("registry")
        if registry is not None:
            if not isinstance(registry, dict):
                errors.append(f"ports.json: {key} registry is not an object")
            else:
                for field in ("namespace", "component", "directory"):
                    value = registry.get(field)
                    if not isinstance(value, str) or not value.strip():
                        errors.append(f"ports.json: {key} registry is missing {field}")
    return errors


def _registry_component_errors(
    component_dir: Path,
    key: str,
    registry_dir: str,
    label: str,
    port_readme: Path | None = None,
) -> list[str]:
    """Check the license, license file and README of a registry component."""
    errors: list[str] = []
    component_manifest = component_dir / "idf_component.yml"
    if not component_manifest.is_file():
        return [f"ports.json: {key} registry directory {registry_dir} has no idf_component.yml"]
    text = component_manifest.read_text(encoding="utf-8")
    match = re.search(r"(?m)^license\s*:\s*(.*?)\s*$", text)
    value = match.group(1).split("#", 1)[0].strip().strip("\"'") if match else ""
    if not value:
        errors.append(f"{label}: registry component needs a license field")
    if not any((component_dir / name).is_file() for name in ("LICENSE", "LICENSE.txt")):
        errors.append(f"{label}: registry component {registry_dir} has no LICENSE file")
    component_readme = component_dir / "README.md"
    if not component_readme.is_file():
        errors.append(f"{label}: registry component {registry_dir} has no README.md")
    elif port_readme is not None:
        if not port_readme.is_file():
            errors.append(f"{label}: port README.md is missing")
        elif component_readme.read_bytes() != port_readme.read_bytes():
            errors.append(
                f"{label}: registry component {registry_dir} README.md differs from the port README.md"
            )
    return errors


def validate_versions(root: Path, port: str | None = None) -> list[str]:
    """Return mismatch messages for the source tree; empty means valid."""
    manifest = load_manifest(root)
    ports = manifest["ports"]
    if port is not None and port not in ports:
        return [f"ports.json: unknown port {port!r}"]
    errors = _validate_manifest_shape(manifest)
    selected = [port] if port else list(ports)

    for key in selected:
        info = ports[key]
        if key == "esp_idf":
            idf_version = info.get("idf_version")
            if isinstance(idf_version, str) and IDF_VERSION.fullmatch(idf_version):
                errors.extend(_esp_idf_version_errors(root, idf_version))
        expected = info.get("version")
        directory = info.get("directory")
        if not directory or not expected:
            continue
        port_root = root / "ports" / directory

        registry = info.get("registry")
        if isinstance(registry, dict):
            registry_dir = registry.get("directory")
            if isinstance(registry_dir, str) and registry_dir.strip():
                component_dir = port_root / registry_dir
                label = (component_dir / "idf_component.yml").relative_to(root).as_posix()
                errors.extend(
                    _registry_component_errors(
                        component_dir, key, registry_dir, label, port_root / "README.md"
                    )
                )

        spec = METADATA.get(key)
        if spec is not None:
            path = port_root / spec[0]
            found, problem = _version_from_metadata(path, key)
            if problem:
                errors.append(f"{path.relative_to(root).as_posix()}: version {problem}")
            elif found != expected:
                field_name = "project.version" if key == "circuitpython" else "version"
                errors.append(
                    f"{path.relative_to(root).as_posix()}: {field_name} says {found}, expected {expected}"
                )

        runtime = RUNTIME.get(key)
        if runtime is not None:
            path = port_root / runtime[0]
            found = _first_match(path, runtime[1])
            if found is None:
                errors.append(f"{path.relative_to(root).as_posix()}: __version__ missing")
            elif found != expected:
                errors.append(
                    f"{path.relative_to(root).as_posix()}: __version__ says {found}, expected {expected}"
                )

        conf = port_root / "docs" / "conf.py"
        if conf.is_file():
            text = conf.read_text(encoding="utf-8")
            for field_name in ("version", "release"):
                match = re.search(rf"(?m)^{field_name}\s*=\s*['\"]([^'\"]+)['\"]", text)
                found = match.group(1) if match else None
                if found != expected:
                    errors.append(
                        f"{conf.relative_to(root).as_posix()}: {field_name} says {found or 'missing'}, expected {expected}"
                    )

        changelog = port_root / "CHANGELOG.md"
        if not changelog.is_file():
            errors.append(f"{changelog.relative_to(root).as_posix()}: file missing")
        else:
            text = changelog.read_text(encoding="utf-8")[:6000]
            match = CHANGELOG_HEADING.search(text)
            found = match.group(1) if match else None
            if found != expected:
                errors.append(
                    f"{changelog.relative_to(root).as_posix()}: top heading says {found or 'missing'}, expected {expected}"
                )

    for name in ("docs/index.md", "docs/compatibility.md"):
        path = root / name
        if not path.is_file():
            errors.append(f"{name}: file missing")
            continue
        table = _doc_versions(path.read_text(encoding="utf-8"))
        for key in selected:
            info = ports[key]
            expected = info.get("version")
            found = table.get(key)
            if found != expected:
                errors.append(
                    f"{name}: version table row for {key} says {found or 'missing'}, expected {expected}"
                )

    evidence_path = root / "docs" / "validation-evidence.md"
    if not evidence_path.is_file():
        errors.append("docs/validation-evidence.md: file missing")
        return errors
    rows, problems = _evidence_rows(evidence_path.read_text(encoding="utf-8"))
    errors.extend(f"docs/validation-evidence.md: {problem}" for problem in problems)
    for key in selected:
        info = ports[key]
        row = rows.get(key)
        if row is None:
            errors.append(f"docs/validation-evidence.md: missing row for {key}")
            continue
        expected = info.get("version")
        raw_current = row.get("Current manifest version", "")
        current_match = re.fullmatch(r"v?(\d+\.\d+\.\d+)", raw_current)
        if current_match is None:
            errors.append(
                f"docs/validation-evidence.md: malformed current manifest version for {key}: {raw_current!r}"
            )
        elif current_match.group(1) != expected:
            errors.append(
                f"docs/validation-evidence.md: current manifest version for {key} says "
                f"{current_match.group(1)}, expected {expected}"
            )
        gap = row.get("Gap/status", "").strip()
        if len(gap) < 8 or not re.search(r"[A-Za-z]", gap):
            errors.append(
                f"docs/validation-evidence.md: gap/status for {key} is missing"
            )
    return errors


def validate_exported_tree(
    tree: Path, port: str, version: str, root: Path | None = None
) -> list[str]:
    """Validate a clean exported distribution directory for one port."""
    errors: list[str] = []
    if not tree.is_dir():
        return [f"{tree}: exported directory is missing"]
    for name in ("LICENSE", "README.md", "CHANGELOG.md", "wiki/Protocol-Reference.md"):
        if not (tree / name).is_file():
            errors.append(f"{name}: required file missing")
    if port in METADATA:
        relpath = METADATA[port][0]
        found, problem = _version_from_metadata(tree / relpath, port)
        if problem:
            errors.append(f"{relpath}: version {problem}")
        elif found != version:
            field_name = "project.version" if port == "circuitpython" else "version"
            errors.append(f"{relpath}: {field_name} says {found}, expected {version}")
    if port in RUNTIME:
        relpath, regex = RUNTIME[port]
        found = _first_match(tree / relpath, regex)
        if found is None:
            errors.append(f"{relpath}: __version__ missing")
        elif found != version:
            errors.append(f"{relpath}: __version__ says {found}, expected {version}")
    conf = tree / "docs" / "conf.py"
    if not conf.is_file():
        errors.append("docs/conf.py: required file missing")
    else:
        text = conf.read_text(encoding="utf-8")
        for field_name in ("version", "release"):
            match = re.search(rf"(?m)^{field_name}\s*=\s*['\"]([^'\"]+)['\"]", text)
            found = match.group(1) if match else None
            if found != version:
                errors.append(
                    f"docs/conf.py: {field_name} says {found or 'missing'}, expected {version}"
                )
    changelog = tree / "CHANGELOG.md"
    if changelog.is_file():
        text = changelog.read_text(encoding="utf-8")[:6000]
        match = CHANGELOG_HEADING.search(text)
        found = match.group(1) if match else None
        if found != version:
            errors.append(f"CHANGELOG.md: top heading says {found or 'missing'}, expected {version}")
    try:
        manifest = load_manifest(root or ROOT)
    except SystemExit:
        manifest = {}
    info = manifest.get("ports", {}).get(port, {})
    registry = info.get("registry") if isinstance(info, dict) else None
    if isinstance(registry, dict):
        registry_dir = registry.get("directory")
        if isinstance(registry_dir, str) and registry_dir.strip():
            component_dir = tree / registry_dir
            errors.extend(
                _registry_component_errors(
                    component_dir, port, registry_dir, f"{port} export", tree / "README.md"
                )
            )
    return errors


def write_report(path: Path, root: Path, port: str | None = None) -> None:
    manifest = load_manifest(root)
    ports = manifest["ports"]
    selected = [port] if port else list(ports)
    lines = [
        "| Port | Directory | Manifest version | Status | First finding |",
        "|---|---|---|---|---|",
    ]
    for key in selected:
        info = ports[key]
        findings = validate_versions(root, key)
        status = "PASS" if not findings else "FAIL"
        first = findings[0].replace("|", "\\|") if findings else ""
        lines.append(
            f"| {key} | {info.get('directory', '')} | {info.get('version', '')} | {status} | {first} |"
        )
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", default=str(ROOT), help="public repository root")
    parser.add_argument("--port", help="manifest key to check")
    parser.add_argument("--tree", help="exported distribution directory to validate")
    parser.add_argument("--version", help="expected version for --tree")
    parser.add_argument("--report", help="write a Markdown validation report")
    args = parser.parse_args(argv)
    root = Path(args.root).resolve()

    if args.tree:
        if not args.port or not args.version:
            parser.error("--tree requires --port and --version")
        errors = validate_exported_tree(Path(args.tree), args.port, args.version, root)
    else:
        errors = validate_versions(root, args.port)

    if args.report:
        try:
            write_report(Path(args.report), root, args.port)
        except SystemExit as exc:
            print(exc, file=sys.stderr)
            return 1
    for error in errors:
        print(f"::error::{error}", file=sys.stderr)
    if errors:
        return 1
    print("version validation passed" + (f" for {args.port}" if args.port else ""))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
