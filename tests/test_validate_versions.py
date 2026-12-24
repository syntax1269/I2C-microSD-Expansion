#!/usr/bin/env python3
"""Tests for scripts/validate_versions.py."""

from __future__ import annotations

import io
import json
import sys
import tempfile
import unittest
from contextlib import redirect_stderr
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import validate_versions as vv  # noqa: E402

PORTS = {
    "arduino": ("Arduino", "0.1.72", "I2C-microSD-Expansion_Arduino"),
    "circuitpython": ("CircuitPython", "1.0.28", "I2C_microSD_Expansion_CircuitPython"),
    "qwiic_py": ("qwiic_Py", "1.0.29", "I2C_microSD_Expansion_Qwiic_Py"),
    "micropython": ("MicroPython", "1.0.18", "I2C_microSD_Expansion_MicroPython"),
    "esp_idf": ("ESP-IDF", "0.1.13", "I2C_microSD_Expansion_ESP-IDF"),
    "zephyr": ("Zephyr", "1.0.12", "I2C_microSD_Expansion_Zephyr"),
    "esphome": ("ESPHome", "0.1.7", "I2C-microSD-Expansion_ESPHome"),
}
LABELS = {
    "arduino": "Arduino",
    "circuitpython": "CircuitPython",
    "qwiic_py": "Qwiic Python",
    "micropython": "MicroPython",
    "esp_idf": "ESP-IDF",
    "zephyr": "Zephyr",
    "esphome": "ESPHome",
}


def write(path: Path, text: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8")


def make_tree(root: Path) -> None:
    ports = {}
    for key, (directory, version, repo) in PORTS.items():
        entry = {
            "directory": directory,
            "repository": f"syntax1269/{repo}",
            "version": version,
            "language": "C++",
            "channel": "test",
            "tag_prefix": f"ports/{directory}/v",
        }
        if key == "esp_idf":
            entry["idf_version"] = "5.4.5"
            entry["registry"] = {
                "namespace": "syntax1269",
                "component": "i2c_microsd_expansion",
                "directory": "i2c_microsd_expansion",
            }
        ports[key] = entry
    manifest = {
        "project": "I2C-microSD-Expansion",
        "protocol_revision": 2,
        "default_branch": "main",
        "ports": ports,
    }
    write(root / "ports.json", json.dumps(manifest))
    for key, (directory, version, _repo) in PORTS.items():
        port = root / "ports" / directory
        write(port / "CHANGELOG.md", f"# Changelog\n\n## [{version}] - 2026-12-19\n\n- test\n")
        write(port / "docs" / "conf.py", f'version = "{version}"\nrelease = "{version}"\n')
        if key == "arduino":
            write(port / "library.properties", f"name=Test\nversion={version}\n")
        elif key == "circuitpython":
            write(port / "pyproject.toml", f'[project]\nname = "test"\nversion = "{version}"\n')
            write(port / "i2c_microsd_module" / "__init__.py", f'__version__ = "{version}"\n')
        elif key == "qwiic_py":
            write(port / "setup.py", f"setup(\n    name='x',\n    version='{version}',\n)\n")
            write(port / "qwiic_sd_expansion_py.py", f'__version__ = "{version}"\n')
        elif key == "micropython":
            write(port / "setup.py", f'setup(\n    name="x",\n    version="{version}",\n)\n')
            write(port / "i2c_microsd.py", f'__version__ = "{version}"\n')
        elif key == "esp_idf":
            write(
                port / "i2c_microsd_expansion" / "idf_component.yml",
                f'version: "{version}"\nlicense: "MIT"\n',
            )
            write(port / "i2c_microsd_expansion" / "LICENSE", "MIT\n")
            readme = (
                "readme\n"
                "tested on\nESP-IDF 5.4.5\n"
                "Tested version: ESP-IDF 5.4.5.\n"
            )
            write(port / "README.md", readme)
            write(port / "i2c_microsd_expansion" / "README.md", readme)
            write(port / "docs" / "index.rst", "Tested version: ESP-IDF 5.4.5.\n")
            write(
                port / "tests" / "host" / "README.md",
                "Full target builds run in the release\nworkflow with ESP-IDF 5.4.5.\n",
            )
    write(root / "llms.txt", "(tested on 5.4.5)\n")
    write(root / "llms-full.txt", "(tested on ESP-IDF 5.4.5)\n")
    write(
        root / ".github" / "workflows" / "publish-port.yml",
        "            espressif/idf:v5.4.5 \\\n",
    )
    for name in ("docs/index.md", "docs/compatibility.md"):
        rows = "\n".join(
            f"| {LABELS[key]} | C++ | {version} | x |"
            for key, (_directory, version, _repo) in PORTS.items()
        )
        write(root / name, f"# Docs\n\n| Library | Language | Version | Notes |\n|---|---|---|---|\n{rows}\n")
    evidence_rows = "\n".join(
        f"| {LABELS[key]} | 0.0.1 (historical) | abc1234 | v19.12.8 | test board | 1 MHz | FAT16 | file roundtrip | {version} | Hardware tested (historical record only) |"
        for key, (_directory, version, _repo) in PORTS.items()
    )
    write(
        root / "docs" / "validation-evidence.md",
        "# Validation evidence index\n\n"
        "| Port | Latest physically tested version | Central source commit | Firmware banner | Board/runtime | I²C clock | Card/filesystem | Feature scenarios covered | Current manifest version | Gap/status |\n"
        "|---|---|---|---|---|---|---|---|---|---|\n"
        f"{evidence_rows}\n",
    )


class VersionValidation(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix="versions-")
        self.root = Path(self.tmp.name)
        make_tree(self.root)

    def tearDown(self):
        self.tmp.cleanup()

    def test_valid_tree_returns_empty(self):
        self.assertEqual(vv.validate_versions(self.root), [])

    def test_esp_idf_version_claims_are_checked(self):
        cases = [
            (".github/workflows/publish-port.yml", "v5.4.5", "v5.2"),
            ("ports/ESP-IDF/README.md", "5.4.5", "9.9.9"),
            ("ports/ESP-IDF/docs/index.rst", "5.4.5", "9.9.9"),
            ("ports/ESP-IDF/tests/host/README.md", "5.4.5", "9.9.9"),
            ("llms.txt", "5.4.5", "9.9.9"),
            ("llms-full.txt", "5.4.5", "9.9.9"),
        ]
        for relpath, old, new in cases:
            path = self.root / relpath
            original = path.read_text(encoding="utf-8")
            component = self.root / "ports/ESP-IDF/i2c_microsd_expansion/README.md"
            component_original = component.read_text(encoding="utf-8")
            path.write_text(original.replace(old, new), encoding="utf-8")
            if relpath == "ports/ESP-IDF/README.md":
                component.write_text(
                    component_original.replace(old, new), encoding="utf-8"
                )
            try:
                findings = vv.validate_versions(self.root)
                self.assertTrue(
                    any(relpath in finding for finding in findings),
                    (relpath, findings),
                )
            finally:
                path.write_text(original, encoding="utf-8")
                component.write_text(component_original, encoding="utf-8")

        manifest_path = self.root / "ports.json"
        original = manifest_path.read_text(encoding="utf-8")
        manifest = json.loads(original)
        del manifest["ports"]["esp_idf"]["idf_version"]
        manifest_path.write_text(json.dumps(manifest), encoding="utf-8")
        findings = vv.validate_versions(self.root)
        self.assertTrue(any("missing idf_version" in f for f in findings), findings)
        manifest["ports"]["esp_idf"]["idf_version"] = "9.9.9"
        manifest_path.write_text(json.dumps(manifest), encoding="utf-8")
        findings = vv.validate_versions(self.root)
        self.assertTrue(
            any(".github/workflows/publish-port.yml" in f for f in findings),
            findings,
        )
        manifest_path.write_text(original, encoding="utf-8")

    def test_malformed_idf_version_is_rejected(self):
        manifest_path = self.root / "ports.json"
        original = manifest_path.read_text(encoding="utf-8")
        manifest = json.loads(original)
        for bad in ("   ", 5.4, "5.4.x", None, ""):
            manifest["ports"]["esp_idf"]["idf_version"] = bad
            manifest_path.write_text(json.dumps(manifest), encoding="utf-8")
            findings = vv.validate_versions(self.root)
            self.assertTrue(any("idf_version" in f for f in findings), (bad, findings))
        manifest_path.write_text(original, encoding="utf-8")

    def test_every_version_location_is_checked(self):
        cases = [
            ("ports/Arduino/library.properties", "version=0.1.72", "version=9.9.9"),
            ("ports/CircuitPython/pyproject.toml", 'version = "1.0.28"', 'version = "9.9.9"'),
            ("ports/CircuitPython/i2c_microsd_module/__init__.py", '1.0.28', '9.9.9'),
            ("ports/qwiic_Py/setup.py", "version='1.0.29'", "version='9.9.9'"),
            ("ports/qwiic_Py/qwiic_sd_expansion_py.py", "1.0.29", "9.9.9"),
            ("ports/MicroPython/setup.py", 'version="1.0.18"', 'version="9.9.9"'),
            ("ports/MicroPython/i2c_microsd.py", "1.0.18", "9.9.9"),
            ("ports/ESP-IDF/i2c_microsd_expansion/idf_component.yml", "0.1.13", "9.9.9"),
            ("ports/Zephyr/docs/conf.py", 'release = "1.0.12"', 'release = "9.9.9"'),
            ("ports/Arduino/CHANGELOG.md", "[0.1.72]", "[9.9.9]"),
            ("docs/index.md", "| Arduino | C++ | 0.1.72 |", "| Arduino | C++ | 9.9.9 |"),
            ("docs/compatibility.md", "| Zephyr | C++ | 1.0.12 |", "| Zephyr | C++ | 9.9.9 |"),
        ]
        for relpath, old, new in cases:
            path = self.root / relpath
            original = path.read_text(encoding="utf-8")
            path.write_text(original.replace(old, new), encoding="utf-8")
            findings = vv.validate_versions(self.root)
            self.assertTrue(findings, f"no finding for {relpath}")
            self.assertTrue(any(relpath in f for f in findings), findings)
            path.write_text(original, encoding="utf-8")

    def test_registry_manifest_entry_is_checked(self):
        path = self.root / "ports.json"
        original = path.read_text(encoding="utf-8")
        manifest = json.loads(original)
        manifest["ports"]["esp_idf"]["registry"] = {"namespace": "syntax1269"}
        path.write_text(json.dumps(manifest), encoding="utf-8")
        findings = vv.validate_versions(self.root)
        self.assertTrue(any("registry is missing component" in f for f in findings), findings)
        self.assertTrue(any("registry is missing directory" in f for f in findings), findings)
        manifest["ports"]["esp_idf"]["registry"] = {
            "namespace": "syntax1269",
            "component": "i2c_microsd_expansion",
            "directory": "missing_component",
        }
        path.write_text(json.dumps(manifest), encoding="utf-8")
        findings = vv.validate_versions(self.root)
        self.assertTrue(
            any("registry directory missing_component has no idf_component.yml" in f for f in findings),
            findings,
        )
        manifest["ports"]["esp_idf"]["registry"] = "syntax1269/i2c_microsd_expansion"
        path.write_text(json.dumps(manifest), encoding="utf-8")
        findings = vv.validate_versions(self.root)
        self.assertTrue(any("registry is not an object" in f for f in findings), findings)
        path.write_text(original, encoding="utf-8")

    def test_registry_component_needs_license_field_and_file(self):
        manifest = self.root / "ports/ESP-IDF/i2c_microsd_expansion/idf_component.yml"
        original = manifest.read_text(encoding="utf-8")
        manifest.write_text('version: "0.1.13"\n', encoding="utf-8")
        findings = vv.validate_versions(self.root)
        self.assertTrue(
            any("registry component needs a license field" in f for f in findings), findings
        )
        manifest.write_text(original, encoding="utf-8")
        license_file = self.root / "ports/ESP-IDF/i2c_microsd_expansion/LICENSE"
        license_file.unlink()
        findings = vv.validate_versions(self.root)
        self.assertTrue(
            any("registry component i2c_microsd_expansion has no LICENSE file" in f for f in findings),
            findings,
        )

    def test_registry_component_needs_matching_readme(self):
        component_readme = self.root / "ports/ESP-IDF/i2c_microsd_expansion/README.md"
        component_readme.write_text("different\n", encoding="utf-8")
        findings = vv.validate_versions(self.root)
        self.assertTrue(
            any("README.md differs from the port README.md" in f for f in findings), findings
        )
        component_readme.unlink()
        findings = vv.validate_versions(self.root)
        self.assertTrue(
            any("registry component i2c_microsd_expansion has no README.md" in f for f in findings),
            findings,
        )

    def test_registry_component_requires_the_port_readme(self):
        (self.root / "ports/ESP-IDF/README.md").unlink()
        findings = vv.validate_versions(self.root)
        self.assertTrue(any("port README.md is missing" in f for f in findings), findings)

    def test_registry_component_accepts_license_txt_and_license_formats(self):
        component = self.root / "ports/ESP-IDF/i2c_microsd_expansion"
        license_file = component / "LICENSE"
        manifest = component / "idf_component.yml"
        original = manifest.read_text(encoding="utf-8")
        license_file.rename(component / "LICENSE.txt")
        self.assertEqual(vv.validate_versions(self.root), [])
        for value in ("MIT", "'MIT'", '"MIT" # SPDX', "MIT # comment"):
            manifest.write_text(f'version: "0.1.13"\nlicense: {value}\n', encoding="utf-8")
            findings = vv.validate_versions(self.root)
            self.assertFalse(any("needs a license field" in f for f in findings), (value, findings))
        for value in ('""', "''", "# comment"):
            manifest.write_text(f'version: "0.1.13"\nlicense: {value}\n', encoding="utf-8")
            findings = vv.validate_versions(self.root)
            self.assertTrue(
                any("registry component needs a license field" in f for f in findings),
                (value, findings),
            )
        manifest.write_text(original, encoding="utf-8")
        (component / "LICENSE.txt").rename(license_file)

    def test_exported_tree_checks_registry_license(self):
        tree = self.root / "export"
        write(tree / "LICENSE", "MIT\n")
        write(tree / "README.md", "readme\n")
        write(tree / "CHANGELOG.md", "## [0.1.13] - 2026-12-19\n")
        write(tree / "wiki/Protocol-Reference.md", "protocol\n")
        write(tree / "docs/conf.py", 'version = "0.1.13"\nrelease = "0.1.13"\n')
        component = tree / "i2c_microsd_expansion"
        write(component / "idf_component.yml", 'version: "0.1.13"\nlicense: "MIT"\n')
        write(component / "LICENSE", "MIT\n")
        write(component / "README.md", "readme\n")
        self.assertEqual(vv.validate_exported_tree(tree, "esp_idf", "0.1.13", self.root), [])
        (component / "LICENSE").unlink()
        findings = vv.validate_exported_tree(tree, "esp_idf", "0.1.13", self.root)
        self.assertTrue(
            any("registry component i2c_microsd_expansion has no LICENSE file" in f for f in findings),
            findings,
        )
        write(component / "idf_component.yml", 'version: "0.1.13"\nlicense: ""\n')
        findings = vv.validate_exported_tree(tree, "esp_idf", "0.1.13", self.root)
        self.assertTrue(
            any("registry component needs a license field" in f for f in findings), findings
        )
        write(component / "README.md", "stale\n")
        findings = vv.validate_exported_tree(tree, "esp_idf", "0.1.13", self.root)
        self.assertTrue(
            any("README.md differs from the port README.md" in f for f in findings), findings
        )
        (component / "README.md").unlink()
        findings = vv.validate_exported_tree(tree, "esp_idf", "0.1.13", self.root)
        self.assertTrue(any("has no README.md" in f for f in findings), findings)

    def test_circuitpython_pyproject_mismatch_names_file_and_field(self):
        path = self.root / "ports/CircuitPython/pyproject.toml"
        path.write_text('[project]\nname = "test"\nversion = "9.9.9"\n', encoding="utf-8")
        findings = vv.validate_versions(self.root)
        matched = [f for f in findings if "pyproject.toml" in f]
        self.assertTrue(matched)
        self.assertIn("project.version", matched[0])
        self.assertIn("9.9.9", matched[0])
        self.assertIn("1.0.28", matched[0])

    def test_exported_tree_validates_pyproject_and_startup_files(self):
        tree = self.root / "export"
        write(tree / "LICENSE", "MIT\n")
        write(tree / "README.md", "readme\n")
        write(tree / "CHANGELOG.md", "## [1.0.28] - 2026-12-19\n")
        write(tree / "wiki/Protocol-Reference.md", "protocol\n")
        write(tree / "pyproject.toml", '[project]\nname = "test"\nversion = "1.0.28"\n')
        write(tree / "i2c_microsd_module/__init__.py", '__version__ = "1.0.28"\n')
        write(tree / "docs/conf.py", 'version = "1.0.28"\nrelease = "1.0.28"\n')
        self.assertEqual(vv.validate_exported_tree(tree, "circuitpython", "1.0.28"), [])
        (tree / "pyproject.toml").write_text(
            '[project]\nname = "test"\nversion = "9.9.9"\n', encoding="utf-8"
        )
        self.assertTrue(any("9.9.9" in f for f in vv.validate_exported_tree(tree, "circuitpython", "1.0.28")))
        (tree / "pyproject.toml").unlink()
        self.assertTrue(any("pyproject.toml" in f for f in vv.validate_exported_tree(tree, "circuitpython", "1.0.28")))
        (tree / "LICENSE").unlink()
        self.assertTrue(any("LICENSE" in f for f in vv.validate_exported_tree(tree, "circuitpython", "1.0.28")))

    def test_validation_evidence_current_versions_are_checked(self):
        path = self.root / "docs/validation-evidence.md"
        original = path.read_text(encoding="utf-8")
        path.write_text(
            original.replace("| Arduino | 0.0.1 (historical) | abc1234 | v19.12.8 | test board | 1 MHz | FAT16 | file roundtrip | 0.1.72 |",
                             "| Arduino | 0.0.1 (historical) | abc1234 | v19.12.8 | test board | 1 MHz | FAT16 | file roundtrip | 0.1.71 |"),
            encoding="utf-8",
        )
        findings = vv.validate_versions(self.root)
        self.assertTrue(
            any("docs/validation-evidence.md" in f and "arduino" in f
                and "0.1.71" in f and "0.1.72" in f for f in findings),
            findings,
        )
        path.write_text(original, encoding="utf-8")

    def test_validation_evidence_latest_tested_version_is_independent(self):
        path = self.root / "docs/validation-evidence.md"
        original = path.read_text(encoding="utf-8")
        path.write_text(
            original.replace("| Arduino | 0.0.1 (historical) |", "| Arduino | 9.9.9 (historical) |"),
            encoding="utf-8",
        )
        self.assertEqual(vv.validate_versions(self.root), [])
        path.write_text(original, encoding="utf-8")

    def test_validation_evidence_missing_duplicate_and_malformed_rows(self):
        path = self.root / "docs/validation-evidence.md"
        original = path.read_text(encoding="utf-8")
        lines = original.splitlines()
        missing = "\n".join(line for line in lines if not line.startswith("| CircuitPython |"))
        path.write_text(missing + "\n", encoding="utf-8")
        findings = vv.validate_versions(self.root)
        self.assertTrue(any("missing row" in f and "circuitpython" in f for f in findings), findings)

        zp_line = next(line for line in lines if line.startswith("| Zephyr |"))
        duplicate = original.rstrip("\n") + "\n" + zp_line + "\n"
        path.write_text(duplicate, encoding="utf-8")
        findings = vv.validate_versions(self.root)
        self.assertTrue(any("duplicate row" in f and "zephyr" in f for f in findings), findings)

        path.write_text(original.replace("| ESPHome | 0.0.1 (historical) | abc1234 | v19.12.8 | test board | 1 MHz | FAT16 | file roundtrip | 0.1.7 |",
                                         "| ESPHome | 0.0.1 (historical) | abc1234 | v19.12.8 | test board | 1 MHz | FAT16 | file roundtrip | 0.1.x |"),
                          encoding="utf-8")
        findings = vv.validate_versions(self.root)
        self.assertTrue(any("malformed" in f and "esphome" in f for f in findings), findings)

        path.write_text(original.replace("| Hardware tested (historical record only) |\n", "|  |\n", 1), encoding="utf-8")
        findings = vv.validate_versions(self.root)
        self.assertTrue(any("gap/status" in f and "arduino" in f for f in findings), findings)
        path.write_text(original, encoding="utf-8")

    def test_validation_evidence_wrong_width_and_trailing_table(self):
        path = self.root / "docs/validation-evidence.md"
        original = path.read_text(encoding="utf-8")
        duplicate = original.rstrip("\n") + "\n| Arduino | 0.0.1 | abc |\n"
        path.write_text(duplicate, encoding="utf-8")
        findings = vv.validate_versions(self.root)
        self.assertTrue(
            any("duplicate row" in f and "arduino" in f for f in findings), findings
        )

        arduino_row = next(
            line for line in original.splitlines() if line.startswith("| Arduino |")
        )
        malformed = original.replace(arduino_row, "| Arduino | 0.0.1 | abc |")
        path.write_text(malformed, encoding="utf-8")
        findings = vv.validate_versions(self.root)
        self.assertTrue(
            any("cells" in f and "arduino" in f for f in findings), findings
        )
        self.assertTrue(
            any("expected 10" in f for f in findings), findings
        )

        trailing = (
            original
            + "\n| Port | Latest physically tested version | Central source commit | Firmware banner | Board/runtime | I²C clock | Card/filesystem | Feature scenarios covered | Current manifest version | Gap/status |\n"
            + "|---|---|---|---|---|---|---|---|---|---|\n"
            + "| Arduino | 0.0.1 | abc1234 | v19.12.8 | test board | 1 MHz | FAT16 | file roundtrip | 9.9.9 | Hardware tested |\n"
        )
        path.write_text(trailing, encoding="utf-8")
        self.assertEqual(vv.validate_versions(self.root), [])
        path.write_text(original, encoding="utf-8")

    def test_report_shows_evidence_failure(self):
        path = self.root / "docs/validation-evidence.md"
        original = path.read_text(encoding="utf-8")
        path.write_text(
            original.replace("| Arduino | 0.0.1 (historical) | abc1234 | v19.12.8 | test board | 1 MHz | FAT16 | file roundtrip | 0.1.72 |",
                             "| Arduino | 0.0.1 (historical) | abc1234 | v19.12.8 | test board | 1 MHz | FAT16 | file roundtrip | 0.1.71 |"),
            encoding="utf-8",
        )
        report = self.root / "report.md"
        vv.write_report(report, self.root)
        arduino_row = next(line for line in report.read_text(encoding="utf-8").splitlines()
                           if line.startswith("| arduino |"))
        self.assertIn("FAIL", arduino_row)
        self.assertIn("docs/validation-evidence.md", arduino_row)
        path.write_text(original, encoding="utf-8")

    def test_report_lists_all_seven_ports(self):
        report = self.root / "report.md"
        vv.write_report(report, self.root)
        lines = [line for line in report.read_text(encoding="utf-8").splitlines() if line.startswith("|")]
        self.assertEqual(len(lines), 9)  # header + separator + seven ports
        self.assertIn("PASS", report.read_text(encoding="utf-8"))

    def test_cli_failure_returns_one(self):
        (self.root / "ports/Arduino/library.properties").write_text(
            "version=9.9.9\n", encoding="utf-8"
        )
        err = io.StringIO()
        with redirect_stderr(err):
            code = vv.main(["--root", str(self.root)])
        self.assertEqual(code, 1)
        self.assertIn("Arduino", err.getvalue())


if __name__ == "__main__":
    unittest.main(verbosity=2)
