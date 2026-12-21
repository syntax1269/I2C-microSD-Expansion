#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 I2C microSD Expansion contributors
# SPDX-License-Identifier: MIT

"""Shared conformance matrix for the three mock-driven Python ports.

One runner drives each port's desktop mock through the same fourteen shared
scenarios:

- ``status-failed-short``: a failed STATUS read aborts the operation and is
  never treated as success.
- ``nack-during-write``: a NACKed WRITE fails safely or retries, and data
  committed after the retry stays valid.
- ``interrupted-append``: a failed append leaves the committed prefix and a
  later retry succeeds.
- ``repeated-close-sync``: repeated sync and close calls are idempotent and
  preserve committed bytes.
- ``seek-eof-read``: seek past EOF on a read handle is allowed and reads
  empty.
- ``mixed-read-write``: a read/write handle seeks, overwrites and preserves
  the other bytes.
- ``capability-reserved``: truncated or reserved capability frames fail
  cleanly without enabling optional features.
- ``reboot-pending``: reboot and abandoned async state clear pending work and
  invalidate cached capabilities.
- ``pending-query-refusal``: while an async op is pending, legacy queries,
  synchronous open, seek, format and close calls, and ``set_block_mode()``
  refuse locally and send no transaction.
- ``mode-switch``: the storage-mode guard refuses file calls locally and a
  same-mode switch is a no-op that keeps the open handle.
- ``multiple-addresses``: modules at other runtime addresses keep independent
  state and handles.
- ``timeout-retry``: a wait timeout reports TIMEOUT and a later wait
  succeeds.
- ``malformed-stream``: a short stream frame fails with INVALID and discards
  the partial data.
- ``unexpected-bus-response``: a wrong-answer device is rejected and never
  adopted.

The four compiled ports (Arduino, ESP-IDF, Zephyr, ESPHome) have no host mock;
their own native suites, not this runner, are their gate. Compiled-port cells
proven by the ESP-IDF or Zephyr host stub tests are shown as
``unit-pass: host stub tests (not mock)``. The remaining compiled-port cells
are shown as ``unsupported: no native mock suite (see 4.1)``. Neither status is
counted as a mock pass.

Run from the public tree root:  python tests/conformance/run.py
Use ``--summary`` to print the seven-port Markdown status matrix.
Exit status: 0 when all 42 mock-driven cells pass, 1 otherwise.
"""

import argparse
import contextlib
import importlib
import io
import pathlib
import sys
import traceback

PUBLIC = pathlib.Path(__file__).resolve().parents[2]
PORTS = ("CircuitPython", "qwiic_Py", "MicroPython")
NATIVE = ("Arduino", "ESP-IDF", "Zephyr", "ESPHome")

SCENARIO_IDS = (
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
)


def _load(port, module):
    for path in (PUBLIC / "ports" / port / "tests", PUBLIC / "ports" / port):
        if str(path) not in sys.path:
            sys.path.insert(0, str(path))
    return importlib.import_module(module)


cp = _load("CircuitPython", "test_local")
q = _load("qwiic_Py", "test_qwiic_sd_expansion_py")
m = _load("MicroPython", "test_driver")


def _cp_check(scenario_id):
    name = "test_scenario_" + scenario_id.replace("-", "_")
    return getattr(cp, name)


def _q_check(scenario_id):
    method = "test_scenario_" + scenario_id.replace("-", "_")

    def check():
        case = q.TestSharedScenarios(method)
        getattr(case, method)()

    return check


def _m_check(scenario_id):
    name = "test_scenario_" + scenario_id.replace("-", "_")
    return getattr(m, name)


SCENARIOS = tuple(
    (scenario_id, _cp_check(scenario_id), _q_check(scenario_id),
     _m_check(scenario_id))
    for scenario_id in SCENARIO_IDS
)

SUMMARY_COLUMNS = (
    ("Arduino", None),
    ("CircuitPython", "CircuitPython"),
    ("Qwiic Python", "qwiic_Py"),
    ("MicroPython", "MicroPython"),
    ("ESP-IDF", None),
    ("Zephyr", None),
    ("ESPHome", None),
)
COMPILED_STATUS = "unsupported: no native mock suite (see 4.1)"
HOST_UNIT_STATUS = "unit-pass: host stub tests (not mock)"
HOST_UNIT_COVERAGE = {
    "ESP-IDF": frozenset({
        "status-failed-short",
        "capability-reserved",
        "multiple-addresses",
    }),
    "Zephyr": frozenset({
        "status-failed-short",
        "capability-reserved",
        "multiple-addresses",
        "timeout-retry",
    }),
}


def _collect():
    rows = []
    failures = []
    for name, *checks in SCENARIOS:
        cells = []
        for port, check in zip(PORTS, checks):
            try:
                with contextlib.redirect_stdout(io.StringIO()):
                    check()
            except Exception:
                cells.append("fail")
                failures.append((name, port, traceback.format_exc()))
            else:
                cells.append("pass")
        rows.append((name, cells))
    return rows, failures


def _print_default(rows, failures):
    print("Shared conformance matrix - three mock-driven Python ports")
    print(f"{'scenario':<24}{'CircuitPython':<15}{'qwiic_Py':<11}{'MicroPython':<12}")
    print("-" * 62)
    for name, cells in rows:
        print(f"{name:<24}{cells[0].upper():<15}{cells[1].upper():<11}{cells[2].upper():<12}")
    print("-" * 62)
    total = len(SCENARIOS) * len(PORTS)
    print(f"{total} mock-driven cells: {total - len(failures)} passed, {len(failures)} failed")
    print("native suites (not mock-driven, not counted here): " + ", ".join(NATIVE))


def _print_summary(rows):
    header = "| Scenario | " + " | ".join(label for label, _ in SUMMARY_COLUMNS) + " |"
    print(header)
    print("|" + "---|" * (len(SUMMARY_COLUMNS) + 1))
    for name, cells in rows:
        by_port = dict(zip(PORTS, cells))
        out = []
        for label, key in SUMMARY_COLUMNS:
            if key is not None:
                out.append(by_port[key])
            elif name in HOST_UNIT_COVERAGE.get(label, ()):
                out.append(HOST_UNIT_STATUS)
            else:
                out.append(COMPILED_STATUS)
        print(f"| `{name}` | " + " | ".join(out) + " |")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--summary",
        action="store_true",
        help="print the seven-port Markdown status matrix",
    )
    args = parser.parse_args(argv)
    rows, failures = _collect()
    if args.summary:
        _print_summary(rows)
    else:
        _print_default(rows, failures)
    for name, port, detail in failures:
        print(f"\nFAIL {name} / {port}\n{detail}", file=sys.stderr)
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
