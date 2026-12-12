"""Host-side unit tests for pure-Python logic (no hardware required).

Run with:  python -m pytest tests
       or:  PYTHONPATH=. python tests/test_driver.py   (no pytest needed)
"""
import sys
import types

# Stub MicroPython's machine module so the driver can be imported on CPython.
machine = types.ModuleType("machine")


class I2C:
    pass


machine.I2C = I2C
sys.modules.setdefault("machine", machine)

# MicroPython's time.ticks_ms/ticks_diff are absent from CPython's time module.
import time as _time  # noqa: E402

if not hasattr(_time, "ticks_ms"):
    _time.ticks_ms = lambda: 0
    _time.ticks_diff = lambda a, b: a - b
if not hasattr(_time, "sleep_ms"):
    _time.sleep_ms = lambda ms: None

import i2c_microsd  # noqa: E402
from i2c_microsd import (  # noqa: E402
    ASYNC_BUSY, ASYNC_OK, ASYNC_IOERR,
    BITBANG_PROFILE_NEOPIXEL, CMD_BITBANG_BUFFER, CMD_BITBANG_EXECUTE,
    CMD_BITBANG_SET_MODE, CMD_CLOCK, CMD_FILE_SIZE, CMD_LIST_DIR,
    CMD_MAKE_DIR, CMD_PA1_CONTROL, CMD_PA5_SET_MODE, CMD_PIN_MODE_READ, CMD_READ,
    CMD_STATUS, CMD_VERSION, Capabilities, CardInfo, DirEntry,
    I2CmicroSD, MicroSDExpError, MicroSDExpFile, PIN_PA5, PIN_PA0, PIN_PA1,
    PIN_MODE_PWM_OUTPUT,
    PATH_MAX, AsyncOp, open_file, _caps_crc16, _le32,
)


def test_crc16_check_value():
    # CRC-16/CCITT-FALSE check vector.
    assert _caps_crc16(b"123456789") == 0x29B1


def build_frame(features_a=0x00000900, features_b=0x000000C0, rx=128, tx=128):
    b = bytearray(32)
    b[0] = 2
    b[1:4] = bytes([18, 10, 0])
    b[4:8] = features_a.to_bytes(4, "little")
    b[8:12] = features_b.to_bytes(4, "little")
    b[12:14] = (259).to_bytes(2, "little")
    b[14:16] = rx.to_bytes(2, "little")
    b[16:18] = tx.to_bytes(2, "little")
    b[18] = 3
    b[19] = 0
    b[20] = 1
    b[21] = 0
    b[22] = 255
    crc = _caps_crc16(b[:30])
    b[30:32] = crc.to_bytes(2, "little")
    return bytes(b)


def test_capabilities_parsing():
    caps = Capabilities(build_frame())
    assert caps.rev == 2
    assert (caps.fw_major, caps.fw_minor, caps.fw_patch) == (18, 10, 0)
    assert caps.features_a == 0x00000900
    assert caps.features_b == 0x000000C0
    assert caps.max_path == 259
    assert caps.max_file_name == 255
    assert caps.rx_block_bytes == caps.tx_block_bytes == 128
    assert caps.expansion_pin_count == 3
    assert caps.card_detect_present == 0
    assert caps.max_open_files == 1
    assert caps.current_storage_mode == 0


def test_error_codes():
    assert MicroSDExpError.OK == 0
    assert MicroSDExpError.INVALID == 6
    assert MicroSDExpError.UNSUPPORTED == 10


class _ErrorBus:
    """Fake I2C bus whose module reports ERROR for every operation."""

    def __init__(self):
        self.writes = []

    def readfrom_mem(self, addr, cmd, n, addrsize=8):
        b = bytearray(n)
        if cmd == 0x20:  # STATUS: rev 2, state ERROR
            b[0], b[1], b[2], b[3] = 2, 6, 1, 2
        return bytes(b)

    def writeto(self, addr, data, stop=True):
        self.writes.append(bytes(data))
        return len(data)


def test_failed_open_sends_close_and_preserves_error():
    bus = _ErrorBus()
    sd = I2CmicroSD(bus)
    assert not sd.open_write("/NO-SUCH-DIR/X.TXT")
    assert sd.last_error == MicroSDExpError.OPEN_FAIL
    # CLOSE (0x24) clears the module-side ERROR so the next open can succeed.
    assert any(w == b"\x24" for w in bus.writes)


# ---- new wrappers: tests ---------------------------------------------------
class _FakeBus:
    """Configurable fake bus: records writes, serves canned readfrom_mem."""

    def __init__(self, responses=None, status_seq=None, nack_cmds=None):
        self.writes = []
        self.responses = dict(responses or {})
        # begin() now asks for the banner as part of its probe (D7).
        self.responses.setdefault(
            CMD_VERSION,
            b"v18.10.0\nI2C microSD Expansion\n"
            b"Copyright (C) 2026 syntax1269@gmail.com\x00",
        )
        self.status_seq = status_seq or []
        # Command bytes to refuse once, so a NACK can be injected at one call.
        self.nack_cmds = list(nack_cmds or [])

    def readfrom_mem(self, addr, cmd, n, addrsize=8):
        if cmd == CMD_STATUS and self.status_seq:
            if len(self.status_seq) > 1:
                return self.status_seq.pop(0)[:n]
            return self.status_seq[0][:n]
        resp = self.responses.get(cmd)
        if resp is None:
            return bytes(n)
        if isinstance(resp, list):
            return resp[0][:n] if len(resp) == 1 else resp.pop(0)[:n]
        return bytes(resp[:n])

    def writeto(self, addr, data, stop=True):
        if data and data[0] in self.nack_cmds:
            self.nack_cmds.remove(data[0])
            raise OSError(5, "NACK injected")
        self.writes.append(bytes(data))
        return len(data)


def _status_frame(op_done=0, state=0, error=0, rx_free=0, tx_avail=0,
                  result=0):
    b = bytearray(12)
    b[0] = 2
    b[1] = state
    b[2] = op_done & 0xFF
    b[3] = error
    b[4:6] = (rx_free & 0xFFFF).to_bytes(2, "little")
    b[6:8] = (tx_avail & 0xFFFF).to_bytes(2, "little")
    b[8:12] = (result & 0xFFFFFFFF).to_bytes(4, "little")
    return bytes(b)


def _card_info_bytes(mounted=1, fat=32, sectors=1000, free_clusters=500,
                     sck_hz=1000000):
    b = bytearray(24)
    b[0] = mounted
    b[1] = fat
    b[4:8] = sectors.to_bytes(4, "little")
    b[8:12] = free_clusters.to_bytes(4, "little")
    b[16:20] = (900).to_bytes(4, "little")
    b[20:24] = sck_hz.to_bytes(4, "little")
    return bytes(b)


def test_firmware_banner():
    bus = _FakeBus({CMD_VERSION: b"v9.9.9\nI2C microSD Expansion\n\x00"})
    sd = I2CmicroSD(bus)
    banner = sd.firmware_banner()
    assert "v9.9.9" in banner
    assert sd.last_error == MicroSDExpError.OK


def test_version_validates_banner():
    bus = _FakeBus({CMD_VERSION: b"garbage\n"})
    sd = I2CmicroSD(bus)
    assert sd.version() == ""
    assert sd.last_error == MicroSDExpError.INVALID


def test_module_clock_hz():
    bus = _FakeBus({0x1B: (20000000).to_bytes(4, "little")})
    sd = I2CmicroSD(bus)
    assert sd.module_clock_hz() == 20000000
    assert sd.firmware_clock_hz() == 20000000


def test_pin_mode_and_pin_modes():
    bus = _FakeBus({CMD_PIN_MODE_READ: bytes([0, 1, 2, 3, 4, 0xFF])})
    sd = I2CmicroSD(bus)
    modes = sd.pin_modes()
    assert modes == {"PA5": 0, "PB2": 1, "PB3": 2, "PA0": 3, "PA1": 4,
                     "PA4": None}
    assert sd.pin_mode(PIN_PA5) == 0
    assert sd.last_error == MicroSDExpError.OK


def test_volume_name_and_temperature():
    bus = _FakeBus({0x1F: b"MYCARD\x00" + b"\x00" * 9,
                    0x17: (294).to_bytes(2, "little"),
                    0x18: (0xABCD).to_bytes(2, "little")})
    sd = I2CmicroSD(bus)
    assert sd.volume_name() == "MYCARD"
    assert sd.temperature_k() == 294
    assert sd.adc_pa5() == 0xABCD


def test_card_info_and_diagnostics():
    bus = _FakeBus({0x29: _card_info_bytes(),
                    CMD_VERSION: b"v9.9.9\nX\nY\n\x00",
                    CMD_PIN_MODE_READ: bytes(6)})
    sd = I2CmicroSD(bus)
    ci = sd.card_info()
    assert ci.mounted == 1 and ci.fat_type == 32
    assert ci.sector_count == 1000 and ci.free_clusters == 500
    diag = sd.diagnostics()
    assert "Module detected:" in diag and "SD card detected:  yes" in diag


def test_mkdir_sends_command():
    bus = _FakeBus(status_seq=[_status_frame(op_done=1),
                               _status_frame(op_done=2)])
    sd = I2CmicroSD(bus)
    assert sd.mkdir("/LOGS")
    assert bus.writes[0] == b"\x01/LOGS\x00"
    assert bus.writes[1] == b"\x09"


def _micropython_time_stub():
    """A stand-in for MicroPython's ``time`` module: no ``monotonic``.

    Mirrors the documented MicroPython surface (gmtime, localtime, mktime,
    sleep, sleep_ms, sleep_us, ticks_ms, ticks_us, ticks_cpu, ticks_add,
    ticks_diff, time, time_ns).  CPython's ``monotonic`` is deliberately absent,
    so code hand-ported from desktop timing fails here instead of on hardware.
    """
    stub = types.ModuleType("time")
    clock = [1000]

    def ticks_ms():
        clock[0] += 1  # advance so no loop depends on a frozen clock
        return clock[0] & 0x3FFFFFFF

    stub.ticks_ms = ticks_ms
    stub.ticks_us = ticks_ms
    stub.ticks_cpu = ticks_ms
    stub.ticks_add = lambda ticks, delta: (ticks + delta) & 0x3FFFFFFF
    stub.ticks_diff = lambda a, b: a - b
    stub.sleep = lambda seconds: None
    stub.sleep_ms = lambda ms: None
    stub.sleep_us = lambda us: None
    stub.time = lambda: clock[0] / 1000
    stub.time_ns = lambda: clock[0] * 1000000
    stub.gmtime = stub.localtime = lambda secs=None: (2024, 1, 1, 0, 0, 0, 0, 1)
    stub.mktime = lambda tup: 0
    return stub


def test_list_dir_runs_on_micropython_time_surface():
    """list_dir() must not depend on time.monotonic(), absent on MicroPython."""
    stub = _micropython_time_stub()
    assert not hasattr(stub, "monotonic")
    stream = b"FA.TXT\x00" + (123).to_bytes(4, "little")
    stream += b"Dsubdir\x00" + (0).to_bytes(4, "little")
    stream += b"\xff"
    bus = _FakeBus(
        responses={CMD_READ: stream},
        status_seq=[_status_frame(op_done=2),
                    _status_frame(op_done=3, state=4, tx_avail=len(stream)),
                    _status_frame(op_done=3, state=4, tx_avail=len(stream))],
    )
    sd = I2CmicroSD(bus)
    # Swap the driver's module-level ``time`` for the MicroPython surface, so
    # every timer call inside list_dir() (ticks_ms, ticks_diff, sleep_ms) runs
    # against the real MicroPython API set and monotonic() is unavailable.
    saved_time = i2c_microsd.time
    i2c_microsd.time = stub
    try:
        entries = sd.list_dir("/")
    finally:
        i2c_microsd.time = saved_time
    assert [e.name for e in entries] == ["A.TXT", "subdir"]
    assert entries[0].is_dir is False and entries[0].size == 123
    assert entries[1].is_dir is True


def test_list_dir_parses_stream():
    stream = b"FA.TXT\x00" + (123).to_bytes(4, "little")
    stream += b"Dsubdir\x00" + (0).to_bytes(4, "little")
    stream += b"\xff"
    bus = _FakeBus(
        responses={CMD_READ: stream},
        status_seq=[_status_frame(op_done=2),
                    _status_frame(op_done=3, state=4, tx_avail=len(stream)),
                    _status_frame(op_done=3, state=4, tx_avail=len(stream))],
    )
    sd = I2CmicroSD(bus)
    entries = sd.list_dir("/")
    assert [e.name for e in entries] == ["A.TXT", "subdir"]
    assert entries[0].is_dir is False and entries[0].size == 123
    assert entries[1].is_dir is True


def test_pin_mode_retries_after_nack():
    """D4: a NACKed mode change must not poison the dedup cache."""
    bus = _FakeBus(nack_cmds=[CMD_PA5_SET_MODE])
    sd = I2CmicroSD(bus)
    assert sd.set_pin_mode(PIN_PA5, PIN_MODE_PWM_OUTPUT) is False
    # The retry must reach the bus, not short-circuit on the failed apply.
    assert sd.set_pin_mode(PIN_PA5, PIN_MODE_PWM_OUTPUT) is True
    assert [w for w in bus.writes
            if w[0] == CMD_PA5_SET_MODE] == [bytes([CMD_PA5_SET_MODE,
                                                    PIN_MODE_PWM_OUTPUT])]


def test_set_pin_mode_dedup():
    bus = _FakeBus()
    sd = I2CmicroSD(bus)
    assert sd.set_pin_mode(PIN_PA5, 0)
    assert sd.set_pin_mode(PIN_PA5, 0)  # redundant: library-side no-op
    assert [w for w in bus.writes if w[0] == CMD_PA5_SET_MODE].__len__() == 1
    sd.last_error = MicroSDExpError.TIMEOUT
    assert sd.set_pin_mode(PIN_PA5, 0)
    assert sd.last_error == MicroSDExpError.OK
    assert sd.set_pin_mode(PIN_PA5, 1)
    assert len([w for w in bus.writes if w[0] == CMD_PA5_SET_MODE]) == 2


def test_adc_requests_two_bytes():
    bus = _FakeBus()
    sd = I2CmicroSD(bus)
    sizes = []
    orig = bus.readfrom_mem

    def recorded(addr, cmd, n, addrsize=8):
        if cmd == i2c_microsd.CMD_ADC_READ_PA5:
            sizes.append(n)
        return orig(addr, cmd, n, addrsize=addrsize)

    bus.readfrom_mem = recorded
    sd.adc_pa5()
    assert sizes == [2], sizes


def test_write_on_read_handle_is_rejected():
    bus = _FakeBus()
    sd = I2CmicroSD(bus)
    sd._file_open = True
    sd._read_started = True
    sd._append_mode = False
    assert sd.write(b"x") == 0
    assert sd.last_error == MicroSDExpError.INVALID, sd.last_error
    assert sd.write_now(b"x") == 0
    assert sd.last_error == MicroSDExpError.INVALID, sd.last_error


class _CommitBus:
    """STATUS always advances opDone/result so close() can complete."""

    def __init__(self):
        self.writes = []
        self.n = 0

    def readfrom_mem(self, addr, cmd, n, addrsize=8):
        self.n += 1
        return _status_frame(op_done=self.n, rx_free=255,
                             result=self.n * 1000)[:n]

    def writeto(self, addr, data, stop=True):
        self.writes.append(bytes(data))
        return len(data)


def test_one_shot_file_helpers():
    bus = _CommitBus()
    sd = I2CmicroSD(bus)
    assert sd.write_text("T.TXT", "hello")
    assert not sd._file_open
    assert any(b"hello" in w for w in bus.writes)
    assert sd.append_text("T.TXT", " more")
    assert not sd._file_open
    assert sd.write_file("B.BIN", bytes([1, 2, 3]))
    assert not sd._file_open
    assert sd.append_file("B.BIN", bytes([4, 5]))
    assert not sd._file_open


def test_pwm_write_sends_raw_duty():
    bus = _FakeBus()
    sd = I2CmicroSD(bus)
    assert sd.set_pin_mode(PIN_PA1, PIN_MODE_PWM_OUTPUT)
    assert sd.pwm_write(PIN_PA1, 128)
    assert bus.writes[-1] == bytes([CMD_PA1_CONTROL, 128])
    assert sd.write_pin(PIN_PA1, 200)  # pass-through, not coerced to 1
    assert bus.writes[-1] == bytes([CMD_PA1_CONTROL, 200])
    assert not sd.pwm_write(PIN_PA0, 128)  # PA0 has no PWM
    assert not sd.pwm_write(PIN_PA1, 256)  # duty out of range


def test_show_neopixels_writes():
    bus = _FakeBus()
    sd = I2CmicroSD(bus)
    assert sd.show_neopixels(PIN_PA5, bytes([0, 40, 0]))
    cmds = [w[0] for w in bus.writes]
    assert cmds[0] == CMD_BITBANG_SET_MODE
    assert cmds[-1] == CMD_BITBANG_EXECUTE
    assert CMD_BITBANG_BUFFER in cmds


def test_async_open_write_poll():
    bus = _FakeBus(status_seq=[_status_frame(op_done=5),
                               _status_frame(op_done=7),
                               _status_frame(op_done=5)])
    sd = I2CmicroSD(bus)
    op = AsyncOp()
    assert sd.begin_open_write("/X.BIN", op)
    assert sd.poll_op(op) == ASYNC_OK
    assert sd.poll_op(op) == ASYNC_BUSY
    assert sd.last_error == MicroSDExpError.OK


def test_open_file_helper():
    bus = _FakeBus(status_seq=[_status_frame(op_done=1),
                               _status_frame(op_done=2)])
    sd = I2CmicroSD(bus)
    f = sd.open("/X.TXT", "r")
    assert f is not None and f.is_open and f.microSDexp is sd
    assert sd.open("nope", "z") is None  # invalid mode


def test_overlong_path_is_rejected_before_i2c():
    bus = _FakeBus()
    sd = I2CmicroSD(bus)
    overlong = "/" + "a" * PATH_MAX
    bus.writes.clear()

    assert sd.open_write(overlong) is False
    assert sd.last_error == MicroSDExpError.INVALID
    assert sd.open_read(overlong) is False
    assert sd.last_error == MicroSDExpError.INVALID
    assert sd.exists(overlong) is False
    assert sd.last_error == MicroSDExpError.INVALID
    assert sd.list_dir(overlong) == []
    assert sd.last_error == MicroSDExpError.INVALID

    # Nothing reached the bus: no truncated OPEN, no STATUS poll.
    assert bus.writes == []


def test_path_length_boundary():
    sd = I2CmicroSD(_FakeBus())
    longest = "/" + "a" * (PATH_MAX - 1)
    assert len(longest.encode("utf-8")) == PATH_MAX
    assert sd._path_bytes(longest) == longest.encode("utf-8") + b"\x00"
    assert sd.last_error == MicroSDExpError.OK
    assert sd._path_bytes(longest + "a") is None
    assert sd.last_error == MicroSDExpError.INVALID
    assert sd._path_bytes("") is None
    assert sd.last_error == MicroSDExpError.INVALID


def test_error_slot_needs_no_instance_dict():
    """last_error must not need a writable instance __dict__.

    MicroPython builds differ on whether an instance __dict__ can be written
    through, and CircuitPython's is read-only. A __slots__ host has no
    __dict__ at all, so any dependence on it fails here on the desktop too.
    """

    class Host:
        __slots__ = ("_last_error_value", "_sticky_error")

    slot = i2c_microsd.I2CmicroSD.__dict__["last_error"]
    host = Host()
    slot.__set__(host, MicroSDExpError.CARD_ERR)
    assert slot.__get__(host) == MicroSDExpError.CARD_ERR
    assert host._sticky_error == MicroSDExpError.CARD_ERR

    clean = Host()
    slot.__set__(clean, MicroSDExpError.OK)
    assert slot.__get__(clean) == MicroSDExpError.OK
    assert not hasattr(clean, "_sticky_error")


class _DeadStatusBus:
    """STATUS reads raise, as a transient bus error does on hardware (D1)."""

    def __init__(self):
        self.writes = []

    def readfrom_mem(self, addr, cmd, n, addrsize=8):
        raise OSError(5)

    def readfrom_into(self, addr, buf):
        raise OSError(5)

    def readfrom(self, addr, n):
        raise OSError(5)

    def writeto(self, addr, data, stop=True):
        self.writes.append(bytes(data))
        return len(data)


def test_status_preread_failure_aborts_instead_of_using_zero():
    """D1: no baseline means no submission, never a guessed op_done = 0."""
    bus = _DeadStatusBus()
    sd = I2CmicroSD(bus)
    assert sd._op_done_before() is None
    assert sd.list_dir("/") == []
    assert sd.last_error != MicroSDExpError.OK
    assert sd.open_read("T.TXT") is False
    # The whole point: nothing was submitted with a guessed baseline, so the
    # next nonzero op_done cannot be mistaken for this operation's completion.
    # (The only bytes on the bus are the STATUS probe itself.)
    assert [w for w in bus.writes if w[0] != CMD_STATUS] == []


def test_timeout_scales_with_bus_clock():
    """D5: protocol section 8 scaling - floor at base, 2x under 50 kHz, 120 s cap."""

    class _ClockBus:
        def __init__(self, hz):
            self.hz = hz

        def freq(self, *args):
            return self.hz

    assert I2CmicroSD(_ClockBus(100000)).scale_timeout(15000) == 15000
    assert I2CmicroSD(_ClockBus(50000)).scale_timeout(15000) == 30000
    assert I2CmicroSD(_ClockBus(40000)).scale_timeout(15000) == 37500
    assert I2CmicroSD(_ClockBus(10000)).scale_timeout(15000) == 120000
    assert I2CmicroSD(object()).scale_timeout(15000) == 15000  # no freq(): unscaled


class _AddrBus(_FakeBus):
    """A bus where only one address answers, for the D7 scan test."""

    def __init__(self, live, **kwargs):
        kwargs.setdefault("status_seq", [_status_frame()])
        super().__init__(**kwargs)
        self.live = live

    def readfrom_mem(self, addr, cmd, n, addrsize=8):
        if addr != self.live:
            return b""  # a short read, so the driver keeps its mem-read path
        return super().readfrom_mem(addr, cmd, n, addrsize)


def test_begin_finds_moved_module():
    """D7: a module at 0x6C is found from a driver bound to 0x6E."""
    sd = I2CmicroSD(_AddrBus(0x6C))
    assert sd.begin(), sd.last_error
    assert sd.address == 0x6C, hex(sd.address)


class _NackAddrBus(_FakeBus):
    """A bus where a wrong address raises OSError, as hardware I2C does."""

    def __init__(self, live, **kwargs):
        kwargs.setdefault("status_seq", [_status_frame()])
        super().__init__(**kwargs)
        self.live = live

    def readfrom_mem(self, addr, cmd, n, addrsize=8):
        if addr != self.live:
            raise OSError(19)  # ENODEV
        return super().readfrom_mem(addr, cmd, n, addrsize)

    def writeto(self, addr, data, stop=True):
        if addr != self.live:
            raise OSError(19)
        return super().writeto(addr, data, stop)

    def readfrom_into(self, addr, buf):
        # The hardware fallback has no repeated START; it must not rescue a
        # driver that lost the mem path after a wrong-address NACK.
        raise OSError(19)


def test_begin_finds_module_after_nack_scan():
    """D7: a NACK at a wrong address must not disable the mem-read path."""
    sd = I2CmicroSD(_NackAddrBus(0x6E), address=0x6A)
    assert sd.begin(), sd.last_error
    assert sd.address == 0x6E, hex(sd.address)


def test_begin_rejects_bad_banner():
    """D7: rev 2 alone is not enough; the banner must name the product."""
    bus = _FakeBus(
        status_seq=[_status_frame()],
        responses={CMD_VERSION: b"v9.9.9\nSome other device\x00"},
    )
    sd = I2CmicroSD(bus)
    assert not sd.begin()
    assert sd.last_error == MicroSDExpError.NO_MODULE


def test_list_dir_drain_error_is_not_cleared():
    """D2: a card error during the LIST_DIR drain must survive the parse."""
    bus = _FakeBus(status_seq=[
        _status_frame(op_done=4, state=0),
        _status_frame(op_done=5, state=5),          # wait_op sees the completion
        _status_frame(op_done=5, state=6, error=3),  # drain sees ST_ERROR
    ])
    sd = I2CmicroSD(bus)
    assert sd.list_dir("/") == []
    assert sd.last_error == MicroSDExpError.CARD_ERR


if __name__ == "__main__":
    # The publish workflow runs this file directly (no pytest on the job), so
    # discover and call every test_* function here and fail the job loudly.
    # Discovery rather than a hand-written list: a new test cannot be forgotten.
    tests = sorted(
        (name, obj) for name, obj in globals().items()
        if name.startswith("test_") and callable(obj)
    )
    failed = []
    for name, fn in tests:
        try:
            fn()
        except Exception as exc:  # noqa: BLE001 - report every failure, keep going
            failed.append(name)
            print("%s FAIL: %r" % (name, exc))
        else:
            print("%s PASS" % name)
    print("%d/%d tests passed" % (len(tests) - len(failed), len(tests)))
    sys.exit(1 if failed else 0)
