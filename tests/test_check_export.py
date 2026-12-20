#!/usr/bin/env python3
"""Tests for scripts/check_export.py."""

from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import check_export as ce  # noqa: E402


def write(path: Path, text: str = "x\n") -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8")


class ExportTreeCheck(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix="export-check-")
        self.tree = Path(self.tmp.name) / "tree"
        for relpath in ("LICENSE", "README.md", "CHANGELOG.md", "wiki/Protocol-Reference.md",
                        "pyproject.toml", "i2c_microsd_module/__init__.py",
                        "docs/conf.py"):
            write(self.tree / relpath)

    def tearDown(self):
        self.tmp.cleanup()

    def test_valid_tree_passes(self):
        self.assertEqual(ce.check_export_tree(self.tree, "circuitpython", "1.0.28"), [])

    def test_missing_required_file_fails(self):
        for relpath in ("LICENSE", "README.md", "CHANGELOG.md",
                        "wiki/Protocol-Reference.md", "pyproject.toml"):
            target = self.tree / relpath
            content = target.read_text(encoding="utf-8")
            target.unlink()
            findings = ce.check_export_tree(self.tree, "circuitpython", "1.0.28")
            self.assertTrue(any(relpath in f for f in findings), (relpath, findings))
            write(target, content)

    def test_forbidden_entries_fail(self):
        cases = [
            (self.tree / ".git" / "config", "x\n", ".git"),
            (self.tree / "__pycache__" / "a.pyc", "x", "__pycache__"),
            (self.tree / "debug.log", "x\n", "debug.log"),
            (self.tree / "firmware.bin", "x", "firmware.bin"),
            (self.tree / "sdkconfig", "x\n", "sdkconfig"),
            (self.tree / "build" / "out.txt", "x\n", "build"),
            (self.tree / ".esphome" / "cache", "x\n", ".esphome"),
        ]
        for path, content, word in cases:
            write(path, content)
            findings = ce.check_export_tree(self.tree, "circuitpython", "1.0.28")
            self.assertTrue(any(word in f for f in findings), (path, findings))
            path.unlink()
            parent = path.parent
            while parent != self.tree and not any(parent.iterdir()):
                parent.rmdir()
                parent = parent.parent

    def test_valid_tree_under_dist_parent_passes(self):
        tree = Path(self.tmp.name) / "dist" / "tree"
        for relpath in ("LICENSE", "README.md", "CHANGELOG.md", "wiki/Protocol-Reference.md",
                        "pyproject.toml", "i2c_microsd_module/__init__.py"):
            write(tree / relpath)
        self.assertEqual(ce.check_export_tree(tree, "circuitpython", "1.0.28"), [])

    def test_unknown_port_fails(self):
        self.assertTrue(ce.check_export_tree(self.tree, "unknown", "1.0.0"))

    def test_sdkconfig_defaults_are_allowed(self):
        write(self.tree / "examples" / "basic" / "sdkconfig.defaults", "CONFIG_X=y\n")
        write(self.tree / "examples" / "basic" / "sdkconfig.defaults.esp32s3", "CONFIG_X=y\n")
        self.assertEqual(ce.check_export_tree(self.tree, "circuitpython", "1.0.28"), [])


if __name__ == "__main__":
    unittest.main(verbosity=2)
