# SPDX-FileCopyrightText: 2026 I2C microSD Expansion contributors
# SPDX-License-Identifier: MIT

"""Desktop tests for the qwiic_sd_expansion_py driver (no hardware required).

Run from the library directory:

    python -m unittest discover -s tests -v

The suite drives the real driver against an in-memory module
(``tests/mock_qwiic.py``), so it covers the wire protocol, the flow pacing, the
Qwiic discovery metadata and the file/pin APIs.
"""

import os
import random
import unittest
from unittest import mock

import mock_qwiic
import qwiic_sd_expansion_py
from qwiic_sd_expansion_py import QwiicSDExpansion


def make_device(**kwargs):
    bus = mock_qwiic.MockI2CDriver()
    return QwiicSDExpansion(i2c_driver=bus, **kwargs), bus


class _DecoyDriver(mock_qwiic.MockI2CDriver):
    """A decoy at 0x6A and the real module at 0x6E."""

    def __init__(self, rev=1, banner=None):
        super().__init__()
        self.rev = rev
        self.banner = banner

    def _check(self, address):
        if address in (0x6A, 0x6E):
            return
        raise OSError(2, "NACK on address 0x%02X" % address)

    def isDeviceConnected(self, address):
        return address in (0x6A, 0x6E)

    def writeReadBlock(self, address, writeBytes, readNBytes):
        self._check(address)
        if address == 0x6A:
            if list(writeBytes) == [0x20]:
                return bytearray([self.rev, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0])
            if list(writeBytes) == [0x0F] and self.banner is not None:
                return bytearray(self.banner + b"\x00")
            raise OSError(2, "NACK on address 0x6A")
        return super().writeReadBlock(address, writeBytes, readNBytes)


class TestQwiicContract(unittest.TestCase):
    def test_package_metadata_is_project_owned(self):
        """setup.py names this project, uses Beta status and has no vendor contact."""
        setup_path = os.path.join(os.path.dirname(__file__), "..", "setup.py")
        with open(setup_path, encoding="utf-8") as handle:
            text = handle.read()
        self.assertIn("author='syntax1269'", text)
        self.assertIn("author_email='syntax1269@users.noreply.github.com'", text)
        self.assertIn("'Development Status :: 4 - Beta'", text)
        self.assertNotIn("Development Status :: 5 - Production/Stable", text)
        self.assertIn("https://github.com/syntax1269/I2C_microSD_Expansion_Qwiic_Py", text)
        self.assertIn("https://github.com/syntax1269/I2C-microSD-Expansion", text)
        self.assertNotIn("sparkfun" + ".com", text.lower())
        self.assertNotIn("info@" + "sparkfun", text.lower())
        self.assertNotIn("don" + "ate", text.lower())
        self.assertNotIn("don" + "ation", text.lower())

    def test_discovery_metadata(self):
        dev = QwiicSDExpansion
        self.assertEqual(dev.device_name, "I2C microSD Expansion")
        self.assertEqual(dev.available_addresses[0], 0x6E)
        self.assertEqual(
            sorted(dev.available_addresses), [0x6A, 0x6B, 0x6C, 0x6D, 0x6E, 0x6F]
        )
        # Qwiic_Py derives the class name from the module name by title-casing
        # the underscored parts; the alias must satisfy that lookup.
        derived = "Qwiic" + "".join(
            part.title() for part in "qwiic_sd_expansion_py".split("_")[1:]
        )
        self.assertEqual(derived, "QwiicSdExpansionPy")
        self.assertTrue(hasattr(qwiic_sd_expansion_py, derived))
        self.assertIs(getattr(qwiic_sd_expansion_py, derived), QwiicSDExpansion)

    def test_constructor_signature_defaults(self):
        microSDexp = QwiicSDExpansion(i2c_driver=mock_qwiic.MockI2CDriver())
        self.assertEqual(microSDexp.address, 0x6E)
        # A bogus address falls back to the default, like other Qwiic drivers
        microSDexp = QwiicSDExpansion(address=0x6C, i2c_driver=mock_qwiic.MockI2CDriver())
        self.assertEqual(microSDexp.address, 0x6C)

    def test_connected_and_begin(self):
        microSDexp, _bus = make_device()
        self.assertTrue(microSDexp.is_connected())
        self.assertTrue(microSDexp.connected)
        self.assertTrue(microSDexp.begin())

    def test_reboot_invalidates_capability_cache(self):
        """reboot() drops the cached frame so byte 21 reflects the new mode."""
        dev, bus = make_device()
        bus.microSDexp.storage_mode = 0
        self.assertTrue(dev.begin())
        caps = dev.capabilities()
        self.assertIsNotNone(caps)
        self.assertEqual(caps.current_storage_mode, 0)

        bus.microSDexp.storage_mode = 1
        self.assertTrue(dev.reboot())
        caps = dev.capabilities()
        self.assertIsNotNone(caps)
        self.assertEqual(caps.current_storage_mode, 1)

        bus.microSDexp.storage_mode = 0
        self.assertTrue(dev.reboot())
        caps = dev.capabilities()
        self.assertIsNotNone(caps)
        self.assertEqual(caps.current_storage_mode, 0)

    def test_begin_scans_runtime_address_range(self):
        bus = mock_qwiic.MockI2CDriver()
        bus.microSDexp.device_address = 0x6B
        microSDexp = QwiicSDExpansion(i2c_driver=bus)
        self.assertFalse(microSDexp.is_connected())
        self.assertTrue(microSDexp.begin())
        self.assertEqual(microSDexp.address, 0x6B)

    def test_begin_rejects_decoy(self):
        """A twelve-byte answer at 0x6A must not be adopted."""
        bus = _DecoyDriver()
        microSDexp = QwiicSDExpansion(i2c_driver=bus, address=0x6A)
        self.assertTrue(microSDexp.begin())
        self.assertEqual(microSDexp.address, 0x6E)

    def test_begin_rejects_bad_banner(self):
        """Rev 2 alone is not enough; the banner must name the product."""
        bus = _DecoyDriver(rev=2, banner=b"v9.9.9\nSome other device")
        microSDexp = QwiicSDExpansion(i2c_driver=bus, address=0x6A)
        self.assertTrue(microSDexp.begin())
        self.assertEqual(microSDexp.address, 0x6E)

    def test_sticky_error(self):
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        self.assertEqual(dev.sticky_error, qwiic_sd_expansion_py.MicroSDExpError.OK)
        self.assertFalse(dev.bitbang_set_mode(7))
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID)
        self.assertTrue(dev.version())       # later successful call
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.OK)
        self.assertEqual(dev.sticky_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID)
        dev.clear_error()
        self.assertEqual(dev.sticky_error, qwiic_sd_expansion_py.MicroSDExpError.OK)
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.OK)

    def test_no_module(self):
        bus = mock_qwiic.MockI2CDriver(microSDexp=mock_qwiic.MockMicroSDExp(address=0x50))
        microSDexp = QwiicSDExpansion(i2c_driver=bus)
        self.assertFalse(microSDexp.is_connected())
        self.assertFalse(microSDexp.begin())
        self.assertEqual(microSDexp.last_error, qwiic_sd_expansion_py.MicroSDExpError.NO_MODULE)
        self.assertEqual(microSDexp.version(), "")

    def test_failed_open_clears_phantom_file(self):
        """poll_op() must undo the optimistic _file_open when OPEN fails."""
        from qwiic_sd_expansion_py import (
            AsyncOp, OP_OPEN_WRITE, OP_OPEN_READ, MICROSDEXP_ERR_OPEN,
        )

        class DoneWithError:
            def __init__(self, done, err):
                self.op_done, self.error, self.result = done, err, 0

        for kind in (OP_OPEN_WRITE, OP_OPEN_READ):
            microSDexp, _bus = make_device()
            self.assertTrue(microSDexp.begin())
            op = AsyncOp()
            op.done_before = microSDexp.read_status().op_done
            op.kind = kind
            microSDexp._async_pending = True
            microSDexp._file_open = True  # what the submit path sets
            microSDexp._read_started = False

            writes = []
            microSDexp._write = lambda data: (writes.append(bytes(data)), True)[1]
            microSDexp.read_status = lambda: DoneWithError(
                (op.done_before + 1) & 0xFF, MICROSDEXP_ERR_OPEN
            )

            rc = microSDexp.poll_op(op)
            self.assertEqual(rc, MICROSDEXP_ERR_OPEN)
            self.assertFalse(microSDexp.file_open)
            self.assertFalse(microSDexp._read_started)
            self.assertEqual(writes, [])

    def test_async_abandonment_recovers(self):
        """Two busy polls, abandon, then reboot/begin must clear the op."""
        from qwiic_sd_expansion_py import AsyncOp

        microSDexp, _bus = make_device()
        self.assertTrue(microSDexp.begin())

        class Busy:
            def __init__(self, done):
                self.op_done, self.error, self.result = done, 0, 0

        orig = microSDexp.read_status
        op = AsyncOp()
        self.assertTrue(microSDexp.begin_open_write("ABANDON.TXT", op))
        microSDexp.read_status = lambda: Busy(op.done_before)  # never completes
        self.assertEqual(microSDexp.poll_op(op), qwiic_sd_expansion_py.ASYNC_BUSY)
        self.assertEqual(microSDexp.poll_op(op), qwiic_sd_expansion_py.ASYNC_BUSY)
        self.assertTrue(microSDexp._async_pending and microSDexp.file_open)

        # Synchronous calls while an op is pending are rejected, not interleaved.
        self.assertEqual(microSDexp.write(b"x"), 0)
        self.assertEqual(microSDexp.read(8), b"")
        self.assertFalse(microSDexp.close())
        self.assertFalse(microSDexp.sync())
        self.assertFalse(microSDexp.format())
        self.assertFalse(microSDexp.open_write("OTHER.TXT"))
        self.assertEqual(
            microSDexp.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID
        )

        # reboot() wipes the module's RAM and must clear the abandoned op.
        microSDexp.reboot()
        self.assertFalse(microSDexp._async_pending)
        self.assertFalse(microSDexp.file_open)
        microSDexp.read_status = orig
        op2 = AsyncOp()
        self.assertTrue(microSDexp.begin_open_write("AFTER.TXT", op2))

        # begin() (e.g. after a power cycle) also recovers without a reboot.
        other, _bus2 = make_device()
        self.assertTrue(other.begin())
        orig2 = other.read_status
        op3 = AsyncOp()
        self.assertTrue(other.begin_open_write("ABANDON2.TXT", op3))
        other.read_status = lambda: Busy(op3.done_before)
        self.assertEqual(other.poll_op(op3), qwiic_sd_expansion_py.ASYNC_BUSY)
        other.read_status = orig2  # the bus answers again; the op is still pending
        self.assertTrue(other.begin())
        self.assertFalse(other._async_pending)
        self.assertFalse(other.file_open)

    def test_single_handle_guardrails(self):
        """Mutating housekeeping rejects while a file is open; switch auto-closes."""
        dev, _bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.mkdir("DIR"))

        w = dev.open("B.TXT", "w")
        self.assertEqual(w.write(b"BBBB"), 4)
        self.assertTrue(w.close())

        a = dev.open("A.TXT", "w")
        self.assertEqual(a.write(b"PAYLOAD"), 7)  # left open on purpose

        self.assertFalse(dev.mkdir("D2"))
        self.assertFalse(dev.rmdir("DIR"))
        self.assertFalse(dev.remove("B.TXT"))
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID)
        # Metadata queries are refused locally while a writable stream is open.
        self.assertIs(dev.exists("B.TXT"), False)
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID)

        r = dev.open("B.TXT", "r")
        self.assertEqual(r.read(8), b"BBBB")
        self.assertTrue(r.close())
        chk = dev.open("A.TXT", "r")
        self.assertEqual(chk.read(16), b"PAYLOAD")
        chk.close()
        ok, present = dev.exists_checked("B.TXT")
        self.assertTrue(ok and present)


class TestClock(unittest.TestCase):
    def test_default_clock_and_roundtrip(self):
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        # Firmware boots at 2026-11-01 00:00:00.
        self.assertEqual(dev.read_clock(), (2026, 11, 1, 0, 0, 0))
        self.assertTrue(dev.last_ok)

        self.assertTrue(dev.set_clock(2026, 11, 22, 13, 45, 7))
        self.assertEqual(bus.microSDexp._clock, (26, 11, 22, 13, 45, 7))
        self.assertEqual(dev.read_clock(), (2026, 11, 22, 13, 45, 7))
        self.assertTrue(dev.last_ok)

        # 2255 is the largest year the one-byte offset can represent.
        self.assertTrue(dev.set_clock(2255, 12, 31, 23, 59, 59))
        self.assertEqual(dev.read_clock(), (2255, 12, 31, 23, 59, 59))

    def test_set_clock_validates_fields(self):
        dev, bus = make_device()
        invalid = qwiic_sd_expansion_py.MicroSDExpError.INVALID
        before = bus.microSDexp.transactions
        bad = [
            (1999, 11, 1, 0, 0, 0), (2256, 1, 1, 0, 0, 0),
            (2026, 0, 1, 0, 0, 0), (2026, 13, 1, 0, 0, 0),
            (2026, 1, 0, 0, 0, 0), (2026, 1, 32, 0, 0, 0),
            (2026, 1, 1, 24, 0, 0), (2026, 1, 1, 0, 60, 0),
            (2026, 1, 1, 0, 0, 60), (None, 1, 1, 0, 0, 0),
        ]
        for args in bad:
            self.assertFalse(dev.set_clock(*args), args)
            self.assertEqual(dev.last_error, invalid, args)
        # Rejected input must not touch the bus or the stored date/time.
        self.assertEqual(bus.microSDexp.transactions, before)
        self.assertEqual(bus.microSDexp._clock, (26, 11, 1, 0, 0, 0))

    def test_read_clock_short_frame(self):
        dev, bus = make_device()
        bus.microSDexp._clock_read_len = 5
        self.assertIsNone(dev.read_clock())
        self.assertEqual(
            dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID
        )
        bus.microSDexp._clock_read_len = None
        self.assertEqual(dev.read_clock(), (2026, 11, 1, 0, 0, 0))
        self.assertTrue(dev.last_ok)

    def test_read_clock_no_module(self):
        dead = mock_qwiic.MockI2CDriver(
            microSDexp=mock_qwiic.MockMicroSDExp(address=0x50)
        )
        dev = QwiicSDExpansion(i2c_driver=dead)
        self.assertIsNone(dev.read_clock())
        self.assertEqual(
            dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID
        )
        self.assertFalse(dev.set_clock(2026, 11, 1, 0, 0, 0))
        self.assertEqual(
            dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.NO_MODULE
        )

    def test_diagnostics_zero_pads_clock(self):
        dev, bus = make_device()
        self.assertTrue(dev.set_clock(2024, 1, 2, 3, 4, 5))
        self.assertIn("Current Date/Time: 2024-01-02 03:04:05", dev.diagnostics())
        bus.microSDexp._clock_read_len = 0
        self.assertIn("Current Date/Time: n/a", dev.diagnostics())


class TestFileApi(unittest.TestCase):
    def test_write_read_roundtrip(self):
        microSDexp, bus = make_device()
        self.assertTrue(microSDexp.begin())

        f = microSDexp.open("HELLO.TXT", "w")
        self.assertIsNotNone(f)
        self.assertEqual(f.write(b"HELLO-WORLD"), 11)
        self.assertTrue(f.close())
        self.assertEqual(bus.microSDexp.file_bytes("HELLO.TXT"), b"HELLO-WORLD")

        r = microSDexp.open("HELLO.TXT", "r")
        self.assertEqual(r.read(32), b"HELLO-WORLD")
        self.assertEqual(r.read(8), b"")
        r.close()

    def test_metadata_queries_refused_during_write_session(self):
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.open_write("/X.TXT"))
        self.assertEqual(dev.write(b"ABCD"), 4)
        before = bus.microSDexp.transactions
        wrong = qwiic_sd_expansion_py.MicroSDExpError.INVALID
        self.assertIs(dev.exists("/X.TXT"), False)
        self.assertEqual(dev.last_error, wrong)
        self.assertEqual(dev.file_size("/X.TXT"), 0)
        self.assertEqual(dev.last_error, wrong)
        self.assertEqual(dev.file_size64("/X.TXT"), 0)
        self.assertEqual(dev.last_error, wrong)
        self.assertIs(dev.is_directory("/X.TXT"), False)
        self.assertEqual(dev.last_error, wrong)
        self.assertEqual(bus.microSDexp.transactions, before)
        self.assertTrue(dev.sync())
        self.assertEqual(dev.write(b"EF"), 2)
        self.assertTrue(dev.close())
        self.assertTrue(dev.open_read("/X.TXT"))
        self.assertEqual(dev.file_size64("/X.TXT"), 6)
        self.assertEqual(dev.read(6), b"ABCDEF")
        self.assertTrue(dev.close())

    def test_metadata_queries_refused_after_write_then_read(self):
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.write_file("/RW.TXT", b"S" * 16))
        self.assertTrue(dev.open_read_write("/RW.TXT"))
        self.assertEqual(dev.write(b"W" * 100), 100)
        self.assertTrue(dev.seek(0))
        self.assertEqual(len(dev.read(8)), 8)
        before = bus.microSDexp.transactions
        wrong = qwiic_sd_expansion_py.MicroSDExpError.INVALID
        self.assertIs(dev.exists("/OTHER.BIN"), False)
        self.assertEqual(dev.last_error, wrong)
        self.assertEqual(dev.file_size("/OTHER.BIN"), 0)
        self.assertEqual(dev.last_error, wrong)
        self.assertEqual(dev.file_size64("/OTHER.BIN"), 0)
        self.assertEqual(dev.last_error, wrong)
        self.assertIs(dev.is_directory("/OTHER.BIN"), False)
        self.assertEqual(dev.last_error, wrong)
        self.assertEqual(bus.microSDexp.transactions, before)
        self.assertTrue(dev.close())

    def test_sync_waits_after_write_then_read(self):
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.write_file("/RW.TXT", b"S" * 16))
        self.assertTrue(dev.open_read_write("/RW.TXT"))
        self.assertEqual(dev.write(b"W" * 100), 100)
        self.assertTrue(dev.seek(0))
        self.assertEqual(len(dev.read(8)), 8)
        seen = []
        original = dev.wait_for_committed
        dev.wait_for_committed = lambda target, timeout_ms=5: (
            seen.append(target), False
        )[1]
        try:
            self.assertFalse(dev.sync())
        finally:
            dev.wait_for_committed = original
        self.assertEqual(seen, [100])
        self.assertTrue(dev.close())

    def test_metadata_queries_allowed_on_read_and_after_failed_query(self):
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.write_text("READ.TXT", "READ"))
        self.assertTrue(dev.open_read("READ.TXT"))
        self.assertIs(dev.exists("READ.TXT"), True)
        self.assertEqual(dev.file_size("READ.TXT"), 4)
        self.assertIs(dev.is_directory("READ.TXT"), False)
        self.assertEqual(dev.file_size64("READ.TXT"), 4)
        self.assertEqual(dev.read(2), b"RE")
        bus.microSDexp.nack_cmds = [qwiic_sd_expansion_py.MICROSDEXP_CMD_FILE_SIZE]
        self.assertEqual(dev.file_size_checked("READ.TXT"), (False, 0))
        self.assertNotEqual(
            dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.OK
        )
        self.assertEqual(dev.read(2), b"AD")
        self.assertTrue(dev.close())

    def test_non_ascii_path_roundtrip(self):
        # Protocol 9.1: non-ASCII names are UTF-8 on the wire and are never
        # rejected by the host; the module answers ERR_OPEN until it advertises
        # bitmap B bit 6 (UTF8_NAMES).
        microSDexp, bus = make_device()
        name = "di\u00e1-with-acute.txt"
        payload = b"utf-8 name\n"

        f = microSDexp.open(name, "w")
        self.assertIsNotNone(f, microSDexp.last_error)
        self.assertEqual(f.write(payload), len(payload))
        self.assertTrue(f.close())
        self.assertTrue(microSDexp.exists(name))
        self.assertEqual(microSDexp.file_size(name), len(payload))
        self.assertEqual(bus.microSDexp.file_bytes(name), payload)

        r = microSDexp.open(name, "r")
        self.assertIsNotNone(r, microSDexp.last_error)
        self.assertEqual(r.read(len(payload)), payload)
        r.close()

        self.assertEqual(
            [(e.name, e.size) for e in microSDexp.list_dir("/")],
            [(name, len(payload))],
        )
        self.assertTrue(microSDexp.remove(name))
        self.assertFalse(microSDexp.exists(name))

        # max_path counts encoded bytes: 200 x 'e-acute' is 400 bytes > 259.
        # valid_path() must reject what the senders reject, on the same measure.
        self.assertFalse(microSDexp.valid_path("/" + "\u00e9" * 200))
        self.assertEqual(
            microSDexp.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID
        )
        self.assertFalse(microSDexp.exists("/" + "\u00e9" * 200))
        self.assertEqual(
            microSDexp.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID
        )

    def test_large_write_is_chunked_within_block_limit(self):
        microSDexp, bus = make_device()
        payload = bytes(bytearray(range(200))) * 2  # 400 bytes
        f = microSDexp.open("BIG.BIN", "w")
        self.assertEqual(f.write(payload), len(payload))
        self.assertTrue(f.close())
        self.assertEqual(bus.microSDexp.file_bytes("BIG.BIN"), payload)
        self.assertLessEqual(bus.microSDexp.largest_write_payload, 32)

    def test_adc_requests_two_bytes(self):
        microSDexp, bus = make_device()
        bus.microSDexp.set_pin_layout(
            6, 1, (0x1F, 0x1D, 0x1D, 0x0D, 0x0F, 0x1F)
        )
        sizes = []
        orig = bus.writeReadBlock

        def recorded(address, writeBytes, readNBytes):
            if list(writeBytes) in ([0x18], [0x34]):
                sizes.append(readNBytes)
            return orig(address, writeBytes, readNBytes)

        bus.writeReadBlock = recorded
        microSDexp.adc_pa5()
        self.assertEqual(sizes, [2])
        sizes.clear()
        microSDexp.adc_pin(qwiic_sd_expansion_py.MICROSDEXP_PIN_PA4)
        self.assertEqual(sizes, [2])

    def test_write_on_read_handle_is_rejected(self):
        microSDexp, _bus = make_device()
        f = microSDexp.open("RO.TXT", "w")
        f.write(b"abc")
        f.close()
        r = microSDexp.open("RO.TXT", "r")
        self.assertEqual(r.write(b"x"), 0)
        self.assertEqual(
            microSDexp.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID
        )
        r.close()

    def test_write_now_uses_configured_chunk(self):
        microSDexp, bus = make_device()
        microSDexp.set_write_chunk_bytes(16)
        f = microSDexp.open("ASYNC.BIN", "w")
        self.assertEqual(microSDexp.write_now(bytes(40)), 16)
        self.assertLessEqual(bus.microSDexp.largest_write_payload, 16)
        f.close()

    def test_constructor_raises_without_driver(self):
        with mock.patch.object(
            qwiic_sd_expansion_py.qwiic_i2c, "getI2CDriver", return_value=None
        ):
            with self.assertRaises(RuntimeError):
                QwiicSDExpansion()

    def test_write_chunk_is_configurable(self):
        microSDexp, bus = make_device()
        microSDexp.set_write_chunk_bytes(16)
        self.assertEqual(microSDexp.write_chunk_bytes(), 16)
        f = microSDexp.open("TUNE.BIN", "w")
        f.write(bytes(50))
        f.close()
        self.assertEqual(len(bus.microSDexp.file_bytes("TUNE.BIN")), 50)
        self.assertLessEqual(bus.microSDexp.largest_write_payload, 16)

        microSDexp.set_write_chunk_bytes(999)
        self.assertEqual(microSDexp.write_chunk_bytes(), 512)

    def test_circuitpython_defaults_to_full_rx_block(self):
        # busio.I2C has no SMBus 32 B ceiling, so on CircuitPython the driver
        # starts at the firmware's 128 B RX block. Other backends stay at 32.
        microSDexp, _bus = make_device()
        self.assertEqual(microSDexp.write_chunk_bytes(), 32)

        real_sys = qwiic_sd_expansion_py.sys

        class _FakeCircuitPython(object):
            class implementation(object):
                name = "circuitpython"

        qwiic_sd_expansion_py.sys = _FakeCircuitPython
        try:
            microSDexp, _bus = make_device()
            self.assertEqual(microSDexp.write_chunk_bytes(), 512)
        finally:
            qwiic_sd_expansion_py.sys = real_sys

    def test_write_polls_status_only_on_nack(self):
        # The ACK path must not spend a STATUS turnaround per chunk: the
        # firmware publishes one RX block per transaction, so a fresh push is
        # always placeable.
        microSDexp, bus = make_device()
        f = microSDexp.open("PACE.BIN", "w")
        bus.microSDexp.status_reads = 0
        self.assertEqual(f.write(bytes(1024)), 1024)
        self.assertEqual(bus.microSDexp.status_reads, 0)
        self.assertTrue(f.close())
        self.assertEqual(len(bus.microSDexp.file_bytes("PACE.BIN")), 1024)

    def test_write_retries_after_nack(self):
        microSDexp, bus = make_device()
        microSDexp.set_flow_poll_ms(0)
        payload = b"0123456789" * 10
        f = microSDexp.open("RETRY.BIN", "w")
        bus.microSDexp.nack_writes = 3
        self.assertEqual(f.write(payload), len(payload))
        self.assertTrue(f.close())
        self.assertEqual(bus.microSDexp.file_bytes("RETRY.BIN"), payload)
        self.assertGreaterEqual(bus.microSDexp.status_reads, 1)

    def test_ack_paced_push_uses_full_chunk(self):
        # ACK pacing should fill each transaction to the configured chunk
        # instead of hesitating over a partly drained RX block.
        microSDexp, bus = make_device()
        microSDexp.set_write_chunk_bytes(16)
        payload = bytes(bytearray(range(50)))
        f = microSDexp.open("CHUNK.BIN", "w")
        self.assertEqual(f.write(payload), len(payload))
        self.assertTrue(f.close())
        self.assertEqual(bus.microSDexp.file_bytes("CHUNK.BIN"), payload)
        self.assertEqual(bus.microSDexp.write_payload_sizes[:3], [16, 16, 16])

    def test_flow_poll_is_configurable(self):
        microSDexp, _bus = make_device()
        self.assertEqual(microSDexp.flow_poll_ms(), 1)
        microSDexp.set_flow_poll_ms(0)
        self.assertEqual(microSDexp.flow_poll_ms(), 0)
        microSDexp.set_flow_poll_ms(-5)
        self.assertEqual(microSDexp.flow_poll_ms(), 0)
        microSDexp.set_flow_poll_ms(4)
        self.assertEqual(microSDexp.flow_poll_ms(), 4)

    def test_portable_path_when_no_raw_bus(self):
        microSDexp, _bus = make_device()
        self.assertIsNone(microSDexp._raw_i2c)
        self.assertIsNone(microSDexp._raw_read)

    def test_raw_bus_detected_on_default_driver_path(self):
        # Documented usage is QwiicSDExpansion() with no driver argument. The
        # detection must look at the driver the constructor loaded into
        # self._i2c, not at the (None) argument, or CircuitPython users never
        # get the fast path the class advertises.
        bus = mock_qwiic.MockI2CDriver(raw=True)
        with mock.patch.object(
            qwiic_sd_expansion_py.qwiic_i2c, "getI2CDriver", return_value=bus
        ):
            microSDexp = QwiicSDExpansion()
        self.assertIs(microSDexp._i2c, bus)
        self.assertIs(microSDexp._raw_i2c, bus.raw)
        self.assertIs(microSDexp._raw_read, bus.raw)

        # The raw path carries a multi-block file end to end.
        self.assertTrue(microSDexp.begin())
        payload = bytes(bytearray((i * 11 + 5) & 0xFF for i in range(1024)))
        f = microSDexp.open("DEFAULT.BIN", "w")
        self.assertEqual(f.write(payload), len(payload))
        self.assertTrue(f.close())
        self.assertEqual(bus.microSDexp.file_bytes("DEFAULT.BIN"), payload)
        self.assertGreater(bus.raw.writes, 0)

    def test_raw_bus_write_and_read_roundtrip(self):
        # CircuitPython exposes busio.I2C as `_i2cbus`; the driver should
        # detect it and stream 128 B blocks through reusable buffers instead
        # of rebuilding a boxed list per transaction.
        bus = mock_qwiic.MockI2CDriver(raw=True)
        microSDexp = QwiicSDExpansion(i2c_driver=bus)
        self.assertTrue(microSDexp.begin())
        self.assertIsNotNone(microSDexp._raw_i2c)
        self.assertIsNotNone(microSDexp._raw_read)
        microSDexp.set_write_chunk_bytes(128)

        payload = bytes(bytearray((i * 7 + 3) & 0xFF for i in range(4096)))
        f = microSDexp.open("RAW.BIN", "w")
        self.assertEqual(f.write(payload), len(payload))
        self.assertTrue(f.close())
        self.assertEqual(bus.microSDexp.file_bytes("RAW.BIN"), payload)
        self.assertEqual(bus.microSDexp.largest_write_payload, 128)
        self.assertGreater(bus.raw.writes, 0)

        r = microSDexp.open("RAW.BIN", "r")
        self.assertEqual(r.read(len(payload)), payload)
        self.assertTrue(r.close())
        self.assertGreater(bus.raw.reads, 0)

    def test_raw_write_retries_after_nack(self):
        bus = mock_qwiic.MockI2CDriver(raw=True)
        microSDexp = QwiicSDExpansion(i2c_driver=bus)
        self.assertTrue(microSDexp.begin())
        microSDexp.set_write_chunk_bytes(128)
        payload = b"0123456789" * 10
        f = microSDexp.open("RAW_NACK.BIN", "w")
        bus.microSDexp.nack_writes = 2
        self.assertEqual(f.write(payload), len(payload))
        self.assertTrue(f.close())
        self.assertEqual(bus.microSDexp.file_bytes("RAW_NACK.BIN"), payload)
        self.assertGreaterEqual(bus.microSDexp.status_reads, 1)

    def test_raw_read_error_sets_no_module(self):
        bus = mock_qwiic.MockI2CDriver(raw=True)
        microSDexp = QwiicSDExpansion(i2c_driver=bus)
        self.assertIsNotNone(microSDexp._raw_read)

        def boom(*args, **kwargs):
            raise OSError(5, "bus error")

        bus.raw.writeto_then_readfrom = boom
        self.assertIsNone(
            microSDexp._read(qwiic_sd_expansion_py.MICROSDEXP_CMD_STATUS, 12)
        )
        self.assertEqual(
            microSDexp.last_error, qwiic_sd_expansion_py.MicroSDExpError.NO_MODULE
        )
        # The failed attempt must not leave the bus locked.
        self.assertTrue(bus.raw.try_lock())
        bus.raw.unlock()

    def test_append(self):
        microSDexp, bus = make_device()
        f = microSDexp.open("LOG.TXT", "a")
        f.write(b"one\n")
        f.write(b"two\n")
        f.close()
        self.assertEqual(bus.microSDexp.file_bytes("LOG.TXT"), b"one\ntwo\n")

    def test_queries_and_listing(self):
        microSDexp, bus = make_device()
        bus.microSDexp.seed_file("DATA.BIN", b"12345")
        bus.microSDexp.seed_file("SUB/IN.TXT", b"x")
        bus.microSDexp._dirs.add("/SUB")

        self.assertTrue(microSDexp.exists("DATA.BIN"))
        self.assertFalse(microSDexp.exists("NOPE.BIN"))
        self.assertEqual(microSDexp.file_size("DATA.BIN"), 5)
        self.assertEqual(microSDexp.file_size("NOPE.BIN"), 0)
        self.assertTrue(microSDexp.is_directory("SUB"))
        self.assertFalse(microSDexp.is_directory("DATA.BIN"))

        self.assertTrue(microSDexp.mkdir("NEWDIR"))
        self.assertTrue(microSDexp.exists("NEWDIR"))
        self.assertTrue(microSDexp.rmdir("NEWDIR"))
        self.assertFalse(microSDexp.exists("NEWDIR"))

        self.assertTrue(microSDexp.remove("DATA.BIN"))
        self.assertFalse(microSDexp.exists("DATA.BIN"))

        entries = microSDexp.list_dir("/")
        self.assertEqual(
            [(e.is_dir, e.name, e.size) for e in entries], [(False, "SUB/IN.TXT", 1)]
        )

    def test_invalid_paths_send_nothing(self):
        microSDexp, bus = make_device()
        before = bus.microSDexp.transactions
        self.assertFalse(microSDexp.exists(""))
        self.assertFalse(microSDexp.mkdir("X" * 300))
        self.assertIsNone(microSDexp.open("", "r"))
        self.assertEqual(microSDexp.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID)
        self.assertEqual(bus.microSDexp.transactions, before)

    def test_card_info_and_version(self):
        microSDexp, _bus = make_device()
        # The module answers 0x0F with the whole 3-line banner (no clock);
        # version() returns it verbatim, minus NUL padding and trailing space.
        banner = (
            "v0.0.0-mock\n"
            "I2C microSD Expansion\n"
            "Copyright (C) 2026 syntax1269@gmail.com"
        )
        self.assertEqual(microSDexp.version(), banner)
        self.assertEqual(microSDexp.firmware_banner(), banner)
        self.assertEqual(microSDexp.module_clock_hz(), 20000000)
        self.assertEqual(microSDexp.firmware_clock_hz(), 20000000)
        info = microSDexp.card_info()
        self.assertEqual(info.mounted, 1)
        self.assertEqual(info.fat_type, qwiic_sd_expansion_py.MICROSDEXP_FAT32)
        self.assertEqual(info.sector_count, 8388608)
        self.assertEqual(info.sck_hz, 5000000)

    def test_version_legacy_short_form(self):
        microSDexp, bus = make_device()
        bus.microSDexp._version = b"1.2.3"
        self.assertEqual(microSDexp.version(), "1.2.3")
        self.assertEqual(microSDexp.firmware_banner(), "1.2.3")
        # The clock no longer comes from the banner: both methods use 0x1B.
        self.assertEqual(microSDexp.module_clock_hz(), 20000000)
        self.assertEqual(microSDexp.firmware_clock_hz(), 20000000)

    def test_module_clock_hz(self):
        microSDexp, bus = make_device()
        self.assertEqual(microSDexp.module_clock_hz(), 20000000)
        self.assertTrue(microSDexp.last_ok)
        bus.microSDexp._module_clock = 8000000
        self.assertEqual(microSDexp.module_clock_hz(), 8000000)
        # The deprecated alias reads the same command.
        self.assertEqual(microSDexp.firmware_clock_hz(), 8000000)

        dead = mock_qwiic.MockI2CDriver(microSDexp=mock_qwiic.MockMicroSDExp(address=0x50))
        other = QwiicSDExpansion(i2c_driver=dead)
        self.assertEqual(other.module_clock_hz(), 0)
        self.assertEqual(other.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID)

    def test_pin_mode_and_pin_modes(self):
        from qwiic_sd_expansion_py import (
            MICROSDEXP_PIN_PA0, MICROSDEXP_PIN_PA1, MICROSDEXP_PIN_PA4,
            MICROSDEXP_PIN_PA5, MICROSDEXP_PIN_PA6, MICROSDEXP_PIN_PA7,
        )

        # Default board is six-pin: PA6/PA7 are the ID 2/3 names and all six
        # slots are present in the capability metadata.
        microSDexp, bus = make_device()
        self.assertTrue(microSDexp.begin())

        self.assertEqual(microSDexp.pin_mode(MICROSDEXP_PIN_PA5), 0)
        self.assertEqual(microSDexp.pin_mode(MICROSDEXP_PIN_PA6), 0)
        self.assertEqual(microSDexp.pin_mode(MICROSDEXP_PIN_PA7), 0)
        self.assertEqual(microSDexp.pin_mode(MICROSDEXP_PIN_PA0), 0xFF)
        self.assertEqual(microSDexp.pin_mode(MICROSDEXP_PIN_PA1), 0xFF)
        self.assertEqual(microSDexp.pin_mode(MICROSDEXP_PIN_PA4), 0xFF)
        self.assertEqual(
            microSDexp.pin_modes(),
            {"PA5": 0, "PA6": 0, "PA7": 0, "PA0": None, "PA1": None, "PA4": None},
        )
        self.assertTrue(microSDexp.last_ok)

        # One read per call, mapped by logical pin ID.
        before = bus.microSDexp.transactions
        microSDexp.pin_modes()
        self.assertEqual(bus.microSDexp.transactions, before + 1)

        # Modes outside the advertised mask are rejected without bus traffic.
        before = bus.microSDexp.transactions
        for pin, mode in (
            (MICROSDEXP_PIN_PA6, 1),
            (MICROSDEXP_PIN_PA7, 1),
            (MICROSDEXP_PIN_PA0, 1),
            (MICROSDEXP_PIN_PA0, 4),
            (MICROSDEXP_PIN_PA1, 4),
        ):
            self.assertFalse(microSDexp.set_pin_mode(pin, mode), (pin, mode))
        self.assertEqual(bus.microSDexp.transactions, before)
        self.assertEqual(
            microSDexp.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID
        )
        self.assertEqual(microSDexp.pin_mode(99), 0xFF)
        self.assertEqual(microSDexp.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID)

        # Six-pin mask checks against a fresh device.
        six, six_bus = make_device()
        six_bus.microSDexp.set_pin_layout(
            6, 1, (0x1F, 0x1D, 0x1D, 0x0D, 0x0F, 0x1F)
        )
        self.assertTrue(six.begin())
        self.assertEqual(
            six.pin_modes(),
            {"PA5": 0, "PA6": 0, "PA7": 0, "PA0": None, "PA1": None, "PA4": None},
        )
        self.assertEqual(six.pin_name(MICROSDEXP_PIN_PA6), "PA6")
        self.assertEqual(six.pin_name(MICROSDEXP_PIN_PA7), "PA7")
        self.assertEqual(
            six.pin_names(), ("PA5", "PA6", "PA7", "PA0", "PA1", "PA4")
        )
        caps = six.capabilities()
        self.assertEqual(caps.pin_name_scheme, 1)
        self.assertEqual(caps.pin_valid_modes, (0x1F, 0x1D, 0x1D, 0x0D, 0x0F, 0x1F))
        self.assertEqual(caps.valid_mode_mask(MICROSDEXP_PIN_PA6), 0x1D)
        self.assertTrue(caps.pin_supports_mode(MICROSDEXP_PIN_PA6, 4))
        self.assertFalse(caps.pin_supports_mode(MICROSDEXP_PIN_PA6, 1))

        self.assertTrue(six.set_pin_mode(MICROSDEXP_PIN_PA4, 4))
        self.assertEqual(six.pin_mode(MICROSDEXP_PIN_PA4), 4)
        self.assertEqual(six.pin_modes()["PA4"], 4)
        self.assertTrue(six.set_pin_mode(MICROSDEXP_PIN_PA0, 0))
        self.assertEqual(six.pin_modes()["PA0"], 0)
        self.assertTrue(six.set_pin_mode(MICROSDEXP_PIN_PA6, 4))
        self.assertEqual(six.pin_modes()["PA6"], 4)

        # Six-pin mode rules: PA6/PA7 have no PWM, PA0 is digital only,
        # PA1 has no analog input, PA4 has no analog-input mode? It does;
        # check PA4 PWM and PA1 analog rejection.
        before = six_bus.microSDexp.transactions
        for pin, mode in (
            (MICROSDEXP_PIN_PA6, 1),
            (MICROSDEXP_PIN_PA7, 1),
            (MICROSDEXP_PIN_PA0, 1),
            (MICROSDEXP_PIN_PA0, 4),
            (MICROSDEXP_PIN_PA1, 4),
        ):
            self.assertFalse(six.set_pin_mode(pin, mode), (pin, mode))
            self.assertEqual(
                six.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID
            )
        self.assertFalse(six.pwm_write(MICROSDEXP_PIN_PA6, 128))
        self.assertFalse(six.pwm_write(MICROSDEXP_PIN_PA7, 128))
        self.assertFalse(six.pwm_write(MICROSDEXP_PIN_PA0, 128))
        self.assertEqual(six_bus.microSDexp.transactions, before)

        self.assertTrue(six.set_pin_mode(MICROSDEXP_PIN_PA1, 1))
        self.assertTrue(six.pwm_write(MICROSDEXP_PIN_PA1, 128))
        self.assertEqual(six.adc_pin(MICROSDEXP_PIN_PA4), 0x5678)
        self.assertTrue(six.set_pin_mode(MICROSDEXP_PIN_PA4, 1))
        self.assertTrue(six.pwm_write(MICROSDEXP_PIN_PA4, 128))

    def test_capability_frame_fallbacks_and_missing_caps(self):
        from qwiic_sd_expansion_py import (
            Capabilities, MICROSDEXP_PIN_PA5, MICROSDEXP_PIN_PA6,
            MICROSDEXP_PIN_PA7, MICROSDEXP_PIN_PA0, MICROSDEXP_PIN_PA1,
            MICROSDEXP_PIN_PA4,
        )

        # Pre-extension frame: bytes 23..29 all zero, pin count decides.
        bus = mock_qwiic.MockI2CDriver()
        bus.microSDexp.set_pin_layout(6, 0, (0, 0, 0, 0, 0, 0))
        caps = Capabilities(bus.microSDexp._caps_bytes())
        self.assertEqual(caps.pin_name_scheme, 1)
        self.assertEqual(caps.pin_valid_modes, (0x1F, 0x1D, 0x1D, 0x0D, 0x0F, 0x1F))
        self.assertEqual(caps.pin_name(MICROSDEXP_PIN_PA6), "PA6")
        bus.microSDexp.set_pin_layout(3, 0, (0, 0, 0, 0, 0, 0))
        caps = Capabilities(bus.microSDexp._caps_bytes())
        self.assertEqual(caps.pin_name_scheme, 1)
        self.assertEqual(caps.pin_valid_modes, (0, 0, 0, 0, 0, 0))
        self.assertEqual(caps.pin_name(MICROSDEXP_PIN_PA7), "PA7")

        # Non-zero masks are authoritative; any other scheme byte normalizes.
        bus.microSDexp.set_pin_layout(
            6, 9, (0x1F, 0x1D, 0x1D, 0x0D, 0x0F, 0x1F)
        )
        caps = Capabilities(bus.microSDexp._caps_bytes())
        self.assertEqual(caps.pin_name_scheme, 1)
        self.assertEqual(caps.pin_valid_modes, (0x1F, 0x1D, 0x1D, 0x0D, 0x0F, 0x1F))
        self.assertEqual(caps.pin_name(MICROSDEXP_PIN_PA6), "PA6")

        for count in (0, 4, 5):
            bus.microSDexp.set_pin_layout(count, 1, (0, 0, 0, 0, 0, 0))
            caps = Capabilities(bus.microSDexp._caps_bytes())
            self.assertEqual(caps.pin_name_scheme, 1, count)
            self.assertEqual(caps.pin_valid_modes, (0, 0, 0, 0, 0, 0), count)
            self.assertFalse(caps.pin_supports_mode(MICROSDEXP_PIN_PA5, 0))

        # No CAPABILITIES frame: baseline allows all modes on every pin.
        nf_bus = mock_qwiic.MockI2CDriver()
        nf_bus.microSDexp.set_pin_layout(6, 1, (0x1F,) * 6)
        nf_bus.microSDexp.nack_read_cmds = [
            qwiic_sd_expansion_py.MICROSDEXP_CMD_CAPABILITIES
        ]
        nf = QwiicSDExpansion(i2c_driver=nf_bus)
        self.assertTrue(nf.begin())
        self.assertFalse(nf._caps_ok)
        for pin in (MICROSDEXP_PIN_PA5, MICROSDEXP_PIN_PA6, MICROSDEXP_PIN_PA7,
                    MICROSDEXP_PIN_PA0, MICROSDEXP_PIN_PA1, MICROSDEXP_PIN_PA4):
            for mode in range(5):
                self.assertTrue(nf.pin_supports_mode(pin, mode), (pin, mode))
        self.assertTrue(nf.set_pin_mode(MICROSDEXP_PIN_PA0, 1))
        self.assertTrue(nf.pwm_write(MICROSDEXP_PIN_PA0, 128))
        self.assertTrue(nf.set_pin_mode(MICROSDEXP_PIN_PA6, 4))
        self.assertEqual(nf.last_error, qwiic_sd_expansion_py.MicroSDExpError.OK)

        # Old firmware that NACKs 0x45 still works with safe legacy defaults.
        dev, bus = make_device()
        bus.microSDexp.nack_read_cmds = [
            qwiic_sd_expansion_py.MICROSDEXP_CMD_CAPABILITIES
        ]
        self.assertTrue(dev.begin())
        dev._query_capabilities = lambda: False
        self.assertEqual(
            dev.pin_names(), ("PA5", "PA6", "PA7", "PA0", "PA1", "PA4")
        )
        self.assertTrue(dev.set_pin_mode(MICROSDEXP_PIN_PA5, 0))
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.OK)

    def test_volume_name(self):
        microSDexp, bus = make_device()
        self.assertEqual(microSDexp.volume_name(), "SDCARD")
        self.assertTrue(microSDexp.last_ok)
        bus.microSDexp._volume_name = b"MYLABEL"
        self.assertEqual(microSDexp.volume_name(), "MYLABEL")
        bus.microSDexp._volume_name = b""
        self.assertEqual(microSDexp.volume_name(), "")
        self.assertTrue(microSDexp.last_ok)

    def test_diagnostics_layout(self):
        from qwiic_sd_expansion_py import MicroSDExpError

        microSDexp, _bus = make_device()
        self.assertTrue(microSDexp.begin())
        expected = "\n".join(
            [
                "I2C microSD Expansion",
                "---------------------",
                "Module detected:   yes",
                "Current Date/Time: 2026-11-01 00:00:00",
                "Protocol version:  2",
                "Firmware version:  v0.0.0-mock",
                "I2C microSD Expansion",
                "Copyright (C) 2026 syntax1269@gmail.com",
                "SD card detected:  yes",
                "Filesystem:        FAT32",
                "Volume Name:       SDCARD",
                "Capacity:          4096.0 MiB / 4.00 GiB",
                "Free space:        2048.0 MiB / 2.00 GiB",
                "I2C address:       0x6E",
                "I2C speed:         n/a (host bus)",
                "Module Clock:      20000000 Hz",
                "PIN PA5:           DIGITAL_OUTPUT",
                "PIN PA6:           DIGITAL_OUTPUT",
                "PIN PA7:           DIGITAL_OUTPUT",
                "PIN PA0:           absent",
                "PIN PA1:           absent",
                "PIN PA4:           absent",
                "Communication:     OK",
            ]
        )
        self.assertEqual(microSDexp.diagnostics(), expected)

        # The report is read-only from the caller's point of view.
        self.assertEqual(microSDexp.last_error, MicroSDExpError.OK)
        self.assertEqual(microSDexp.pin_mode(99), 0xFF)
        self.assertEqual(microSDexp.last_error, MicroSDExpError.INVALID)
        microSDexp.diagnostics()
        self.assertEqual(microSDexp.last_error, MicroSDExpError.INVALID)

    def test_op_completion_ignores_reboot(self):
        microSDexp, bus = make_device()
        self.assertTrue(microSDexp.begin())
        bus.microSDexp._op_done = 41
        # A module reset wraps opDone to 0 without completing anything.
        bus.microSDexp._op_done = 0
        bus.microSDexp._state = qwiic_sd_expansion_py.MICROSDEXP_ST_IDLE
        self.assertEqual(microSDexp.wait_for_op_complete(41, timeout_ms=20), -1)
        self.assertEqual(
            microSDexp.last_error, qwiic_sd_expansion_py.MicroSDExpError.TIMEOUT
        )
        # A real completion is still reported.
        self.assertTrue(microSDexp.mkdir("REALDIR"))
        done = bus.microSDexp._op_done
        self.assertEqual(microSDexp.wait_for_op_complete(done - 1), 0)

    def test_sync_card_error_with_result_at_target(self):
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.open_write("SYNCERR1.BIN"))
        self.assertEqual(dev.write(b"data"), 4)
        bus.microSDexp._state = qwiic_sd_expansion_py.MICROSDEXP_ST_ERROR
        bus.microSDexp._pending_result = 1 << 20
        self.assertFalse(dev.sync())
        self.assertEqual(
            dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.CARD_ERR
        )

    def test_sync_preserves_card_error_when_result_below_target(self):
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.open_write("SYNCERR2.BIN"))
        self.assertEqual(dev.write(b"data"), 4)
        bus.microSDexp._state = qwiic_sd_expansion_py.MICROSDEXP_ST_ERROR
        bus.microSDexp._pending_result = 0
        self.assertFalse(dev.sync())
        self.assertEqual(
            dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.CARD_ERR
        )

    def test_format(self):
        microSDexp, bus = make_device()
        bus.microSDexp.seed_file("OLD.TXT", b"x")
        self.assertTrue(microSDexp.format(0))
        self.assertFalse(microSDexp.exists("OLD.TXT"))


    def test_zero_length_and_chunk_boundaries(self):
        """Zero-length calls are clean no-ops; boundary sizes round-trip."""
        # The default desktop mock NACKs blocks over 32 B; widen it so the
        # 64 B full-build chunk can be exercised here.
        bus = mock_qwiic.MockI2CDriver(
            microSDexp=mock_qwiic.MockMicroSDExp(max_block_write=128)
        )
        dev = QwiicSDExpansion(i2c_driver=bus)
        self.assertTrue(dev.begin())
        self.assertEqual(dev.write(b""), 0)
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.OK)
        self.assertEqual(dev.read(0), b"")
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.OK)

        for chunk in (64, 16):  # full build and tiny-build chunk sizes
            dev.set_write_chunk_bytes(chunk)
            for size in (1, 63, 64, 65, 255, 256):
                payload = bytes(bytearray((i * 7 + 3) & 0xFF for i in range(size)))
                f = dev.open("BOUND.BIN", "w")
                self.assertEqual(f.write(payload), size, (chunk, size))
                self.assertTrue(f.close())
                r = dev.open("BOUND.BIN", "r")
                got = b""
                while len(got) < size:
                    part = r.read(min(128, size - len(got)))
                    if not part:
                        break
                    got += part
                self.assertEqual(got, payload, (chunk, size, len(got)))
                r.close()


    def test_chaotic_sequence(self):
        """500 seeded calls in random order: no exceptions, consistent errors.

        Host-side state-machine fuzz only.
        """
        from qwiic_sd_expansion_py import MICROSDEXP_PIN_PA5

        random.seed(42)
        dev, _bus = make_device()
        self.assertTrue(dev.begin())

        old_op = qwiic_sd_expansion_py.OP_TIMEOUT_MS
        old_commit = qwiic_sd_expansion_py.COMMIT_TIMEOUT_MS
        qwiic_sd_expansion_py.OP_TIMEOUT_MS = 5
        qwiic_sd_expansion_py.COMMIT_TIMEOUT_MS = 5
        # Default-argument timeouts are bound at definition time, so patch the
        # instance methods too; otherwise chaotic write()/close() would spend
        # seconds in the driver's deliberate flow-control retry loops.
        orig_woc = dev.wait_for_op_complete
        orig_wfc = dev.wait_for_committed
        dev.wait_for_op_complete = lambda db, timeout_ms=5: orig_woc(db, 5)
        dev.wait_for_committed = lambda target, timeout_ms=5: orig_wfc(target, 5)
        dev._flow_poll_ms = 0
        payload = bytes(bytearray((i * 7 + 3) & 0xFF for i in range(64)))
        calls = [
            lambda: dev.open_write("FUZZ.TXT"),
            lambda: dev.write(payload),
            lambda: dev.sync(),
            lambda: dev.close(),
            lambda: dev.open_read("FUZZ.TXT"),
            lambda: dev.read(16),
            lambda: dev.exists("FUZZ.TXT"),
            lambda: dev.list_dir("/"),
            lambda: dev.adc_pa5(),
            lambda: dev.show_neopixels(MICROSDEXP_PIN_PA5, bytes(12), 4),
        ]
        try:
            for i in range(500):
                try:
                    calls[random.randrange(len(calls))]()
                except (OSError, ValueError, IndexError, TypeError) as exc:
                    self.fail(f"iteration {i}: unexpected {exc!r}")
                self.assertEqual(dev.last_ok, dev.last_error == qwiic_sd_expansion_py.MicroSDExpError.OK, i)
                self.assertEqual(dev.file_open, dev._file_open, i)
        finally:
            qwiic_sd_expansion_py.OP_TIMEOUT_MS = old_op
            qwiic_sd_expansion_py.COMMIT_TIMEOUT_MS = old_commit
            dev.wait_for_op_complete = orig_woc
            dev.wait_for_committed = orig_wfc
            dev._flow_poll_ms = 10

        # Iteration 501: a clean valid round trip must still work completely.
        original = bytes(bytearray((i * 11 + 5) & 0xFF for i in range(256)))
        f = dev.open("FUZZ_FINAL.BIN", "w")
        self.assertIsNotNone(f)
        self.assertEqual(f.write(original), len(original))
        self.assertTrue(f.close())
        r = dev.open("FUZZ_FINAL.BIN", "r")
        got = b""
        while len(got) < len(original):
            part = r.read(min(64, len(original) - len(got)))
            if not part:
                break
            got += part
        r.close()
        self.assertEqual(got, original, (len(got), len(original)))

        def crc(data):
            c = 0xFFFFFFFF
            for byte in data:
                c ^= byte
                for _ in range(8):
                    c = ((c >> 1) ^ 0xEDB88320) if (c & 1) else (c >> 1)
            return c ^ 0xFFFFFFFF

        self.assertEqual(crc(got), crc(original))


    def test_extra_user_pins(self):
        """PA0/PA1/PA4 are addressable through the generic pin API."""
        from qwiic_sd_expansion_py import (
            MICROSDEXP_PIN_PA0, MICROSDEXP_PIN_PA1, MICROSDEXP_PIN_PA4,
            MICROSDEXP_PIN_PA5,
        )

        dev, _bus = make_device()
        _bus.microSDexp.set_pin_layout(
            6, 1, (0x1F, 0x1D, 0x1D, 0x0D, 0x0F, 0x1F)
        )
        self.assertTrue(dev.begin())

        # PA0: digital only.
        self.assertTrue(dev.set_pin_mode(MICROSDEXP_PIN_PA0, 0))
        self.assertFalse(dev.set_pin_mode(MICROSDEXP_PIN_PA0, 1))  # no PWM
        self.assertFalse(dev.pwm_write(MICROSDEXP_PIN_PA0, 128))
        self.assertTrue(dev.write_pin(MICROSDEXP_PIN_PA0, 1))

        # PA1: digital + PWM. The duty byte must reach the wire unchanged.
        self.assertTrue(dev.set_pin_mode(MICROSDEXP_PIN_PA1, 1))
        self.assertTrue(dev.pwm_write(MICROSDEXP_PIN_PA1, 128))
        self.assertEqual(
            _bus.microSDexp.control_values[
                mock_qwiic.protocol.MICROSDEXP_CMD_PA1_CONTROL], 128)
        self.assertTrue(dev.write_pin(MICROSDEXP_PIN_PA1, 200))
        self.assertEqual(
            _bus.microSDexp.control_values[
                mock_qwiic.protocol.MICROSDEXP_CMD_PA1_CONTROL], 200)

        # PA4: digital + PWM + ADC (AIN24).
        self.assertTrue(dev.set_pin_mode(MICROSDEXP_PIN_PA4, 4))
        self.assertEqual(dev.adc_pin(MICROSDEXP_PIN_PA4), 0x5678)

        self.assertEqual(dev.adc_pa5(), 0x1234)
        self.assertEqual(dev.adc_pin(MICROSDEXP_PIN_PA1), 0xFFFF)
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID)
        self.assertTrue(dev.card_present())
        self.assertTrue(dev.last_ok)
        _bus.microSDexp._card_present = False
        self.assertFalse(dev.card_present())
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.NO_CARD)


    def test_one_shot_file_helpers(self):
        """write_*/append_* commit and leave no open file behind."""
        dev, bus = make_device()
        self.assertTrue(dev.begin())

        self.assertTrue(dev.write_text("T.TXT", "hello"))
        self.assertFalse(dev._file_open)
        self.assertIn(5, bus.microSDexp.write_payload_sizes)
        self.assertTrue(dev.append_text("T.TXT", " more"))
        self.assertFalse(dev._file_open)
        self.assertTrue(dev.write_file("B.BIN", bytes([1, 2, 3])))
        self.assertIn(3, bus.microSDexp.write_payload_sizes)
        self.assertTrue(dev.append_file("B.BIN", bytes([4, 5])))
        self.assertFalse(dev._file_open)


    def test_vfs_stat_refused_during_write_session(self):
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.write_file("/OTHER.TXT", b"x"))
        vfs = qwiic_sd_expansion_py.I2CmicroSDVfs(dev)
        handle = vfs.open("/W.TXT", "w")
        self.assertEqual(handle.write(b"AB"), 2)
        with self.assertRaises(OSError) as caught:
            vfs.stat("/OTHER.TXT")
        self.assertEqual(caught.exception.args[0], 5)
        self.assertIsNone(handle.close())
        self.assertTrue(dev.open_read_write("/W.TXT"))
        self.assertEqual(dev.write(b"CD"), 2)
        self.assertTrue(dev.seek(0))
        self.assertEqual(len(dev.read(2)), 2)
        with self.assertRaises(OSError) as caught:
            vfs.stat("/OTHER.TXT")
        self.assertEqual(caught.exception.args[0], 5)
        self.assertTrue(dev.close())
        self.assertEqual(vfs.stat("/OTHER.TXT")[0], 0x8000)

    def test_vfs_facade(self):
        """VFS facade: open r/w/a, single-file guard, stat/statvfs, dirs."""
        dev, _bus = make_device()
        self.assertTrue(dev.begin())
        vfs = qwiic_sd_expansion_py.I2CmicroSDVfs(dev)
        vfs.mount()

        with vfs.open("/DATA.TXT", "w") as f:
            self.assertEqual(f.write(b"hello"), 5)
            self.assertEqual(f.write(" world"), 6)
            f.flush()
            self.assertFalse(f.readable())
            self.assertTrue(f.writable())
        self.assertEqual(vfs.stat("/DATA.TXT")[0], 0x8000)
        self.assertEqual(vfs.stat("/DATA.TXT")[6], 11)
        with vfs.open("DATA.TXT", "a") as f:
            self.assertEqual(f.write(b"!"), 1)
        with vfs.open("/DATA.TXT", "rb") as f:
            buf = bytearray(5)
            self.assertEqual(f.readinto(buf), 5)
            self.assertEqual(bytes(buf), b"hello")
            self.assertEqual(f.read(), b" world!")
        self.assertIn("DATA.TXT", vfs.listdir("/"))
        entries = list(vfs.ilistdir("/"))
        self.assertTrue(any(e[0] == "DATA.TXT" and e[1] == 0x8000 and e[3] == 12 for e in entries))

        # One open file at a time, matching the firmware session limit.
        holder = vfs.open("/DATA.TXT", "r")
        helper = qwiic_sd_expansion_py.I2CmicroSDVfs(dev)
        with self.assertRaises(OSError) as cm:
            helper.open("/DATA.TXT", "r")
        self.assertEqual(cm.exception.args[0], 24)
        holder.close()

        # Directories and missing paths.
        vfs.mkdir("/DIR")
        self.assertEqual(vfs.stat("/DIR")[0], 0x4000)
        vfs.rmdir("/DIR")
        with vfs.open("/TMP.TXT", "w") as f:
            f.write(b"x")
        vfs.remove("/TMP.TXT")
        with self.assertRaises(OSError) as cm:
            vfs.stat("/TMP.TXT")
        self.assertEqual(cm.exception.args[0], 2)
        with self.assertRaises(OSError) as cm:
            vfs.open("/MISSING.TXT", "r")
        self.assertEqual(cm.exception.args[0], 2)

        # statvfs: free blocks from CARD_INFO and f_namemax fallback/byte 22.
        st = vfs.statvfs("/")
        self.assertEqual(len(st), 10)
        self.assertEqual(st[0], 512)
        self.assertGreater(st[2], 0)
        self.assertGreater(st[3], 0)
        self.assertEqual(st[9], 255)

        # rename is deliberately unsupported until firmware rename exists.
        with self.assertRaises(OSError) as cm:
            vfs.rename("/DATA.TXT", "/NEW.TXT")
        self.assertEqual(cm.exception.args[0], 95)

        # Raw mode guard when a capability frame is cached.
        class _Caps(object):
            current_storage_mode = 1
            max_file_name = 255
        dev._caps = _Caps()
        with self.assertRaises(OSError) as cm:
            vfs.open("/DATA.TXT", "r")
        self.assertEqual(cm.exception.args[0], 22)
        vfs.umount()

    def test_vfs_support_table(self):
        """Pin every supported VFS operation and documented OSError mapping."""
        dev, _bus = make_device()
        self.assertTrue(dev.begin())
        vfs = qwiic_sd_expansion_py.I2CmicroSDVfs(dev)

        def expect(errno, fn):
            with self.assertRaises(OSError) as cm:
                fn()
            self.assertEqual(cm.exception.args[0], errno)

        expect(95, lambda: vfs.mount(mkfs=True))
        expect(95, lambda: vfs.rename("/A.TXT", "/B.TXT"))
        expect(95, lambda: vfs.ioctl(99))
        vfs.mount()
        for bad_mode in ("x", "r+", "w+", "a+"):
            expect(22, lambda m=bad_mode: vfs.open("/A.TXT", m))
        vfs.mount(readonly=True)
        expect(30, lambda: vfs.open("/A.TXT", "w"))
        vfs.mount()

        with vfs.open("/S.TXT", "w") as handle:
            self.assertEqual(handle.write(b"hi"), 2)
            handle.flush()
            self.assertTrue(handle.writable())
            self.assertFalse(handle.readable())
        with vfs.open("/S.TXT", "a") as handle:
            self.assertEqual(handle.write(b"!"), 1)
        with vfs.open("/S.TXT", "rb") as handle:
            buf = bytearray(1)
            self.assertEqual(handle.readinto(buf), 1)
            self.assertEqual(bytes(buf), b"h")
            self.assertEqual(handle.read(), b"i!")
        holder = vfs.open("/S.TXT", "r")
        expect(24, lambda: vfs.open("/S.TXT", "r"))
        holder.close()
        self.assertEqual(vfs.listdir("/"), ["S.TXT"])
        self.assertEqual(list(vfs.ilistdir("/"))[0][0], "S.TXT")
        self.assertEqual(vfs.stat("/S.TXT")[0], 0x8000)
        self.assertEqual(vfs.statvfs("/")[0], 512)
        vfs.mkdir("/D")
        vfs.rmdir("/D")
        vfs.remove("/S.TXT")
        vfs.sync()
        self.assertEqual(vfs.ioctl(1), 0)
        self.assertEqual(vfs.ioctl(3), 0)

        handle = vfs.open("/F.TXT", "w")
        handle.write(b"a")
        original_sync = handle._inner.sync
        handle._inner.sync = lambda: False
        expect(5, handle.flush)
        handle._inner.sync = original_sync
        self.assertTrue(handle.closed)
        self.assertFalse(vfs._file_in_use)
        with vfs.open("/F.TXT", "r") as reopened:
            self.assertEqual(reopened.read(), b"a")

        handle = vfs.open("/C.TXT", "w")
        handle.write(b"c")
        original_close = handle._inner.close

        def bad_close():
            original_close()
            return False

        handle._inner.close = bad_close
        expect(5, handle.close)
        self.assertTrue(handle.closed)
        self.assertFalse(vfs._file_in_use)
        with vfs.open("/C.TXT", "r") as reopened:
            self.assertEqual(reopened.read(), b"c")
        vfs.remove("/F.TXT")
        vfs.remove("/C.TXT")

        saved_caps = dev._caps

        class _Caps(object):
            current_storage_mode = 1
            max_file_name = 255

        dev._caps = _Caps()
        for action in (
            lambda: vfs.mount(),
            lambda: vfs.open("/X.TXT", "r"),
            lambda: vfs.listdir("/"),
            lambda: list(vfs.ilistdir("/")),
            lambda: vfs.stat("/"),
            lambda: vfs.statvfs("/"),
            lambda: vfs.mkdir("/X"),
            lambda: vfs.remove("/X.TXT"),
            lambda: vfs.rmdir("/X"),
            lambda: vfs.sync(),
        ):
            expect(22, action)
        dev._caps = saved_caps
        self.assertEqual(vfs.ioctl(2), 0)

    def test_raw_mode_guard(self):
        """Cached raw-mode frame rejects file-tier calls with WRONG_MODE."""
        self.assertEqual(qwiic_sd_expansion_py.MICROSDEXP_CMD_RAW_READ_SECTOR, 0x50)
        self.assertEqual(qwiic_sd_expansion_py.MICROSDEXP_CMD_RAW_WRITE_SECTOR, 0x51)
        self.assertEqual(qwiic_sd_expansion_py.MICROSDEXP_CMD_BLOCK_MODE, 0x53)
        self.assertEqual(qwiic_sd_expansion_py.MICROSDEXP_RAW_SECTOR_SIZE, 512)
        self.assertEqual(qwiic_sd_expansion_py.MICROSDEXP_CAP_RAW_READ, 1 << 20)
        self.assertEqual(qwiic_sd_expansion_py.MICROSDEXP_CAP_RAW_WRITE, 1 << 21)
        self.assertEqual(qwiic_sd_expansion_py.MICROSDEXP_CAP_BLOCK_MODE, 1 << 23)
        self.assertEqual(qwiic_sd_expansion_py.MICROSDEXP_CAPB_BLOCK_MODE_PERSIST, 1 << 4)
        dev, _bus = make_device()
        self.assertTrue(dev.begin())

        class _Caps(object):
            current_storage_mode = 1
            max_file_name = 255

        dev._caps = _Caps()
        dev._caps_ok = True
        wrong = qwiic_sd_expansion_py.MicroSDExpError.WRONG_MODE
        self.assertEqual(wrong, 11)
        self.assertFalse(dev.open_write("/X.BIN"))
        self.assertEqual(dev.last_error, wrong)
        self.assertFalse(dev.open_read("/X.BIN"))
        self.assertEqual(dev.last_error, wrong)
        self.assertFalse(dev.write_file("/X.BIN", b"data"))
        self.assertEqual(dev.last_error, wrong)
        self.assertFalse(dev.append_file("/X.BIN", b"data"))
        self.assertEqual(dev.last_error, wrong)
        self.assertFalse(dev.mkdir("/DIR"))
        self.assertEqual(dev.last_error, wrong)
        self.assertEqual(dev.exists_checked("/X.BIN"), (False, False))
        self.assertEqual(dev.last_error, wrong)
        self.assertEqual(dev.file_size_checked("/X.BIN"), (False, 0))
        self.assertEqual(dev.last_error, wrong)
        self.assertEqual(dev.list_dir("/"), [])
        self.assertEqual(dev.last_error, wrong)
        self.assertFalse(dev.format(0))
        self.assertEqual(dev.last_error, wrong)
        op = qwiic_sd_expansion_py.AsyncOp()
        self.assertFalse(dev.begin_open_write("/X.BIN", op))
        self.assertEqual(dev.last_error, wrong)
        self.assertFalse(dev.begin_format(0, op))
        self.assertEqual(dev.last_error, wrong)
        self.assertFalse(
            dev.begin_query(qwiic_sd_expansion_py.MICROSDEXP_CMD_FILE_EXISTS, "/X.BIN", op)
        )
        self.assertEqual(dev.last_error, wrong)



class TestPinsAndBitBang(unittest.TestCase):
    def test_pin_mode_dedup_and_save(self):
        microSDexp, bus = make_device()
        self.assertTrue(microSDexp.set_pin_mode(qwiic_sd_expansion_py.MICROSDEXP_PIN_PA5, 0))
        after_first = bus.microSDexp.transactions
        self.assertTrue(microSDexp.set_pin_mode(qwiic_sd_expansion_py.MICROSDEXP_PIN_PA5, 0))
        self.assertEqual(bus.microSDexp.transactions, after_first)
        microSDexp._last_error = qwiic_sd_expansion_py.MicroSDExpError.TIMEOUT
        self.assertTrue(microSDexp.set_pin_mode(qwiic_sd_expansion_py.MICROSDEXP_PIN_PA5, 0))
        self.assertEqual(
            microSDexp.last_error, qwiic_sd_expansion_py.MicroSDExpError.OK
        )
        self.assertTrue(microSDexp.write_pin(qwiic_sd_expansion_py.MICROSDEXP_PIN_PA5, 1))

        self.assertFalse(bus.microSDexp._eeprom_saved)
        self.assertTrue(microSDexp.save_pin_mode())
        self.assertTrue(bus.microSDexp._eeprom_saved)

        self.assertFalse(microSDexp.set_pin_mode(99, 0))
        self.assertEqual(microSDexp.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID)

    def test_neopixel_frame_limits_and_chunking(self):
        microSDexp, bus = make_device()
        self.assertTrue(microSDexp.set_pin_mode(qwiic_sd_expansion_py.MICROSDEXP_PIN_PA6, 0))

        frame = bytes(bytearray(range(255)))
        self.assertTrue(microSDexp.show_neopixels(qwiic_sd_expansion_py.MICROSDEXP_PIN_PA6, frame))
        self.assertEqual(bus.microSDexp._bb_pin, qwiic_sd_expansion_py.MICROSDEXP_PIN_PA6)
        self.assertEqual(bytes(bus.microSDexp._bb_ws[:255]), frame)
        self.assertEqual(bus.microSDexp._bb_len, 255)
        self.assertEqual(
            bus.microSDexp._bb_profile, qwiic_sd_expansion_py.MICROSDEXP_BITBANG_PROFILE_NEOPIXEL
        )
        self.assertLessEqual(bus.microSDexp.largest_write_payload, 32)

        # 86 pixels = 258 bytes does not fit the 256 B workspace
        self.assertFalse(
            microSDexp.show_neopixels(qwiic_sd_expansion_py.MICROSDEXP_PIN_PA6, bytes(258))
        )
        self.assertEqual(microSDexp.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID)

    def test_bitbang_clear(self):
        microSDexp, bus = make_device()
        microSDexp.bitbang_buffer(0, b"\xaa" * 40)
        self.assertTrue(microSDexp.bitbang_clear())
        self.assertEqual(bus.microSDexp._bb_len, 0)
        self.assertEqual(bytes(bus.microSDexp._bb_ws), bytes(256))

    def test_bitbang_workspace_bounds(self):
        microSDexp, bus = make_device()
        invalid = qwiic_sd_expansion_py.MicroSDExpError.INVALID

        # Filling the workspace to the last byte is legal.
        self.assertTrue(microSDexp.bitbang_buffer(240, bytes(16)))
        self.assertEqual(bus.microSDexp._bb_len, 256)
        self.assertTrue(microSDexp.bitbang_buffer(255, bytes(1)))

        # A request that would cross the 256 B end is refused, not clipped.
        self.assertFalse(microSDexp.bitbang_buffer(240, bytes(17)))
        self.assertEqual(microSDexp.last_error, invalid)
        self.assertFalse(microSDexp.bitbang_buffer(255, bytes(2)))
        self.assertFalse(microSDexp.bitbang_buffer(256, bytes(1)))
        self.assertFalse(microSDexp.bitbang_buffer(-1, bytes(1)))
        self.assertFalse(microSDexp.bitbang_buffer(0, b""))

        # The whole workspace in one call (split into transactions).
        self.assertTrue(microSDexp.bitbang_buffer(0, bytes(256)))
        self.assertEqual(bus.microSDexp._bb_len, 256)
        self.assertLessEqual(bus.microSDexp.largest_write_payload, 32)


class TestErrorSlot(unittest.TestCase):
    def test_error_slot_needs_no_instance_dict(self):
        """last_error must not need a writable instance __dict__.

        CircuitPython exposes an instance __dict__ as a read-only mapping, so
        a descriptor that writes through it raises TypeError on hardware while
        CPython accepts it. A __slots__ host has no __dict__ at all.
        """

        class Host:
            __slots__ = ("_last_error_value", "_sticky_error")

        slot = QwiicSDExpansion.__dict__["_last_error"]
        host = Host()
        slot.__set__(host, qwiic_sd_expansion_py.MicroSDExpError.CARD_ERR)
        self.assertEqual(slot.__get__(host), qwiic_sd_expansion_py.MicroSDExpError.CARD_ERR)
        self.assertEqual(host._sticky_error, qwiic_sd_expansion_py.MicroSDExpError.CARD_ERR)

        clean = Host()
        slot.__set__(clean, qwiic_sd_expansion_py.MicroSDExpError.OK)
        self.assertEqual(slot.__get__(clean), qwiic_sd_expansion_py.MicroSDExpError.OK)
        self.assertFalse(hasattr(clean, "_sticky_error"))

class TestCompletionBaseline(unittest.TestCase):
    """The done-before pre-read may never fall back to 0."""

    def test_done_before_aborts_on_status_failure(self):
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        sent = []
        real_write = dev._write

        def spy(cmd, *args, **kwargs):
            sent.append(bytes(cmd))
            return real_write(cmd, *args, **kwargs)

        dev._write = spy
        dev.read_status = lambda: None      # transient pre-read failure
        self.assertIsNone(dev._op_done_before())
        before = len(sent)
        self.assertEqual(dev.list_dir("/"), [])
        # The visible symptom of the old defect: a legacy op claimed success.
        self.assertEqual(
            dev._legacy_op(qwiic_sd_expansion_py.MICROSDEXP_CMD_OPEN_READ, "/x"),
            (102, 0))
        # Nothing was submitted with a guessed baseline.
        self.assertEqual(len(sent), before)


class TestReadCompletion(unittest.TestCase):
    """A read failure must survive the return, and a NACKed prime is a
    failure, not a primed stream."""

    def test_read_now_keeps_card_error(self):
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.open_write("ERRNOW.TXT"))
        self.assertEqual(dev.write(b"ABCDEFGH"), 8)
        self.assertTrue(dev.close())
        self.assertTrue(dev.open_read("ERRNOW.TXT"))
        bus.microSDexp.nack_read_cmds = [
            qwiic_sd_expansion_py.MICROSDEXP_CMD_READ]
        self.assertEqual(dev.read_now(4), b"")
        self.assertEqual(
            dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.CARD_ERR)

    def test_open_read_prime_nack_is_not_success(self):
        """open_read is lazy; a NACKed prime on the first read reports NO_FILE."""
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.open_write("PRIME.TXT"))
        self.assertEqual(dev.write(b"hello"), 5)
        self.assertTrue(dev.close())
        self.assertTrue(dev.open_read("PRIME.TXT"))
        self.assertEqual(bus.microSDexp.read_primes, 0)
        bus.microSDexp.nack_cmds = [qwiic_sd_expansion_py.MICROSDEXP_CMD_READ]
        self.assertEqual(dev.read(4), b"")
        self.assertEqual(
            dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.NO_FILE)
        self.assertFalse(dev.file_open)
        self.assertFalse(dev._read_started)


class TestPinCacheOrder(unittest.TestCase):
    """Cache a pin mode only after the module ACKs it."""

    def test_pin_mode_retries_after_nack(self):
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        pin = qwiic_sd_expansion_py.MICROSDEXP_PIN_PA6
        bus.microSDexp.nack_cmds = [
            qwiic_sd_expansion_py.MICROSDEXP_CMD_PA6_SET_MODE]
        self.assertFalse(dev.set_pin_mode(pin, 4))
        self.assertTrue(dev.set_pin_mode(pin, 4))
        self.assertEqual(bus.microSDexp._pa6_mode, 4)
        self.assertEqual(dev.pin_mode(pin), 4)


class TestAsyncStateConsistency(unittest.TestCase):
    """One token reports one answer, and a dead handle leaves no state."""

    def test_poll_op_is_single_consumer(self):
        """A finished token latches its answer; a repeat poll reads no STATUS."""
        from qwiic_sd_expansion_py import AsyncOp

        dev, bus = make_device()
        self.assertTrue(dev.begin())
        op = AsyncOp()
        self.assertTrue(dev.begin_open_write("LATCH.TXT", op))
        self.assertEqual(dev.poll_op(op), qwiic_sd_expansion_py.ASYNC_OK)
        self.assertTrue(op.complete)
        self.assertEqual(op.result, qwiic_sd_expansion_py.ASYNC_OK)

        # A second poll must not open a STATUS frame: with STATUS NACKed it
        # still answers the latched code instead of ASYNC_IOERR, and never a
        # later operation's error.
        bus.microSDexp.nack_read_cmds = [
            qwiic_sd_expansion_py.MICROSDEXP_CMD_STATUS
        ]
        self.assertEqual(dev.poll_op(op), qwiic_sd_expansion_py.ASYNC_OK)
        self.assertEqual(dev.poll_op(op), qwiic_sd_expansion_py.ASYNC_OK)
        # The NACK is still queued, so neither poll read a frame: a fresh read
        # would have consumed it and answered ASYNC_IOERR.
        self.assertEqual(
            bus.microSDexp.nack_read_cmds,
            [qwiic_sd_expansion_py.MICROSDEXP_CMD_STATUS],
        )
        self.assertTrue(dev.close())

    def test_poll_op_latches_failure(self):
        """A failed op reports the same error on every poll of its token."""
        from qwiic_sd_expansion_py import AsyncOp, MICROSDEXP_ERR_OPEN

        dev, bus = make_device()
        self.assertTrue(dev.begin())
        op = AsyncOp()
        self.assertTrue(dev.begin_open_read("MISSING.TXT", op))
        self.assertEqual(dev.poll_op(op), MICROSDEXP_ERR_OPEN)
        self.assertTrue(op.complete)
        self.assertEqual(op.result, MICROSDEXP_ERR_OPEN)
        self.assertFalse(dev.file_open)
        self.assertFalse(dev._read_started)
        bus.microSDexp.nack_read_cmds = [
            qwiic_sd_expansion_py.MICROSDEXP_CMD_STATUS
        ]
        self.assertEqual(dev.poll_op(op), MICROSDEXP_ERR_OPEN)

    def test_poll_op_status_read_failure_keeps_op_pending(self):
        """A failed repeated-START read leaves the async open pending, not open."""
        from qwiic_sd_expansion_py import AsyncOp

        dev, bus = make_device()
        self.assertTrue(dev.begin())
        op = AsyncOp()
        self.assertTrue(dev.begin_open_write("IOERR.TXT", op))
        bus.microSDexp.nack_read_cmds = [
            qwiic_sd_expansion_py.MICROSDEXP_CMD_STATUS
        ]
        self.assertEqual(dev.poll_op(op), qwiic_sd_expansion_py.ASYNC_IOERR)
        self.assertFalse(op.complete)
        self.assertTrue(dev._async_pending and dev.file_open)
        # The next poll sees the real completion and consumes it exactly once.
        self.assertEqual(dev.poll_op(op), qwiic_sd_expansion_py.ASYNC_OK)
        self.assertTrue(op.complete)
        self.assertFalse(dev._async_pending)
        self.assertTrue(dev.file_open)
        self.assertEqual(dev.write(b"x"), 1)
        self.assertTrue(dev.close())

    def test_poll_op_across_op_done_wraparound(self):
        """Completion is op_done != baseline, so 0xFF -> 0x00 is a finish."""
        from qwiic_sd_expansion_py import AsyncOp

        dev, bus = make_device()
        self.assertTrue(dev.begin())
        bus.microSDexp._op_done = 0xFF
        op = AsyncOp()
        self.assertTrue(dev.begin_open_write("WRAP.TXT", op))
        self.assertEqual(op.done_before, 0xFF)
        self.assertEqual(bus.microSDexp._op_done, 0x00)  # advanced and wrapped
        self.assertNotEqual(op.done_before, bus.microSDexp._op_done)
        self.assertEqual(dev.poll_op(op), qwiic_sd_expansion_py.ASYNC_OK)
        self.assertTrue(op.complete)
        self.assertEqual(op.result, qwiic_sd_expansion_py.ASYNC_OK)
        self.assertFalse(dev._async_pending)  # the wrap completed the op, once

    def test_async_open_read_prime_nack_is_not_success(self):
        """Async open_read is lazy; a NACKed prime on the first read fails."""
        from qwiic_sd_expansion_py import AsyncOp

        dev, bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.open_write("APRIME.TXT"))
        self.assertEqual(dev.write(b"hello"), 5)
        self.assertTrue(dev.close())

        op = AsyncOp()
        self.assertTrue(dev.begin_open_read("APRIME.TXT", op))
        self.assertEqual(dev.poll_op(op), qwiic_sd_expansion_py.ASYNC_OK)
        self.assertTrue(op.complete)
        self.assertEqual(op.result, qwiic_sd_expansion_py.ASYNC_OK)
        self.assertTrue(dev.file_open)
        self.assertFalse(dev._read_started)
        self.assertEqual(bus.microSDexp.read_primes, 0)
        bus.microSDexp.nack_cmds = [qwiic_sd_expansion_py.MICROSDEXP_CMD_READ]
        self.assertEqual(dev.read(4), b"")
        self.assertFalse(dev.file_open)
        self.assertFalse(dev._read_started)
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.NO_FILE)

    def test_begin_close_on_append_completes_immediately(self):
        """An append handle closes without a module op; the token polls OK."""
        from qwiic_sd_expansion_py import AsyncOp

        dev, _bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.open_append("APPEND.TXT"))
        op = AsyncOp()
        self.assertTrue(dev.begin_close(op))
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.OK)
        self.assertFalse(dev.file_open)
        self.assertEqual(dev.poll_op(op), qwiic_sd_expansion_py.ASYNC_OK)
        self.assertEqual(dev.poll_op(op), qwiic_sd_expansion_py.ASYNC_OK)

    def test_format_mode_is_validated(self):
        """Only 0/1/2 reach the wire; invalid values never reach the bus."""
        from qwiic_sd_expansion_py import AsyncOp

        dev, bus = make_device()
        self.assertTrue(dev.begin())
        before = bus.microSDexp.transactions
        for bad in (-1, 3, 255, 1.5, "0", True, None):
            self.assertFalse(dev.format(bad), bad)
            self.assertEqual(
                dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID, bad
            )
            op = AsyncOp()
            self.assertFalse(dev.begin_format(bad, op), bad)
            self.assertEqual(
                dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID, bad
            )
        self.assertEqual(bus.microSDexp.transactions, before)  # nothing was sent
        op = AsyncOp()
        self.assertTrue(dev.begin_format(2, op))
        self.assertEqual(dev.poll_op(op), qwiic_sd_expansion_py.ASYNC_OK)
        self.assertTrue(dev.format(2))
        self.assertEqual(bus.microSDexp._format_modes, [2, 2])
        self.assertTrue(dev.format(0))
        self.assertTrue(dev.format(1))
        self.assertEqual(bus.microSDexp._format_modes, [2, 2, 0, 1])

    def test_pin_mode_and_bitbang_pin_are_validated(self):
        """Out-of-range modes and unwired bit-bang pins never reach the bus."""
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        before = bus.microSDexp.transactions
        for bad in (-1, 5, 255, 1.0, "0", None):
            self.assertFalse(
                dev.set_pin_mode(qwiic_sd_expansion_py.MICROSDEXP_PIN_PA6, bad), bad
            )
            self.assertEqual(
                dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID, bad
            )
        self.assertEqual(bus.microSDexp.transactions, before)
        self.assertEqual(bus.microSDexp._pa6_mode, 0)

        for pin in (
            qwiic_sd_expansion_py.MICROSDEXP_PIN_PA0,
            qwiic_sd_expansion_py.MICROSDEXP_PIN_PA1,
            qwiic_sd_expansion_py.MICROSDEXP_PIN_PA4,
            7,
            99,
        ):
            self.assertFalse(dev.bitbang_set_mode(pin), pin)
            self.assertEqual(
                dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID, pin
            )
        self.assertEqual(bus.microSDexp.transactions, before)
        for pin in (
            qwiic_sd_expansion_py.MICROSDEXP_PIN_PA5,
            qwiic_sd_expansion_py.MICROSDEXP_PIN_PA6,
            qwiic_sd_expansion_py.MICROSDEXP_PIN_PA7,
        ):
            self.assertTrue(dev.bitbang_set_mode(pin), pin)
            self.assertEqual(bus.microSDexp._bb_pin, pin)

    def test_bitbang_clear_and_reboot_report_result(self):
        """Both transmit-only commands answer True on ACK and False on NACK."""
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.bitbang_buffer(0, b"\x01\x02"))
        self.assertTrue(dev.bitbang_clear())
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.OK)
        self.assertEqual(bus.microSDexp._bb_len, 0)

        bus.microSDexp.nack_cmds = [
            qwiic_sd_expansion_py.MICROSDEXP_CMD_BITBANG_CLEAR
        ]
        self.assertFalse(dev.bitbang_clear())
        self.assertEqual(
            dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.NO_MODULE
        )

        self.assertTrue(dev.reboot())
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.OK)
        bus.microSDexp.nack_cmds = [qwiic_sd_expansion_py.MICROSDEXP_CMD_REBOOT]
        self.assertFalse(dev.reboot())
        self.assertEqual(
            dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.NO_MODULE
        )

    def test_path_mode_and_read_are_validated(self):
        """Embedded NULs, unknown open modes and negative reads are refused."""
        dev, bus = make_device()
        self.assertTrue(dev.begin())

        before = bus.microSDexp.transactions
        for bad in ("BAD\x00NAME.TXT", "/a\x00", "\x00"):
            self.assertFalse(dev.valid_path(bad), bad)
            self.assertEqual(
                dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID, bad
            )
            self.assertIsNone(dev.open(bad, "w"), bad)
            self.assertEqual(
                dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID, bad
            )
        self.assertFalse(dev.file_open)

        for mode in ("x", "", 1, None):  # only the first char counts; "rw" is "r"
            self.assertIsNone(dev.open("OK.TXT", mode), mode)
            self.assertEqual(
                dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID, mode
            )
        self.assertFalse(dev.file_open)
        self.assertEqual(bus.microSDexp.transactions, before)

        self.assertTrue(dev.open_write("OK.TXT"))
        before = bus.microSDexp.transactions
        for bad in (-1, -255):
            # Clear first: the previous call's error must not stand in for the
            # error this one is supposed to raise.
            dev.clear_error()
            self.assertEqual(dev.read(bad), b"", bad)
            self.assertEqual(
                dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID, bad
            )
            dev.clear_error()
            self.assertEqual(dev.read_now(bad), b"", bad)
            self.assertEqual(
                dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID, bad
            )
        self.assertEqual(bus.microSDexp.transactions, before)
        self.assertEqual(dev.write(b"AB"), 2)
        self.assertTrue(dev.close())

    def test_state_cleanup_is_centralized(self):
        """A closed or failed handle leaves no file state behind, in any path."""
        dev, bus = make_device()
        self.assertTrue(dev.begin())

        def assert_clean(label):
            self.assertFalse(dev._file_open, label)
            self.assertFalse(dev._append_mode, label)
            self.assertFalse(dev._read_started, label)
            self.assertFalse(dev._async_pending, label)
            self.assertEqual((dev._written, dev._base_written), (0, 0), label)

        # A failed synchronous open.
        self.assertFalse(dev.open_read("NOPE.TXT"))
        assert_clean("failed open_read")

        # An append handle that is closed.
        self.assertTrue(dev.open_append("APP.TXT"))
        self.assertEqual(dev.write(b"x"), 1)
        self.assertTrue(dev.close())
        assert_clean("closed append")

        # A card error during a drain drops the stream with the state.
        self.assertTrue(dev.open_write("CE.TXT"))
        self.assertEqual(dev.write(b"DATA"), 4)
        self.assertTrue(dev.close())
        self.assertTrue(dev.open_read("CE.TXT"))
        bus.microSDexp._state = qwiic_sd_expansion_py.MICROSDEXP_ST_ERROR
        self.assertEqual(dev.read(4), b"")
        self.assertEqual(
            dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.CARD_ERR
        )
        assert_clean("card error in read")
        bus.microSDexp._state = qwiic_sd_expansion_py.MICROSDEXP_ST_IDLE

        # reset_async_state() clears the append mode too, not just the handle.
        self.assertTrue(dev.open_append("APP2.TXT"))
        dev.reset_async_state()
        assert_clean("reset_async_state")

    def test_legacy_op_result_failure_is_not_success(self):
        """A result read that fails after a good op is a failure, not (0, 0)."""
        dev, _bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.write_text("L.TXT", "abc"))

        # The op completes, but its answer frame cannot be read.
        dev._op_done_before = lambda: 3
        dev.wait_for_op_complete = lambda *args, **kwargs: 0
        dev.read_status = lambda: None
        self.assertEqual(
            dev._legacy_op(
                qwiic_sd_expansion_py.MICROSDEXP_CMD_FILE_SIZE, "L.TXT",
                want_result=True,
            ),
            (103, 0),
        )
        self.assertEqual(
            dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.NO_MODULE
        )
        self.assertEqual(dev.file_size_checked("L.TXT"), (False, 0))
        self.assertEqual(dev.exists_checked("L.TXT"), (False, False))

    def test_pending_async_refuses_legacy_queries(self):
        """While an async op is pending, legacy queries refuse locally."""
        from qwiic_sd_expansion_py import AsyncOp, ASYNC_BUSY
        dev, bus = make_device()
        bus.microSDexp._files["PRE.TXT"] = bytearray(b"x")
        self.assertTrue(dev.begin())

        class _Caps(object):
            features_a = qwiic_sd_expansion_py.MICROSDEXP_CAP_BLOCK_MODE
            features_b = qwiic_sd_expansion_py.MICROSDEXP_CAPB_BLOCK_MODE_PERSIST
            current_storage_mode = 0
            max_file_name = 255

        dev._caps = _Caps()
        dev._caps_ok = True
        bus.microSDexp.hold_ops = True
        op = AsyncOp()
        self.assertTrue(dev.begin_open_write("PENDING.TXT", op))
        self.assertEqual(dev.poll_op(op), ASYNC_BUSY)
        before = bus.microSDexp.transactions
        wrong = qwiic_sd_expansion_py.MicroSDExpError.INVALID
        self.assertEqual(dev.exists_checked("PRE.TXT"), (False, False))
        self.assertEqual(dev.last_error, wrong)
        self.assertEqual(dev.is_directory_checked("PRE.TXT"), (False, False))
        self.assertEqual(dev.last_error, wrong)
        self.assertEqual(dev.file_size_checked("PRE.TXT"), (False, 0))
        self.assertEqual(dev.last_error, wrong)
        self.assertEqual(dev.file_size64_checked("PRE.TXT"), (False, 0))
        self.assertEqual(dev.last_error, wrong)
        self.assertEqual(dev.list_dir("/"), [])
        self.assertEqual(dev.last_error, wrong)
        for call in (
            lambda: dev.open_write("OTHER.TXT"),
            lambda: dev.open_read("OTHER.TXT"),
            lambda: dev.open_read_write("OTHER.TXT"),
            lambda: dev.seek(0),
            lambda: dev.format(0),
            lambda: dev.set_block_mode(0),
            lambda: dev.sync(),
            lambda: dev.close(),
        ):
            self.assertFalse(call())
            self.assertEqual(dev.last_error, wrong)
        self.assertEqual(bus.microSDexp.transactions, before)
        self.assertTrue(dev._async_pending)
        bus.microSDexp.release_held()
        self.assertEqual(dev.poll_op(op), qwiic_sd_expansion_py.ASYNC_OK)
        self.assertEqual(dev.exists_checked("PRE.TXT"), (False, False))
        self.assertEqual(dev.last_error, wrong)
        self.assertTrue(dev.close())
        self.assertEqual(dev.exists_checked("PRE.TXT"), (True, True))


class TestSeekTell(unittest.TestCase):
    """SEEK/TELL/OPEN_RDWR/FILE_SIZE64 and lazy read priming (firmware v19.12+)."""

    def test_capability_bits_advertised(self):
        dev, _bus = make_device()
        self.assertTrue(dev.begin())
        caps = dev.capabilities()
        self.assertIsNotNone(caps)
        self.assertEqual(caps.features_a & 0x0C, 0x0C)
        self.assertTrue(dev.supports(qwiic_sd_expansion_py.MICROSDEXP_CAP_SEEK))
        self.assertTrue(dev.supports(qwiic_sd_expansion_py.MICROSDEXP_CAP_TELL))
        self.assertTrue(dev.supports_a(qwiic_sd_expansion_py.MICROSDEXP_CAP_SEEK))
        self.assertTrue(dev.supports_a(qwiic_sd_expansion_py.MICROSDEXP_CAP_TELL))

    def test_supports_b_uses_wire_bits(self):
        dev, _bus = make_device()

        class _Caps(object):
            features_b = (1 << 8) | (1 << 24)

        dev._caps = _Caps()
        dev._caps_ok = True
        self.assertTrue(dev.supports_b(1 << 8))
        self.assertFalse(dev.supports_b(1 << 24))

    def test_seek_tell_read_back(self):
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.write_text("SK.TXT", "0123456789ABCDEF"))
        self.assertTrue(dev.open_read("SK.TXT"))
        self.assertEqual(bus.microSDexp.read_primes, 0)  # lazy open
        self.assertTrue(dev.seek(4))
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.OK)
        self.assertEqual(dev.tell(), 4)
        self.assertEqual(dev.read(4), b"4567")
        self.assertEqual(dev.tell(), 8)
        self.assertEqual(dev.read(12), b"89ABCDEF")
        self.assertTrue(dev.seek(0))  # stream reached EOF: seek is allowed
        self.assertEqual(dev.read(16), b"0123456789ABCDEF")
        self.assertTrue(dev.close())

    def test_seek_then_read_primes_once(self):
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.write_text("LZ.TXT", "0123456789"))
        self.assertTrue(dev.open_read("LZ.TXT"))
        self.assertEqual(bus.microSDexp.read_primes, 0)
        self.assertTrue(dev.seek(4))
        self.assertEqual(bus.microSDexp.read_primes, 0)
        self.assertEqual(dev.read(3), b"456")
        self.assertEqual(bus.microSDexp.read_primes, 1)
        self.assertEqual(dev.read(3), b"789")
        self.assertEqual(bus.microSDexp.read_primes, 1)
        self.assertTrue(dev.close())

    def test_seek_past_eof_on_read_handle(self):
        dev, _bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.write_text("PE.TXT", "DATA"))
        self.assertTrue(dev.open_read("PE.TXT"))
        self.assertTrue(dev.seek(5000))
        self.assertEqual(dev.tell(), 5000)
        self.assertEqual(dev.read(8), b"")
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.OK)
        self.assertTrue(dev.close())
        # Cursor is preserved across close and TELL works with no file open.
        self.assertEqual(dev.tell(), 5000)
        self.assertTrue(dev.open_read("PE.TXT"))
        self.assertEqual(dev.tell(), 0)
        self.assertTrue(dev.close())

    def test_seek_refusals(self):
        dev, bus = make_device()
        self.assertTrue(dev.begin())

        # No open file.
        self.assertFalse(dev.seek(0))
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.NO_FILE)

        self.assertTrue(dev.write_text("RF.TXT", "abcdef"))
        self.assertTrue(dev.open_read("RF.TXT"))
        before = bus.microSDexp.transactions
        for bad in (-1, True, 1.5, "1", None, 1 << 64):
            self.assertFalse(dev.seek(bad), bad)
            self.assertEqual(
                dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID, bad)
        for bad_origin in (1, -1, 2, True, "0", None):
            self.assertFalse(dev.seek(0, bad_origin), bad_origin)
            self.assertEqual(
                dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID,
                bad_origin)
        self.assertEqual(bus.microSDexp.transactions, before)

        # Active read stream (partially drained) refuses.
        self.assertEqual(dev.read(2), b"ab")
        self.assertFalse(dev.seek(4))
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID)
        self.assertTrue(dev.close())
        # Seeking to exactly EOF (no stream started) is allowed.
        self.assertTrue(dev.open_read("RF.TXT"))
        self.assertTrue(dev.seek(6))
        self.assertTrue(dev.close())

        # Append handle refuses locally with no bus traffic.
        self.assertTrue(dev.open_append("AP.TXT"))
        before = bus.microSDexp.transactions
        self.assertFalse(dev.seek(0))
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID)
        self.assertEqual(bus.microSDexp.transactions, before)
        self.assertTrue(dev.close())

        # Write handle: EOF allowed, past EOF refused.
        self.assertTrue(dev.open_write("WF.TXT"))
        self.assertEqual(dev.write(b"abc"), 3)
        self.assertFalse(dev.seek(4))
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID)
        self.assertTrue(dev.seek(3))
        self.assertEqual(dev.write(b"d"), 1)
        self.assertTrue(dev.close())
        self.assertEqual(bus.microSDexp.file_bytes("WF.TXT"), b"abcd")

        # RDWR handle: past EOF refused too.
        self.assertTrue(dev.open_read_write("WF.TXT"))
        self.assertFalse(dev.seek(5))
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID)
        self.assertTrue(dev.close())

    def test_zero_write_sync_preserves_failed_seek_error(self):
        dev, _bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.write_text("ZS.TXT", "x"))
        self.assertTrue(dev.open_read_write("ZS.TXT"))
        self.assertFalse(dev.seek(2))
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID)
        before = _bus.microSDexp.transactions
        self.assertTrue(dev.sync())
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID)
        self.assertEqual(_bus.microSDexp.transactions, before)
        self.assertTrue(dev.close())

    def test_read_only_handle_refuses_write(self):
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.write_text("RO.TXT", "hello"))
        self.assertTrue(dev.open_read("RO.TXT"))
        self.assertEqual(dev.write(b"x"), 0)
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID)
        self.assertEqual(dev.read(2), b"he")
        self.assertEqual(dev.write(b"x"), 0)
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID)
        self.assertTrue(dev.close())
        self.assertEqual(bus.microSDexp.file_bytes("RO.TXT"), b"hello")

    def test_open_read_write_resume_clamp_and_other_path(self):
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        bus.microSDexp.seed_file("RW.BIN", b"ABCDEFGHIJKLMNOP")
        self.assertTrue(dev.open_read_write("RW.BIN"))
        self.assertEqual(dev.tell(), 0)
        self.assertTrue(dev.seek(10))
        self.assertEqual(dev.write(b"xyz"), 3)
        self.assertTrue(dev.close())
        self.assertEqual(bus.microSDexp.file_bytes("RW.BIN"), b"ABCDEFGHIJxyzNOP")

        # Same path resumes at the preserved cursor; no truncation.
        self.assertTrue(dev.open_read_write("RW.BIN"))
        self.assertEqual(dev.position(), 13)
        self.assertEqual(dev.read(3), b"NOP")
        self.assertTrue(dev.close())
        self.assertEqual(bus.microSDexp.file_bytes("RW.BIN"), b"ABCDEFGHIJxyzNOP")

        # A saved cursor past the current EOF clamps to the file size.
        self.assertTrue(dev.open_read("RW.BIN"))
        self.assertTrue(dev.seek(5000))
        self.assertTrue(dev.close())
        self.assertTrue(dev.open_read_write("RW.BIN"))
        self.assertEqual(dev.tell(), 16)
        self.assertTrue(dev.close())

        # A different path starts at 0; a missing path is created.
        self.assertTrue(dev.open_read_write("NEW.BIN"))
        self.assertEqual(dev.tell(), 0)
        self.assertEqual(dev.write(b"hi"), 2)
        self.assertTrue(dev.close())
        self.assertEqual(bus.microSDexp.file_bytes("NEW.BIN"), b"hi")
        self.assertEqual(bus.microSDexp.file_bytes("RW.BIN"), b"ABCDEFGHIJxyzNOP")
        self.assertTrue(dev.open_read_write("MADE.BIN"))
        self.assertEqual(dev.tell(), 0)
        self.assertTrue(dev.close())
        self.assertIn("MADE.BIN", bus.microSDexp._files)

    def test_rdwr_read_then_reseek_after_eof(self):
        dev, _bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.write_text("RR.BIN", "0123456789"))
        self.assertTrue(dev.open_read_write("RR.BIN"))
        self.assertEqual(dev.tell(), 10)  # same path resumes at the saved cursor
        self.assertTrue(dev.seek(0))
        self.assertEqual(dev.read(10), b"0123456789")
        self.assertTrue(dev.seek(0))  # stream reached EOF: seek is allowed
        self.assertEqual(dev.read(4), b"0123")
        self.assertTrue(dev.close())

    def test_position_cache_and_idle_refresh(self):
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.write_text("POS.TXT", "0123456789"))
        self.assertTrue(dev.open_read("POS.TXT"))
        self.assertTrue(dev.seek(7))
        before = bus.microSDexp.transactions
        self.assertEqual(dev.position(), 7)  # fresh cache: no bus traffic
        self.assertEqual(bus.microSDexp.transactions, before)
        # After a read the cache is invalid, so position() queries TELL.
        self.assertEqual(dev.read(2), b"78")
        self.assertEqual(dev.position(), 9)
        self.assertGreater(bus.microSDexp.transactions, before)
        # A stale cache (> 5 s) is refreshed with TELL.
        bus.microSDexp._cursor = 3
        dev._cursor_at -= (qwiic_sd_expansion_py.CURSOR_IDLE_REFRESH_S + 1.0)
        self.assertEqual(dev.position(), 3)
        # Within the window it is served from the cache again.
        bus.microSDexp._cursor = 5
        before = bus.microSDexp.transactions
        self.assertEqual(dev.position(), 3)
        self.assertEqual(bus.microSDexp.transactions, before)
        self.assertTrue(dev.close())

    def test_tell_64bit_and_short_frame(self):
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.write_text("BIG.TXT", "abc"))
        self.assertTrue(dev.open_read("BIG.TXT"))
        big = (1 << 40) + 7
        self.assertTrue(dev.seek(big))
        self.assertEqual(dev.tell(), big)
        bus.microSDexp._tell_read_len = 3
        self.assertIsNone(dev.tell())
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID)
        self.assertTrue(dev.close())

    def test_file_size64(self):
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.write_text("S64.TXT", "hello"))
        self.assertEqual(dev.file_size64_checked("S64.TXT"), (True, 5))
        self.assertEqual(dev.file_size64("S64.TXT"), 5)
        self.assertTrue(dev.last_ok)
        # Missing file returns 0 with ok=True (the 0x05 convention).
        self.assertEqual(dev.file_size64_checked("NOPE.BIN"), (True, 0))
        self.assertEqual(dev.file_size64("NOPE.BIN"), 0)
        # 64-bit size above 4 GiB is decoded without truncation.
        bus.microSDexp._size64_override = (1 << 33) + 12345
        self.assertEqual(dev.file_size64("S64.TXT"), (1 << 33) + 12345)
        # A short answer is a failure, not a size.
        bus.microSDexp._size64_read_len = 4
        self.assertEqual(dev.file_size64_checked("S64.TXT"), (False, 0))
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID)
        self.assertEqual(dev.file_size64_checked("BAD\x00NAME"), (False, 0))
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID)
        # The deprecated 32-bit query still works alongside 0x3F.
        self.assertEqual(dev.file_size("S64.TXT"), 5)
        self.assertTrue(dev.last_ok)

    def test_lazy_read_now_primes(self):
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.write_text("RN.TXT", "0123456789"))
        self.assertTrue(dev.open_read("RN.TXT"))
        self.assertEqual(bus.microSDexp.read_primes, 0)
        self.assertEqual(dev.read_now(4), b"0123")
        self.assertEqual(bus.microSDexp.read_primes, 1)
        self.assertEqual(dev.position(), 4)
        self.assertEqual(dev.read(4), b"4567")
        self.assertEqual(bus.microSDexp.read_primes, 1)
        self.assertTrue(dev.close())
        # A NACKed lazy prime in read_now fails like the old open_read prime.
        self.assertTrue(dev.open_read("RN.TXT"))
        bus.microSDexp.nack_cmds = [qwiic_sd_expansion_py.MICROSDEXP_CMD_READ]
        self.assertEqual(dev.read_now(4), b"")
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.NO_FILE)
        self.assertFalse(dev.file_open)
        self.assertFalse(dev._read_started)

    def test_positioning_in_raw_mode_refused(self):
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        bus.microSDexp.storage_mode = 1
        dev._caps_ok = False
        caps = dev.capabilities()
        self.assertIsNotNone(caps)
        self.assertEqual(caps.current_storage_mode, 1)
        before = bus.microSDexp.transactions
        self.assertFalse(dev.open_read_write("X.BIN"))
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.WRONG_MODE)
        self.assertFalse(dev.seek(0))
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.WRONG_MODE)
        self.assertIsNone(dev.tell())
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.WRONG_MODE)
        self.assertEqual(dev.file_size64_checked("X.BIN"), (False, 0))
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.WRONG_MODE)
        self.assertEqual(dev.position(), 0)
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.WRONG_MODE)
        self.assertEqual(bus.microSDexp.transactions, before)
        bus.microSDexp.storage_mode = 0
        dev._caps_ok = False
        self.assertTrue(dev.open_read_write("X.BIN"))
        self.assertTrue(dev.close())


class TestBlockMode(unittest.TestCase):
    def test_set_block_mode_noop_keeps_open_file(self):
        """set_block_mode(0) in file mode is a no-op and keeps the open file."""
        dev, bus = make_device()
        self.assertTrue(dev.begin())

        class _Caps(object):
            features_a = qwiic_sd_expansion_py.MICROSDEXP_CAP_BLOCK_MODE
            features_b = qwiic_sd_expansion_py.MICROSDEXP_CAPB_BLOCK_MODE_PERSIST
            current_storage_mode = 0
            max_file_name = 255

        dev._caps = _Caps()
        dev._caps_ok = True
        self.assertTrue(dev.open_write("KEEP.TXT"))
        self.assertTrue(dev.file_open)
        before = bus.microSDexp.transactions
        self.assertTrue(dev.set_block_mode(0))
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.OK)
        self.assertTrue(dev.file_open)
        self.assertEqual(bus.microSDexp._open_mode, "w")
        self.assertEqual(bus.microSDexp._open_path, "KEEP.TXT")
        self.assertEqual(bus.microSDexp.transactions, before)
        self.assertEqual(dev.write(b"x"), 1)
        self.assertTrue(dev.close())


class TestRawBlockDev(unittest.TestCase):
    def test_blockdev_mode_bounds_and_roundtrip(self):
        class _FakeSD(object):
            def __init__(self, mode):
                self.mode = mode
                self.last_error = qwiic_sd_expansion_py.MicroSDExpError.OK
                self.sectors = {}

            def _raw_ready(self, bit):
                if self.mode != 1:
                    self.last_error = qwiic_sd_expansion_py.MicroSDExpError.WRONG_MODE
                    return False
                return True

            def raw_read_sector(self, lba):
                data = self.sectors.get(lba)
                if data is None:
                    self.last_error = qwiic_sd_expansion_py.MicroSDExpError.INVALID
                    return None
                return data

            def raw_write_sector(self, lba, data):
                self.sectors[lba] = bytes(data)
                return True

            def read_status(self):
                class _St(object):
                    state = qwiic_sd_expansion_py.MICROSDEXP_ST_COMPLETE
                return _St()

        err = qwiic_sd_expansion_py.MicroSDExpError
        f0 = _FakeSD(0)
        bd0 = qwiic_sd_expansion_py.I2CSDBlockDev(f0, start_block=10, block_count=2)
        self.assertEqual(bd0.ioctl(4), 0)
        self.assertEqual(f0.last_error, err.WRONG_MODE)
        self.assertEqual(bd0.readblocks(0, bytearray(512)), -22)
        self.assertEqual(bd0.writeblocks(0, bytes(512)), -22)

        f1 = _FakeSD(1)
        bd = qwiic_sd_expansion_py.I2CSDBlockDev(f1, start_block=10, block_count=2)
        self.assertEqual(bd.ioctl(4), 2)
        self.assertEqual(bd.ioctl(5), 512)
        self.assertEqual(bd.ioctl(6), 0)
        payload = bytes((i * 3) & 0xFF for i in range(1024))
        self.assertIsNone(bd.writeblocks(0, payload))
        self.assertIn(10, f1.sectors)
        self.assertIn(11, f1.sectors)
        out = bytearray(1024)
        self.assertIsNone(bd.readblocks(0, out))
        self.assertEqual(bytes(out), payload)
        self.assertEqual(bd.writeblocks(2, bytes(512)), -22)
        self.assertEqual(bd.writeblocks(0, b"x" * 513), -22)
        self.assertEqual(bd.ioctl(3), 0)



class _RecordingDriver(mock_qwiic.MockI2CDriver):
    """Mock driver that records every STOP write payload."""

    def __init__(self):
        super().__init__()
        self.sent = []

    def writeBlock(self, address, commandCode, value):
        self.sent.append(bytes([commandCode]) + bytes(bytearray(value)))
        return super().writeBlock(address, commandCode, value)

    def writeCommand(self, address, commandCode):
        self.sent.append(bytes([commandCode]))
        return super().writeCommand(address, commandCode)


class TestCapabilityAndPathContract(unittest.TestCase):
    """Capability fallback, reserved bits and exact path bytes on the wire."""

    def test_shared_path_semantics(self):
        driver = _RecordingDriver()
        dev = QwiicSDExpansion(i2c_driver=driver)
        self.assertTrue(dev.begin())
        cmd = qwiic_sd_expansion_py.MICROSDEXP_CMD_FILENAME
        invalid = qwiic_sd_expansion_py.MicroSDExpError.INVALID

        for bad in ("", "/" + "a" * 259):
            before = len(driver.sent)
            self.assertFalse(dev.exists(bad))
            self.assertEqual(dev.last_error, invalid)
            self.assertEqual(len(driver.sent), before)

        paths = (
            "/DIR/Sub/",
            "DIR\\SUB\\FILE.TXT",
            "/" + "a" * 258,
            "MixedCase-Long-File.Txt",
            "./A.TXT",
            "../B.TXT",
            "/",
        )
        for path in paths:
            before = len(driver.sent)
            dev.exists(path)
            expected = bytes([cmd]) + path.encode("utf-8") + b"\x00"
            self.assertIn(expected, driver.sent[before:])

    def test_no_retired_pin_names_or_scheme_tables(self):
        retired = ("PB" + "2", "PB" + "3")
        for attr in dir(qwiic_sd_expansion_py):
            upper = attr.upper()
            for bad in retired:
                self.assertNotIn(bad, upper, attr)
        for scheme in range(8):
            bus = mock_qwiic.MockI2CDriver()
            bus.microSDexp.set_pin_layout(
                6, scheme, (0x1F, 0x1D, 0x1D, 0x0D, 0x0F, 0x1F)
            )
            caps = qwiic_sd_expansion_py.Capabilities(bus.microSDexp._caps_bytes())
            self.assertEqual(caps.pin_name_scheme, 1)
            self.assertEqual(
                caps.pin_names(), ("PA5", "PA6", "PA7", "PA0", "PA1", "PA4")
            )
            self.assertEqual(caps.pin_name(qwiic_sd_expansion_py.MICROSDEXP_PIN_PA6), "PA6")
            self.assertEqual(caps.pin_name(qwiic_sd_expansion_py.MICROSDEXP_PIN_PA7), "PA7")
            for pin in range(6):
                for bad in retired:
                    self.assertNotEqual(caps.pin_name(pin), bad, (scheme, pin))

    def test_capability_malformed_and_reserved(self):
        # Short frame and bad CRC are discarded, leaving permissive baseline.
        bus = mock_qwiic.MockI2CDriver()
        good = bus.microSDexp._caps_bytes()
        for frame in (good[:20], good[:30] + b"\x00\x00"):
            bus = mock_qwiic.MockI2CDriver()
            bus.microSDexp._caps_bytes = lambda frame=frame: frame
            dev = QwiicSDExpansion(i2c_driver=bus)
            self.assertTrue(dev.begin())
            self.assertIsNone(dev.capabilities())
            self.assertTrue(dev.pin_supports_mode(
                qwiic_sd_expansion_py.MICROSDEXP_PIN_PA6, 4))

        # Reserved bitmap bits and high mask bits never enable features.
        bus = mock_qwiic.MockI2CDriver()
        bus.microSDexp.set_pin_layout(6, 1, (0x1F, 0x1D, 0x1D, 0x0D, 0x0F, 0x1F))
        frame = bytearray(bus.microSDexp._caps_bytes())
        frame[4:8] = (1 << 31).to_bytes(4, "little")
        frame[8:12] = (1 << 31).to_bytes(4, "little")
        for i in range(6):
            frame[24 + i] |= 0xE0
        crc = qwiic_sd_expansion_py._caps_crc16(frame[:30])
        frame[30] = crc & 0xFF
        frame[31] = (crc >> 8) & 0xFF
        bus.microSDexp._caps_bytes = lambda: bytes(frame)
        dev = QwiicSDExpansion(i2c_driver=bus)
        self.assertTrue(dev.begin())
        caps = dev.capabilities()
        self.assertIsNotNone(caps)
        self.assertEqual(caps.pin_valid_modes, (0x1F, 0x1D, 0x1D, 0x0D, 0x0F, 0x1F))
        self.assertFalse(dev.supports_b(1 << 4))
        self.assertFalse(caps.pin_supports_mode(
            qwiic_sd_expansion_py.MICROSDEXP_PIN_PA6, 1))

        # Non-zero masks win over pin count; any scheme byte normalizes to 1.
        edge_masks = (0x1F, 0x1D, 0x0F, 0x07, 0x03, 0x01)
        bus = mock_qwiic.MockI2CDriver()
        bus.microSDexp.set_pin_layout(2, 7, edge_masks)
        dev = QwiicSDExpansion(i2c_driver=bus)
        self.assertTrue(dev.begin())
        edge_caps = dev.capabilities()
        self.assertIsNotNone(edge_caps)
        self.assertEqual(edge_caps.pin_name_scheme, 1)
        self.assertEqual(edge_caps.pin_valid_modes, edge_masks)

        # Absent optional bits refuse raw access locally with no bus write.
        bus = mock_qwiic.MockI2CDriver()
        bus.microSDexp.storage_mode = 0
        frame = bytearray(bus.microSDexp._caps_bytes())
        frame[4:8] = (0).to_bytes(4, "little")
        crc = qwiic_sd_expansion_py._caps_crc16(frame[:30])
        frame[30] = crc & 0xFF
        frame[31] = (crc >> 8) & 0xFF
        bus.microSDexp._caps_bytes = lambda: bytes(frame)
        dev = QwiicSDExpansion(i2c_driver=bus)
        self.assertTrue(dev.begin())
        before = bus.microSDexp.transactions
        self.assertIsNone(dev.raw_read_sector(0))
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.WRONG_MODE)
        self.assertEqual(bus.microSDexp.transactions, before)

        bus = mock_qwiic.MockI2CDriver()
        bus.microSDexp.storage_mode = 1
        frame = bytearray(bus.microSDexp._caps_bytes())
        frame[4:8] = (0).to_bytes(4, "little")
        crc = qwiic_sd_expansion_py._caps_crc16(frame[:30])
        frame[30] = crc & 0xFF
        frame[31] = (crc >> 8) & 0xFF
        bus.microSDexp._caps_bytes = lambda: bytes(frame)
        dev = QwiicSDExpansion(i2c_driver=bus)
        self.assertTrue(dev.begin())
        before = bus.microSDexp.transactions
        self.assertIsNone(dev.raw_read_sector(0))
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.UNSUPPORTED)
        self.assertEqual(bus.microSDexp.transactions, before)


class TestSharedScenarios(unittest.TestCase):
    """Shared conformance scenarios mapped by tests/conformance/run.py."""

    def _run(self, cls_name, method):
        case = globals()[cls_name](method)
        getattr(case, method)()

    def test_scenario_status_failed_short(self):
        """status-failed-short: a failed STATUS read aborts the operation and is not success."""
        self._run("TestCompletionBaseline", "test_done_before_aborts_on_status_failure")

    def test_scenario_nack_during_write(self):
        """nack-during-write: a failed WRITE retries safely and commits a valid file."""
        self._run("TestFileApi", "test_write_retries_after_nack")

    def test_scenario_interrupted_append(self):
        """interrupted-append: a failed append leaves the committed prefix and later retry succeeds."""
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.write_file("AP.TXT", b"abc"))
        self.assertTrue(dev.open_append("AP.TXT"))
        bus.microSDexp.nack_cmds = [qwiic_sd_expansion_py.MICROSDEXP_CMD_APPEND_FILE]
        self.assertEqual(dev.write(b"def"), 0)
        self.assertNotEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.OK)
        self.assertTrue(dev.close())
        self.assertTrue(dev.open_read("AP.TXT"))
        self.assertEqual(dev.read(16), b"abc")
        self.assertTrue(dev.close())
        self.assertTrue(dev.open_append("AP.TXT"))
        self.assertEqual(dev.write(b"def"), 3)
        self.assertTrue(dev.close())
        self.assertTrue(dev.open_read("AP.TXT"))
        self.assertEqual(dev.read(16), b"abcdef")
        self.assertTrue(dev.close())

    def test_scenario_repeated_close_sync(self):
        """repeated-close-sync: sync and close are idempotent and preserve committed bytes."""
        dev, _bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.open_write("CS.TXT"))
        self.assertEqual(dev.write(b"hi"), 2)
        self.assertTrue(dev.sync())
        self.assertTrue(dev.sync())
        self.assertTrue(dev.close())
        self.assertTrue(dev.close())
        self.assertTrue(dev.sync())
        self.assertTrue(dev.open_read("CS.TXT"))
        self.assertEqual(dev.read(8), b"hi")
        self.assertTrue(dev.close())

    def test_scenario_seek_eof_read(self):
        """seek-eof-read: seek past EOF on a read handle is allowed and reads empty."""
        self._run("TestSeekTell", "test_seek_tell_read_back")
        self._run("TestSeekTell", "test_seek_past_eof_on_read_handle")

    def test_scenario_mixed_read_write(self):
        """mixed-read-write: read/write handle seeks, overwrites and preserves other bytes."""
        self._run("TestSeekTell", "test_rdwr_read_then_reseek_after_eof")
        self._run("TestSeekTell", "test_open_read_write_resume_clamp_and_other_path")

    def test_scenario_capability_reserved(self):
        """capability-reserved: truncated or reserved capability frames fail cleanly."""
        self._run("TestCapabilityAndPathContract", "test_capability_malformed_and_reserved")

    def test_scenario_reboot_pending(self):
        """reboot-pending: reboot and abandoned async state clear pending work and caps."""
        self._run("TestQwiicContract", "test_reboot_invalidates_capability_cache")
        self._run("TestQwiicContract", "test_async_abandonment_recovers")

    def test_scenario_pending_query_refusal(self):
        """pending-query-refusal: pending async op refuses queries and sync file calls."""
        self._run("TestAsyncStateConsistency", "test_pending_async_refuses_legacy_queries")

    def test_scenario_mode_switch(self):
        """mode-switch: storage-mode guard refuses file calls and same-mode switch is a no-op."""
        self._run("TestBlockMode", "test_set_block_mode_noop_keeps_open_file")
        self._run("TestFileApi", "test_raw_mode_guard")

    def test_scenario_multiple_addresses(self):
        """multiple-addresses: modules at other runtime addresses keep independent state."""
        bus1 = mock_qwiic.MockI2CDriver(address=0x6E)
        bus2 = mock_qwiic.MockI2CDriver(address=0x6C)
        dev1 = QwiicSDExpansion(i2c_driver=bus1)
        dev2 = QwiicSDExpansion(address=0x6C, i2c_driver=bus2)
        self.assertTrue(dev1.begin())
        self.assertTrue(dev2.begin())
        self.assertEqual(dev1.address, 0x6E)
        self.assertEqual(dev2.address, 0x6C)
        self.assertTrue(dev1.write_file("ONE.TXT", b"one"))
        self.assertTrue(dev2.write_file("TWO.TXT", b"two"))
        self.assertTrue(dev1.open_read("ONE.TXT"))
        self.assertEqual(dev1.read(8), b"one")
        self.assertTrue(dev1.close())
        self.assertTrue(dev2.open_read("TWO.TXT"))
        self.assertEqual(dev2.read(8), b"two")
        self.assertTrue(dev2.close())

    def test_scenario_timeout_retry(self):
        """timeout-retry: a wait timeout reports TIMEOUT and a later wait succeeds."""
        dev, _bus = make_device()
        self.assertTrue(dev.begin())

        class _St:
            state = qwiic_sd_expansion_py.MICROSDEXP_ST_COMPLETE

            def __init__(self, done):
                self.op_done = done
                self.error = 0
                self.result = 0

        state = [_St(0)]
        dev.read_status = lambda: state[0]
        self.assertEqual(dev.wait_for_op_complete(0, timeout_ms=0), -1)
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.TIMEOUT)
        state[0] = _St(7)
        self.assertEqual(dev.wait_for_op_complete(0, timeout_ms=50), 0)
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.OK)

    def test_scenario_malformed_stream(self):
        """malformed-stream: a short stream frame fails with INVALID via the capability check."""
        self._run("TestCapabilityAndPathContract", "test_capability_malformed_and_reserved")
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        bus.microSDexp._clock_read_len = 2
        self.assertIsNone(dev.read_clock())
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID)

    def test_scenario_unexpected_bus_response(self):
        """unexpected-bus-response: a wrong-answer device is rejected and not adopted."""
        self._run("TestQwiicContract", "test_begin_rejects_decoy")

    def test_scenario_metadata_query_guard(self):
        """metadata-query-guard: writable stream refuses metadata queries locally."""
        self._run("TestFileApi", "test_metadata_queries_refused_during_write_session")
        self._run("TestFileApi", "test_metadata_queries_allowed_on_read_and_after_failed_query")

    def test_scenario_write_then_read_guard(self):
        """write-then-read-guard: write-then-read session keeps the query guard and commit wait."""
        self._run("TestFileApi", "test_metadata_queries_refused_after_write_then_read")
        self._run("TestFileApi", "test_sync_waits_after_write_then_read")

    def test_scenario_zero_write_sync(self):
        """zero-write-sync: zero-write sync preserves a latched error and sends nothing."""
        self._run("TestSeekTell", "test_zero_write_sync_preserves_failed_seek_error")

    def test_scenario_opdone_wrap(self):
        """opdone-wrap: opDone 255 -> 0 completes; reset-to-0 IDLE still times out."""
        dev, _bus = make_device()
        self.assertTrue(dev.begin())

        class _St:
            def __init__(self, done,
                         state=qwiic_sd_expansion_py.MICROSDEXP_ST_COMPLETE,
                         error=0):
                self.op_done = done
                self.state = state
                self.error = error
                self.result = 0

        frames = iter([_St(255), _St(0)])
        dev.read_status = lambda: next(frames)
        self.assertEqual(dev.wait_for_op_complete(255, timeout_ms=50), 0)
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.OK)
        dev.read_status = lambda: _St(0, qwiic_sd_expansion_py.MICROSDEXP_ST_IDLE)
        self.assertEqual(dev.wait_for_op_complete(0, timeout_ms=2), -1)
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.TIMEOUT)

    def test_scenario_queue_full_overflow(self):
        """queue-full-overflow: STATUS QUEUE/OVERFLOW map and retry keeps data intact."""
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.write_file("Q.TXT", b"data"))
        real_status = dev.read_status

        class _St:
            def __init__(self, done, error=0):
                self.op_done = done
                self.state = qwiic_sd_expansion_py.MICROSDEXP_ST_COMPLETE
                self.error = error
                self.result = 0

        for wire, expected in (
            (qwiic_sd_expansion_py.MICROSDEXP_ERR_QUEUE,
             qwiic_sd_expansion_py.MicroSDExpError.QUEUE_FULL),
            (qwiic_sd_expansion_py.MICROSDEXP_ERR_OVERFLOW,
             qwiic_sd_expansion_py.MicroSDExpError.OVERFLOW),
        ):
            frames = iter([_St(10), _St(11, wire)])
            dev.read_status = lambda frames=frames: next(frames)
            self.assertEqual(dev.file_size64_checked("Q.TXT"), (False, 0))
            self.assertEqual(dev.last_error, expected)
        dev.read_status = real_status
        self.assertEqual(dev.file_size64_checked("Q.TXT"), (True, 4))
        self.assertEqual(bus.microSDexp.file_bytes("Q.TXT"), b"data")
        self.assertTrue(dev.open_read("Q.TXT"))
        self.assertEqual(dev.read(8), b"data")
        self.assertTrue(dev.close())

    def test_scenario_interrupted_streaming_write(self):
        """interrupted-streaming-write: failed second chunk keeps the readable prefix."""
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.open_write("IS.TXT"))
        first = b"FIRST-"
        self.assertEqual(dev.write(first), len(first))
        mock = bus.microSDexp
        mock._state = qwiic_sd_expansion_py.MICROSDEXP_ST_ERROR
        mock._error = qwiic_sd_expansion_py.MICROSDEXP_ERR_CARD
        mock.nack_writes = 1
        self.assertEqual(dev.write(b"SECOND"), 0)
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.CARD_ERR)
        self.assertFalse(dev.file_open)
        mock._state = qwiic_sd_expansion_py.MICROSDEXP_ST_COMPLETE
        mock._error = qwiic_sd_expansion_py.MICROSDEXP_ERR_NONE
        mock.nack_writes = 0
        self.assertTrue(dev.close())
        self.assertTrue(dev.open_read("IS.TXT"))
        self.assertEqual(dev.read(32), first)
        self.assertTrue(dev.close())
        self.assertTrue(dev.write_file("IS.TXT", b"retry"))
        self.assertEqual(mock.file_bytes("IS.TXT"), b"retry")
        self.assertTrue(dev.open_read("IS.TXT"))
        self.assertEqual(dev.read(32), b"retry")
        self.assertTrue(dev.close())

    def test_scenario_read_prefetch_seek(self):
        """read-prefetch-seek: cursor advances on read and seek back reads exact bytes."""
        dev, _bus = make_device()
        self.assertTrue(dev.begin())
        self.assertTrue(dev.write_file("PREF.TXT", b"0123456789ABCDEF"))
        self.assertTrue(dev.open_read("PREF.TXT"))
        self.assertTrue(dev.seek(4))
        self.assertEqual(dev.tell(), 4)
        self.assertEqual(dev.read(4), b"4567")
        self.assertEqual(dev.tell(), 8)
        self.assertEqual(dev.read(64), b"89ABCDEF")
        self.assertTrue(dev.seek(2))
        self.assertEqual(dev.tell(), 2)
        self.assertEqual(dev.read(4), b"2345")
        self.assertEqual(dev.tell(), 6)
        self.assertTrue(dev.close())

    def test_scenario_stale_capability_cache(self):
        """stale-capability-cache: reboot/malformed refresh clears and valid refresh restores."""
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        base = bus.microSDexp._caps_bytes()
        self.assertTrue(dev.reboot())
        self.assertFalse(dev._caps_ok)
        frame = bytearray(base)
        frame[4:8] = (0).to_bytes(4, "little")
        frame[21] = 1  # raw mode, but RAW_READ feature bit absent
        crc = qwiic_sd_expansion_py._caps_crc16(frame[:30])
        frame[30] = crc & 0xFF
        frame[31] = (crc >> 8) & 0xFF
        bus.microSDexp._caps_bytes = lambda: bytes(frame)
        self.assertIsNotNone(dev.capabilities())
        self.assertTrue(dev._caps_ok)
        before = bus.microSDexp.transactions
        self.assertIsNone(dev.raw_read_sector(0))
        self.assertEqual(dev.last_error, qwiic_sd_expansion_py.MicroSDExpError.UNSUPPORTED)
        self.assertEqual(bus.microSDexp.transactions, before)
        self.assertTrue(dev.reboot())
        self.assertFalse(dev._caps_ok)
        malformed = bytes(frame[:20])
        bus.microSDexp._caps_bytes = lambda: malformed
        self.assertIsNone(dev.capabilities())
        self.assertFalse(dev._caps_ok)
        good = bytearray(frame)
        good[4:8] = (qwiic_sd_expansion_py.MICROSDEXP_CAP_RAW_READ
                     | qwiic_sd_expansion_py.MICROSDEXP_CAP_BLOCK_MODE).to_bytes(4, "little")
        crc = qwiic_sd_expansion_py._caps_crc16(good[:30])
        good[30] = crc & 0xFF
        good[31] = (crc >> 8) & 0xFF
        bus.microSDexp._caps_bytes = lambda: bytes(good)
        self.assertIsNotNone(dev.capabilities())
        self.assertTrue(dev.supports_a(qwiic_sd_expansion_py.MICROSDEXP_CAP_RAW_READ))

    def test_scenario_one_open_file(self):
        """one-open-file: guarded second open and pending async submit refuse locally."""
        dev, bus = make_device()
        self.assertTrue(dev.begin())
        vfs = qwiic_sd_expansion_py.I2CmicroSDVfs(dev)
        vfs.mount()
        holder = vfs.open("/ONE.TXT", "w")
        before = bus.microSDexp.transactions
        with self.assertRaises(OSError) as cm:
            vfs.open("/TWO.TXT", "w")
        self.assertEqual(cm.exception.args[0], 24)
        self.assertEqual(bus.microSDexp.transactions, before)
        holder.close()
        reopened = vfs.open("/TWO.TXT", "w")
        reopened.close()

        dev2, bus2 = make_device()
        self.assertTrue(dev2.begin())
        bus2.microSDexp.hold_ops = True
        op = qwiic_sd_expansion_py.AsyncOp()
        self.assertTrue(dev2.begin_open_write("P1.TXT", op))
        before = bus2.microSDexp.transactions
        op2 = qwiic_sd_expansion_py.AsyncOp()
        self.assertFalse(dev2.begin_open_write("P2.TXT", op2))
        self.assertEqual(dev2.last_error, qwiic_sd_expansion_py.MicroSDExpError.INVALID)
        self.assertEqual(bus2.microSDexp.transactions, before)
        bus2.microSDexp.release_held()
        self.assertEqual(dev2.poll_op(op), 0)
        self.assertTrue(dev2.close())


if __name__ == "__main__":
    unittest.main()
