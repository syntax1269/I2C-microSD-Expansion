#!/usr/bin/env python3
"""Tests for scripts/check_repository_urls.py."""

from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import check_repository_urls as cru  # noqa: E402

UMBRELLA = "syntax1269/I2C-microSD-Expansion"
PORTS = {
    "arduino": ("Arduino", "Arduino", "I2C-microSD-Expansion_Arduino"),
    "circuitpython": ("CircuitPython", "CircuitPython", "I2C_microSD_Expansion_CircuitPython"),
    "qwiic_py": ("qwiic_Py", "Qwiic Python", "I2C_microSD_Expansion_Qwiic_Py"),
    "micropython": ("MicroPython", "MicroPython", "I2C_microSD_Expansion_MicroPython"),
    "esp_idf": ("ESP-IDF", "ESP-IDF", "I2C_microSD_Expansion_ESP-IDF"),
    "zephyr": ("Zephyr", "Zephyr", "I2C_microSD_Expansion_Zephyr"),
    "esphome": ("ESPHome", "ESPHome", "I2C-microSD-Expansion_ESPHome"),
}


def write(path: Path, text: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8")


class UrlCheck(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix="urls-")
        self.root = Path(self.tmp.name)
        manifest = {
            "ports": {
                key: {
                    "directory": directory,
                    "repository": f"syntax1269/{repo}",
                    "version": "1.0.0",
                }
                for key, (directory, _display, repo) in PORTS.items()
            }
        }
        write(self.root / "ports.json", json.dumps(manifest))
        rows = ["| Library | Repository |", "|---|---|"]
        rows += [
            f"| {display} | [repo](https://github.com/syntax1269/{repo}) |"
            for _key, (_directory, display, repo) in PORTS.items()
        ]
        table = "\n".join(rows) + f"\nUmbrella: https://github.com/{UMBRELLA}\n"
        write(self.root / "README.md", table)
        write(self.root / "docs/index.md", table)
        write(self.root / "docs/compatibility.md",
              f"See [guide](https://github.com/{UMBRELLA}/blob/main/docs/raw-block-mode.md).\n")
        write(self.root / "ports/Arduino/library.properties",
              "name=I2C_microSD_Expansion\n"
              "url=https://github.com/syntax1269/I2C-microSD-Expansion_Arduino\n")
        write(self.root / "ports/CircuitPython/pyproject.toml",
              'urls = {Homepage = "https://github.com/syntax1269/I2C_microSD_Expansion_CircuitPython", '
              'Source = "https://github.com/syntax1269/I2C_microSD_Expansion_CircuitPython", '
              f'"Umbrella project" = "https://github.com/{UMBRELLA}"}}\n')
        write(self.root / "ports/qwiic_Py/setup.py",
              "url='https://github.com/syntax1269/I2C_microSD_Expansion_Qwiic_Py'\n"
              "project_urls={\n"
              "  'Source': 'https://github.com/syntax1269/I2C_microSD_Expansion_Qwiic_Py',\n"
              f"  'Umbrella project': 'https://github.com/{UMBRELLA}',\n"
              "}\n")
        write(self.root / "ports/MicroPython/setup.py",
              'url="https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython"\n'
              "project_urls={\n"
              '  "Source": "https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython",\n'
              f'  "Umbrella project": "https://github.com/{UMBRELLA}",\n'
              "}\n")
        write(self.root / "ports/ESP-IDF/i2c_microsd_expansion/idf_component.yml",
              "url: https://github.com/syntax1269/I2C_microSD_Expansion_ESP-IDF\n")
        write(self.root / "ports/Zephyr/README.md",
              "Source and issue tracker: [I2C_microSD_Expansion_Zephyr]"
              "(https://github.com/syntax1269/I2C_microSD_Expansion_Zephyr).\n")
        write(self.root / "ports/ESPHome/README.md",
              "external_components:\n"
              "  - source: github://syntax1269/I2C-microSD-Expansion_ESPHome\n")
        write(self.root / "scripts/export_port.py", 'target = port["repository"]\n')
        write(self.root / ".github/workflows/publish-port.yml",
              "ports.json\nport['repository']\n")

    def tearDown(self):
        self.tmp.cleanup()

    def test_valid_fixture_passes(self):
        self.assertEqual(cru.check_urls(self.root), [])

    def test_wrong_slug_in_metadata_fails(self):
        write(self.root / "ports/Arduino/library.properties",
              "url=https://github.com/syntax1269/Wrong_Arduino\n")
        findings = cru.check_urls(self.root)
        self.assertTrue(any("library.properties" in f for f in findings), findings)

    def test_wrong_readme_link_fails(self):
        path = self.root / "README.md"
        path.write_text(path.read_text(encoding="utf-8").replace(
            "syntax1269/I2C-microSD-Expansion_Arduino", "syntax1269/Wrong_Arduino"),
            encoding="utf-8")
        findings = cru.check_urls(self.root)
        self.assertTrue(any("README.md" in f for f in findings), findings)

    def test_wrong_slug_in_each_metadata_file_fails(self):
        cases = [
            ("ports/Arduino/library.properties", "I2C-microSD-Expansion_Arduino", "Wrong_Arduino"),
            ("ports/CircuitPython/pyproject.toml", "I2C_microSD_Expansion_CircuitPython", "Wrong_CircuitPython"),
            ("ports/qwiic_Py/setup.py", "I2C_microSD_Expansion_Qwiic_Py", "Wrong_Qwiic"),
            ("ports/MicroPython/setup.py", "I2C_microSD_Expansion_MicroPython", "Wrong_MicroPython"),
            ("ports/ESP-IDF/i2c_microsd_expansion/idf_component.yml", "I2C_microSD_Expansion_ESP-IDF", "Wrong_ESPIDF"),
        ]
        for relpath, good, bad in cases:
            with self.subTest(relpath=relpath):
                path = self.root / relpath
                original = path.read_text(encoding="utf-8")
                try:
                    path.write_text(original.replace(good, bad), encoding="utf-8")
                    findings = cru.check_urls(self.root)
                    self.assertTrue(any(relpath in f for f in findings), findings)
                finally:
                    path.write_text(original, encoding="utf-8")

    def test_missing_expected_url_field_fails(self):
        arduino = self.root / "ports/Arduino/library.properties"
        arduino.write_text("name=I2C microSD Expansion\n", encoding="utf-8")
        findings = cru.check_urls(self.root)
        self.assertTrue(any("ports/Arduino/library.properties" in f for f in findings), findings)
        pyproject = self.root / "ports/CircuitPython/pyproject.toml"
        pyproject.write_text("urls = {}\n", encoding="utf-8")
        findings = cru.check_urls(self.root)
        self.assertTrue(any("ports/CircuitPython/pyproject.toml" in f for f in findings), findings)

    def test_commented_canonical_url_does_not_hide_wrong_field(self):
        arduino = self.root / "ports/Arduino/library.properties"
        arduino.write_text(
            "url=https://github.com/syntax1269/Wrong_Arduino\n"
            "# https://github.com/syntax1269/I2C-microSD-Expansion_Arduino\n",
            encoding="utf-8",
        )
        findings = cru.check_urls(self.root)
        self.assertTrue(any("ports/Arduino/library.properties" in f for f in findings), findings)

    def test_wrong_umbrella_url_fails(self):
        path = self.root / "ports/qwiic_Py/setup.py"
        path.write_text(path.read_text(encoding="utf-8").replace(
            f"https://github.com/{UMBRELLA}", "https://github.com/syntax1269/Wrong_Umbrella"),
            encoding="utf-8")
        findings = cru.check_urls(self.root)
        self.assertTrue(any("ports/qwiic_Py/setup.py" in f for f in findings), findings)

    def test_wrong_owner_link_in_compatibility_fails(self):
        write(self.root / "docs/compatibility.md", "See https://github.com/someone/Wrong_Port\n")
        findings = cru.check_urls(self.root)
        self.assertTrue(any("docs/compatibility.md" in f for f in findings), findings)

    def test_wrong_docs_index_link_fails(self):
        path = self.root / "docs/index.md"
        path.write_text(path.read_text(encoding="utf-8").replace(
            "syntax1269/I2C_microSD_Expansion_Qwiic_Py", "syntax1269/Wrong_Qwiic"),
            encoding="utf-8")
        findings = cru.check_urls(self.root)
        self.assertTrue(any("docs/index.md" in f for f in findings), findings)

    def test_stale_slug_is_rejected(self):
        write(self.root / "ports/Arduino/README.md", "See syntax1269/I2C-microSD-Expansion_Old\n")
        findings = cru.check_urls(self.root)
        self.assertTrue(any("stale repository slug" in f for f in findings), findings)

    def test_export_target_not_from_manifest_fails(self):
        write(self.root / "scripts/export_port.py", 'target = "hard-coded"\n')
        findings = cru.check_urls(self.root)
        self.assertTrue(any("export_port.py" in f for f in findings), findings)


if __name__ == "__main__":
    unittest.main(verbosity=2)
