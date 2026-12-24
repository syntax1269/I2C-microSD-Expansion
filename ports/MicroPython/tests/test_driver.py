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
    _tick_ms = [0]

    def _ticks_ms():
        _tick_ms[0] += 1  # advance so timeout loops do not depend on a frozen clock
        return _tick_ms[0]

    _time.ticks_ms = _ticks_ms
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
    I2CmicroSD, I2CmicroSDVfs, I2CSDBlockDev,
    MicroSDExpError, MicroSDExpFile, PIN_PA5, PIN_PA0, PIN_PA1,
    PIN_MODE_PWM_OUTPUT, PIN_MODE_ANALOG_INPUT, PIN_NAME_SCHEME_PA6_PA7,
    PATH_MAX, AsyncOp, open_file, _caps_crc16, _le32, _le64,
    CMD_BITBANG_CLEAR, CMD_CLOSE_FLUSH, CMD_FORMAT, CMD_REBOOT, CMD_CAPABILITIES,
    CMD_SEEK, CMD_TELL, CMD_OPEN_RDWR, CMD_FILE_SIZE64, CMD_OPEN_WRITE,
    SEEK_ORIGIN_START, CAP_FEAT_SEEK, CAP_FEAT_TELL,
    PIN_PA4, PIN_PA6, PIN_PA7, ST_IDLE, ST_TX_READY, ST_COMPLETE, ST_ERR_CARD,
    ST_ERR_OPEN, ST_ERROR,
)


def test_crc16_check_value():
    # CRC-16/CCITT-FALSE check vector.
    assert _caps_crc16(b"123456789") == 0x29B1


def build_frame(features_a=0x00000900, features_b=0x000000C0, rx=128, tx=128,
                pin_count=6, pin_name_scheme=1, pin_masks=None, storage_mode=0):
    b = bytearray(32)
    b[0] = 2
    b[1:4] = bytes([18, 10, 0])
    b[4:8] = features_a.to_bytes(4, "little")
    b[8:12] = features_b.to_bytes(4, "little")
    b[12:14] = (259).to_bytes(2, "little")
    b[14:16] = rx.to_bytes(2, "little")
    b[16:18] = tx.to_bytes(2, "little")
    b[18] = pin_count
    b[19] = 0
    b[20] = 1
    b[21] = storage_mode
    b[22] = 255
    b[23] = pin_name_scheme
    if pin_masks is not None:
        for i, mask in enumerate(pin_masks):
            b[24 + i] = mask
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
    assert caps.expansion_pin_count == 6
    assert caps.card_detect_present == 0
    assert caps.max_open_files == 1
    assert caps.current_storage_mode == 0
    assert caps.pin_name_scheme == PIN_NAME_SCHEME_PA6_PA7
    assert caps.pin_valid_modes == (0x1F, 0x1D, 0x1D, 0x0D, 0x0F, 0x1F)


def test_supports_b_uses_wire_bits():
    class _Caps(object):
        features_b = (1 << 8) | (1 << 24)

    sd = I2CmicroSD(_SeekBus())
    sd._caps = _Caps()
    sd._caps_ok = True
    assert sd.supports_b(1 << 8) is True
    assert sd.supports_b(1 << 24) is False


def test_capabilities_pin_metadata_and_fallback():
    six = build_frame(pin_count=6, pin_name_scheme=1,
                      pin_masks=(0x1F, 0x1D, 0x1D, 0x0D, 0x0F, 0x1F))
    caps = Capabilities(six)
    assert caps.pin_name_scheme == PIN_NAME_SCHEME_PA6_PA7
    assert caps.pin_valid_modes == (0x1F, 0x1D, 0x1D, 0x0D, 0x0F, 0x1F)
    assert caps.pin_names() == ("PA5", "PA6", "PA7", "PA0", "PA1", "PA4")
    assert caps.pin_name(PIN_PA6) == "PA6"
    assert caps.pin_name(PIN_PA7) == "PA7"
    assert caps.pin_name(99) is None
    assert caps.pin_supports_mode(PIN_PA6, PIN_MODE_PWM_OUTPUT) is False
    assert caps.pin_supports_mode(PIN_PA6, PIN_MODE_ANALOG_INPUT) is True
    assert caps.pin_supports_mode(PIN_PA0, PIN_MODE_PWM_OUTPUT) is False
    assert caps.pin_supports_mode(PIN_PA0, PIN_MODE_ANALOG_INPUT) is False
    assert caps.pin_supports_mode(PIN_PA1, PIN_MODE_ANALOG_INPUT) is False

    # Pre-extension frames leave bytes 23..29 zero: fallback by pin count.
    caps = Capabilities(build_frame(pin_count=6))
    assert caps.pin_name_scheme == PIN_NAME_SCHEME_PA6_PA7
    assert caps.pin_valid_modes == (0x1F, 0x1D, 0x1D, 0x0D, 0x0F, 0x1F)
    caps = Capabilities(build_frame(pin_count=3))
    assert caps.pin_name_scheme == PIN_NAME_SCHEME_PA6_PA7
    assert caps.pin_valid_modes == (0, 0, 0, 0, 0, 0)
    caps = Capabilities(build_frame(pin_count=6, pin_name_scheme=7))
    assert caps.pin_name_scheme == PIN_NAME_SCHEME_PA6_PA7
    assert caps.pin_names() == ("PA5", "PA6", "PA7", "PA0", "PA1", "PA4")
    for count in (0, 4, 5):
        caps = Capabilities(build_frame(pin_count=count, pin_name_scheme=1))
        assert caps.pin_name_scheme == PIN_NAME_SCHEME_PA6_PA7
        assert caps.pin_valid_modes == (0, 0, 0, 0, 0, 0)
        assert caps.pin_supports_mode(PIN_PA5, 0) is False


def test_missing_capabilities_frame_uses_permissive_baseline():
    bus = _FakeBus(nack_read_cmds=[CMD_CAPABILITIES])
    sd = I2CmicroSD(bus)
    assert sd.capabilities() is None
    assert sd.pin_names() == ("PA5", "PA6", "PA7", "PA0", "PA1", "PA4")
    for pin in (PIN_PA5, PIN_PA6, PIN_PA7, PIN_PA0, PIN_PA1, PIN_PA4):
        assert sd.pin_mode_mask(pin) == 0x1F, pin
        for mode in range(5):
            assert sd.pin_supports_mode(pin, mode), (pin, mode)
    assert sd.set_pin_mode(PIN_PA6, PIN_MODE_ANALOG_INPUT) is True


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

    def __init__(self, responses=None, status_seq=None, nack_cmds=None,
                 nack_read_cmds=None):
        self.writes = []
        self.reads = []
        self.responses = dict(responses or {})
        # begin() now asks for the banner as part of its probe.
        self.responses.setdefault(
            CMD_VERSION,
            b"v18.10.0\nI2C microSD Expansion\n"
            b"Copyright (C) 2026 syntax1269@gmail.com\x00",
        )
        self.status_seq = status_seq or []
        # Command bytes to refuse once, so a NACK can be injected at one call.
        self.nack_cmds = list(nack_cmds or [])
        self.nack_read_cmds = list(nack_read_cmds or [])

    def readfrom_mem(self, addr, cmd, n, addrsize=8):
        self.reads.append(cmd)
        if cmd in self.nack_read_cmds:
            raise OSError(5, "NACK injected")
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

    def readfrom_into(self, addr, buf, addrsize=None):
        if self.writes and self.writes[-1] and self.writes[-1][0] in self.nack_read_cmds:
            raise OSError(5, "NACK injected")
        for i in range(len(buf)):
            buf[i] = 0

    def writeto(self, addr, data, stop=True):
        if data and data[0] in self.nack_cmds:
            self.nack_cmds.remove(data[0])
            raise OSError(5, "NACK injected")
        self.writes.append(bytes(data))
        return len(data)


def _status_frame(op_done=0, state=ST_COMPLETE, error=0, rx_free=0, tx_avail=0,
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
    assert modes == {"PA5": 0, "PA6": 1, "PA7": 2, "PA0": 3, "PA1": 4,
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
    """A NACKed mode change must not poison the dedup cache."""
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
    bus = _FakeBus(responses={
        CMD_CAPABILITIES: build_frame(
            pin_count=6, pin_masks=(0x1F, 0x1D, 0x1D, 0x0D, 0x0F, 0x1F))
    })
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
    # A token is single-consumer: the repeat poll reports the latched answer
    # instead of a later STATUS frame (op_done goes back to 5 in this bus).
    assert sd.poll_op(op) == ASYNC_OK
    assert sd.last_error == MicroSDExpError.OK


def test_open_file_helper():
    # OPEN runs a CLOSE_FLUSH barrier first: baseline, barrier wait, OPEN
    # baseline, OPEN wait, then the post-open STATUS reads.
    bus = _FakeBus(status_seq=[_status_frame(op_done=1),
                               _status_frame(op_done=2),
                               _status_frame(op_done=2),
                               _status_frame(op_done=3)])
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
    """STATUS reads raise, as a transient bus error does on hardware."""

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
    """No baseline means no submission, never a guessed op_done = 0."""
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
    """Protocol section 8 scaling - floor at base, 2x under 50 kHz, 120 s cap."""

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
    """A bus where only one address answers, for the scan test."""

    def __init__(self, live, **kwargs):
        kwargs.setdefault("status_seq", [_status_frame()])
        super().__init__(**kwargs)
        self.live = live

    def readfrom_mem(self, addr, cmd, n, addrsize=8):
        if addr != self.live:
            return b""  # a short read, so the driver keeps its mem-read path
        return super().readfrom_mem(addr, cmd, n, addrsize)


def test_begin_finds_moved_module():
    """A module at 0x6C is found from a driver bound to 0x6E."""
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
    """A NACK at a wrong address must not disable the mem-read path."""
    sd = I2CmicroSD(_NackAddrBus(0x6E), address=0x6A)
    assert sd.begin(), sd.last_error
    assert sd.address == 0x6E, hex(sd.address)


def test_begin_rejects_bad_banner():
    """Rev 2 alone is not enough; the banner must name the product."""
    bus = _FakeBus(
        status_seq=[_status_frame()],
        responses={CMD_VERSION: b"v9.9.9\nSome other device\x00"},
    )
    sd = I2CmicroSD(bus)
    assert not sd.begin()
    assert sd.last_error == MicroSDExpError.NO_MODULE


def test_list_dir_drain_error_is_not_cleared():
    """A card error during the LIST_DIR drain must survive the parse."""
    bus = _FakeBus(status_seq=[
        _status_frame(op_done=4, state=0),
        _status_frame(op_done=5, state=5),          # wait_op sees the completion
        _status_frame(op_done=5, state=6, error=3),  # drain sees ST_ERROR
    ])
    sd = I2CmicroSD(bus)
    assert sd.list_dir("/") == []
    assert sd.last_error == MicroSDExpError.CARD_ERR


def _assert_no_file_state(sd, label):
    """Every piece of file state is cleared, not just the handle flag."""
    assert not sd._file_open, label
    assert not sd._append_mode, label
    assert not sd._read_started, label
    assert not sd._async_pending, label
    assert sd._written == 0 and sd._base_written == 0, label
    assert sd._append_path == "", label


def test_poll_op_is_single_consumer():
    """A finished token latches its answer; a repeat poll reads no STATUS."""
    bus = _FakeBus(status_seq=[_status_frame(op_done=5),
                               _status_frame(op_done=7)])
    sd = I2CmicroSD(bus)
    op = AsyncOp()
    assert sd.begin_open_write("/LATCH.TXT", op)
    assert sd.poll_op(op) == ASYNC_OK
    assert op.complete and op.result == ASYNC_OK

    # A second poll must not read a frame: with STATUS dead it still answers
    # the latched code instead of ASYNC_IOERR.
    saved = sd.read_status
    sd.read_status = lambda: None
    try:
        assert sd.poll_op(op) == ASYNC_OK
        assert sd.poll_op(op) == ASYNC_OK
    finally:
        sd.read_status = saved


def test_poll_op_latches_failure():
    """A failed op reports the same error on every poll of its token."""
    bus = _FakeBus(status_seq=[
        _status_frame(op_done=5),
        _status_frame(op_done=6, state=ST_ERROR, error=ST_ERR_OPEN),
    ])
    sd = I2CmicroSD(bus)
    op = AsyncOp()
    assert sd.begin_open_read("/MISSING.TXT", op)
    assert sd.poll_op(op) == ST_ERR_OPEN
    assert op.complete and op.result == ST_ERR_OPEN
    assert not sd.file_open and not sd._read_started
    saved = sd.read_status
    sd.read_status = lambda: None
    try:
        assert sd.poll_op(op) == ST_ERR_OPEN
    finally:
        sd.read_status = saved


def test_poll_op_status_read_failure_keeps_op_pending():
    """A failed repeated-START STATUS read leaves the async open pending."""
    bus = _FakeBus(status_seq=[_status_frame(op_done=5),
                               _status_frame(op_done=6, rx_free=128)])
    sd = I2CmicroSD(bus)
    op = AsyncOp()
    assert sd.begin_open_write("/IOERR.TXT", op)
    saved = sd.read_status
    sd.read_status = lambda: None      # the repeated-START read fails here
    try:
        assert sd.poll_op(op) == ASYNC_IOERR
        assert not op.complete
        assert sd._async_pending and sd.file_open
    finally:
        sd.read_status = saved
    # The next poll sees the real completion and consumes it exactly once.
    assert sd.poll_op(op) == ASYNC_OK
    assert op.complete and not sd._async_pending and sd.file_open


def test_committed_bytes_checked_distinguishes_zero_and_error():
    """A real zero differs from a failed or short STATUS read."""
    bus = _FakeBus(status_seq=[
        _status_frame(result=0),
        _status_frame(result=130560),
    ])
    sd = I2CmicroSD(bus)
    assert sd.committed_bytes_checked() == (True, 0)
    assert sd.last_error == MicroSDExpError.OK
    assert sd.committed_bytes() == 130560
    assert sd.last_error == MicroSDExpError.OK

    # I²C failure on STATUS: checked form reports failure, legacy form returns 0.
    bus = _FakeBus(nack_cmds=[CMD_STATUS], nack_read_cmds=[CMD_STATUS])
    sd = I2CmicroSD(bus)
    assert sd.committed_bytes_checked() == (False, 0)
    assert sd.last_error == MicroSDExpError.NO_MODULE
    assert sd.committed_bytes() == 0
    assert sd.last_error == MicroSDExpError.NO_MODULE

    # Short STATUS frame: same distinction, not a valid zero.
    bus = _FakeBus(responses={CMD_STATUS: b"\x02"})
    sd = I2CmicroSD(bus)
    assert sd.committed_bytes_checked() == (False, 0)
    assert sd.last_error == MicroSDExpError.NO_MODULE
    assert sd.committed_bytes() == 0
    assert sd.last_error == MicroSDExpError.NO_MODULE


def test_poll_op_across_op_done_wraparound():
    """Completion is op_done != baseline, so 0xFF -> 0x00 is a finish."""
    bus = _FakeBus(status_seq=[_status_frame(op_done=0xFF),
                               _status_frame(op_done=0x00)])
    sd = I2CmicroSD(bus)
    op = AsyncOp()
    assert sd.begin_open_write("/WRAP.TXT", op)
    assert op.done_before == 0xFF, op.done_before
    assert sd.poll_op(op) == ASYNC_OK
    assert op.complete and op.result == ASYNC_OK
    assert not sd._async_pending  # the wrap counted as a completion, once


def test_async_open_read_prime_nack_is_not_success():
    """poll_op opens lazily; a NACKed prime on the first read fails cleanly."""
    bus = _FakeBus(status_seq=[_status_frame(op_done=4),
                               _status_frame(op_done=5, tx_avail=8)])
    sd = I2CmicroSD(bus)
    op = AsyncOp()
    assert sd.begin_open_read("/A.TXT", op)
    assert sd.poll_op(op) == ASYNC_OK
    assert sd.file_open and not sd._read_started
    assert not any(w[0] == CMD_READ for w in bus.writes)
    bus.nack_cmds = [CMD_READ]
    assert sd.read(4) == b""
    assert sd.last_error == MicroSDExpError.NO_FILE
    assert not sd.file_open and not sd._read_started
    assert any(w[0] == CMD_CLOSE_FLUSH for w in bus.writes)


def test_async_open_read_poll_is_lazy_and_seekable():
    """begin_open_read -> poll -> seek -> read works on the async path."""
    bus = _SeekBus(files={"/R.BIN": b"0123456789AB"})
    sd = I2CmicroSD(bus)
    op = AsyncOp()
    assert sd.begin_open_read("/R.BIN", op)
    assert sd.poll_op(op) == ASYNC_OK
    assert sd.file_open and not sd._read_started
    assert not any(w[0] == CMD_READ for w in bus.writes)
    assert sd.seek(8)
    assert sd.tell() == 8
    assert sd.read(4) == b"89AB"
    assert sd.close()


def test_async_read_now_primes_lazily():
    """read_now primes a lazily completed async read on first use."""
    bus = _SeekBus(files={"/R.BIN": b"0123456789AB"})
    sd = I2CmicroSD(bus)
    op = AsyncOp()
    assert sd.begin_open_read("/R.BIN", op)
    assert sd.poll_op(op) == ASYNC_OK
    assert sd.read_now(4) == b"0123"


def test_sync_refuses_while_async_pending():
    """sync() refuses locally while an async op is pending and keeps it."""
    bus = _FakeBus(status_seq=[_status_frame(op_done=5)])
    sd = I2CmicroSD(bus)
    op = AsyncOp()
    assert sd.begin_open_write("/PENDING.TXT", op)
    assert sd.poll_op(op) == ASYNC_BUSY
    before = (len(bus.writes), len(bus.reads))
    assert sd.sync() is False
    assert sd.last_error == MicroSDExpError.INVALID
    assert (len(bus.writes), len(bus.reads)) == before
    assert sd._async_pending
    bus.status_seq = [_status_frame(op_done=6, state=ST_COMPLETE)]
    assert sd.poll_op(op) == ASYNC_OK
    assert sd.file_open


def test_metadata_queries_refused_during_write_session():
    """Metadata queries refuse locally while a writable stream is open."""
    bus = _VfsBus()
    sd = I2CmicroSD(bus)
    assert sd.open_write("/X.TXT")
    assert sd.write(b"ABCD") == 4
    before = len(bus.writes)
    assert sd.exists_checked("/X.TXT") == (False, False)
    assert sd.last_error == MicroSDExpError.INVALID
    assert sd.file_size_checked("/X.TXT") == (False, 0)
    assert sd.last_error == MicroSDExpError.INVALID
    assert sd.file_size64_checked("/X.TXT") == (False, 0)
    assert sd.last_error == MicroSDExpError.INVALID
    assert sd.is_directory_checked("/X.TXT") == (False, False)
    assert sd.last_error == MicroSDExpError.INVALID
    assert len(bus.writes) == before
    assert sd.sync() is True
    assert sd.write(b"EF") == 2
    assert sd.close() is True
    assert sd.exists_checked("/X.TXT") == (True, True)
    assert sd.file_size64_checked("/X.TXT") == (True, 6)
    assert sd.open_read("/X.TXT") is True
    assert sd.read(6) == b"ABCDEF"
    assert sd.close() is True


def test_metadata_queries_refused_after_write_then_read():
    """Write-then-read is still a writable session for the query guard."""
    bus = _VfsBus(files={"/RW.TXT": b"S" * 16})
    sd = I2CmicroSD(bus)
    assert sd.open_read_write("/RW.TXT") is True
    assert sd.write(b"W" * 100) == 100
    assert sd.seek(0) is True
    assert len(sd.read(8)) == 8
    before = len(bus.writes)
    assert sd.exists_checked("/OTHER.BIN") == (False, False)
    assert sd.last_error == MicroSDExpError.INVALID
    assert sd.file_size_checked("/OTHER.BIN") == (False, 0)
    assert sd.last_error == MicroSDExpError.INVALID
    assert sd.file_size64_checked("/OTHER.BIN") == (False, 0)
    assert sd.last_error == MicroSDExpError.INVALID
    assert sd.is_directory_checked("/OTHER.BIN") == (False, False)
    assert sd.last_error == MicroSDExpError.INVALID
    assert len(bus.writes) == before
    assert sd.sync() is True
    assert sd.close() is True


def test_metadata_queries_allowed_on_read_and_after_failed_query():
    bus = _VfsBus(files={"/READ.TXT": b"READ"})
    sd = I2CmicroSD(bus)
    assert sd.open_read("/READ.TXT") is True
    assert sd.exists_checked("/READ.TXT") == (True, True)
    assert sd.file_size_checked("/READ.TXT") == (True, 4)
    assert sd.is_directory_checked("/READ.TXT") == (True, False)
    assert sd.file_size64_checked("/READ.TXT") == (True, 4)
    assert sd.read(2) == b"RE"
    bus.nack_cmds = [CMD_FILE_SIZE]
    assert sd.file_size_checked("/READ.TXT") == (False, 0)
    assert sd.last_error != MicroSDExpError.OK
    assert sd.read(2) == b"AD"  # failed query did not disturb the read cursor
    assert sd.close() is True


def test_zero_write_sync_preserves_failed_seek_error():
    bus = _VfsBus(files={"/ZS.TXT": b"x"})
    sd = I2CmicroSD(bus)
    assert sd.open_write("/ZS.TXT") is True
    assert sd.seek(2) is False
    assert sd.last_error == MicroSDExpError.INVALID
    before = len(bus.writes)
    assert sd.sync() is True
    assert sd.last_error == MicroSDExpError.INVALID
    assert len(bus.writes) == before
    assert sd.close() is True


def test_pending_async_refuses_legacy_queries():
    """While an async op is pending, legacy queries refuse locally."""
    caps = build_frame(
        features_a=i2c_microsd.CAP_FEAT_BLOCK_MODE,
        features_b=i2c_microsd.CAP_FEAT_BLOCK_MODE_PERSIST)
    bus = _FakeBus(responses={CMD_CAPABILITIES: caps},
                   status_seq=[_status_frame(op_done=5)])
    sd = I2CmicroSD(bus)
    assert sd.capabilities() is not None
    op = AsyncOp()
    assert sd.begin_open_write("/PENDING.TXT", op)
    assert sd.poll_op(op) == ASYNC_BUSY
    before = (len(bus.writes), len(bus.reads))
    assert sd.exists_checked("/X.TXT") == (False, False)
    assert sd.last_error == MicroSDExpError.INVALID
    assert sd.is_directory_checked("/X.TXT") == (False, False)
    assert sd.last_error == MicroSDExpError.INVALID
    assert sd.file_size_checked("/X.TXT") == (False, 0)
    assert sd.last_error == MicroSDExpError.INVALID
    assert sd.file_size64_checked("/X.TXT") == (False, 0)
    assert sd.last_error == MicroSDExpError.INVALID
    assert sd.list_dir("/") == []
    assert sd.last_error == MicroSDExpError.INVALID
    for call in (
        lambda: sd.open_write("/OTHER.TXT"),
        lambda: sd.open_read("/OTHER.TXT"),
        lambda: sd.open_read_write("/OTHER.TXT"),
        lambda: sd.seek(0),
        lambda: sd.format(0),
        lambda: sd.set_block_mode(0),
        lambda: sd.sync(),
        lambda: sd.close(),
    ):
        assert call() is False
        assert sd.last_error == MicroSDExpError.INVALID
    assert (len(bus.writes), len(bus.reads)) == before
    assert sd._async_pending
    # The held op is still the one that completes; its latch is intact.
    bus.status_seq = [_status_frame(op_done=6, state=ST_COMPLETE)]
    assert sd.poll_op(op) == ASYNC_OK
    assert not sd._async_pending and sd.file_open


def test_pending_async_refuses_sync_file_ops():
    """Pending async op refuses sync open/seek/format/close without traffic."""
    bus = _FakeBus(status_seq=[_status_frame(op_done=5)])
    sd = I2CmicroSD(bus)
    op = AsyncOp()
    assert sd.begin_open_write("/PENDING.TXT", op)
    assert sd.poll_op(op) == ASYNC_BUSY
    before = (len(bus.writes), len(bus.reads))
    for call in (
        lambda: sd.open_write("/X.TXT"),
        lambda: sd.open_read("/X.TXT"),
        lambda: sd.open_read_write("/X.TXT"),
        lambda: sd.seek(0),
        lambda: sd.format(0),
        lambda: sd.close(),
    ):
        assert call() is False
        assert sd.last_error == MicroSDExpError.INVALID
    assert (len(bus.writes), len(bus.reads)) == before
    assert sd._async_pending
    bus.status_seq = [_status_frame(op_done=6, state=ST_COMPLETE)]
    assert sd.poll_op(op) == ASYNC_OK


def test_format_mode_is_validated():
    """Only 0, 1 and 2 reach the wire; a negative mode used to arrive as 0xFF."""
    bus = _FakeBus()
    sd = I2CmicroSD(bus)
    bus.writes.clear()
    for bad in (-1, 3, 255, 1.0, "0", True, None):
        assert sd.format(bad) is False, bad
        assert sd.last_error == MicroSDExpError.INVALID, bad
        op = AsyncOp()
        assert sd.begin_format(bad, op) is False, bad
        assert sd.last_error == MicroSDExpError.INVALID, bad
    assert bus.writes == [], "an invalid mode reached the bus"

    sd = I2CmicroSD(_CommitBus())
    op = AsyncOp()
    assert sd.begin_format(0, op)
    assert sd.poll_op(op) == ASYNC_OK
    assert sd.format(0) is True
    op = AsyncOp()
    assert sd.begin_format(2, op)
    assert sd.poll_op(op) == ASYNC_OK
    assert sd.format(2) is True
    assert bytes([CMD_FORMAT, 2]) in sd.i2c.writes


def test_six_pin_capabilities_drive_names_and_mode_checks():
    frame = build_frame(pin_count=6, pin_name_scheme=1,
                        pin_masks=(0x1F, 0x1D, 0x1D, 0x0D, 0x0F, 0x1F))
    bus = _FakeBus({CMD_CAPABILITIES: frame,
                    CMD_PIN_MODE_READ: bytes([0, 4, 4, 0, 1, 0])})
    sd = I2CmicroSD(bus)
    assert sd.pin_names() == ("PA5", "PA6", "PA7", "PA0", "PA1", "PA4")
    assert sd.pin_name(PIN_PA6) == "PA6"
    assert sd.pin_name(PIN_PA7) == "PA7"
    assert sd.pin_mode_mask(PIN_PA6) == 0x1D
    assert sd.pin_supports_mode(PIN_PA6, PIN_MODE_ANALOG_INPUT) is True
    assert sd.pin_supports_mode(PIN_PA6, PIN_MODE_PWM_OUTPUT) is False
    assert sd.pin_modes() == {"PA5": 0, "PA6": 4, "PA7": 4,
                              "PA0": 0, "PA1": 1, "PA4": 0}

    bus.writes.clear()
    assert sd.set_pin_mode(PIN_PA6, PIN_MODE_PWM_OUTPUT) is False
    assert sd.last_error == MicroSDExpError.INVALID
    assert sd.pwm_write(PIN_PA6, 128) is False
    assert sd.pwm_write(PIN_PA0, 128) is False
    assert sd.set_pin_mode(PIN_PA0, PIN_MODE_ANALOG_INPUT) is False
    assert sd.set_pin_mode(PIN_PA1, PIN_MODE_ANALOG_INPUT) is False
    assert sd.adc_pin(PIN_PA0) == 0xFFFF
    assert bus.writes == [], "a mode the pin does not advertise reached the bus"

    assert sd.set_pin_mode(PIN_PA6, PIN_MODE_ANALOG_INPUT) is True
    assert bus.writes[-1] == bytes([i2c_microsd.CMD_PA6_SET_MODE,
                                    PIN_MODE_ANALOG_INPUT])


def test_pin_mode_and_bitbang_pin_are_validated():
    """Out-of-range modes and unwired bit-bang pins never reach the bus."""
    bus = _FakeBus()
    sd = I2CmicroSD(bus)
    bus.writes.clear()
    for bad in (-1, 5, 255, 1.0, "0", None):
        assert sd.set_pin_mode(PIN_PA6, bad) is False, bad
        assert sd.last_error == MicroSDExpError.INVALID, bad
    assert bus.writes == [], "an invalid mode reached the bus"
    assert sd.set_pin_mode(PIN_PA6, 0) is True

    for pin in (PIN_PA0, PIN_PA1, PIN_PA4, 7, 99):
        assert sd.bitbang_set_mode(pin) is False, pin
        assert sd.last_error == MicroSDExpError.INVALID, pin
    for pin in (PIN_PA5, PIN_PA6, PIN_PA7):
        bus.writes.clear()
        assert sd.bitbang_set_mode(pin) is True, pin
        assert bus.writes == [bytes([CMD_BITBANG_SET_MODE, pin])], pin


def test_bitbang_clear_and_reboot_report_result():
    """Both transmit-only commands answer True on ACK and False on NACK."""
    bus = _FakeBus()
    sd = I2CmicroSD(bus)
    assert sd.bitbang_clear() is True
    assert sd.last_error == MicroSDExpError.OK
    bus.nack_cmds = [CMD_BITBANG_CLEAR]
    assert sd.bitbang_clear() is False
    assert sd.last_error == MicroSDExpError.NO_MODULE

    bus.nack_cmds = [CMD_REBOOT]
    assert sd.reboot() is False
    assert sd.last_error == MicroSDExpError.NO_MODULE
    assert sd.reboot() is True
    assert sd.last_error == MicroSDExpError.OK


def test_path_mode_and_read_are_validated():
    """Embedded NULs, unknown open modes and negative reads are refused."""
    bus = _FakeBus()
    sd = I2CmicroSD(bus)
    bus.writes.clear()
    for bad in ("BAD\x00NAME.TXT", "/a\x00", "\x00"):
        assert sd.valid_path(bad) is False, bad
        assert sd.last_error == MicroSDExpError.INVALID, bad
        assert sd.open(bad, "w") is None, bad
        assert sd.last_error == MicroSDExpError.INVALID, bad
    for mode in ("z", "", 1, None):
        assert sd.open("/OK.TXT", mode) is None, mode
        assert sd.last_error == MicroSDExpError.INVALID, mode
    assert bus.writes == [], "an invalid path or mode reached the bus"

    # A negative count is refused before the handle state matters.
    sd._file_open = True
    sd._read_started = True
    for bad in (-1, -255):
        assert sd.read(bad) == b"", bad
        assert sd.last_error == MicroSDExpError.INVALID, bad
        assert sd.read_now(bad) == b"", bad
        assert sd.last_error == MicroSDExpError.INVALID, bad


def test_state_cleanup_is_centralized():
    """A closed or failed handle leaves no file state behind, in any path."""
    sd = I2CmicroSD(_ErrorBus())
    assert sd.open_read("/X.TXT") is False
    _assert_no_file_state(sd, "failed open_read")

    # An append handle that is closed.
    sd = I2CmicroSD(_FakeBus())
    assert sd.open_append("/APP.TXT")
    assert sd.close() is True
    _assert_no_file_state(sd, "closed append")

    # A card error during a read drops the stream with the state.
    bus = _FakeBus(status_seq=[_status_frame(op_done=1, state=ST_ERROR,
                                             error=ST_ERR_CARD)])
    sd = I2CmicroSD(bus)
    sd._file_open = True
    sd._read_started = True
    sd._written = 9
    assert sd.read(4) == b""
    assert sd.last_error == MicroSDExpError.CARD_ERR
    _assert_no_file_state(sd, "card error in read")

    # A module reset and a re-begin release the optimistic state too.
    sd = I2CmicroSD(_FakeBus())
    assert sd.open_append("/APP2.TXT")
    assert sd.reboot() is True
    _assert_no_file_state(sd, "reboot")

    sd = I2CmicroSD(_FakeBus(status_seq=[_status_frame()]))
    assert sd.open_append("/APP3.TXT")
    assert sd.begin()
    _assert_no_file_state(sd, "begin")


def test_legacy_op_result_failure_is_not_success():
    """A result read that fails after a good op is a failure, not (0, 0)."""
    sd = I2CmicroSD(_FakeBus())
    sd._op_done_before = lambda: 3
    sd._wait_op = lambda *args, **kwargs: 0
    sd.read_status = lambda: None
    assert sd._legacy_op(CMD_FILE_SIZE, "/L.TXT", want_result=True) == (103, 0)
    assert sd.last_error == MicroSDExpError.NO_MODULE


def test_raw_mode_guard():
    """Cached raw-mode capability frame rejects file-tier calls with WRONG_MODE."""
    assert i2c_microsd.CMD_RAW_READ_SECTOR == 0x50
    assert i2c_microsd.CMD_RAW_WRITE_SECTOR == 0x51
    assert i2c_microsd.CMD_BLOCK_MODE == 0x53
    assert i2c_microsd.RAW_SECTOR_SIZE == 512
    assert i2c_microsd.CAP_FEAT_RAW_READ == (1 << 20)
    assert i2c_microsd.CAP_FEAT_RAW_WRITE == (1 << 21)
    assert i2c_microsd.CAP_FEAT_BLOCK_MODE == (1 << 23)
    assert i2c_microsd.CAP_FEAT_BLOCK_MODE_PERSIST == (1 << 4)

    bus = _FakeBus(status_seq=[_status_frame()])
    sd = I2CmicroSD(bus)
    assert sd.begin()

    class _Caps:
        current_storage_mode = 1
        max_file_name = 255

    sd._caps = _Caps()
    sd._caps_ok = True
    bus.writes.clear()
    wrong = MicroSDExpError.WRONG_MODE

    assert sd.open_write("/X.BIN") is False and sd.last_error == wrong
    assert sd.open_read("/X.BIN") is False and sd.last_error == wrong
    assert sd.open("/X.BIN", "r") is None and sd.last_error == wrong
    assert sd.open_append("/X.BIN") is False and sd.last_error == wrong
    assert sd.write_file("/X.BIN", b"data") is False and sd.last_error == wrong
    assert sd.append_file("/X.BIN", b"data") is False and sd.last_error == wrong
    assert sd.mkdir("/DIR") is False and sd.last_error == wrong
    assert sd.rmdir("/DIR") is False and sd.last_error == wrong
    assert sd.remove("/X.BIN") is False and sd.last_error == wrong
    assert sd.exists_checked("/X.BIN") == (False, False) and sd.last_error == wrong
    assert sd.file_size_checked("/X.BIN") == (False, 0) and sd.last_error == wrong
    assert sd.is_directory_checked("/X.BIN") == (False, False) and sd.last_error == wrong
    assert sd.list_dir("/") == [] and sd.last_error == wrong
    assert sd.format(0) is False and sd.last_error == wrong
    op = AsyncOp()
    assert sd.begin_open_write("/X.BIN", op) is False and sd.last_error == wrong
    assert sd.begin_open_read("/X.BIN", op) is False and sd.last_error == wrong
    assert sd.begin_format(0, op) is False and sd.last_error == wrong
    assert sd.begin_query(CMD_FILE_SIZE, "/X.BIN", op) is False and sd.last_error == wrong
    assert bus.writes == []  # the raw-mode guard stops all bus traffic

    # A new capability cache is not stuck in raw mode.
    sd._caps_ok = False
    sd._caps = None
    assert sd.open_append("/X.TXT") is True and sd.last_error == MicroSDExpError.OK
    assert sd.close() is True


def test_raw_sector_last_lba_wire_and_error_mapping():
    """Raw-sector last-LBA bytes, 512-byte drain and error mapping are pinned."""
    sectors = 1984000
    last = sectors - 1
    payload = bytes(((i * 7 + 9) & 0xFF) for i in range(512))
    chunks = [payload[i:i + 128] for i in range(0, 512, 128)]
    bus = _FakeBus(
        status_seq=[
            _status_frame(op_done=10, state=ST_COMPLETE),
            _status_frame(op_done=11, state=ST_TX_READY, tx_avail=512),
            _status_frame(op_done=11, state=ST_TX_READY, tx_avail=512),
        ],
        responses={
            i2c_microsd.CMD_CARD_INFO: _card_info_bytes(sectors=sectors),
            CMD_READ: chunks,
        },
    )
    sd = I2CmicroSD(bus)

    class _Caps:
        current_storage_mode = 1
        features_a = (i2c_microsd.CAP_FEAT_RAW_READ
                      | i2c_microsd.CAP_FEAT_RAW_WRITE
                      | i2c_microsd.CAP_FEAT_BLOCK_MODE)
        features_b = i2c_microsd.CAP_FEAT_BLOCK_MODE_PERSIST

    sd._caps = _Caps()
    sd._caps_ok = True

    assert sd.raw_read_sector(last) == payload
    assert sd.last_error == MicroSDExpError.OK
    assert bus.writes == [bytes([i2c_microsd.CMD_RAW_READ_SECTOR])
                          + last.to_bytes(4, "little")]

    bus.writes.clear()
    bus.status_seq[:] = [
        _status_frame(op_done=20, state=ST_COMPLETE),
        _status_frame(op_done=21, state=ST_COMPLETE),
    ]
    assert sd.raw_write_sector(last, payload) is True
    assert sd.last_error == MicroSDExpError.OK
    assert bus.writes == [bytes([i2c_microsd.CMD_RAW_WRITE_SECTOR])
                          + last.to_bytes(4, "little") + payload]

    bus.writes.clear()
    for bad in (sectors, 0xFFFFFFFF):
        assert sd.raw_read_sector(bad) is None
        assert sd.last_error == MicroSDExpError.INVALID
        assert sd.raw_write_sector(bad, payload) is False
        assert sd.last_error == MicroSDExpError.INVALID
    assert bus.writes == []
    assert last.to_bytes(4, "little") == b"\xff\x45\x1e\x00"

    bus.status_seq[:] = [
        _status_frame(op_done=30, state=ST_COMPLETE),
        _status_frame(op_done=31, state=ST_ERROR, error=ST_ERR_CARD),
    ]
    assert sd.raw_read_sector(last) is None
    assert sd.last_error == MicroSDExpError.CARD_ERR

    bus.status_seq[:] = [
        _status_frame(op_done=40, state=ST_COMPLETE),
        _status_frame(op_done=41, state=ST_ERROR,
                      error=i2c_microsd.ST_ERR_INVALID),
    ]
    assert sd.raw_read_sector(last) is None
    assert sd.last_error == MicroSDExpError.INVALID


def test_raw_command_transport_errors_keep_no_module():
    """OSError on raw commands stays NO_MODULE; it is never rewritten to INVALID."""
    payload = bytes(512)

    class _RawCaps:
        current_storage_mode = 1
        features_a = (i2c_microsd.CAP_FEAT_RAW_READ
                      | i2c_microsd.CAP_FEAT_RAW_WRITE
                      | i2c_microsd.CAP_FEAT_BLOCK_MODE)
        features_b = i2c_microsd.CAP_FEAT_BLOCK_MODE_PERSIST

    for cmd, call in (
        (i2c_microsd.CMD_RAW_READ_SECTOR, lambda sd: sd.raw_read_sector(7)),
        (i2c_microsd.CMD_RAW_WRITE_SECTOR,
         lambda sd: sd.raw_write_sector(7, payload)),
    ):
        bus = _FakeBus(status_seq=[_status_frame(op_done=3)], nack_cmds=[cmd])
        sd = I2CmicroSD(bus)
        sd._caps = _RawCaps()
        sd._caps_ok = True
        sd._sector_count_cache = 1000
        assert call(sd) in (None, False)
        assert sd.last_error == MicroSDExpError.NO_MODULE, (hex(cmd), sd.last_error)

    class _FileCaps:
        current_storage_mode = 0
        features_a = i2c_microsd.CAP_FEAT_BLOCK_MODE
        features_b = i2c_microsd.CAP_FEAT_BLOCK_MODE_PERSIST

    bus = _FakeBus(status_seq=[_status_frame(op_done=3)],
                   nack_cmds=[i2c_microsd.CMD_BLOCK_MODE])
    sd = I2CmicroSD(bus)
    sd._caps = _FileCaps()
    sd._caps_ok = True
    assert sd.set_block_mode(1) is False
    assert sd.last_error == MicroSDExpError.NO_MODULE


def test_raw_local_refusals_keep_their_errors():
    """Bad input, absent bits and file mode refuse locally with their own errors."""
    payload = bytes(512)

    class _RawCaps:
        current_storage_mode = 1
        features_a = (i2c_microsd.CAP_FEAT_RAW_READ
                      | i2c_microsd.CAP_FEAT_RAW_WRITE
                      | i2c_microsd.CAP_FEAT_BLOCK_MODE)
        features_b = i2c_microsd.CAP_FEAT_BLOCK_MODE_PERSIST

    bus = _FakeBus(status_seq=[_status_frame(op_done=3)])
    sd = I2CmicroSD(bus)
    sd._caps = _RawCaps()
    sd._caps_ok = True
    sd._sector_count_cache = 1000
    assert sd.raw_read_sector(-1) is None
    assert sd.last_error == MicroSDExpError.INVALID
    assert sd.raw_read_sector(1000) is None
    assert sd.last_error == MicroSDExpError.INVALID
    assert sd.raw_write_sector(7, bytes(511)) is False
    assert sd.last_error == MicroSDExpError.INVALID
    assert sd.raw_write_sector(1000, payload) is False
    assert sd.last_error == MicroSDExpError.INVALID
    assert bus.writes == []

    class _NoRawCaps(_RawCaps):
        features_a = 0

    sd._caps = _NoRawCaps()
    assert sd.raw_read_sector(7) is None
    assert sd.last_error == MicroSDExpError.UNSUPPORTED

    class _FileCaps(_RawCaps):
        current_storage_mode = 0

    sd._caps = _FileCaps()
    assert sd.raw_read_sector(7) is None
    assert sd.last_error == MicroSDExpError.WRONG_MODE
    assert bus.writes == []


def test_set_block_mode_noop_keeps_open_file():
    """set_block_mode(0) in file mode is a no-op and keeps the open file."""
    bus = _SeekBus(files={"/KEEP.TXT": b"abc"})
    sd = I2CmicroSD(bus)

    class _Caps:
        features_a = i2c_microsd.CAP_FEAT_BLOCK_MODE
        features_b = i2c_microsd.CAP_FEAT_BLOCK_MODE_PERSIST
        current_storage_mode = 0
        max_file_name = 255

    sd._caps = _Caps()
    sd._caps_ok = True
    assert sd.open_write("/KEEP.TXT")
    assert sd.file_open
    bus.writes.clear()
    assert sd.set_block_mode(0) is True
    assert sd.last_error == MicroSDExpError.OK
    assert sd.file_open
    assert bus.writes == []
    assert sd.write(b"x") == 1
    assert sd.close() is True


def test_blockdev_raw_mode():
    """I2CSDBlockDev: mode gate, geometry, bounds and sector round trip."""
    class _FakeSD:
        def __init__(self, mode):
            self.mode = mode
            self.last_error = MicroSDExpError.OK
            self.sectors = {}

        def _raw_ready(self, bit):
            if self.mode != 1:
                self.last_error = MicroSDExpError.WRONG_MODE
                return False
            return True

        def raw_read_sector(self, lba):
            data = self.sectors.get(lba)
            if data is None:
                self.last_error = MicroSDExpError.INVALID
                return None
            return data

        def raw_write_sector(self, lba, data):
            self.sectors[lba] = bytes(data)
            return True

        def read_status(self):
            class _St:
                state = i2c_microsd.ST_COMPLETE
            return _St()

    f0 = _FakeSD(0)
    bd0 = I2CSDBlockDev(f0, start_block=10, block_count=2)
    assert bd0.ioctl(4) == 0 and f0.last_error == MicroSDExpError.WRONG_MODE
    assert bd0.readblocks(0, bytearray(512)) == -22
    assert bd0.writeblocks(0, bytes(512)) == -22

    f1 = _FakeSD(1)
    bd = I2CSDBlockDev(f1, start_block=10, block_count=2)
    assert bd.ioctl(4) == 2 and bd.ioctl(5) == 512 and bd.ioctl(6) == 0
    payload = bytes((i * 3) & 0xFF for i in range(1024))
    assert bd.writeblocks(0, payload) is None
    assert 10 in f1.sectors and 11 in f1.sectors
    out = bytearray(1024)
    assert bd.readblocks(0, out) is None and bytes(out) == payload
    assert bd.writeblocks(2, bytes(512)) == -22
    assert bd.writeblocks(0, b"x" * 513) == -22
    assert bd.ioctl(3) == 0


def test_vfs_facade():
    """VFS facade: open r/w/a, single-file guard, stat/statvfs, dirs."""
    bus = _VfsBus()
    sd = I2CmicroSD(bus)
    vfs = I2CmicroSDVfs(sd)
    vfs.mount()

    with vfs.open("/DATA.TXT", "w") as f:
        assert f.write(b"hello") == 5
        assert f.write(" world") == 6
        f.flush()
        assert not f.readable() and f.writable()
    assert vfs.stat("/DATA.TXT")[0] == 0x8000
    assert vfs.stat("/DATA.TXT")[6] == 11
    with vfs.open("DATA.TXT", "a") as f:
        assert f.write(b"!") == 1
    with vfs.open("/DATA.TXT", "rb") as f:
        buf = bytearray(5)
        assert f.readinto(buf) == 5 and bytes(buf) == b"hello"
        assert f.read() == b" world!"
    assert "DATA.TXT" in vfs.listdir("/")
    entries = list(vfs.ilistdir("/"))
    assert any(e[0] == "DATA.TXT" and e[1] == 0x8000 and e[3] == 12
               for e in entries), entries

    # One open file at a time, matching the firmware session limit.
    holder = vfs.open("/DATA.TXT", "r")
    try:
        vfs.open("/DATA.TXT", "r")
    except OSError as exc:
        assert exc.args[0] == 24
    else:
        raise AssertionError("second open did not raise EMFILE")
    holder.close()

    # Directories and missing paths.
    vfs.mkdir("/DIR")
    assert vfs.stat("/DIR")[0] == 0x4000
    vfs.rmdir("/DIR")
    with vfs.open("/TMP.TXT", "w") as f:
        f.write(b"x")
    vfs.remove("/TMP.TXT")
    try:
        vfs.stat("/TMP.TXT")
    except OSError as exc:
        assert exc.args[0] == 2
    else:
        raise AssertionError("removed file still exists")
    try:
        vfs.open("/MISSING.TXT", "r")
    except OSError as exc:
        assert exc.args[0] == 2
    else:
        raise AssertionError("missing file did not raise ENOENT")

    # statvfs: free blocks from CARD_INFO and f_namemax from byte 22.
    st = vfs.statvfs("/")
    assert len(st) == 10 and st[0] == 512 and st[2] > 0 and st[3] > 0 and st[9] == 255, st

    # rename is deliberately unsupported until firmware rename exists.
    try:
        vfs.rename("/DATA.TXT", "/NEW.TXT")
    except OSError as exc:
        assert exc.args[0] == 95
    else:
        raise AssertionError("rename did not raise ENOTSUP")

    # Read-only mount refuses a write open before any bus traffic.
    vfs.mount(readonly=True)
    try:
        vfs.open("/DATA.TXT", "w")
    except OSError as exc:
        assert exc.args[0] == 30
    else:
        raise AssertionError("read-only open did not raise EROFS")
    vfs.mount()

    # Raw mode guard when a capability frame is cached.
    class _Caps:
        current_storage_mode = 1
        max_file_name = 255
    sd._caps = _Caps()
    try:
        vfs.open("/DATA.TXT", "r")
    except OSError as exc:
        assert exc.args[0] == 22
    else:
        raise AssertionError("raw mode did not raise EINVAL")
    vfs.umount()


def test_vfs_read_open_does_not_query_while_open():
    """Read-open succeeds even if the module refuses queries mid-session."""
    bus = _VfsBus(files={"/DATA.TXT": b"hello"},
                  refuse_queries_while_open=True)
    sd = I2CmicroSD(bus)
    vfs = I2CmicroSDVfs(sd)
    vfs.mount()
    with vfs.open("/DATA.TXT", "r") as f:
        assert f.read() == b"hello"
    assert not sd.file_open and not vfs._file_in_use
    with vfs.open("/DATA.TXT", "rb") as f:
        buf = bytearray(5)
        assert f.readinto(buf) == 5 and bytes(buf) == b"hello"
    assert not sd.file_open and not vfs._file_in_use
    vfs.umount()


def test_vfs_read_open_query_failure_leaves_no_session():
    """A failed pre-open query raises EIO and does not lock the facade."""
    for fail_cmd in (i2c_microsd.CMD_FILE_EXISTS, CMD_FILE_SIZE):
        bus = _VfsBus(files={"/DATA.TXT": b"hello"})
        bus.nack_cmds = [fail_cmd]
        sd = I2CmicroSD(bus)
        vfs = I2CmicroSDVfs(sd)
        vfs.mount()
        try:
            vfs.open("/DATA.TXT", "r")
        except OSError as exc:
            assert exc.args[0] == 5, exc.args
        else:
            raise AssertionError("failed query did not raise EIO")
        assert not sd.file_open and not vfs._file_in_use
        assert bus.files["/DATA.TXT"] == b"hello"
        assert not any(w[0] == i2c_microsd.CMD_OPEN_READ for w in bus.writes), bus.writes
        with vfs.open("/DATA.TXT", "r") as f:
            assert f.read() == b"hello"
        assert not sd.file_open and not vfs._file_in_use
        vfs.umount()


def test_vfs_stat_refused_during_write_session():
    bus = _VfsBus(files={"/OTHER.TXT": b"x"})
    sd = I2CmicroSD(bus)
    vfs = I2CmicroSDVfs(sd)
    vfs.mount()
    handle = vfs.open("/W.TXT", "w")
    assert handle.write(b"AB") == 2
    try:
        vfs.stat("/OTHER.TXT")
    except OSError as exc:
        assert exc.args[0] == 5, exc.args
    else:
        raise AssertionError("stat did not raise EIO during write session")
    handle.close()
    assert sd.open_read_write("/W.TXT")
    assert sd.write(b"CD") == 2
    assert sd.seek(0)
    assert len(sd.read(2)) == 2
    try:
        vfs.stat("/OTHER.TXT")
    except OSError as exc:
        assert exc.args[0] == 5, exc.args
    else:
        raise AssertionError("stat did not raise EIO after write-then-read")
    assert sd.close()
    assert vfs.stat("/OTHER.TXT")[0] == 0x8000


def test_vfs_raw_mode_guard():
    """The VFS facade refuses mount/open while the module is in raw mode."""
    bus = _FakeBus(status_seq=[_status_frame()])
    sd = I2CmicroSD(bus)
    assert sd.begin()

    class _Caps:
        current_storage_mode = 1
        max_file_name = 255

    sd._caps = _Caps()
    sd._caps_ok = True
    vfs = I2CmicroSDVfs(sd)
    for action in (vfs.mount, lambda: vfs.open("/X.TXT", "r")):
        try:
            action()
        except OSError as exc:
            assert exc.args[0] == 22
        else:
            raise AssertionError("raw mode did not raise EINVAL")


def test_vfs_support_table():
    """Pin every supported VFS operation and documented OSError mapping."""
    bus = _VfsBus()
    sd = I2CmicroSD(bus)
    vfs = I2CmicroSDVfs(sd)

    def expect(errno, fn):
        try:
            fn()
        except OSError as exc:
            assert exc.args[0] == errno, (exc.args, errno)
            return
        raise AssertionError("expected OSError(%d)" % errno)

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
        assert handle.write(b"hi") == 2
        handle.flush()
        assert handle.writable() and not handle.readable()
    with vfs.open("/S.TXT", "a") as handle:
        assert handle.write(b"!") == 1
    with vfs.open("/S.TXT", "rb") as handle:
        buf = bytearray(1)
        assert handle.readinto(buf) == 1 and bytes(buf) == b"h"
        assert handle.read() == b"i!"
    holder = vfs.open("/S.TXT", "r")
    expect(24, lambda: vfs.open("/S.TXT", "r"))
    holder.close()
    assert vfs.listdir("/") == ["S.TXT"]
    assert list(vfs.ilistdir("/"))[0][0] == "S.TXT"
    assert vfs.stat("/S.TXT")[0] == 0x8000
    assert vfs.statvfs("/")[0] == 512
    vfs.mkdir("/D")
    vfs.rmdir("/D")
    vfs.remove("/S.TXT")
    vfs.sync()
    assert vfs.ioctl(1) == 0
    assert vfs.ioctl(3) == 0

    handle = vfs.open("/F.TXT", "w")
    handle.write(b"a")
    original_sync = sd.sync
    sd.sync = lambda: False
    expect(5, handle.flush)
    sd.sync = original_sync
    assert handle.closed and not vfs._file_in_use
    with vfs.open("/F.TXT", "r") as reopened:
        assert reopened.read() == b"a"

    handle = vfs.open("/C.TXT", "w")
    handle.write(b"c")
    original_close = sd.close

    def bad_close():
        original_close()
        return False

    sd.close = bad_close
    expect(5, handle.close)
    sd.close = original_close
    assert handle.closed and not vfs._file_in_use
    with vfs.open("/C.TXT", "r") as reopened:
        assert reopened.read() == b"c"
    vfs.remove("/F.TXT")
    vfs.remove("/C.TXT")

    saved_caps = sd._caps
    sd._caps_ok = True

    class _Caps:
        current_storage_mode = 1
        max_file_name = 255

    sd._caps = _Caps()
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
    sd._caps = saved_caps
    assert vfs.ioctl(2) == 0


class _SeekBus:
    """Stateful fake module for SEEK/TELL/OPEN_RDWR/FILE_SIZE64.

    Models one open file, the module cursor (including read prefetch), the
    preserved cursor across CLOSE, same-path resume on OPEN_RDWR and the
    path-and-STOP FILE_SIZE64 query.
    """

    def __init__(self, files=None, caps_a=0x09B0090C, storage_mode=0,
                 read_cap=4):
        self.files = {k: bytearray(v) for k, v in (files or {}).items()}
        self.writes = []
        self.nack_cmds = []
        self.caps_a = caps_a
        self.storage_mode = storage_mode
        self.read_cap = read_cap
        self.op_done = 0
        self.error = 0
        self.result = 0
        self.open_path = None
        self.mode = None
        self.file_open = False
        self.cursor = 0
        self.cursor_path = None
        self.read_active = False
        self.staged = bytearray()
        self.tells = 0
        self.size64_snapshot = b"\x00" * 8
        self.size_override = {}
        self.append_path = ""

    def _finish(self, error=0):
        self.op_done = (self.op_done + 1) & 0xFF
        self.error = error

    def _close_current(self):
        self.file_open = False
        self.open_path = None
        self.mode = None
        self.read_active = False
        self.staged = bytearray()

    def _prefetch(self):
        left = len(self.files[self.open_path]) - self.cursor
        n = min(self.read_cap, left)
        if n > 0:
            self.staged = bytearray(
                self.files[self.open_path][self.cursor:self.cursor + n])
            self.cursor += n
        else:
            self.staged = bytearray()

    def readfrom_mem(self, addr, cmd, n, addrsize=8):
        if cmd == CMD_STATUS:
            state = (i2c_microsd.ST_TX_READY if self.staged
                     and not self.error else i2c_microsd.ST_COMPLETE)
            if self.error:
                state = ST_ERROR
            return _status_frame(op_done=self.op_done, state=state,
                                 error=self.error, rx_free=512,
                                 tx_avail=len(self.staged),
                                 result=self.result)[:n]
        if cmd == CMD_TELL:
            self.tells += 1
            return self.cursor.to_bytes(8, "little")[:n]
        if cmd == CMD_FILE_SIZE64:
            return self.size64_snapshot[:n]
        if cmd == CMD_CAPABILITIES:
            return build_frame(features_a=self.caps_a,
                               storage_mode=self.storage_mode)[:n]
        if cmd == CMD_READ:
            if not self.read_active:
                return b""
            out = bytes(self.staged[:n])
            del self.staged[:len(out)]
            if not self.staged:
                if (self.file_open and self.cursor
                        < len(self.files[self.open_path])):
                    self._prefetch()
                else:
                    self.read_active = False
            return out
        return bytes(n)

    def writeto(self, addr, data, stop=True):
        if data and data[0] in self.nack_cmds:
            self.nack_cmds.remove(data[0])
            raise OSError(5, "NACK injected")
        self.writes.append(bytes(data))
        if not data:
            return 0
        cmd = data[0]
        rest = bytes(data[1:])
        if cmd == i2c_microsd.CMD_FILENAME:
            self.append_path = rest.split(b"\x00")[0].decode()
        elif cmd == i2c_microsd.CMD_APPEND_FILE:
            f = self.files.setdefault(self.append_path, bytearray())
            f.extend(rest)
            self.result += len(rest)
            self._finish(0)
        elif cmd == CMD_CLOSE_FLUSH:
            if self.file_open:
                self._close_current()  # cursor and cursor_path preserved
            self._finish(0)
        elif cmd in (CMD_OPEN_WRITE, 0x25, CMD_OPEN_RDWR):
            self._close_current()
            path = rest.split(b"\x00")[0].decode()
            if cmd == CMD_OPEN_WRITE:
                self.files[path] = bytearray()
                self.mode = "w"
                self.cursor = 0
                self.cursor_path = path
            elif cmd == 0x25:
                if path not in self.files:
                    self._finish(ST_ERR_OPEN)
                    return len(data)
                self.mode = "r"
                self.cursor = 0
                self.cursor_path = path
            else:
                if path not in self.files:
                    self.files[path] = bytearray()
                self.mode = "rdwr"
                if path == self.cursor_path:
                    self.cursor = min(self.cursor, len(self.files[path]))
                else:
                    self.cursor = 0
                self.cursor_path = path
            self.open_path = path
            self.file_open = True
            self._finish(0)
        elif cmd == CMD_READ:
            if not self.file_open or self.mode not in ("r", "rdwr"):
                self._finish(i2c_microsd.ST_ERR_NO_FILE)
            else:
                self.read_active = True
                self._prefetch()
                self._finish(0)
        elif cmd == i2c_microsd.CMD_WRITE:
            if not self.file_open or self.mode not in ("w", "rdwr"):
                self._finish(i2c_microsd.ST_ERR_NO_FILE)
            else:
                f = self.files[self.open_path]
                if self.cursor > len(f):
                    self._finish(i2c_microsd.ST_ERR_INVALID)
                else:
                    end = self.cursor + len(rest)
                    if end > len(f):
                        f.extend(b"\x00" * (end - len(f)))
                    f[self.cursor:end] = rest
                    self.cursor = end
                    self.result += len(rest)
                    self._finish(0)
        elif cmd == CMD_SEEK:
            if len(rest) != 9:
                self._finish(i2c_microsd.ST_ERR_INVALID)
            elif rest[8] != 0:
                self._finish(i2c_microsd.ST_ERR_INVALID)
            elif not self.file_open:
                self._finish(i2c_microsd.ST_ERR_NO_FILE)
            elif self.read_active or self.staged:
                self._finish(i2c_microsd.ST_ERR_INVALID)
            else:
                offset = int.from_bytes(rest[:8], "little")
                size = len(self.files[self.open_path])
                if self.mode != "r" and offset > size:
                    self._finish(i2c_microsd.ST_ERR_INVALID)
                else:
                    self.cursor = offset
                    self.read_active = False
                    self.staged = bytearray()
                    self.cursor_path = self.open_path
                    self._finish(0)
        elif cmd == CMD_FILE_SIZE64:
            path = rest.split(b"\x00")[0].decode()
            size = self.size_override.get(path,
                                          len(self.files.get(path, b"")))
            self.size64_snapshot = size.to_bytes(8, "little")
            self._finish(0)
        return len(data)


class _VfsBus(_SeekBus):
    """Stateful fake module for the VFS facade tests.

    Adds the legacy one-shot queries, directory commands, LIST_DIR stream and
    CARD_INFO to ``_SeekBus``. ``refuse_queries_while_open`` models a module
    that rejects the legacy one-shot queries while a file session is open.
    """

    def __init__(self, files=None, refuse_queries_while_open=False, **kwargs):
        super().__init__(files=files, **kwargs)
        self.dirs = set()
        self.filename = ""
        self.list_active = False
        self.list_payload = b""
        self.list_pos = 0
        self.refuse_queries_while_open = refuse_queries_while_open

    @staticmethod
    def _parent(path):
        i = path.rfind("/")
        return path[:i] if i > 0 else "/"

    def _build_list(self, path):
        base = path if path else "/"
        out = bytearray()
        for name, data in self.files.items():
            if self._parent(name) == base:
                out += b"F" + name.rsplit("/", 1)[1].encode() + b"\x00"
                out += len(data).to_bytes(4, "little")
        for d in self.dirs:
            if self._parent(d) == base:
                out += b"D" + d.rsplit("/", 1)[1].encode() + b"\x00"
                out += (0).to_bytes(4, "little")
        out += b"\xff"
        return bytes(out)

    def readfrom_mem(self, addr, cmd, n, addrsize=8):
        if self.list_active:
            if cmd == CMD_STATUS:
                left = len(self.list_payload) - self.list_pos
                state = (i2c_microsd.ST_TX_READY if left > 0
                         else i2c_microsd.ST_COMPLETE)
                return _status_frame(op_done=self.op_done, state=state,
                                     error=self.error, rx_free=512,
                                     tx_avail=left, result=self.result)[:n]
            if cmd == CMD_READ:
                out = self.list_payload[self.list_pos:self.list_pos + n]
                self.list_pos += len(out)
                if self.list_pos >= len(self.list_payload):
                    self.list_active = False
                return out
        if cmd == i2c_microsd.CMD_CARD_INFO:
            return _card_info_bytes()[:n]
        return super().readfrom_mem(addr, cmd, n, addrsize=addrsize)

    def writeto(self, addr, data, stop=True):
        if not data:
            return super().writeto(addr, data, stop)
        cmd = data[0]
        if cmd in self.nack_cmds:
            self.nack_cmds.remove(cmd)
            raise OSError(5, "NACK injected")
        if cmd == i2c_microsd.CMD_FILENAME:
            self.writes.append(bytes(data))
            self.filename = bytes(data[1:]).split(b"\x00")[0].decode()
            return len(data)
        if cmd in (CMD_FILE_SIZE, i2c_microsd.CMD_FILE_EXISTS,
                   i2c_microsd.CMD_IS_DIRECTORY):
            self.writes.append(bytes(data))
            if self.refuse_queries_while_open and self.file_open:
                self._finish(i2c_microsd.ST_ERR_INVALID)
                return len(data)
            path = self.filename
            if cmd == CMD_FILE_SIZE:
                self.result = len(self.files.get(path, b""))
            elif cmd == i2c_microsd.CMD_FILE_EXISTS:
                self.result = 1 if (path in self.files or path in self.dirs
                                    or path == "/") else 0
            else:
                self.result = 1 if (path in self.dirs or path == "/") else 0
            self._finish(0)
            return len(data)
        if cmd == CMD_LIST_DIR:
            self.writes.append(bytes(data))
            self.list_payload = self._build_list(self.filename)
            self.list_pos = 0
            self.list_active = True
            self._finish(0)
            return len(data)
        if cmd == CMD_MAKE_DIR:
            self.writes.append(bytes(data))
            if self.filename:
                self.dirs.add(self.filename)
            self._finish(0)
            return len(data)
        if cmd == i2c_microsd.CMD_REMOVE_DIR:
            self.writes.append(bytes(data))
            self.dirs.discard(self.filename)
            self._finish(0)
            return len(data)
        if cmd == i2c_microsd.CMD_REMOVE_FILE:
            self.writes.append(bytes(data))
            if self.filename in self.files:
                del self.files[self.filename]
                self._finish(0)
            else:
                self._finish(ST_ERR_CARD)
            return len(data)
        if cmd == i2c_microsd.CMD_APPEND_FILE:
            self.writes.append(bytes(data))
            chunk = bytes(data[1:])
            self.files.setdefault(self.filename, bytearray()).extend(chunk)
            self.result += len(chunk)
            self._finish(0)
            return len(data)
        return super().writeto(addr, data, stop)


def test_le64_helper():
    assert _le64((1 << 40).to_bytes(8, "little") + b"\x00", 0) == (1 << 40)


def test_seek_tell_offset_read_write_roundtrip():
    bus = _SeekBus()
    sd = I2CmicroSD(bus)
    assert sd.open_write("/R.BIN")
    assert sd.write(b"0123456789") == 10
    assert sd.position() == 10  # write advances the cached cursor
    assert sd.tell() == 10
    assert sd.close()
    assert sd.position() == 10  # cursor preserved across close
    assert sd.tell() == 10
    # A read handle is lazy: no READ is sent before the first read().
    assert sd.open_read("/R.BIN")
    assert not any(w[0] == CMD_READ for w in bus.writes)
    assert sd.seek(5)
    assert sd.tell() == 5
    assert sd.read(4) == b"5678"
    assert sd.close()

    # Overwrite at a known offset on a read/write handle.
    assert sd.open_read_write("/R.BIN")
    assert sd.seek(2)
    assert sd.write(b"AB") == 2
    assert sd.close()
    assert bytes(bus.files["/R.BIN"]) == b"01AB456789"

    # Read past the end of the file: seek is allowed and read reports EOF.
    assert sd.open_read("/R.BIN")
    assert sd.read(4) == b"01AB"  # prime + drain part of the staged block
    assert not sd.seek(0)  # active read stream is refused by the module
    assert sd.last_error == MicroSDExpError.INVALID
    assert sd.close()
    assert sd.open_read("/R.BIN")
    assert sd.seek(1000)
    assert sd.tell() == 1000
    assert sd.read(4) == b""
    assert sd.close()


def test_seek_local_and_module_refusals():
    bus = _SeekBus()
    sd = I2CmicroSD(bus)
    assert sd.capabilities() is not None
    bus.writes.clear()
    assert not sd.seek(0)  # no open file
    assert sd.last_error == MicroSDExpError.NO_FILE
    for bad in (-1, 1.5, True, "0", 1 << 64):
        assert not sd.seek(bad), bad
        assert sd.last_error == MicroSDExpError.INVALID, bad
    assert not sd.seek(0, 1)
    assert sd.last_error == MicroSDExpError.INVALID
    assert not sd.seek(0, "0")
    assert sd.last_error == MicroSDExpError.INVALID
    assert bus.writes == [], "local reject reached the bus"

    # Append handles refuse a seek.
    assert sd.open_append("/APP.BIN")
    assert not sd.seek(0)
    assert sd.last_error == MicroSDExpError.INVALID
    assert not any(w[0] == CMD_SEEK for w in bus.writes)
    assert sd.close()

    # Both refusals are the module's decision over the wire.
    assert sd.open_write("/W.BIN")
    assert not sd.seek(1)  # write handle past EOF
    assert sd.last_error == MicroSDExpError.INVALID
    assert sd.seek(0)  # offset == size is allowed
    assert sd.close()

    assert sd.open_write("/W.BIN")
    assert sd.write(b"abc") == 3
    assert sd.close()
    assert sd.open_append("/W.BIN")
    assert not sd.seek(1)
    assert sd.last_error == MicroSDExpError.INVALID
    assert sd.close()


def test_open_read_write_resume_clamp_and_new_path():
    bus = _SeekBus(files={"/DATA.BIN": b"abcdefgh"})
    sd = I2CmicroSD(bus)
    # First open starts at 0 and clamps a tall saved cursor.
    assert sd.open_read_write("/DATA.BIN")
    assert not sd.seek(20)  # past EOF refused on a read/write handle
    assert sd.last_error == MicroSDExpError.INVALID
    assert sd.seek(8)
    assert sd.write(b"ij") == 2
    assert sd.close()
    assert bytes(bus.files["/DATA.BIN"]) == b"abcdefghij"
    assert bus.cursor == 10

    # Same path resumes from the preserved cursor, not truncating.
    assert sd.open_read_write("/DATA.BIN")
    assert sd.position() == 10
    assert bytes(bus.files["/DATA.BIN"]) == b"abcdefghij"
    assert sd.seek(3)
    assert sd.write(b"XYZ") == 3
    assert sd.close()
    assert bytes(bus.files["/DATA.BIN"]) == b"abcXYZghij"

    # A different path starts at 0 and is created without touching the old.
    assert sd.open_read_write("/NEW.BIN")
    assert sd.position() == 0
    assert sd.write(b"new") == 3
    assert sd.close()
    assert bytes(bus.files["/NEW.BIN"]) == b"new"
    assert bytes(bus.files["/DATA.BIN"]) == b"abcXYZghij"

    # Resume clamps a saved cursor that is now beyond the file size.
    assert sd.open_read("/DATA.BIN")
    assert sd.seek(5000)
    assert sd.close()
    assert sd.open_read_write("/DATA.BIN")
    assert sd.position() == 10
    assert sd.close()


def test_file_size64_present_missing_and_short():
    bus = _SeekBus(files={"/BIG.BIN": b"1234567890"})
    sd = I2CmicroSD(bus)
    assert sd.capabilities() is not None
    assert sd.file_size64_checked("/BIG.BIN") == (True, 10)
    assert sd.file_size64("/BIG.BIN") == 10
    assert sd.file_size64_checked("/MISSING.BIN") == (True, 0)
    assert sd.last_error == MicroSDExpError.OK
    bus.size_override["/BIG.BIN"] = (1 << 33) + 5
    assert sd.file_size64_checked("/BIG.BIN") == (True, (1 << 33) + 5)
    assert sd.file_size64("/BIG.BIN") == (1 << 33) + 5

    bus.writes.clear()
    assert sd.file_size64_checked("") == (False, 0)
    assert sd.last_error == MicroSDExpError.INVALID
    assert bus.writes == [], "an invalid path reached the bus"

    class _ShortSizeBus(_SeekBus):
        def readfrom_mem(self, addr, cmd, n, addrsize=8):
            if cmd == CMD_FILE_SIZE64:
                return b"\x01\x02"
            return super().readfrom_mem(addr, cmd, n, addrsize)

    short = I2CmicroSD(_ShortSizeBus(files={"/A.BIN": b"abc"}))
    assert short.file_size64_checked("/A.BIN") == (False, 0)
    assert short.last_error == MicroSDExpError.INVALID


def test_seek_capability_gate_and_raw_mode():
    # Older firmware without bitmap A bits 2/3 is refused before the command.
    bus = _SeekBus(files={"/A.BIN": b"abc"}, caps_a=0x09B00900)
    sd = I2CmicroSD(bus)
    assert sd.capabilities() is not None
    bus.writes.clear()
    assert not sd.open_read_write("/A.BIN")
    assert sd.last_error == MicroSDExpError.UNSUPPORTED
    assert not sd.file_size64_checked("/A.BIN")[0]
    assert sd.last_error == MicroSDExpError.UNSUPPORTED
    assert sd.tell() is None
    assert sd.last_error == MicroSDExpError.UNSUPPORTED
    assert sd.open_read("/A.BIN")
    assert not sd.seek(0)
    assert sd.last_error == MicroSDExpError.UNSUPPORTED
    assert not any(w[0] in (CMD_SEEK, CMD_TELL, CMD_OPEN_RDWR, CMD_FILE_SIZE64)
                   for w in bus.writes)

    # Raw mode refuses every new file-tier call with WRONG_MODE locally.
    raw_bus = _SeekBus(files={"/A.BIN": b"abc"}, storage_mode=1)
    rsd = I2CmicroSD(raw_bus)
    assert rsd.capabilities() is not None
    raw_bus.writes.clear()
    assert not rsd.open_read_write("/A.BIN")
    assert rsd.last_error == MicroSDExpError.WRONG_MODE
    assert rsd.tell() is None
    assert rsd.last_error == MicroSDExpError.WRONG_MODE
    assert not rsd.file_size64_checked("/A.BIN")[0]
    assert rsd.last_error == MicroSDExpError.WRONG_MODE
    assert rsd.seek(0) is False
    assert rsd.last_error == MicroSDExpError.WRONG_MODE
    assert raw_bus.writes == []


def test_seek_tell_short_replies():
    class _ShortTellBus(_SeekBus):
        def readfrom_mem(self, addr, cmd, n, addrsize=8):
            if cmd == CMD_TELL:
                return b"\x01\x02\x03"
            return super().readfrom_mem(addr, cmd, n, addrsize)

    sd = I2CmicroSD(_ShortTellBus())
    assert sd.tell() is None
    assert sd.last_error == MicroSDExpError.INVALID
    assert sd.position() == 0
    assert sd.last_error == MicroSDExpError.INVALID


def test_position_cache_refresh_and_lazy_prime_failure():
    bus = _SeekBus(files={"/A.BIN": b"0123456789"})
    sd = I2CmicroSD(bus)
    assert sd.open_read("/A.BIN")
    assert sd.seek(3)
    tells = bus.tells
    assert sd.position() == 3
    assert bus.tells == tells, "a fresh cursor cache must not read TELL"
    # Simulate a 5 s idle gap: position() refreshes with TELL.
    bus.cursor = 42
    sd._cursor_ms -= 10000
    assert sd.position() == 42
    assert bus.tells == tells + 1

    # A write on a read handle is refused before the first read().
    assert sd.open_read("/A.BIN")
    bus.writes.clear()
    assert sd.write(b"x") == 0
    assert sd.last_error == MicroSDExpError.INVALID
    assert not any(w[0] == 0x22 for w in bus.writes)

    # A NACKed lazy prime releases the handle and reports NO_FILE.
    assert sd.open_read("/A.BIN")
    bus.nack_cmds = [CMD_READ]
    assert sd.read(2) == b""
    assert sd.last_error == MicroSDExpError.NO_FILE
    assert not sd.file_open and not sd._read_started
    assert any(w[0] == CMD_CLOSE_FLUSH for w in bus.writes)


def test_open_file_wrapper_seek_tell():
    bus = _SeekBus(files={"/F.BIN": b"abcdef"})
    sd = I2CmicroSD(bus)
    f = sd.open("/F.BIN", "r")
    assert f is not None
    assert f.seek(2)
    assert f.tell() == 2
    assert f.position() == 2
    assert f.read(3) == b"cde"
    assert f.close() is True
    assert f.seek(0) is False  # closed wrapper


def test_capability_malformed_and_reserved():
    """Bad frames fall back to baseline; reserved bits never enable features."""
    good = build_frame(pin_count=6, pin_name_scheme=1,
                       pin_masks=(0x1F, 0x1D, 0x1D, 0x0D, 0x0F, 0x1F))
    for frame in (good[:20], good[:30] + b"\x00\x00"):
        bus = _FakeBus(responses={CMD_CAPABILITIES: frame})
        sd = I2CmicroSD(bus)
        assert sd.capabilities() is None
        assert sd.pin_supports_mode(PIN_PA6, PIN_MODE_ANALOG_INPUT)

    reserved_frame = build_frame(
        features_a=1 << 31, features_b=1 << 31, pin_count=6,
        pin_name_scheme=1,
        pin_masks=tuple(0x80 | m for m in (0x1F, 0x1D, 0x1D, 0x0D, 0x0F, 0x1F)))
    bus = _FakeBus(responses={CMD_CAPABILITIES: reserved_frame})
    sd = I2CmicroSD(bus)
    caps = sd.capabilities()
    assert caps is not None
    assert caps.pin_valid_modes == (0x1F, 0x1D, 0x1D, 0x0D, 0x0F, 0x1F)
    assert not caps.features_a & (1 << 2)
    assert not caps.features_b & (1 << 4)
    assert caps.pin_supports_mode(PIN_PA6, PIN_MODE_PWM_OUTPUT) is False

    # Non-zero masks win over pin count; any scheme byte normalizes to 1.
    edge_masks = (0x1F, 0x1D, 0x0F, 0x07, 0x03, 0x01)
    edge = build_frame(pin_count=2, pin_name_scheme=7, pin_masks=edge_masks)
    bus = _FakeBus(responses={CMD_CAPABILITIES: edge})
    sd = I2CmicroSD(bus)
    caps = sd.capabilities()
    assert caps is not None
    assert caps.pin_name_scheme == PIN_NAME_SCHEME_PA6_PA7
    assert caps.pin_valid_modes == edge_masks

    # Absent optional bits refuse raw access locally with no bus write.
    for mode, expected in ((0, MicroSDExpError.WRONG_MODE),
                           (1, MicroSDExpError.UNSUPPORTED)):
        frame = build_frame(features_a=0, features_b=0, pin_count=6,
                            pin_name_scheme=1,
                            pin_masks=(0x1F, 0x1D, 0x1D, 0x0D, 0x0F, 0x1F),
                            storage_mode=mode)
        bus = _FakeBus(responses={CMD_CAPABILITIES: frame})
        sd = I2CmicroSD(bus)
        assert sd.capabilities() is not None
        bus.writes.clear()
        assert sd.raw_read_sector(0) is None
        assert sd.last_error == expected
        assert bus.writes == []


def test_advertised_pin_masks_ignore_pin_count():
    masks = (0x1F, 0x1D, 0x0F, 0x07, 0x03, 0x01)
    caps = Capabilities(build_frame(pin_count=2, pin_name_scheme=7, pin_masks=masks))
    assert caps.pin_name_scheme == PIN_NAME_SCHEME_PA6_PA7
    assert caps.pin_valid_modes == masks
    assert caps.pin_mode_mask(PIN_PA0) == 0x07
    assert caps.pin_mode_mask(PIN_PA4) == 0x01


def test_shared_path_semantics():
    """Path bytes reach the bus unchanged; bad paths never reach it."""
    bus = _FakeBus(responses={CMD_CAPABILITIES: build_frame(
        pin_count=6, pin_name_scheme=1,
        pin_masks=(0x1F, 0x1D, 0x1D, 0x0D, 0x0F, 0x1F))})
    sd = I2CmicroSD(bus)
    assert sd.capabilities() is not None

    for bad in ("", "/" + "a" * 259):
        bus.writes.clear()
        assert sd.exists(bad) is False
        assert sd.last_error == MicroSDExpError.INVALID
        assert bus.writes == []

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
        bus.writes.clear()
        sd.exists(path)
        expected = bytes([i2c_microsd.CMD_FILENAME]) + path.encode("utf-8") + b"\x00"
        assert expected in bus.writes, (path, bus.writes)


def test_no_retired_pin_names_or_scheme_tables():
    """Only six-pin names exist; no scheme or table yields retired pads."""
    retired = ("PB" + "2", "PB" + "3")
    for attr in dir(i2c_microsd):
        upper = attr.upper()
        for bad in retired:
            assert bad not in upper, attr
    masks = (0x1F, 0x1D, 0x1D, 0x0D, 0x0F, 0x1F)
    for scheme in range(8):
        caps = Capabilities(build_frame(
            pin_count=6, pin_name_scheme=scheme, pin_masks=masks))
        assert caps.pin_name_scheme == PIN_NAME_SCHEME_PA6_PA7
        assert caps.pin_names() == ("PA5", "PA6", "PA7", "PA0", "PA1", "PA4")
        assert caps.pin_name(PIN_PA6) == "PA6"
        assert caps.pin_name(PIN_PA7) == "PA7"
        for pin in range(6):
            for bad in retired:
                assert caps.pin_name(pin) != bad, (scheme, pin)


# ---- Shared conformance scenarios (tests/conformance/run.py) --------------

def test_scenario_status_failed_short():
    """status-failed-short: a failed STATUS read aborts the operation and is not success."""
    test_status_preread_failure_aborts_instead_of_using_zero()


def test_scenario_nack_during_write():
    """nack-during-write: a failed WRITE retries safely and commits a valid file."""
    bus = _SeekBus()
    sd = I2CmicroSD(bus)
    assert sd.capabilities() is not None
    assert sd.open_write("/NACK.TXT")
    bus.nack_cmds = [i2c_microsd.CMD_WRITE]
    assert sd.write(b"abc") == 3
    assert sd.close()
    assert bytes(bus.files["/NACK.TXT"]) == b"abc"


def test_scenario_interrupted_append():
    """interrupted-append: a failed append leaves the committed prefix and later retry succeeds."""
    bus = _SeekBus()
    sd = I2CmicroSD(bus)
    assert sd.capabilities() is not None
    assert sd.write_file("/AP.TXT", b"abc")
    assert sd.open_append("/AP.TXT")
    bus.nack_cmds = [i2c_microsd.CMD_APPEND_FILE]
    assert sd.write(b"def") == 0
    assert sd.last_error != MicroSDExpError.OK
    assert sd.close()
    assert sd.open_read("/AP.TXT")
    assert sd.read(16) == b"abc"
    assert sd.close()
    assert sd.open_append("/AP.TXT")
    assert sd.write(b"def") == 3
    assert sd.close()
    assert sd.open_read("/AP.TXT")
    assert sd.read(16) == b"abcdef"
    assert sd.close()


def test_scenario_repeated_close_sync():
    """repeated-close-sync: sync and close are idempotent and preserve committed bytes."""
    bus = _SeekBus()
    sd = I2CmicroSD(bus)
    assert sd.capabilities() is not None
    assert sd.open_write("/CS.TXT")
    assert sd.write(b"hi") == 2
    assert sd.sync()
    assert sd.sync()
    assert sd.close()
    assert sd.close()
    assert sd.sync()
    assert sd.open_read("/CS.TXT")
    assert sd.read(8) == b"hi"
    assert sd.close()


def test_scenario_seek_eof_read():
    """seek-eof-read: seek past EOF on a read handle is allowed and reads empty."""
    test_seek_tell_offset_read_write_roundtrip()


def test_scenario_mixed_read_write():
    """mixed-read-write: read/write handle seeks, overwrites and preserves other bytes."""
    test_open_read_write_resume_clamp_and_new_path()


def test_scenario_capability_reserved():
    """capability-reserved: truncated or reserved capability frames fail cleanly."""
    test_capability_malformed_and_reserved()


def test_scenario_reboot_pending():
    """reboot-pending: reboot clears open-file state and invalidates cached capabilities."""
    bus = _SeekBus(files={"/P.TXT": b"abc"})
    sd = I2CmicroSD(bus)
    assert sd.capabilities() is not None
    assert sd.open_write("/P.TXT")
    assert sd.reboot()
    assert not sd.file_open
    assert sd._caps_ok is False
    test_async_open_read_poll_is_lazy_and_seekable()


def test_scenario_mode_switch():
    """mode-switch: storage-mode guard refuses file calls and same-mode switch is a no-op."""
    test_raw_mode_guard()
    test_set_block_mode_noop_keeps_open_file()


def test_scenario_multiple_addresses():
    """multiple-addresses: modules at other runtime addresses keep independent state."""
    bus1 = _SeekBus()
    bus2 = _SeekBus()
    sd1 = I2CmicroSD(bus1, address=0x6E)
    sd2 = I2CmicroSD(bus2, address=0x6C)
    sd1._plausible = lambda: True
    sd2._plausible = lambda: True
    assert sd1.begin()
    assert sd2.begin()
    assert sd1.address == 0x6E
    assert sd2.address == 0x6C
    assert sd1.write_file("/ONE.TXT", b"one")
    assert sd2.write_file("/TWO.TXT", b"two")
    assert bytes(bus1.files["/ONE.TXT"]) == b"one"
    assert "/TWO.TXT" not in bus1.files
    assert bytes(bus2.files["/TWO.TXT"]) == b"two"
    assert "/ONE.TXT" not in bus2.files
    assert sd1.open_read("/ONE.TXT")
    assert sd1.read(8) == b"one"
    assert sd1.close()
    assert sd2.open_read("/TWO.TXT")
    assert sd2.read(8) == b"two"
    assert sd2.close()


def test_wait_helpers_ignore_reboot():
    sd = I2CmicroSD(_FakeBus())

    class _St:
        def __init__(self, done, state=ST_COMPLETE, error=0):
            self.op_done = done
            self.state = state
            self.error = error

    state = [_St(0, ST_IDLE)]
    sd.read_status = lambda: state[0]
    assert sd._wait_op(41, timeout_ms=5) == -1
    assert sd.last_error == MicroSDExpError.TIMEOUT
    assert sd._wait_raw_op(41, timeout_ms=5) == -1
    state[0] = _St(42, ST_COMPLETE)
    assert sd._wait_op(41, timeout_ms=50) == 0
    state[0] = _St(42, ST_TX_READY)
    assert sd._wait_raw_op(41, timeout_ms=50) == 0


def test_scenario_timeout_retry():
    """timeout-retry: a wait timeout reports TIMEOUT and a later wait succeeds."""
    sd = I2CmicroSD(_FakeBus())

    class _St:
        state = ST_COMPLETE

        def __init__(self, done):
            self.op_done = done
            self.error = 0

    state = [_St(0)]
    sd.read_status = lambda: state[0]
    assert sd._wait_op(0, timeout_ms=0) == -1
    assert sd.last_error == MicroSDExpError.TIMEOUT
    state[0] = _St(7)
    assert sd._wait_op(0, timeout_ms=50) == 0


def test_scenario_pending_query_refusal():
    """pending-query-refusal: pending async op refuses queries and sync file calls."""
    test_pending_async_refuses_legacy_queries()


def test_scenario_malformed_stream():
    """malformed-stream: a short stream frame fails with INVALID via the capability check."""
    test_capability_malformed_and_reserved()
    bus = _FakeBus(responses={CMD_CLOCK: b"\x01\x02"})
    sd = I2CmicroSD(bus)
    assert sd.read_clock() is None
    assert sd.last_error == MicroSDExpError.INVALID


def test_scenario_unexpected_bus_response():
    """unexpected-bus-response: a wrong-answer device is rejected and not adopted."""
    test_begin_rejects_bad_banner()


def test_scenario_metadata_query_guard():
    """metadata-query-guard: writable stream refuses metadata queries locally."""
    test_metadata_queries_refused_during_write_session()
    test_metadata_queries_allowed_on_read_and_after_failed_query()


def test_scenario_write_then_read_guard():
    """write-then-read-guard: write-then-read session keeps the query guard and commit wait."""
    test_metadata_queries_refused_after_write_then_read()


def test_scenario_zero_write_sync():
    """zero-write-sync: zero-write sync preserves a latched error and sends nothing."""
    test_zero_write_sync_preserves_failed_seek_error()


def test_scenario_opdone_wrap():
    """opdone-wrap: opDone 255 -> 0 completes; reset-to-0 IDLE still times out."""
    sd = I2CmicroSD(_FakeBus())

    class _St:
        def __init__(self, done, state=ST_COMPLETE, error=0):
            self.op_done = done
            self.state = state
            self.error = error

    frames = [_St(255), _St(0)]

    def status():
        if len(frames) > 1:
            return frames.pop(0)
        return frames[0]

    sd.read_status = status
    assert sd._wait_op(255, timeout_ms=50) == 0
    frames[:] = [_St(0, ST_IDLE)]
    assert sd._wait_op(0, timeout_ms=2) == -1
    assert sd.last_error == MicroSDExpError.TIMEOUT


def test_scenario_queue_full_overflow():
    """queue-full-overflow: STATUS QUEUE/OVERFLOW map and retry keeps data intact."""
    bus = _SeekBus(files={"/Q.TXT": b"data"})
    sd = I2CmicroSD(bus)
    assert sd.capabilities() is not None
    real_status = sd.read_status

    class _St:
        def __init__(self, done, error=0):
            self.op_done = done
            self.state = ST_ERROR if error else ST_COMPLETE
            self.error = error
            self.result = 0

    for wire, expected in (
        (i2c_microsd.ST_ERR_QUEUE, MicroSDExpError.QUEUE_FULL),
        (i2c_microsd.ST_ERR_OVERFLOW, MicroSDExpError.OVERFLOW),
    ):
        frames = iter([_St(10), _St(11, wire)])
        sd.read_status = lambda frames=frames: next(frames)
        assert sd.file_size64_checked("/Q.TXT") == (False, 0)
        assert sd.last_error == expected
    sd.read_status = real_status
    assert sd.file_size64_checked("/Q.TXT") == (True, 4)
    assert bytes(bus.files["/Q.TXT"]) == b"data"
    assert sd.open_read("/Q.TXT")
    assert sd.read(8) == b"data"
    assert sd.close()


def test_scenario_interrupted_streaming_write():
    """interrupted-streaming-write: failed second chunk keeps the readable prefix."""
    bus = _SeekBus()
    sd = I2CmicroSD(bus)
    assert sd.capabilities() is not None
    assert sd.open_write("/IS.TXT")
    first = b"FIRST-"
    assert sd.write(first) == len(first)
    bus.error = ST_ERR_CARD
    bus.nack_cmds = [i2c_microsd.CMD_WRITE]
    assert sd.write(b"SECOND") == 0
    assert sd.last_error == MicroSDExpError.CARD_ERR
    assert sd.close()
    assert not sd.file_open
    assert bytes(bus.files["/IS.TXT"]) == first
    assert sd.open_read("/IS.TXT")
    assert sd.read(32) == first
    assert sd.close()
    assert sd.write_file("/IS.TXT", b"retry")
    assert bytes(bus.files["/IS.TXT"]) == b"retry"
    assert sd.open_read("/IS.TXT")
    assert sd.read(32) == b"retry"
    assert sd.close()


def test_scenario_read_prefetch_seek():
    """read-prefetch-seek: cursor advances on read and seek back reads exact bytes."""
    bus = _SeekBus(files={"/PREF.TXT": b"0123456789ABCDEF"}, read_cap=4)
    sd = I2CmicroSD(bus)
    assert sd.capabilities() is not None
    assert sd.open_read("/PREF.TXT")
    assert sd.seek(4)
    assert sd.tell() == 4
    assert sd.read(4) == b"4567"
    assert sd.tell() == 12  # prefetched next 4-byte block
    assert sd.read(64) == b"89ABCDEF"
    assert sd.seek(2)
    assert sd.tell() == 2
    assert sd.read(4) == b"2345"
    assert sd.tell() == 10  # prefetched next 4-byte block
    assert sd.close()


def test_scenario_stale_capability_cache():
    """stale-capability-cache: reboot/malformed refresh clears and valid refresh restores."""
    bus = _SeekBus(caps_a=0, storage_mode=0)
    sd = I2CmicroSD(bus)
    assert sd.capabilities() is not None
    assert sd._caps_ok
    before = len(bus.writes)
    assert sd.file_size64_checked("/S.TXT") == (False, 0)
    assert sd.last_error == MicroSDExpError.UNSUPPORTED
    assert len(bus.writes) == before
    assert sd.reboot()
    assert not sd._caps_ok
    real_read = bus.readfrom_mem

    def short_caps(addr, cmd, n, addrsize=8):
        if cmd == CMD_CAPABILITIES:
            return b""
        return real_read(addr, cmd, n, addrsize)

    bus.readfrom_mem = short_caps
    assert sd.capabilities() is None
    assert not sd._caps_ok
    bus.readfrom_mem = real_read
    bus.caps_a = CAP_FEAT_SEEK | CAP_FEAT_TELL
    assert sd.capabilities() is not None
    assert sd._caps_ok
    assert sd.write_file("/S.TXT", b"12")
    assert bytes(bus.files["/S.TXT"]) == b"12"
    assert sd.file_size64_checked("/S.TXT") == (True, 2)


def test_scenario_one_open_file():
    """one-open-file: guarded second open and pending async submit refuse locally."""
    bus = _VfsBus()
    sd = I2CmicroSD(bus)
    vfs = I2CmicroSDVfs(sd)
    vfs.mount()
    holder = vfs.open("/ONE.TXT", "w")
    before = len(bus.writes)
    try:
        vfs.open("/TWO.TXT", "w")
    except OSError as exc:
        assert exc.args[0] == 24
    else:
        raise AssertionError("second open did not raise EMFILE")
    assert len(bus.writes) == before
    holder.close()
    reopened = vfs.open("/TWO.TXT", "w")
    reopened.close()

    bus2 = _SeekBus()
    sd2 = I2CmicroSD(bus2)
    assert sd2.capabilities() is not None
    op = AsyncOp()
    assert sd2.begin_open_write("/P1.TXT", op)
    before = len(bus2.writes)
    op2 = AsyncOp()
    assert sd2.begin_open_write("/P2.TXT", op2) is False
    assert sd2.last_error == MicroSDExpError.INVALID
    assert len(bus2.writes) == before
    assert sd2.poll_op(op) == ASYNC_OK
    assert sd2.close()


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
