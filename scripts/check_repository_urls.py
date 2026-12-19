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
PORT_DISPLAY = {
    "arduino": "Arduino",
    "circuitpython": "CircuitPython",
    "qwiic_py": "Qwiic Python",
    "micropython": "MicroPython",
    "esp_idf": "ESP-IDF",
    "zephyr": "Zephyr",
    "esphome": "ESPHome",
}
METADATA_FILES = {
    "arduino": ("ports/Arduino/library.properties", "properties-url"),
    "circuitpython": ("ports/CircuitPython/pyproject.toml", "pyproject-urls"),
    "qwiic_py": ("ports/qwiic_Py/setup.py", "setup-urls"),
    "micropython": ("ports/MicroPython/setup.py", "setup-urls"),
    "esp_idf": ("ports/ESP-IDF/i2c_microsd_expansion/idf_component.yml", "yaml-url"),
    "zephyr": ("ports/Zephyr/README.md", "zephyr-readme"),
    "esphome": ("ports/ESPHome/README.md", "esphome-readme"),
}
STALE_RE = re.compile(r"syntax1269/(I2C[-_]microSD[-_]Expansion[A-Za-z0-9_-]*)")
PRODUCT_REPO_RE = re.compile(r"(?i)^i2c[-_]microsd[-_]expansion")
GITHUB_URL_RE = re.compile(r"https://github\.com/([^/\s)\"'<>]+)/([^/\s)\"'<>#?]+)")


def _canonical(repo: str) -> str:
    return f"https://github.com/{repo}"


def _is_repo_url(value: str, repo: str) -> bool:
    value = value.strip()
    base = _canonical(repo)
    return value == base or value.startswith(base + "/")


def _table_row_ok(text: str, display: str, repo: str) -> bool:
    base = _canonical(repo)
    for line in text.splitlines():
        if not line.lstrip().startswith("|"):
            continue
        if display in line and base in line:
            return True
    return False


def _parse_pairs(body: str, key_pattern: str) -> dict[str, str]:
    pairs: dict[str, str] = {}
    for match in re.finditer(
        rf"(?:[{key_pattern}\s,{{]*)(?:\"([^\"]+)\"|'([^']+)'|([A-Za-z][A-Za-z0-9 _-]*))"
        rf"\s*[:=]\s*[\"']([^\"']+)[\"']",
        body,
    ):
        key = match.group(1) or match.group(2) or match.group(3)
        pairs[key.strip().lower()] = match.group(4)
    return pairs


def _check_metadata(text: str, kind: str, repo: str) -> list[str]:
    errors: list[str] = []
    display = f"canonical repository URL for {repo}"
    expected = _canonical(repo)
    expected_umbrella = _canonical(UMBRELLA)
    if kind == "properties-url":
        match = re.search(r"(?m)^url\s*=\s*(\S+)\s*$", text)
        if not match:
            return ["missing url= field"]
        if match.group(1) != expected:
            errors.append(f"url= field is {match.group(1)}, expected {expected}")
    elif kind == "pyproject-urls":
        match = re.search(r"(?ms)^urls\s*=\s*\{(.*?)\}\s*$", text)
        if not match:
            return ["missing urls field"]
        pairs = _parse_pairs(match.group(1), r"\s")
        for field in ("homepage", "source"):
            value = pairs.get(field)
            if value is None:
                errors.append(f"urls missing {field.title()} entry")
            elif not _is_repo_url(value, repo):
                errors.append(f"urls {field.title()} is {value}, expected {expected}")
        umbrella = pairs.get("umbrella project")
        if umbrella is None:
            errors.append("urls missing Umbrella project entry")
        elif umbrella != expected_umbrella:
            errors.append(f"urls Umbrella project is {umbrella}, expected {expected_umbrella}")
    elif kind == "setup-urls":
        match = re.search(r"(?m)^\s*url\s*=\s*['\"]([^'\"]+)['\"]", text)
        if not match:
            errors.append("missing url= field")
        elif match.group(1) != expected:
            errors.append(f"url= field is {match.group(1)}, expected {expected}")
        block = re.search(r"(?s)project_urls\s*=\s*\{(.*?)\}", text)
        if not block:
            errors.append("missing project_urls field")
        else:
            pairs = _parse_pairs(block.group(1), r"\s")
            source = pairs.get("source")
            if source is None:
                errors.append("project_urls missing Source entry")
            elif not _is_repo_url(source, repo):
                errors.append(f"project_urls Source is {source}, expected {expected}")
            umbrella = pairs.get("umbrella project")
            if umbrella is None:
                errors.append("project_urls missing Umbrella project entry")
            elif umbrella != expected_umbrella:
                errors.append(f"project_urls Umbrella project is {umbrella}, expected {expected_umbrella}")
    elif kind == "yaml-url":
        match = re.search(r"(?m)^url:\s*(\S+)\s*$", text)
        if not match:
            errors.append("missing url: field")
        elif match.group(1) != expected:
            errors.append(f"url: field is {match.group(1)}, expected {expected}")
    elif kind == "zephyr-readme":
        if f"Source and issue tracker" not in text or f"]({expected})" not in text:
            errors.append(f"missing source link ({expected})")
    elif kind == "esphome-readme":
        if f"github://{repo}" not in text:
            errors.append(f"missing external component source github://{repo}")
    if errors:
        return [f"{display}: {e}" for e in errors]
    return []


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

    for name in ("README.md", "docs/index.md"):
        path = root / name
        text = path.read_text(encoding="utf-8") if path.is_file() else ""
        for key, info in ports.items():
            repo = str(info.get("repository", ""))
            display = PORT_DISPLAY.get(key, key)
            if not _table_row_ok(text, display, repo):
                errors.append(f"{name}: missing repository link for {key} in its table row ({repo})")
        if _canonical(UMBRELLA) not in text:
            errors.append(f"{name}: missing umbrella repository link ({UMBRELLA})")

    for key, info in ports.items():
        repo = str(info.get("repository", ""))
        relpath, kind = METADATA_FILES.get(key, ("", ""))
        if not relpath:
            continue
        path = root / relpath
        if not path.is_file():
            errors.append(f"{relpath}: package metadata file missing")
            continue
        for message in _check_metadata(path.read_text(encoding="utf-8"), kind, repo):
            errors.append(f"{relpath}: {message}")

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

    compatibility = root / "docs" / "compatibility.md"
    if compatibility.is_file():
        for owner, repo in GITHUB_URL_RE.findall(compatibility.read_text(encoding="utf-8")):
            slug = f"{owner}/{repo}"
            if slug not in canonical:
                errors.append(
                    f"docs/compatibility.md: unexpected repository link {_canonical(slug)} "
                    f"(expected canonical port or umbrella repository)"
                )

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
            for owner, repo in GITHUB_URL_RE.findall(text):
                if PRODUCT_REPO_RE.match(repo) and f"{owner}/{repo}" not in canonical:
                    errors.append(
                        f"{path.relative_to(root).as_posix()}: non-canonical repository URL "
                        f"{_canonical(owner + '/' + repo)}"
                    )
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
