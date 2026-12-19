# SPDX-FileCopyrightText: 2026 I2C microSD Expansion contributors
# SPDX-License-Identifier: MIT

"""Self-check for the conformance runner's Markdown matrix output.

Run from the public tree root:  python tests/conformance/test_summary.py
"""

import contextlib
import io
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import run  # noqa: E402

PORT_COLUMNS = (
    "Arduino",
    "CircuitPython",
    "Qwiic Python",
    "MicroPython",
    "ESP-IDF",
    "Zephyr",
    "ESPHome",
)


class SummaryContract(unittest.TestCase):
    def _run(self, argv):
        out = io.StringIO()
        err = io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            rc = run.main(argv)
        return rc, out.getvalue(), err.getvalue()

    def test_summary_is_markdown_matrix_with_all_ports_and_scenarios(self):
        rc, out, _err = self._run(["--summary"])
        self.assertEqual(rc, 0)
        lines = [line for line in out.splitlines() if line.startswith("|")]
        self.assertGreaterEqual(len(lines), 2 + len(run.SCENARIOS))
        header = [cell.strip() for cell in lines[0].strip("|").split("|")]
        self.assertEqual(header[0], "Scenario")
        self.assertEqual(tuple(header[1:]), PORT_COLUMNS)
        self.assertEqual(len(lines), 2 + len(run.SCENARIOS))
        ids = [row[0] for row in run.SCENARIOS]
        self.assertEqual(len(ids), 13)
        self.assertEqual(tuple(ids), run.SCENARIO_IDS)
        self.assertEqual(len(set(ids)), len(ids))
        for line, sid in zip(lines[2:], ids):
            cells = [cell.strip() for cell in line.strip("|").split("|")]
            self.assertEqual(len(cells), 8, line)
            self.assertEqual(cells[0], f"`{sid}`")
            for port, status in zip(PORT_COLUMNS, cells[1:]):
                if port in ("CircuitPython", "Qwiic Python", "MicroPython"):
                    self.assertEqual(status, "pass", (sid, port))
                elif sid in run.HOST_UNIT_COVERAGE.get(port, set()):
                    self.assertEqual(status, run.HOST_UNIT_STATUS, (sid, port))
                else:
                    self.assertTrue(
                        status.startswith("unsupported: "), (sid, port, status))
                    self.assertNotEqual(status, "pass")
                    self.assertNotEqual(status, "build-only")

    def test_host_unit_coverage_is_explicit_and_non_mock(self):
        self.assertTrue(run.HOST_UNIT_STATUS.startswith("unit-pass: "))
        self.assertIn("not mock", run.HOST_UNIT_STATUS)
        for port, covered in run.HOST_UNIT_COVERAGE.items():
            self.assertIn(port, PORT_COLUMNS)
            self.assertTrue(covered, port)
            self.assertTrue(covered <= set(run.SCENARIO_IDS), port)
        self.assertIn(("ESP-IDF", "status-failed-short"), [
            (port, sid) for port, covered in run.HOST_UNIT_COVERAGE.items()
            for sid in covered
        ])
        self.assertIn("timeout-retry", run.HOST_UNIT_COVERAGE["Zephyr"])

    def test_summary_exits_nonzero_when_a_mock_cell_fails(self):
        original = run.SCENARIOS

        def boom():
            raise AssertionError("injected failure")

        try:
            run.SCENARIOS = (
                ("injected-failure", boom, boom, boom),
            )
            rc, out, err = self._run(["--summary"])
        finally:
            run.SCENARIOS = original
        self.assertEqual(rc, 1)
        self.assertIn("| `injected-failure` |", out)
        self.assertIn("fail", out)
        self.assertIn("injected failure", err)

    def test_default_output_keeps_cell_counts_and_fail_exit(self):
        original = run.SCENARIOS

        def boom():
            raise AssertionError("injected default failure")

        try:
            rc, out, _err = self._run([])
        finally:
            run.SCENARIOS = original
        self.assertEqual(rc, 0)
        self.assertIn(f"{len(run.SCENARIOS) * 3} mock-driven cells", out)
        try:
            run.SCENARIOS = (("injected-failure", boom, boom, boom),)
            rc2, out2, err2 = self._run([])
        finally:
            run.SCENARIOS = original
        self.assertEqual(rc2, 1)
        self.assertIn("0 passed, 3 failed", out2)
        self.assertIn("injected default failure", err2)


if __name__ == "__main__":
    unittest.main()
