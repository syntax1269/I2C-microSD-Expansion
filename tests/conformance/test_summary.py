# SPDX-FileCopyrightText: 2026 I2C microSD Expansion contributors
# SPDX-License-Identifier: MIT

"""Self-check for the conformance runner's catalog, coverage and output.

Run from the public tree root:  python tests/conformance/test_summary.py
"""

import contextlib
import copy
import io
import json
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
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
EXPECTED_IDS = (
    "status-failed-short",
    "nack-during-write",
    "interrupted-append",
    "repeated-close-sync",
    "seek-eof-read",
    "mixed-read-write",
    "capability-reserved",
    "reboot-pending",
    "pending-query-refusal",
    "mode-switch",
    "multiple-addresses",
    "timeout-retry",
    "malformed-stream",
    "unexpected-bus-response",
    "metadata-query-guard",
    "zero-write-sync",
    "opdone-wrap",
    "queue-full-overflow",
    "interrupted-streaming-write",
    "read-prefetch-seek",
    "stale-capability-cache",
    "one-open-file",
    "write-then-read-guard",
)


class SummaryContract(unittest.TestCase):
    def setUp(self):
        self._coverage = copy.deepcopy(run.COVERAGE)

    def tearDown(self):
        run.COVERAGE = self._coverage

    def _run(self, argv):
        out = io.StringIO()
        err = io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            rc = run.main(argv)
        return rc, out.getvalue(), err.getvalue()

    def test_catalog_has_23_unique_scenarios_and_required_fields(self):
        data = json.loads(run.SCENARIOS_PATH.read_text(encoding="utf-8"))
        rows = data["scenarios"]
        self.assertEqual(len(rows), 23)
        self.assertEqual(tuple(row["id"] for row in rows), EXPECTED_IDS)
        self.assertEqual(run.SCENARIO_IDS, EXPECTED_IDS)
        for row in rows:
            for key in ("title", "expected", "protocol_section"):
                self.assertTrue(row.get(key, "").strip(), (row.get("id"), key))
        self.assertEqual(
            pathlib.Path(run.HARNESS_SOURCES["Arduino"]).name,
            "test_file_api.cpp",
        )

    def test_summary_is_markdown_matrix_with_all_ports_and_scenarios(self):
        rc, out, _err = self._run(["--summary"])
        self.assertEqual(rc, 0)
        lines = [line for line in out.splitlines() if line.startswith("|")]
        self.assertEqual(len(lines), 2 + len(run.SCENARIOS))
        header = [cell.strip() for cell in lines[0].strip("|").split("|")]
        self.assertEqual(header[0], "Scenario")
        self.assertEqual(tuple(header[1:]), PORT_COLUMNS)
        ids = [row[0] for row in run.SCENARIOS]
        self.assertEqual(len(ids), 23)
        self.assertEqual(tuple(ids), run.SCENARIO_IDS)
        self.assertEqual(len(set(ids)), len(ids))
        for line, sid in zip(lines[2:], ids):
            cells = [cell.strip() for cell in line.strip("|").split("|")]
            self.assertEqual(len(cells), 8, line)
            self.assertEqual(cells[0], f"`{sid}`")
            for port, status in zip(PORT_COLUMNS, cells[1:]):
                if port in ("CircuitPython", "Qwiic Python", "MicroPython"):
                    self.assertEqual(status, "pass", (sid, port))
                else:
                    self.assertEqual(status, run._cell(port, sid), (sid, port))
                    self.assertNotEqual(status, "pass", (sid, port))
                    self.assertNotEqual(status, "build-only", (sid, port))
                    self.assertTrue(
                        status == run.HOST_UNIT_STATUS
                        or status.startswith("not exposed: "),
                        (sid, port, status),
                    )
                    if status.startswith("not exposed: "):
                        self.assertGreater(len(status[len("not exposed: "):].strip()), 0)

    def test_host_coverage_is_complete_and_valid(self):
        self.assertEqual(run.coverage_findings(), [])
        self.assertEqual(set(run.COVERAGE), set(run.HOST_PORTS))
        for port in run.HOST_PORTS:
            entries = run.COVERAGE[port]
            self.assertEqual(set(entries), set(run.SCENARIO_IDS), port)
            for sid, entry in entries.items():
                self.assertIn(entry.get("status"), ("host-pass", "not-exposed"), (port, sid))
                if entry["status"] == "host-pass":
                    self.assertEqual(entry.get("test"), run._expected_symbol(sid))
                else:
                    self.assertTrue(entry.get("reason", "").strip(), (port, sid))

    def test_missing_coverage_id_blocks_summary(self):
        cov = copy.deepcopy(self._coverage)
        del cov["ESP-IDF"][run.SCENARIO_IDS[0]]
        run.COVERAGE = cov
        rc, out, err = self._run(["--summary"])
        self.assertEqual(rc, 1)
        self.assertEqual(out, "")
        self.assertIn("missing coverage", err)
        self.assertIn("ESP-IDF", err)
        self.assertIn(run.SCENARIO_IDS[0], err)

    def test_unknown_coverage_id_blocks_summary(self):
        cov = copy.deepcopy(self._coverage)
        cov["Zephyr"]["bogus-scenario"] = {"status": "not-exposed", "reason": "x"}
        run.COVERAGE = cov
        rc, _out, err = self._run(["--summary"])
        self.assertEqual(rc, 1)
        self.assertIn("unknown scenario ID", err)
        self.assertIn("bogus-scenario", err)

    def test_not_exposed_requires_reason_and_never_says_pass(self):
        cov = copy.deepcopy(self._coverage)
        port, sid = "Arduino", run.SCENARIO_IDS[0]
        cov[port][sid] = {"status": "not-exposed", "reason": ""}
        self.assertTrue(
            any("requires a non-empty reason" in msg
                for msg in run.coverage_findings(cov)),
            run.coverage_findings(cov),
        )
        run.COVERAGE = cov
        rc, _out, err = self._run(["--summary"])
        self.assertEqual(rc, 1)
        self.assertIn("requires a non-empty reason", err)

        cov[port][sid] = {"status": "not-exposed", "reason": "API absent in this port"}
        run.COVERAGE = cov
        self.assertFalse(run.coverage_findings(cov))
        cell = run._cell(port, sid)
        self.assertEqual(cell, "not exposed: API absent in this port")
        self.assertNotEqual(cell, "pass")

    def test_host_pass_symbol_must_appear_in_harness_source(self):
        cov = copy.deepcopy(self._coverage)
        port, sid = "Arduino", run.SCENARIO_IDS[0]
        symbol = run._expected_symbol(sid)
        cov[port][sid] = {"status": "host-pass", "test": symbol}
        other_sources = {
            name: run.HARNESS_SOURCES[name].read_text(encoding="utf-8")
            for name in run.HOST_PORTS if name != port
        }
        others = [
            run._expected_symbol(other_sid)
            for other_sid, entry in cov[port].items()
            if other_sid != sid and entry.get("status") == "host-pass"
        ]
        found = dict(other_sources)
        found[port] = "\n".join(
            "static void %s(void) {}" % name for name in others + [symbol]
        )
        self.assertEqual(run.coverage_findings(cov, harness_texts=found), [])
        missing_sources = dict(other_sources)
        missing_sources[port] = "\n".join(
            "static void %s(void) {}" % name for name in others
        ) + "\nstatic void other(void) {}"
        missing = run.coverage_findings(cov, harness_texts=missing_sources)
        self.assertTrue(missing)
        self.assertIn(symbol, missing[0])
        self.assertIn("test_file_api.cpp", missing[0])
        cov[port][sid] = {"status": "host-pass", "test": "test_scenario_wrong"}
        self.assertTrue(
            any("host-pass test must be" in msg for msg in run.coverage_findings(cov))
        )

    def test_generator_check_fails_after_mutating_temporary_header(self):
        script = run.PUBLIC / "scripts" / "generate_conformance_vectors.py"
        scenarios = run.SCENARIOS_PATH
        header = run.PUBLIC / "tests" / "conformance" / "conformance_vectors.h"
        with tempfile.TemporaryDirectory(prefix="conformance-vectors-") as tmp:
            root = pathlib.Path(tmp)
            (root / "scripts").mkdir()
            (root / "tests" / "conformance").mkdir(parents=True)
            shutil.copy2(script, root / "scripts" / "generate_conformance_vectors.py")
            shutil.copy2(scenarios, root / "tests" / "conformance" / "scenarios.json")
            shutil.copy2(header, root / "tests" / "conformance" / "conformance_vectors.h")
            temp_script = root / "scripts" / "generate_conformance_vectors.py"
            good = subprocess.run(
                [sys.executable, str(temp_script), "--check"],
                cwd=root, capture_output=True, text=True, timeout=30,
            )
            self.assertEqual(good.returncode, 0, good.stdout + good.stderr)
            with (root / "tests" / "conformance" / "conformance_vectors.h").open(
                "a", encoding="utf-8"
            ) as handle:
                handle.write("/* stale */\n")
            stale = subprocess.run(
                [sys.executable, str(temp_script), "--check"],
                cwd=root, capture_output=True, text=True, timeout=30,
            )
            self.assertEqual(stale.returncode, 1, stale.stdout + stale.stderr)
            self.assertIn("stale", stale.stderr)

    def test_summary_exits_nonzero_when_a_mock_cell_fails(self):
        original = run.SCENARIOS

        def boom():
            raise AssertionError("injected failure")

        try:
            run.SCENARIOS = (("injected-failure", boom, boom, boom),)
            rc, out, err = self._run(["--summary"])
        finally:
            run.SCENARIOS = original
        self.assertEqual(rc, 1)
        self.assertIn("| `injected-failure` |", out)
        self.assertIn("fail", out)
        self.assertIn("injected failure", err)

    def test_default_output_keeps_cell_counts_and_fail_exit(self):
        original = run.SCENARIOS
        try:
            rc, out, _err = self._run([])
            self.assertEqual(rc, 0)
            self.assertIn("69 mock-driven cells: 69 passed, 0 failed", out)

            def boom():
                raise AssertionError("injected default failure")

            run.SCENARIOS = (("injected-failure", boom, boom, boom),)
            rc2, out2, err2 = self._run([])
        finally:
            run.SCENARIOS = original
        self.assertEqual(rc2, 1)
        self.assertIn("0 passed, 3 failed", out2)
        self.assertIn("injected default failure", err2)


if __name__ == "__main__":
    unittest.main()
