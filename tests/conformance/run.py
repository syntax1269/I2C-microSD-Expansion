#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 I2C microSD Expansion contributors
# SPDX-License-Identifier: MIT

"""Shared conformance matrix for the three mock-driven Python ports.

One runner drives each port's existing desktop mock through the same ten
scenarios:

1. failed pre-read        - a failed STATUS read must never baseline on 0
2. prime NACK             - a NACKed read prime is a failure, not a stream
3. card error mid-stream  - a failed drain must not report OK
4. NACK then retry        - a failed mode change must not poison the cache
5. decoy device           - a wrong-answer device must not be adopted
6. absent file            - a missing path is a clean failure, not success
7. async token latch      - a finished token answers the same on every poll and
                            reads no second frame; a failed STATUS read leaves
                            the operation pending, not complete
8. pending query refusal  - a query during a held async op refuses locally and
                            sends no transaction
9. positioning            - lazy read prime with seek before read, and a
                            refused non-zero seek origin
10. storage-mode guard    - cached raw storage mode refuses file-tier calls
                            locally before any bus traffic

The four compiled ports (Arduino, ESP-IDF, Zephyr, ESPHome) have no host mock;
their own native suites, not this runner, are their gate. They are shown as
``native`` in the matrix and are never counted as a mock pass.

Run from the public tree root:  python tests/conformance/run.py
Exit status: 0 when all 30 mock-driven cells pass, 1 otherwise.
"""

import importlib
import pathlib
import sys
import traceback

PUBLIC = pathlib.Path(__file__).resolve().parents[2]
PORTS = ("CircuitPython", "qwiic_Py", "MicroPython")
NATIVE = ("Arduino", "ESP-IDF", "Zephyr", "ESPHome")


def _load(port, module):
    for path in (PUBLIC / "ports" / port / "tests", PUBLIC / "ports" / port):
        if str(path) not in sys.path:
            sys.path.insert(0, str(path))
    return importlib.import_module(module)


cp = _load("CircuitPython", "test_local")
q = _load("qwiic_Py", "test_qwiic_sd_expansion_py")
m = _load("MicroPython", "test_driver")


# ---- CircuitPython ---------------------------------------------------------
def cp_failed_preread():
    cp.test_done_before_aborts_on_status_failure()


def cp_prime_nack():
    cp.test_open_read_prime_nack_is_not_success()


def cp_card_error():
    cp.test_read_now_keeps_card_error()


def cp_retry():
    cp.test_pin_mode_retries_after_nack()


def cp_decoy():
    cp.test_begin_rejects_decoy()


def cp_absent():
    b = cp.make_microSDexp()
    assert b.begin()
    assert b.open_read("NO-SUCH.TXT") is False
    assert b.last_error != cp.MicroSDExpError.OK


def cp_token_latch():
    # Poll twice: the second poll answers from the token and opens no frame.
    cp.test_poll_op_is_single_consumer()
    # A failed STATUS read leaves the op pending, so the next poll can still
    # see it finish -- the other half of the same contract.
    cp.test_poll_op_status_read_failure_keeps_op_pending()


# ---- qwiic_Py --------------------------------------------------------------
def _q(cls, method):
    case = getattr(q, cls)(method)
    getattr(case, method)()


def q_failed_preread():
    _q("TestCompletionBaseline", "test_done_before_aborts_on_status_failure")


def q_prime_nack():
    _q("TestReadCompletion", "test_open_read_prime_nack_is_not_success")


def q_card_error():
    _q("TestReadCompletion", "test_read_now_keeps_card_error")


def q_retry():
    _q("TestPinCacheOrder", "test_pin_mode_retries_after_nack")


def q_decoy():
    _q("TestQwiicContract", "test_begin_rejects_decoy")


def q_absent():
    dev, _bus = q.make_device()
    assert dev.open_read("NO-SUCH.TXT") is False
    assert dev.last_error != q.qwiic_sd_expansion_py.MicroSDExpError.OK


def q_token_latch():
    _q("TestAsyncStateConsistency", "test_poll_op_is_single_consumer")
    _q("TestAsyncStateConsistency", "test_poll_op_status_read_failure_keeps_op_pending")


# ---- MicroPython -----------------------------------------------------------
def m_failed_preread():
    m.test_status_preread_failure_aborts_instead_of_using_zero()


def m_prime_nack():
    bus = m._FakeBus(nack_cmds=[m.i2c_microsd.CMD_OPEN_READ])
    sd = m.I2CmicroSD(bus)
    assert sd.open_read("PRIME.TXT") is False


def m_card_error():
    # The barrier, pre-read, OPEN completion and result latch each read STATUS.
    bus = m._FakeBus(status_seq=[
        m._status_frame(op_done=0),
        m._status_frame(op_done=1, state=m.i2c_microsd.ST_COMPLETE),
        m._status_frame(op_done=1, state=m.i2c_microsd.ST_COMPLETE),
        m._status_frame(op_done=2, state=m.i2c_microsd.ST_COMPLETE),
        m._status_frame(op_done=2, state=m.i2c_microsd.ST_COMPLETE),
    ])
    sd = m.I2CmicroSD(bus)
    assert sd.open_read("CARD.TXT") is True, sd.last_error
    bus.nack_cmds = [m.CMD_READ]
    assert sd.read(4) == b""
    assert sd.last_error != m.MicroSDExpError.OK


def m_retry():
    m.test_pin_mode_retries_after_nack()


def m_decoy():
    m.test_begin_finds_module_after_nack_scan()


def m_absent():
    bus = m._FakeBus(status_seq=[m._status_frame(state=m.i2c_microsd.ST_ERROR)])
    sd = m.I2CmicroSD(bus)
    assert sd.open_read("NO-SUCH.TXT") is False
    assert sd.last_error == m.MicroSDExpError.OPEN_FAIL


def m_token_latch():
    m.test_poll_op_is_single_consumer()
    m.test_poll_op_status_read_failure_keeps_op_pending()


def cp_pending_query():
    cp.test_pending_async_refuses_legacy_queries()


def q_pending_query():
    _q("TestAsyncStateConsistency", "test_pending_async_refuses_legacy_queries")


def m_pending_query():
    m.test_pending_async_refuses_legacy_queries()


def cp_positioning():
    cp.test_seek_tell_open_read_write()


def q_positioning():
    _q("TestSeekTell", "test_seek_then_read_primes_once")
    _q("TestSeekTell", "test_seek_refusals")


def m_positioning():
    m.test_seek_tell_offset_read_write_roundtrip()
    m.test_seek_local_and_module_refusals()


def cp_storage_mode():
    cp.test_raw_mode_guard()


def q_storage_mode():
    _q("TestFileApi", "test_raw_mode_guard")


def m_storage_mode():
    m.test_raw_mode_guard()


SCENARIOS = (
    ("failed pre-read", cp_failed_preread, q_failed_preread, m_failed_preread),
    ("prime NACK", cp_prime_nack, q_prime_nack, m_prime_nack),
    ("card error mid-stream", cp_card_error, q_card_error, m_card_error),
    ("NACK then retry", cp_retry, q_retry, m_retry),
    ("decoy device", cp_decoy, q_decoy, m_decoy),
    ("absent file", cp_absent, q_absent, m_absent),
    ("async token latch", cp_token_latch, q_token_latch, m_token_latch),
    ("pending query refusal", cp_pending_query, q_pending_query, m_pending_query),
    ("positioning", cp_positioning, q_positioning, m_positioning),
    ("storage-mode guard", cp_storage_mode, q_storage_mode, m_storage_mode),
)


def main():
    print("Shared conformance matrix - three mock-driven Python ports")
    print(f"{'scenario':<24}{'CircuitPython':<15}{'qwiic_Py':<11}{'MicroPython':<12}")
    print("-" * 62)
    failures = []
    for name, *checks in SCENARIOS:
        cells = []
        for port, check in zip(PORTS, checks):
            try:
                check()
            except Exception:
                cells.append("FAIL")
                failures.append((name, port, traceback.format_exc()))
            else:
                cells.append("PASS")
        print(f"{name:<24}{cells[0]:<15}{cells[1]:<11}{cells[2]:<12}")
    print("-" * 62)
    print(f"{len(SCENARIOS) * len(PORTS)} mock-driven cells: "
          f"{len(SCENARIOS) * len(PORTS) - len(failures)} passed, {len(failures)} failed")
    print("native suites (not mock-driven, not counted here): " + ", ".join(NATIVE))
    for name, port, detail in failures:
        print(f"\nFAIL {name} / {port}\n{detail}")
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
