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


class InventoryCheck(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix="inventory-")
        self.root = Path(self.tmp.name)
        manifest = {
            "ports": {
                "arduino": {"directory": "Arduino", "repository": "syntax1269/A", "version": "1.0.0"},
                "circuitpython": {"directory": "CircuitPython", "repository": "syntax1269/B", "version": "1.0.0"},
                "qwiic_py": {"directory": "qwiic_Py", "repository": "syntax1269/C", "version": "1.0.0"},
                "micropython": {"directory": "MicroPython", "repository": "syntax1269/D", "version": "1.0.0"},
                "esp_idf": {"directory": "ESP-IDF", "repository": "syntax1269/E", "version": "1.0.0"},
                "zephyr": {"directory": "Zephyr", "repository": "syntax1269/F", "version": "1.0.0"},
                "esphome": {"directory": "ESPHome", "repository": "syntax1269/G", "version": "1.0.0"},
            }
        }
        (self.root / "ports.json").write_text(json.dumps(manifest), encoding="utf-8")
        names = "Arduino CircuitPython Qwiic Python MicroPython ESP-IDF Zephyr ESPHome\n"
        for name in ("README.md", "docs/index.md", "docs/compatibility.md", "protocol/conformance.md"):
            path = self.root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(names, encoding="utf-8")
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


if __name__ == "__main__":
    unittest.main(verbosity=2)
