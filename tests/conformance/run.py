#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 I2C microSD Expansion contributors
# SPDX-License-Identifier: MIT

"""Shared conformance matrix for the three mock-driven Python ports.

One runner drives each port's desktop mock through the shared scenarios listed
in ``scenarios.json`` (twenty-three scenarios). The compiled ports (Arduino,
ESP-IDF, Zephyr, ESPHome) are shown in ``--summary`` from ``coverage.json``:
each host port maps every catalog ID to ``host-pass`` (with a
``test_scenario_<id>`` symbol verified in the port's harness source) or to
``not-exposed`` with a non-empty reason.

Compiled-port statuses are shown as ``unit-pass: host stub tests (not mock)``
or ``not exposed: <reason>``; neither status is counted as a mock pass.
Missing or unknown scenario IDs and invalid coverage entries make the runner
exit 1.

Run from the public tree root:  python tests/conformance/run.py
Use ``--summary`` to print the seven-port Markdown status matrix.
Exit status: 0 when all mock-driven cells pass and coverage is valid, 1 otherwise.
"""

import argparse
import contextlib
import importlib
import io
import json
import pathlib
import re
import sys
import traceback

PUBLIC = pathlib.Path(__file__).resolve().parents[2]
CONFORMANCE_DIR = pathlib.Path(__file__).resolve().parent
SCENARIOS_PATH = CONFORMANCE_DIR / "scenarios.json"
COVERAGE_PATH = CONFORMANCE_DIR / "coverage.json"
PORTS = ("CircuitPython", "qwiic_Py", "MicroPython")
NATIVE = ("Arduino", "ESP-IDF", "Zephyr", "ESPHome")
HOST_PORTS = NATIVE
HARNESS_SOURCES = {
    "Arduino": PUBLIC / "ports" / "Arduino" / "tests" / "host" / "test_file_api.cpp",
    "ESP-IDF": PUBLIC / "ports" / "ESP-IDF" / "tests" / "host" / "test_transaction_errors.cpp",
    "Zephyr": PUBLIC / "ports" / "Zephyr" / "tests" / "host" / "test_microsdexp_errors.c",
    "ESPHome": PUBLIC / "ports" / "ESPHome" / "tests" / "host" / "test_component.cpp",
}


def _load_catalog():
    data = json.loads(SCENARIOS_PATH.read_text(encoding="utf-8"))
    rows = data.get("scenarios") if isinstance(data, dict) else data
    if not isinstance(rows, list) or not rows:
        raise ValueError("scenarios.json must contain a non-empty scenarios list")
    catalog = []
    seen = set()
    for row in rows:
        if not isinstance(row, dict):
            raise ValueError("each scenario must be an object")
        scenario_id = row.get("id")
        if not isinstance(scenario_id, str) or not scenario_id:
            raise ValueError("each scenario needs a non-empty string id")
        if scenario_id in seen:
            raise ValueError("duplicate scenario id: %s" % scenario_id)
        for key in ("title", "expected", "protocol_section"):
            if not isinstance(row.get(key), str) or not row[key].strip():
                raise ValueError("%s: missing %s" % (scenario_id, key))
        seen.add(scenario_id)
        catalog.append(row)
    return tuple(catalog)


def _load_coverage():
    data = json.loads(COVERAGE_PATH.read_text(encoding="utf-8"))
    if not isinstance(data, dict):
        raise ValueError("coverage.json must be a mapping")
    return data


SCENARIOS_CATALOG = _load_catalog()
SCENARIO_IDS = tuple(row["id"] for row in SCENARIOS_CATALOG)
COVERAGE = _load_coverage()


def _load(port, module):
    for path in (PUBLIC / "ports" / port / "tests", PUBLIC / "ports" / port):
        if str(path) not in sys.path:
            sys.path.insert(0, str(path))
    return importlib.import_module(module)


cp = _load("CircuitPython", "test_local")
q = _load("qwiic_Py", "test_qwiic_sd_expansion_py")
m = _load("MicroPython", "test_driver")


def _expected_symbol(scenario_id):
    return "test_scenario_" + scenario_id.replace("-", "_")


def _cp_check(scenario_id):
    name = _expected_symbol(scenario_id)
    return getattr(cp, name)


def _q_check(scenario_id):
    method = _expected_symbol(scenario_id)

    def check():
        case = q.TestSharedScenarios(method)
        getattr(case, method)()

    return check


def _m_check(scenario_id):
    name = _expected_symbol(scenario_id)
    return getattr(m, name)


SCENARIOS = tuple(
    (scenario_id, _cp_check(scenario_id), _q_check(scenario_id),
     _m_check(scenario_id))
    for scenario_id in SCENARIO_IDS
)

SUMMARY_COLUMNS = (
    ("Arduino", "Arduino"),
    ("CircuitPython", "CircuitPython"),
    ("Qwiic Python", "qwiic_Py"),
    ("MicroPython", "MicroPython"),
    ("ESP-IDF", "ESP-IDF"),
    ("Zephyr", "Zephyr"),
    ("ESPHome", "ESPHome"),
)
COMPILED_STATUS = "unsupported: no native mock suite (see 4.1)"
HOST_UNIT_STATUS = "unit-pass: host stub tests (not mock)"


def coverage_findings(coverage=None, harness_texts=None):
    """Return validation errors for the compiled-port coverage mapping."""
    cov = COVERAGE if coverage is None else coverage
    errors = []
    if not isinstance(cov, dict):
        return ["coverage.json must map host ports to scenario entries"]
    missing_ports = [port for port in HOST_PORTS if port not in cov]
    unknown_ports = sorted(port for port in cov if port not in HOST_PORTS)
    if missing_ports:
        errors.append("missing coverage for port(s): " + ", ".join(missing_ports))
    if unknown_ports:
        errors.append("unknown coverage port(s): " + ", ".join(unknown_ports))
    known_ids = set(SCENARIO_IDS)
    for port in HOST_PORTS:
        if port not in cov:
            continue
        entries = cov[port]
        if not isinstance(entries, dict):
            errors.append("%s: coverage must map scenario IDs to entries" % port)
            continue
        unknown_ids = sorted(set(entries) - known_ids)
        if unknown_ids:
            errors.append(
                "%s: unknown scenario ID(s): %s" % (port, ", ".join(unknown_ids))
            )
        for scenario_id in SCENARIO_IDS:
            if scenario_id not in entries:
                errors.append("%s: missing coverage for scenario %s" % (port, scenario_id))
                continue
            entry = entries[scenario_id]
            label = "%s/%s" % (port, scenario_id)
            if not isinstance(entry, dict):
                errors.append("%s: coverage entry must be an object" % label)
                continue
            status = entry.get("status")
            if status == "not-exposed":
                reason = entry.get("reason")
                if not isinstance(reason, str) or not reason.strip():
                    errors.append("%s: not-exposed entry requires a non-empty reason" % label)
            elif status == "host-pass":
                symbol = entry.get("test")
                expected = _expected_symbol(scenario_id)
                if symbol != expected:
                    errors.append(
                        "%s: host-pass test must be %s, got %r"
                        % (label, expected, symbol)
                    )
                    continue
                if harness_texts is not None:
                    source = harness_texts.get(port, "")
                    source_label = HARNESS_SOURCES[port].relative_to(PUBLIC).as_posix()
                else:
                    source_path = HARNESS_SOURCES[port]
                    source_label = source_path.relative_to(PUBLIC).as_posix()
                    try:
                        source = source_path.read_text(encoding="utf-8")
                    except OSError:
                        errors.append(
                            "%s: harness source %s is missing" % (label, source_label)
                        )
                        continue
                if re.search(r"\b%s\b" % re.escape(symbol), source) is None:
                    errors.append(
                        "%s: host-pass test symbol %s not found in %s"
                        % (label, symbol, source_label)
                    )
            else:
                errors.append(
                    "%s: invalid coverage status %r (expected host-pass or not-exposed)"
                    % (label, status)
                )
    return errors


def _cell(port, scenario_id):
    entry = COVERAGE.get(port, {}).get(scenario_id)
    if not isinstance(entry, dict):
        return "invalid coverage"
    status = entry.get("status")
    if status == "host-pass":
        return HOST_UNIT_STATUS
    if status == "not-exposed":
        reason = entry.get("reason")
        if isinstance(reason, str) and reason.strip():
            return "not exposed: " + reason.strip()
        return "not exposed: missing reason"
    return "invalid coverage"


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
    print("| Scenario | " + " | ".join(label for label, _ in SUMMARY_COLUMNS) + " |")
    print("|" + "---|" * (len(SUMMARY_COLUMNS) + 1))
    for name, cells in rows:
        by_port = dict(zip(PORTS, cells))
        out = []
        for label, key in SUMMARY_COLUMNS:
            if key in PORTS:
                out.append(by_port[key])
            else:
                out.append(_cell(key, name))
        print(f"| `{name}` | " + " | ".join(out) + " |")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--summary",
        action="store_true",
        help="print the seven-port Markdown status matrix",
    )
    args = parser.parse_args(argv)
    coverage_errors = coverage_findings()
    if coverage_errors:
        print("Conformance coverage errors:", file=sys.stderr)
        for error in coverage_errors:
            print(" - " + error, file=sys.stderr)
        return 1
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
