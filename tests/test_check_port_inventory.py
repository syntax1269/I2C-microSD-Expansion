#!/usr/bin/env python3
"""Tests for scripts/check_port_inventory.py."""

from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import check_port_inventory as cpi  # noqa: E402


def default_features() -> dict[str, str]:
    return {
        "async_submit_poll": "yes",
        "vfs": "no",
        "raw_block": "not_exposed",
        "bitbang": "yes",
        "directory_listing": "yes",
        "positioning": "yes",
        "capability_discovery": "yes",
    }


class InventoryCheck(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix="inventory-")
        self.root = Path(self.tmp.name)
        manifest = {
            "ports": {
                "arduino": {"directory": "Arduino", "repository": "syntax1269/A", "version": "1.0.0", "features": default_features()},
                "circuitpython": {"directory": "CircuitPython", "repository": "syntax1269/B", "version": "1.0.0", "features": default_features()},
                "qwiic_py": {"directory": "qwiic_Py", "repository": "syntax1269/C", "version": "1.0.0", "features": default_features()},
                "micropython": {"directory": "MicroPython", "repository": "syntax1269/D", "version": "1.0.0", "features": default_features()},
                "esp_idf": {"directory": "ESP-IDF", "repository": "syntax1269/E", "version": "1.0.0", "features": default_features()},
                "zephyr": {"directory": "Zephyr", "repository": "syntax1269/F", "version": "1.0.0", "features": default_features()},
                "esphome": {"directory": "ESPHome", "repository": "syntax1269/G", "version": "1.0.0", "features": default_features()},
            }
        }
        (self.root / "ports.json").write_text(json.dumps(manifest), encoding="utf-8")
        names = "Arduino CircuitPython Qwiic Python MicroPython ESP-IDF Zephyr ESPHome\n"
        for name in ("README.md", "docs/index.md", "docs/compatibility.md",
                     "protocol/conformance.md", "docs/validation-evidence.md"):
            path = self.root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(names, encoding="utf-8")
        compat = [
            "| Feature | Arduino | CircuitPython | Qwiic Python | MicroPython | ESP-IDF | Zephyr | ESPHome |",
            "|---|---|---|---|---|---|---|---|",
        ]
        for feature, (label, *_rest) in cpi.FEATURES.items():
            value = manifest["ports"]["arduino"]["features"][feature]
            mapped = cpi.ALLOWED_VALUES[value]
            compat.append("| " + label + " | " + " | ".join([mapped] * 7) + " |")
        (self.root / "docs" / "compatibility.md").write_text(
            "\n".join(compat) + "\n", encoding="utf-8")
        for key, info in manifest["ports"].items():
            readme = self.root / "ports" / info["directory"] / "README.md"
            readme.parent.mkdir(parents=True, exist_ok=True)
            links = "\n".join(
                f"https://github.com/{other['repository']}"
                for other in manifest["ports"].values()
            )
            readme.write_text(f"# {info['directory']}\n\n{links}\n", encoding="utf-8")
        readme_rows = [
            "| Port | Direct file calls | Non-blocking submit/poll | Completion / error rule |",
            "|---|---|---|---|",
        ]
        for key in manifest["ports"]:
            markers = " ".join(cpi.SUBMIT_POLL_MARKERS[key])
            readme_rows.append(
                f"| {cpi.COMPAT_COLUMNS[key]} | blocking | {markers} | state |"
            )
        readme_rows.extend([
            "",
            "| Library | Reference targets | Test status | Also works on |",
            "|---|---|---|---|",
        ])
        for key in manifest["ports"]:
            readme_rows.append(
                f"| {cpi.COMPAT_COLUMNS[key]} | Uno | Example maintained | none |"
            )
        (self.root / "README.md").write_text(
            names + "\n".join(readme_rows) + "\n", encoding="utf-8"
        )
        workflow = self.root / ".github" / "workflows" / "publish-port.yml"
        workflow.parent.mkdir(parents=True, exist_ok=True)
        jobs = "\n".join(
            f"  validate-{suffix}:" for suffix in
            ("arduino", "circuitpython", "qwiic", "micropython", "esp-idf", "zephyr", "esphome")
        )
        keys = "\n".join(f"          - {key}" for key in manifest["ports"])
        workflow.write_text(jobs + "\n" + keys + "\n", encoding="utf-8")

    def tearDown(self):
        self.tmp.cleanup()

    def test_complete_inventory_passes(self):
        self.assertEqual(cpi.check_inventory(self.root), [])

    def test_missing_port_in_document_fails(self):
        path = self.root / "README.md"
        path.write_text("Arduino only\n", encoding="utf-8")
        findings = cpi.check_inventory(self.root)
        self.assertTrue(any("README.md" in f and "circuitpython" in f for f in findings), findings)

    def test_missing_validation_job_fails(self):
        path = self.root / ".github/workflows/publish-port.yml"
        path.write_text(path.read_text(encoding="utf-8").replace("  validate-esphome:\n", ""), encoding="utf-8")
        findings = cpi.check_inventory(self.root)
        self.assertTrue(any("validate-esphome" in f for f in findings), findings)

    def test_missing_peer_link_in_port_readme_fails(self):
        path = self.root / "ports" / "Arduino" / "README.md"
        text = path.read_text(encoding="utf-8").replace("https://github.com/syntax1269/G", "")
        path.write_text(text, encoding="utf-8")
        findings = cpi.check_inventory(self.root)
        self.assertTrue(any("missing peer link" in f and "esphome" in f for f in findings), findings)

    def test_wrong_peer_url_fails(self):
        path = self.root / "ports" / "CircuitPython" / "README.md"
        text = path.read_text(encoding="utf-8").replace("https://github.com/syntax1269/A", "https://github.com/syntax1269/WRONG")
        path.write_text(text, encoding="utf-8")
        findings = cpi.check_inventory(self.root)
        self.assertTrue(any("missing peer link" in f and "syntax1269/A" in f for f in findings), findings)

    def test_deleted_feature_cell_fails(self):
        path = self.root / "docs" / "compatibility.md"
        lines = path.read_text(encoding="utf-8").splitlines()
        lines = [
            "| Feature | Arduino | CircuitPython | Qwiic Python | MicroPython | ESP-IDF | Zephyr | ESPHome |"
            if line.startswith("| Async submit/poll") is False and False else
            ("| Async submit/poll | Yes | Yes | Yes | Yes | Yes | Yes |" if line.startswith("| Async submit/poll") else line)
            for line in lines
        ]
        path.write_text("\n".join(lines) + "\n", encoding="utf-8")
        findings = cpi.check_inventory(self.root)
        self.assertTrue(any("Async submit/poll" in f for f in findings), findings)

    def test_stale_feature_value_fails(self):
        path = self.root / "docs" / "compatibility.md"
        text = path.read_text(encoding="utf-8").replace(
            "| VFS facade | No | No | No | No | No | No | No |",
            "| VFS facade | No | No | No | No | No | No | Yes |")
        path.write_text(text, encoding="utf-8")
        findings = cpi.check_inventory(self.root)
        self.assertTrue(any("VFS facade" in f and "esphome" in f for f in findings), findings)

    def test_removed_manifest_feature_fails(self):
        path = self.root / "ports.json"
        manifest = json.loads(path.read_text(encoding="utf-8"))
        del manifest["ports"]["arduino"]["features"]["async_submit_poll"]
        path.write_text(json.dumps(manifest), encoding="utf-8")
        findings = cpi.check_inventory(self.root)
        self.assertTrue(any("missing feature async_submit_poll" in f for f in findings), findings)

    def test_stale_esphome_readme_row_fails(self):
        path = self.root / "README.md"
        lines = path.read_text(encoding="utf-8").splitlines()
        lines = [
            "| ESPHome | blocking helpers | No submit/poll API; the hub has no user-driven token loop | state |"
            if line.startswith("| ESPHome |") else line
            for line in lines
        ]
        path.write_text("\n".join(lines) + "\n", encoding="utf-8")
        findings = cpi.check_inventory(self.root)
        self.assertTrue(any("README.md" in f and "esphome" in f for f in findings), findings)

    def test_missing_readme_submit_poll_marker_fails(self):
        path = self.root / "README.md"
        text = path.read_text(encoding="utf-8").replace("operation_state()", "poll state")
        path.write_text(text, encoding="utf-8")
        findings = cpi.check_inventory(self.root)
        self.assertTrue(any("README.md" in f and "esphome" in f for f in findings), findings)


if __name__ == "__main__":
    unittest.main(verbosity=2)
