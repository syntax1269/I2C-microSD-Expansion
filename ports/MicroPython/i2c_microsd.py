"""MicroPython host driver for the I2C microSD Expansion module.

Uses ``machine.I2C`` directly; no qwiic_i2c dependency. Implements the async
storage protocol (rev 2) and capability discovery (CMD_CAPABILITIES 0x45).

Usage::

    from machine import I2C, Pin
    from i2c_microsd import I2CmicroSD

    # Either hardware I2C or SoftI2C works: the driver auto-selects the read
    # path (readfrom_mem for hardware I2C, explicit repeated START for SoftI2C).
    i2c = I2C(0, scl=Pin(22), sda=Pin(21), freq=100000)
    sd = I2CmicroSD(i2c)
    if sd.begin():
        caps = sd.capabilities()
        print(caps.fw_major, caps.max_path, hex(caps.features_a))
"""
from machine import I2C  # noqa: F401 - re-exported for convenience
import time

__version__ = "1.0.10"

DEFAULT_ADDRESS = 0x6E

# ---- Wire commands (protocol revision 2) ----------------------------------
CMD_FILENAME      = 0x01
CMD_CLOCK_SET     = 0x0E
CMD_CLOCK = CMD_CLOCK_SET  # sibling-style name, same wire byte
CMD_VERSION       = 0x0F
CMD_MODULE_CLOCK  = 0x1B
CMD_PIN_MODE_READ = 0x1E
CMD_VOLUME_NAME   = 0x1F
CMD_STATUS        = 0x20
CMD_OPEN_WRITE    = 0x21
CMD_WRITE         = 0x22
CMD_READ          = 0x23
CMD_CLOSE_FLUSH   = 0x24
CMD_OPEN_READ     = 0x25
CMD_CARD_INFO     = 0x29
CMD_FREE_SPACE    = 0x30
CMD_FREE_SPACE_READ = 0x31
CMD_CARD_PRESENT  = 0x39
CMD_CAPABILITIES  = 0x45  # capability discovery

# ---- Legacy command family (0x01-0x0B, 0x0E) ------------------------------
# Same wire bytes as the Arduino/CircuitPython/Qwiic ports (protocol.py).
CMD_WRITE_FILE    = 0x02
CMD_READ_FILE     = 0x03
CMD_APPEND_FILE   = 0x04
CMD_FILE_SIZE     = 0x05
CMD_FILE_EXISTS   = 0x06
CMD_IS_DIRECTORY  = 0x07
CMD_LIST_DIR      = 0x08
CMD_MAKE_DIR      = 0x09
CMD_REMOVE_DIR    = 0x0A
CMD_REMOVE_FILE   = 0x0B

# ---- Pin / housekeeping commands ------------------------------------------
CMD_PA5_SET_MODE  = 0x10
CMD_PA5_CONTROL   = 0x11
CMD_PB2_SET_MODE  = 0x12
CMD_PB2_CONTROL   = 0x13
CMD_PB3_SET_MODE  = 0x14
CMD_PB3_CONTROL   = 0x15
CMD_I2C_SET_ADDR  = 0x16
CMD_TEMP_READ     = 0x17
CMD_ADC_READ_PA5  = 0x18
CMD_ADC_READ_PB3  = 0x19  # always 0xFF: no ADC read command for ID 3
CMD_SAVEEEPROM    = 0x1A
CMD_PIN_STATE_READ = 0x1C
CMD_FORMAT        = 0x28  # write: 1 B mode (0=auto, 1=force FAT, 2=force exFAT)
CMD_REBOOT        = 0x2F
CMD_BITBANG_SET_MODE = 0x2B
CMD_BITBANG_BUFFER  = 0x2C
CMD_BITBANG_EXECUTE = 0x2D
CMD_BITBANG_CLEAR   = 0x2E

# ---- Extra user pins (PA0, PA1, PA4) ---------------------------------------
CMD_PA0_SET_MODE = 0x32
CMD_PA0_CONTROL = 0x33
CMD_ADC_READ_PA4 = 0x34
CMD_PA1_SET_MODE = 0x35
CMD_PA1_CONTROL = 0x36
CMD_PA4_SET_MODE = 0x37
CMD_PA4_CONTROL = 0x38

# ---- Expansion-pin IDs (bit-bang and pin control) --------------------------
PIN_PA0 = 0
PIN_PA1 = 1
PIN_PA4 = 4
PIN_PA5 = 5
PIN_PB2 = 2
PIN_PB3 = 3
PIN_PF7 = 7  # reserved

# Pin modes accepted by SET_MODE / reported by PIN_MODE_READ (0x1E).
PIN_MODE_DIGITAL_OUTPUT = 0
PIN_MODE_PWM_OUTPUT = 1
PIN_MODE_DIGITAL_INPUT = 2
PIN_MODE_INPUT_PULLUP = 3
PIN_MODE_ANALOG_INPUT = 4
# CAPABILITIES byte 23 pin label schemes.
PIN_NAME_SCHEME_PB2_PB3 = 0
PIN_NAME_SCHEME_PA6_PA7 = 1

# ---- Bit-bang engine profiles ---------------------------------------------
BITBANG_PROFILE_NEOPIXEL = 0x01
BITBANG_PROFILE_SCRIPT = 0x02
BITBANG_WORKSPACE_SIZE = 256
# Payload per workspace write; one write is the command byte + 3 header
# bytes + payload, all in a single bus transaction.
BITBANG_MAX = 120

# ---- STATUS.state ----------------------------------------------------------
ST_IDLE, ST_ACCEPTED, ST_BUSY_RX, ST_BUSY_SD = 0, 1, 2, 3
ST_TX_READY, ST_COMPLETE, ST_ERROR, ST_OVERFLOW = 4, 5, 6, 7

# ---- STATUS.error ---------------------------------------------------------
ST_ERR_NONE, ST_ERR_NO_FILE, ST_ERR_OPEN = 0, 1, 2
ST_ERR_CARD, ST_ERR_QUEUE, ST_ERR_INVALID = 3, 4, 5
ST_ERR_OVERFLOW = 6

# listDir stream terminator
LIST_END = 0xFF
# Membership test for the terminator. `LIST_END in buf` is not usable on
# hardware: MicroPython raises NotImplementedError for an int tested against a
# bytes/bytearray, while CPython accepts it.
LIST_END_BYTE = b"\xff"

# ---- CARD_INFO.fat_type values --------------------------------------------
FAT_NONE = 0
FAT_FAT12, FAT_FAT16, FAT_FAT32 = 12, 16, 32
FAT_EXFAT = 64

# ---- Host-side tuning ------------------------------------------------------
OP_TIMEOUT_MS = 15000
COMMIT_TIMEOUT_MS = 30000
# A FAT rebuild takes tens of seconds on a large card; format() waits
# on its own budget instead of OP_TIMEOUT_MS.
FORMAT_TIMEOUT_MS = 300000
VERSION_BANNER_BYTES = 112

# Non-blocking API token values
ASYNC_IOERR = -2   # STATUS read failed
ASYNC_BUSY = -1    # operation not finished yet
ASYNC_OK = 0       # operation completed with no error

OP_OPEN_WRITE = 1
OP_OPEN_READ = 2
OP_CLOSE = 3
OP_FORMAT = 4
OP_QUERY = 5

PATH_MAX = 259
CHUNK = 64


class MicroSDExpError:
    OK = 0
    NO_MODULE = 1
    NO_FILE = 2
    OPEN_FAIL = 3
    CARD_ERR = 4
    QUEUE_FULL = 5
    INVALID = 6
    OVERFLOW = 7
    TIMEOUT = 8
    NO_CARD = 9
    UNSUPPORTED = 10  # module does not implement the command (e.g. older firmware)


class StatusFrame:
    def __init__(self, b):
        self.rev = b[0]
        self.state = b[1]
        self.op_done = b[2]
        self.error = b[3]
        self.rx_free = b[4] | (b[5] << 8)
        self.tx_avail = b[6] | (b[7] << 8)
        self.result = (b[8] | (b[9] << 8) | (b[10] << 16) | (b[11] << 24))


def _caps_crc16(data):
    """CRC-16/CCITT-FALSE over capability-frame bytes 0..29."""
    crc = 0xFFFF
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


class Capabilities:
    """Parsed capability frame (bytes 0..29); the CRC at 30..31 is validated.

    Bytes 23..29 carry the pin label scheme and the valid-mode mask for each
    pin in PIN_MODE_READ wire order. Pre-extension firmware reports them as
    zero; this object applies the protocol fallback from expansion_pin_count.
    """

    def __init__(self, b):
        self.rev = b[0]
        self.fw_major = b[1]
        self.fw_minor = b[2]
        self.fw_patch = b[3]
        self.features_a = b[4] | (b[5] << 8) | (b[6] << 16) | (b[7] << 24)
        self.features_b = b[8] | (b[9] << 8) | (b[10] << 16) | (b[11] << 24)
        self.max_path = b[12] | (b[13] << 8)
        self.rx_block_bytes = b[14] | (b[15] << 8)
        self.tx_block_bytes = b[16] | (b[17] << 8)
        self.expansion_pin_count = b[18]
        self.card_detect_present = b[19]
        self.max_open_files = b[20]
        self.current_storage_mode = b[21]  # 0 = file, 1 = raw block
        self.max_file_name = b[22]
        raw = (b[24] & 0x1F, b[25] & 0x1F, b[26] & 0x1F,
               b[27] & 0x1F, b[28] & 0x1F, b[29] & 0x1F)
        advertised = 0
        for mask in raw:
            advertised |= mask
        if not advertised:
            if self.expansion_pin_count == 6:
                self.pin_name_scheme = PIN_NAME_SCHEME_PA6_PA7
                self.pin_valid_modes = _PIN_MODE_MASKS_SIX
            else:
                self.pin_name_scheme = PIN_NAME_SCHEME_PB2_PB3
                self.pin_valid_modes = _PIN_MODE_MASKS_THREE
        else:
            self.pin_name_scheme = (b[23] if b[23] <= 1
                                    else PIN_NAME_SCHEME_PB2_PB3)
            masks = []
            for i in range(6):
                masks.append(raw[i] if i < self.expansion_pin_count else 0)
            self.pin_valid_modes = tuple(masks)

    def pin_names(self):
        """Pin names in PIN_MODE_READ wire order (six slots)."""
        return _PIN_MODE_NAMES_BY_SCHEME[self.pin_name_scheme]

    def pin_name(self, pin_id):
        """Resolved name of a logical pin ID, or None for an unknown ID."""
        try:
            slot = _PIN_MODE_READ_ORDER.index(pin_id)
        except ValueError:
            return None
        return self.pin_names()[slot]

    def pin_mode_mask(self, pin_id):
        """Valid-mode mask of a logical pin ID (0 = absent or unknown)."""
        try:
            slot = _PIN_MODE_READ_ORDER.index(pin_id)
        except ValueError:
            return 0
        return self.pin_valid_modes[slot]

    def pin_supports_mode(self, pin_id, mode):
        """True when the pin advertises ``mode`` (0..4)."""
        if (not isinstance(mode, int) or isinstance(mode, bool)
                or not (0 <= mode <= PIN_MODE_ANALOG_INPUT)):
            return False
        return bool(self.pin_mode_mask(pin_id) & (1 << mode))


def _le16(b, off):
    return b[off] | (b[off + 1] << 8)


def _le32(b, off):
    return (b[off] | (b[off + 1] << 8) | (b[off + 2] << 16)
            | (b[off + 3] << 24))


# Pin mapping tables (mirror the CircuitPython/Qwiic ports).
_PIN_IDS = (PIN_PA0, PIN_PA1, PIN_PA4, PIN_PA5, PIN_PB2, PIN_PB3)
# Wire order of the 6-byte CMD_PIN_MODE_READ (0x1E) answer.
_PIN_MODE_READ_ORDER = (PIN_PA5, PIN_PB2, PIN_PB3, PIN_PA0, PIN_PA1,
                        PIN_PA4)
_PIN_MODE_NAMES_BY_SCHEME = (
    ("PA5", "PB2", "PB3", "PA0", "PA1", "PA4"),
    ("PA5", "PA6", "PA7", "PA0", "PA1", "PA4"),
)
_PIN_MODE_LABELS = ("DIGITAL_OUTPUT", "PWM_OUTPUT", "DIGITAL_INPUT",
                    "INPUT_PULLUP", "ANALOG_INPUT")
_PIN_ABSENT = 0xFF
# Valid-mode masks for the six-pin and three-pin layouts, and the permissive
# baseline used when the module does not implement CAPABILITIES.
_PIN_MODE_MASKS_SIX = (0x1F, 0x1D, 0x1D, 0x0D, 0x0F, 0x1F)
_PIN_MODE_MASKS_THREE = (0x1F, 0x0F, 0x0F, 0x00, 0x00, 0x00)
_PIN_MODE_MASKS_BASELINE = (0x1F, 0x1F, 0x1F, 0x0D, 0x0F, 0x1F)
# Pins the bit-bang engine can drive: IDs 5, 2 and 3 (PA5 and the two
# slot-dependent pins PB2/PB3 or PA6/PA7).
_BITBANG_PINS = frozenset((PIN_PA5, PIN_PB2, PIN_PB3))

_PIN_MODE_CMD = {
    PIN_PA5: CMD_PA5_SET_MODE,
    PIN_PB2: CMD_PB2_SET_MODE,
    PIN_PB3: CMD_PB3_SET_MODE,
    PIN_PA0: CMD_PA0_SET_MODE,
    PIN_PA1: CMD_PA1_SET_MODE,
    PIN_PA4: CMD_PA4_SET_MODE,
}
_PIN_CONTROL_CMD = {
    PIN_PA5: CMD_PA5_CONTROL,
    PIN_PB2: CMD_PB2_CONTROL,
    PIN_PB3: CMD_PB3_CONTROL,
    PIN_PA0: CMD_PA0_CONTROL,
    PIN_PA1: CMD_PA1_CONTROL,
    PIN_PA4: CMD_PA4_CONTROL,
}


class CardInfo:
    """24-byte CARD_INFO snapshot (all little-endian)."""

    def __init__(self):
        self.mounted = 0
        self.fat_type = 0
        self.card_type = 0
        self.sector_count = 0
        self.free_clusters = 0
        self.err_code = 0
        self.err_data = 0
        self.cluster_count = 0
        self.sck_hz = 0

    def __repr__(self):
        return ("CardInfo(mounted=%d, fat=%d, sectors=%d, free_clusters=%d)"
                % (self.mounted, self.fat_type, self.sector_count,
                   self.free_clusters))


class DirEntry:
    """One entry in a directory listing."""

    def __init__(self, is_dir=False, name="", size=0):
        self.is_dir = is_dir
        self.name = name
        self.size = size

    def __repr__(self):
        return "%s %r %d" % ("D" if self.is_dir else "F", self.name,
                             self.size)


class AsyncOp:
    """Token returned by begin_*() calls; pass to poll_op().

    A finished token is latched: ``complete`` is set and ``result`` holds the
    code that finished it, so polling it again reports that answer instead of
    reading a later operation's STATUS frame."""

    __slots__ = ("done_before", "kind", "complete", "result")

    def __init__(self):
        self.done_before = 0
        self.kind = 0
        self.complete = False   # set when the operation has finished
        self.result = ASYNC_OK  # final code once complete


class _ErrorSlot:
    """last_error: last result plus first failure since clear_error().

    Internal library calls may overwrite ``last_error``; a real fault stays
    visible in ``sticky_error`` until the caller explicitly clears it.
    """

    def __get__(self, obj, objtype=None):
        if obj is None:
            return self
        return getattr(obj, "_last_error_value", MicroSDExpError.OK)

    def __set__(self, obj, value):
        # Plain attribute access, never obj.__dict__[name]: MicroPython builds
        # differ on whether an instance __dict__ is writable, so the descriptor
        # must not depend on it.
        setattr(obj, "_last_error_value", value)
        if value != MicroSDExpError.OK:
            setattr(obj, "_sticky_error", value)


class I2CmicroSD:
    """One module on the bus, one active file at a time."""

    # last_error is a descriptor so internal calls cannot erase a real fault.
    last_error = _ErrorSlot()

    def __init__(self, i2c, address=DEFAULT_ADDRESS, poll_ms=10):
        self.i2c = i2c
        self.address = address
        self.poll_ms = poll_ms
        self.last_error = MicroSDExpError.OK
        self._caps = None
        self._caps_ok = False
        self._file_open = False
        self._base_written = 0
        self._written = 0
        self._read_started = False
        # None = undetermined, True = use readfrom_mem (hardware I2C path),
        # False = use explicit writeto(stop=False)+readfrom (SoftI2C path).
        self._mem_reads = None
        # Async (non-blocking) file API state.
        self._async_pending = False
        self._append_mode = False
        self._append_path = ""
        # Bytes requested per READ drain (clamped to 256 on query).
        self._read_chunk = 256
        # Last mode applied per expansion pin (None = "none yet").
        self._pin_last_mode = {pid: None for pid in _PIN_IDS}

    # ---- low-level transport ----------------------------------------------
    def _write(self, cmd, payload=None, stop=True):
        data = bytes([cmd]) + (bytes(payload) if payload else b"")
        try:
            self.i2c.writeto(self.address, data, stop)
            self.last_error = MicroSDExpError.OK
            return True
        except OSError:
            self.last_error = MicroSDExpError.NO_MODULE
            return False

    def _read(self, cmd, n):
        # Two ways to get the repeated START this module requires:
        #  * readfrom_mem(addr, cmd, n) sends addr+W, cmd as the "memory
        #    address", repeated START, addr+R in ONE host transfer. This is
        #    the only path that works on MicroPython ESP32 hardware I2C.
        #  * writeto(..., stop=False) + readfrom() is an explicit repeated
        #    START and works on SoftI2C (readfrom_mem fails there).
        # Probe once, then stick to the working path. An OSError is not proof
        # that the host lacks readfrom_mem: during the begin() scan it usually
        # means no device answered at this address. Disabling the mem path
        # there would hide the module at its real address.
        if self._mem_reads is not False:
            try:
                data = self.i2c.readfrom_mem(self.address, cmd, n, addrsize=8)
                self._mem_reads = True
                self.last_error = MicroSDExpError.OK
                return bytes(data[:n])
            except (AttributeError, TypeError):
                self._mem_reads = False
            except OSError:
                pass

        if not self._write(cmd, None, False):
            return None
        buf = bytearray(n)
        try:
            self.i2c.readfrom_into(self.address, buf)
        except OSError:
            self.last_error = MicroSDExpError.NO_MODULE
            return None
        if self._mem_reads is None:
            self._mem_reads = False  # the fallback is the path this host needs
        self.last_error = MicroSDExpError.OK
        return bytes(buf)

    def read_status(self):
        b = self._read(CMD_STATUS, 12)
        return StatusFrame(b) if b is not None and len(b) == 12 else None

    # ---- capability discovery ----------------------------------------
    def _query_capabilities(self):
        b = self._read(CMD_CAPABILITIES, 32)
        if b is None or len(b) < 32:
            self.last_error = MicroSDExpError.UNSUPPORTED
            return False
        crc = _caps_crc16(b[:30])
        wire_crc = b[30] | (b[31] << 8)
        if b[0] != 2 or crc != wire_crc or b[21] > 1 or b[22] == 0:
            self.last_error = MicroSDExpError.INVALID
            return False
        self._caps = Capabilities(b)
        self._caps_ok = True
        self.last_error = MicroSDExpError.OK
        return True

    def capabilities(self):
        if not self._caps_ok and not self._query_capabilities():
            return None
        return self._caps

    def _ensure_caps(self):
        """Query capabilities once without changing the caller's error state."""
        if self._caps_ok:
            return self._caps
        saved = getattr(self, "_last_error_value", MicroSDExpError.OK)
        saved_sticky = getattr(self, "_sticky_error", None)
        ok = self._query_capabilities()
        self._last_error_value = saved
        if saved_sticky is None:
            if hasattr(self, "_sticky_error"):
                del self._sticky_error
        else:
            self._sticky_error = saved_sticky
        return self._caps if ok else None

    def pin_names(self):
        """Pin names in PIN_MODE_READ wire order for this board layout."""
        caps = self._ensure_caps()
        if caps is not None:
            return caps.pin_names()
        return _PIN_MODE_NAMES_BY_SCHEME[PIN_NAME_SCHEME_PB2_PB3]

    def pin_name(self, pin_id):
        """Resolved name of a logical pin ID, or None for an unknown ID."""
        try:
            slot = _PIN_MODE_READ_ORDER.index(pin_id)
        except ValueError:
            return None
        return self.pin_names()[slot]

    def pin_mode_mask(self, pin_id):
        """Valid-mode bitmask for a logical pin ID (0 = absent or unknown)."""
        try:
            slot = _PIN_MODE_READ_ORDER.index(pin_id)
        except ValueError:
            return 0
        caps = self._ensure_caps()
        if caps is not None:
            return caps.pin_valid_modes[slot]
        return _PIN_MODE_MASKS_BASELINE[slot]

    def pin_supports_mode(self, pin_id, mode):
        """True when the pin advertises ``mode`` (0..4)."""
        if (not isinstance(mode, int) or isinstance(mode, bool)
                or not (0 <= mode <= PIN_MODE_ANALOG_INPUT)):
            return False
        return bool(self.pin_mode_mask(pin_id) & (1 << mode))

    def supports(self, bit):
        """bit < 1<<16 tests bitmap A, otherwise bitmap B (bit >> 16)."""
        if not self._caps_ok and not self._query_capabilities():
            return False
        if bit < 0x10000:
            return bool(self._caps.features_a & bit)
        return bool(self._caps.features_b & (bit >> 16))

    def supports_a(self, bit):
        """True if a bitmap-A bit is set, in wire numbering.

        Bitmap A spans bits 0..31, so supports_a(1 << 24) is CARD_PRESENT and
        supports_a(1 << 27) is COPY_PROGRESS. supports() cannot answer these
        above bit 15: their values are bitmap B's 8..11.
        """
        if not self._caps_ok and not self._query_capabilities():
            return False
        return bool(self._caps.features_a & bit)

    def supports_b(self, bit):
        """True if a bitmap-B bit is set, by its own bit number.

        supports_b(1 << 8) is EXFAT and supports_b(1 << 10) is NEO_LOOP - no
        1<<16 offset, which is what supports() applies to reach bitmap B.
        """
        if not self._caps_ok and not self._query_capabilities():
            return False
        return bool(self._caps.features_b & bit)

    # ---- lifecycle --------------------------------------------------------
    def _plausible(self):
        """True only for a module that answers like one.

        The predicate the ESPHome port uses: rev 2, state and error inside
        the protocol's bounds, then a banner that starts with 'v' and a
        digit and names the product. Any other device that answers twelve
        bytes is not adopted.
        """
        st = self.read_status()
        if (st is None or st.rev != 2 or st.state > ST_OVERFLOW or
                st.error > ST_ERR_OVERFLOW):
            return False
        b = self.firmware_banner()
        return (len(b) > 1 and b[0] == "v" and
                "0" <= b[1] <= "9" and "microSD" in b)

    def begin(self):
        self._reset_file_state()  # a re-begin follows a power cycle / reconnect
        self._caps_ok = False     # a power cycle invalidates the cache
        saved_addr = self.address
        if self._plausible():
            self._query_capabilities()  # NACK on old firmware is non-fatal
            self.last_error = MicroSDExpError.OK
            return True
        # The module may have been re-addressed in a previous session: step
        # through the host-settable range the way set_address() does.
        for addr in range(0x6A, 0x70):
            if addr == saved_addr:
                continue
            self.address = addr
            if self._plausible():
                self._query_capabilities()  # NACK on old firmware is non-fatal
                self.last_error = MicroSDExpError.OK
                return True
        self.address = saved_addr
        self.last_error = MicroSDExpError.NO_MODULE
        return False

    def card_present(self):
        b = self._read(CMD_CARD_PRESENT, 1)
        if b is None:
            self.last_error = MicroSDExpError.NO_MODULE
            return False
        self.last_error = MicroSDExpError.OK if b[0] else MicroSDExpError.NO_CARD
        return bool(b[0])

    def _op_done_before(self):
        """Completion baseline for the next operation (protocol §5).

        The module advances ``op_done`` when an operation finishes, so a wait
        compares against the value read *before* submitting. Returns ``None``
        when that pre-read fails: substituting 0 would let a later nonzero
        ``op_done`` look like THIS operation's completion, turning a transient
        read error into a false success.
        """
        st = self.read_status()
        if st is None:
            return None
        return st.op_done

    def _wait_op(self, done_before, timeout_ms=None):
        if timeout_ms is None:
            timeout_ms = self.scale_timeout(OP_TIMEOUT_MS)
        start = time.ticks_ms()
        while time.ticks_diff(time.ticks_ms(), start) < timeout_ms:
            st = self.read_status()
            if st is None:
                time.sleep_ms(self.poll_ms)
                continue
            if st.state == ST_ERROR:
                self.last_error = MicroSDExpError.CARD_ERR
                return -1
            if st.op_done != done_before:
                return 0
            time.sleep_ms(self.poll_ms)
        self.last_error = MicroSDExpError.TIMEOUT
        return -1

    def bus_hz(self):
        """Current bus clock in Hz, or 0 when the driver does not report one."""
        freq = getattr(self.i2c, "freq", None)
        if freq is None:
            return 0
        try:
            return int(freq())
        except Exception:
            return 0

    def scale_timeout(self, base_ms):
        """Scale a timeout for the bus clock (protocol §8).

        ``base * 100000 / scl_hz``, never shorter than ``base``, doubled below
        50 kHz and capped at 120 s. ``FORMAT`` keeps its own unscaled budget.
        """
        hz = self.bus_hz()
        if hz <= 0:
            return base_ms
        scaled = base_ms * 100000 // hz
        if scaled < base_ms:
            scaled = base_ms
        if hz < 50000 and scaled < base_ms * 2:
            scaled = base_ms * 2
        if scaled > 120000:
            scaled = 120000
        return scaled

    def _reset_file_state(self):
        """Drop every piece of file state in one place.

        A close, a failed open, a card or bus error and a module reset all end
        the same way: the handle, the append mode, the primed read stream and
        the pending async op are cleared together, so they cannot drift apart
        and make a dead handle look open.
        """
        self._async_pending = False
        self._file_open = False
        self._append_mode = False
        self._read_started = False
        self._written = 0
        self._base_written = 0
        self._append_path = ""

    def _clear_error(self):
        """Send CLOSE to clear a module-side ERROR after a failed command.

        A rejected OPEN leaves the module in ERROR; without a CLOSE the next
        OPEN is rejected too.  Preserve ``last_error`` so the caller still sees
        the original cause (e.g. OPEN_FAIL).
        """
        err = self.last_error
        self._write(CMD_CLOSE_FLUSH, None, True)
        self._reset_file_state()
        self.last_error = err

    def _path_bytes(self, path):
        """Encode a path for the wire, or return None if it cannot be sent.

        An empty path, a non-string object, an embedded NUL and anything
        longer than ``PATH_MAX`` bytes (NUL not counted) are rejected here,
        before any I2C traffic, so a bad path is an error rather than a silent
        truncation.
        """
        if isinstance(path, str):
            p = path.encode("utf-8")
        elif isinstance(path, (bytes, bytearray)):
            p = bytes(path)
        else:
            self.last_error = MicroSDExpError.INVALID
            return None
        if not p or len(p) > PATH_MAX:
            self.last_error = MicroSDExpError.INVALID
            return None
        if b"\x00" in p:
            # The module stops at the first NUL, so an internal one would send
            # a truncated path and touch the wrong file.
            self.last_error = MicroSDExpError.INVALID
            return None
        return p + b"\x00"

    # ---- streaming file API ------------------------------------------------
    def open_write(self, path):
        self._reset_file_state()
        payload = self._path_bytes(path)
        if payload is None:
            return False
        before = self.read_status()
        if before is None:
            return False
        if not self._write(CMD_OPEN_WRITE, payload, True):
            return False
        if self._wait_op(before.op_done) != 0:
            self.last_error = MicroSDExpError.OPEN_FAIL
            self._clear_error()
            return False
        self._base_written = before.result
        self._written = 0
        self._file_open = True
        return True

    def open_read(self, path):
        self._reset_file_state()
        payload = self._path_bytes(path)
        if payload is None:
            return False
        before = self.read_status()
        if before is None:
            return False
        if not self._write(CMD_OPEN_READ, payload, True):
            return False
        if self._wait_op(before.op_done) != 0:
            self.last_error = MicroSDExpError.OPEN_FAIL
            self._clear_error()
            return False
        self._file_open = True
        self._read_started = False
        return True

    def write(self, data):
        if not data:
            return 0
        if not self._file_open:
            self.last_error = MicroSDExpError.NO_FILE
            return 0
        if self._read_started:
            self.last_error = MicroSDExpError.INVALID  # read handle is write-only
            return 0
        data = bytes(data)
        if self._append_mode:
            off = 0
            while off < len(data):
                chunk = data[off:off + CHUNK]
                if not self._append_chunk(chunk):
                    self._written += off
                    return off
                off += len(chunk)
            self._written += off
            return off
        off = 0
        while off < len(data):
            chunk = data[off:off + CHUNK]
            for _ in range(400):
                st = self.read_status()
                if st is None:
                    time.sleep_ms(self.poll_ms)
                    continue
                if st.state == ST_ERROR:
                    self.last_error = MicroSDExpError.CARD_ERR
                    self._reset_file_state()
                    return off
                if st.rx_free >= len(chunk):
                    break
                time.sleep_ms(self.poll_ms)
            else:
                self.last_error = MicroSDExpError.TIMEOUT
                return off
            if not self._write(CMD_WRITE, chunk, True):
                return off
            off += len(chunk)
        self._written += off
        return off

    def read(self, n):
        """Read up to n bytes. Returns bytes (short at EOF).

        A negative or non-integer count is refused with INVALID before any bus
        traffic; zero stays a clean no-op.
        """
        if not isinstance(n, int) or isinstance(n, bool) or n < 0:
            self.last_error = MicroSDExpError.INVALID
            return b""
        if self._append_mode:
            self.last_error = MicroSDExpError.INVALID
            return b""
        if not self._file_open or n == 0:
            return b""
        if not self._read_started:
            if not self._write(CMD_READ, None, True):
                # A NACKed prime is not a primed stream: release the module's
                # one open file and report the failure, never an empty read.
                self._write(CMD_CLOSE_FLUSH, None, True)
                self._reset_file_state()
                self.last_error = MicroSDExpError.NO_FILE
                return b""
            self._read_started = True
        out = bytearray()
        deadline = time.ticks_ms() + self.scale_timeout(OP_TIMEOUT_MS)
        while len(out) < n and time.ticks_diff(deadline, time.ticks_ms()) > 0:
            st = self.read_status()
            if st is None:
                time.sleep_ms(self.poll_ms)
                continue
            if st.state == ST_ERROR:
                self.last_error = MicroSDExpError.CARD_ERR
                self._reset_file_state()
                break
            want = min(st.tx_avail, n - len(out), self._read_chunk)
            if want <= 0:
                if st.state == ST_COMPLETE:
                    break
                time.sleep_ms(self.poll_ms)
                continue
            chunk = self._read(CMD_READ, want)
            if chunk is None or not chunk:
                break
            out += chunk
        return bytes(out)

    def sync(self):
        target = self._base_written + self._written
        deadline = time.ticks_ms() + self.scale_timeout(COMMIT_TIMEOUT_MS)
        while time.ticks_diff(deadline, time.ticks_ms()) > 0:
            st = self.read_status()
            if st is None:
                time.sleep_ms(self.poll_ms)
                continue
            if st.state == ST_ERROR:
                self.last_error = MicroSDExpError.CARD_ERR
                self._reset_file_state()
                return False
            if st.result >= target:
                return True
            time.sleep_ms(self.poll_ms)
        self.last_error = MicroSDExpError.TIMEOUT
        return False

    def close(self):
        """Commit and close the open file. Returns True when it is closed.

        Every exit path releases the whole file state, so a failed close can
        never leave a handle behind that looks open.
        """
        if not self._file_open:
            return True
        if self._append_mode:
            self._reset_file_state()
            return True
        before = self.read_status()
        if before is None:
            self._reset_file_state()
            return False
        if not self._write(CMD_CLOSE_FLUSH, None, True):
            self._reset_file_state()
            return False
        ok = self._wait_op(before.op_done) == 0
        self._reset_file_state()
        return ok

    # ---- One-shot file helpers -----------------------------------------------
    def write_file(self, path, data):
        """Create/truncate, write, commit and close in one call."""
        if not self.open_write(path):
            return False
        data = bytes(data) if data else b""
        if data and self.write(data) != len(data):
            self.close()
            return False
        return self.close()

    def write_text(self, path, text):
        """One-shot write of a string (no length argument)."""
        return self.write_file(path, text.encode("utf-8") if isinstance(text, str) else bytes(text))

    def append_file(self, path, data):
        """Append bytes in committed chunks (not a whole-call transaction).

        Each chunk is committed and closed independently, so no ``close()``
        is needed. A failure part-way leaves the earlier chunks in the file
        and returns ``False``.
        """
        if not self.open_append(path):
            return False
        data = bytes(data) if data else b""
        if data and self.write(data) != len(data):
            self.close()
            return False
        return self.close()

    def append_text(self, path, text):
        """One-shot append of a string (no length argument)."""
        return self.append_file(path, text.encode("utf-8") if isinstance(text, str) else bytes(text))

    def reboot(self):
        """Reset the module. Returns True on ACK, False on NACK.

        A reset drops every in-flight op and closes whatever file the module
        had open, so the host file state is released either way.
        """
        self._caps_ok = False
        ok = self._write(CMD_REBOOT, None, True)
        self._reset_file_state()
        self.last_error = MicroSDExpError.OK if ok else MicroSDExpError.NO_MODULE
        return ok

    # ---- general helpers and error state -------------------------------------
    @property
    def last_ok(self):
        """True when the most recent call completed without error."""
        return self.last_error == MicroSDExpError.OK

    @property
    def sticky_error(self):
        """First error since clear_error(); OK if no failure was recorded."""
        return getattr(self, "_sticky_error", MicroSDExpError.OK)

    def clear_error(self):
        """Reset both last_error and sticky_error to OK."""
        self.last_error = MicroSDExpError.OK
        setattr(self, "_sticky_error", MicroSDExpError.OK)

    @property
    def file_open(self):
        return self._file_open

    def set_poll_interval(self, ms):
        self.poll_ms = ms

    def set_read_chunk_bytes(self, n):
        """Bytes requested per READ drain, clamped to 1..256."""
        if n < 1:
            n = 1
        if n > 256:
            n = 256
        self._read_chunk = n

    def read_chunk_bytes(self):
        return self._read_chunk

    # ---- paths -----------------------------------------------------------------
    def valid_path(self, path):
        """Length-gate only (the module handles LFN semantics).

        Invalid: None, empty, non-string or overlong (> ``PATH_MAX`` bytes).
        Rejected before any I2C traffic, never truncated.
        """
        return self._path_bytes(path) is not None

    def _legacy_op(self, cmd, path, want_result=False):
        """Legacy op: FILENAME write, cmd write, poll until opDone advances."""
        payload = self._path_bytes(path)
        if payload is None:
            return (100, 0)
        done_before = self._op_done_before()
        if done_before is None:
            return (102, 0)   # STATUS pre-read failed: no baseline, no submission
        if not self._write(CMD_FILENAME, payload):
            return (100, 0)
        if not self._write(cmd):
            return (101, 0)
        err = self._wait_op(done_before)
        if err != 0:
            return (err, 0)
        result = 0
        if want_result:
            st2 = self.read_status()
            if st2 is None:
                # The op finished, but its answer is unreadable. Reporting 0
                # would read as "not found" or "size 0", so report the failed
                # read instead of inventing a value.
                self.last_error = MicroSDExpError.NO_MODULE
                return (103, 0)
            result = st2.result
        return (0, result)

    def _guard_single_handle(self):
        """Mutating housekeeping commands must not disturb an open file/op."""
        if self._file_open or self._async_pending:
            self.last_error = MicroSDExpError.INVALID
            return False
        return True

    # ---- directories -------------------------------------------------------------
    def mkdir(self, path):
        if not self._guard_single_handle() or not self.valid_path(path):
            return False
        return self._legacy_op(CMD_MAKE_DIR, path)[0] == 0

    def rmdir(self, path):
        if not self._guard_single_handle() or not self.valid_path(path):
            return False
        return self._legacy_op(CMD_REMOVE_DIR, path)[0] == 0

    def remove(self, path):
        if not self._guard_single_handle() or not self.valid_path(path):
            return False
        return self._legacy_op(CMD_REMOVE_FILE, path)[0] == 0

    def exists_checked(self, path):
        """Return (ok, exists). ok is False on I2C/card/path error."""
        if not self.valid_path(path):
            return (False, False)
        err, res = self._legacy_op(CMD_FILE_EXISTS, path, want_result=True)
        return (err == 0, err == 0 and res == 1)

    def exists(self, path):
        """True if the path exists; False on error (check last_ok)."""
        return self.exists_checked(path)[1]

    def file_size_checked(self, path):
        """Return (ok, size_bytes); ok distinguishes 0 bytes from an error."""
        if not self.valid_path(path):
            return (False, 0)
        err, res = self._legacy_op(CMD_FILE_SIZE, path, want_result=True)
        return (err == 0, res if err == 0 else 0)

    def file_size(self, path):
        """Size in bytes; 0 on not-found or error (check last_ok)."""
        return self.file_size_checked(path)[1]

    def is_directory_checked(self, path):
        """Return (ok, is_directory). ok is False on error."""
        if not self.valid_path(path):
            return (False, False)
        err, res = self._legacy_op(CMD_IS_DIRECTORY, path, want_result=True)
        return (err == 0, err == 0 and res == 1)

    def is_directory(self, path):
        """True if the path is a directory; check last_ok on error."""
        return self.is_directory_checked(path)[1]

    def list_dir(self, path, max_entries=64):
        """Enumerate a directory via the 0x08 TX stream.

        Stream: 'F'/'D' + NUL basename + 4 B size LE; 0xFF terminates.
        Returns a list of DirEntry (capped at max_entries)."""
        payload = self._path_bytes(path)
        if payload is None or max_entries == 0:
            return []
        done_before = self._op_done_before()
        if done_before is None:
            return []
        if not self._write(CMD_FILENAME, payload):
            return []
        if not self._write(CMD_LIST_DIR):
            return []
        if self._wait_op(done_before) != 0:
            return []

        buf = bytearray()
        err = 0
        deadline = time.ticks_ms() + self.scale_timeout(COMMIT_TIMEOUT_MS)
        while True:
            st = self.read_status()
            if st is None:
                time.sleep_ms(self.poll_ms)
                continue
            if st.state == ST_ERROR:
                err = MicroSDExpError.CARD_ERR
                break
            if st.tx_avail > 0:
                data = self._read(CMD_READ, min(st.tx_avail, 256))
                if data:
                    buf += data
            if buf.find(LIST_END_BYTE) >= 0 or st.state == ST_COMPLETE:
                break
            if time.ticks_diff(deadline, time.ticks_ms()) <= 0:
                err = MicroSDExpError.TIMEOUT
                break
            time.sleep_ms(self.poll_ms)

        # Parse the stream: 'F'/'D' + NUL name + 4 B LE size + LIST_END.
        entries = []
        i = 0
        n = len(buf)
        while i < n and len(entries) < max_entries:
            b = buf[i]
            if b == LIST_END:
                break
            if b != 0x46 and b != 0x44:  # 'F' / 'D'
                break
            is_dir = (b == 0x44)
            j = i + 1
            start = j
            while j < n and buf[j] != 0:
                j += 1
            if j >= n:
                break
            name = bytes(buf[start:j]).decode("utf-8", "replace")
            j += 1  # skip the NUL
            if j + 4 > n:
                break
            size = _le32(buf, j)
            entries.append(DirEntry(is_dir=is_dir, name=name,
                                    size=0 if is_dir else size))
            i = j + 4
        # A card error or a budget expiry during the drain is not a clean
        # listing: keep the error and return the entries parsed so far.
        self.last_error = err if err else MicroSDExpError.OK
        return entries

    # ---- identity and card info --------------------------------------------------
    def firmware_banner(self):
        """Full identification banner from CMD_VERSION (0x0F), or ""."""
        b = self._read(CMD_VERSION, VERSION_BANNER_BYTES)
        if b is None or len(b) == 0:
            self.last_error = MicroSDExpError.INVALID
            return ""
        end = b.find(0)
        text = bytes(b[:end] if end >= 0 else b).decode("utf-8", "replace")
        self.last_error = MicroSDExpError.OK
        return text

    def version(self):
        """The whole identification banner, or "" on error.

        Sets INVALID when the answer is empty or not a complete banner."""
        text = self.firmware_banner()
        # Not str.splitlines(): it is absent from some MicroPython builds (the
        # ESP8266 one), where the banner check raised AttributeError instead of
        # returning the banner. split("\n") exists on every port.
        lines = text.replace("\r\n", "\n").replace("\r", "\n").split("\n")
        if len(lines) < 3 or not lines[0].lower().startswith("v"):
            self.last_error = MicroSDExpError.INVALID
            return ""
        return text

    def module_clock_hz(self):
        """Measured CPU clock in Hz from CMD_MODULE_CLOCK (0x1B); else 0."""
        b = self._read(CMD_MODULE_CLOCK, 4)
        if b is None or len(b) < 4:
            self.last_error = MicroSDExpError.INVALID
            return 0
        self.last_error = MicroSDExpError.OK
        return _le32(b, 0)

    def firmware_clock_hz(self):
        """Deprecated alias of module_clock_hz()."""
        return self.module_clock_hz()

    def _pin_mode_bytes(self):
        b = self._read(CMD_PIN_MODE_READ, 6)
        if b is None or len(b) < 6:
            self.last_error = MicroSDExpError.INVALID
            return None
        self.last_error = MicroSDExpError.OK
        return bytes(b)

    def pin_mode(self, pin_id):
        """Current mode of one expansion pin: 0..4, or 0xFF if absent."""
        if pin_id not in _PIN_MODE_READ_ORDER:
            self.last_error = MicroSDExpError.INVALID
            return _PIN_ABSENT
        modes = self._pin_mode_bytes()
        if modes is None:
            return _PIN_ABSENT
        mode = modes[_PIN_MODE_READ_ORDER.index(pin_id)]
        if mode not in (0, 1, 2, 3, 4, _PIN_ABSENT):
            self.last_error = MicroSDExpError.INVALID
            return _PIN_ABSENT
        return mode

    def pin_modes(self):
        """Map resolved pin names to modes (0..4) or None when absent."""
        names = self.pin_names()
        modes = self._pin_mode_bytes()
        if modes is None:
            return {}
        out = {}
        for name, mode in zip(names, modes):
            if mode == _PIN_ABSENT:
                out[name] = None
            elif mode in (0, 1, 2, 3, 4):
                out[name] = mode
            else:
                self.last_error = MicroSDExpError.INVALID
                return {}
        return out

    def volume_name(self):
        """NUL-terminated volume label from CMD_VOLUME_NAME (0x1F), or ""."""
        b = self._read(CMD_VOLUME_NAME, 16)
        if b is None or len(b) < 16:
            self.last_error = MicroSDExpError.INVALID
            return ""
        end = 0
        while end < 16 and b[end] != 0:
            end += 1
        self.last_error = MicroSDExpError.OK
        return bytes(b[:end]).decode("utf-8", "replace").strip()

    def temperature_k(self):
        """Die temperature in whole kelvin (2-byte LE); 0xFFFF on error."""
        b = self._read(CMD_TEMP_READ, 2)
        if b is None or len(b) < 2:
            self.last_error = MicroSDExpError.INVALID
            return 0xFFFF
        self.last_error = MicroSDExpError.OK
        return _le16(b, 0)

    def adc_pin(self, pin):
        """Raw 12-bit ADC word by logical pin ID (PA5=5, PA4=4).

        Only PA5 and PA4 have ADC read commands. PA6 and PA7 accept analog
        input mode on a six-pin board but have no read command in this protocol.
        """
        commands = {PIN_PA5: CMD_ADC_READ_PA5, PIN_PA4: CMD_ADC_READ_PA4}
        if (pin not in commands
                or not self.pin_supports_mode(pin, PIN_MODE_ANALOG_INPUT)):
            self.last_error = MicroSDExpError.INVALID
            return 0xFFFF
        b = self._read(commands[pin], 2)
        if b is None or len(b) < 2 or (b[0] == 0xFF and b[1] == 0xFF):
            self.last_error = MicroSDExpError.INVALID
            return 0xFFFF
        self.last_error = MicroSDExpError.OK
        return _le16(b, 0)

    def adc_pa5(self):
        """Raw 12-bit ADC word from PA5."""
        return self.adc_pin(PIN_PA5)

    def card_info(self):
        """24-byte CARD_INFO snapshot as CardInfo, or None."""
        b = self._read(CMD_CARD_INFO, 24)
        if b is None or len(b) < 24:
            self.last_error = MicroSDExpError.INVALID
            return None
        out = CardInfo()
        out.mounted = b[0]
        out.fat_type = b[1]
        out.card_type = b[2]
        out.sector_count = _le32(b, 4)
        out.free_clusters = _le32(b, 8)
        out.err_code = _le16(b, 12)
        out.err_data = _le16(b, 14)
        out.cluster_count = _le32(b, 16)
        out.sck_hz = _le32(b, 20)
        self.last_error = MicroSDExpError.OK
        return out

    def diagnostics(self):
        """One-page health report for troubleshooting (same as other ports)."""
        preserved = self.last_error
        lines = ["I2C microSD Expansion", "---------------------"]
        st = self.read_status()
        lines.append("Module detected:   %s" % ("yes" if st is not None else "no"))
        clk = self.read_clock()
        lines.append("Current Date/Time: %s" % (
            "%04d-%02d-%02d %02d:%02d:%02d" % clk if clk is not None else "n/a"))
        lines.append("Protocol version:  %s" % (st.rev if st is not None else "n/a"))
        fw = self.firmware_banner()
        lines.append("Firmware version:  %s" % (fw if fw else "unknown"))
        ci = self.card_info()
        lines.append("SD card detected:  %s" % ("yes" if ci is not None and ci.mounted else "no"))
        if ci is not None:
            fat_names = {12: "FAT12", 16: "FAT16", 32: "FAT32", 64: "exFAT"}
            lines.append("Filesystem:        %s" % fat_names.get(ci.fat_type, "unknown"))
            vol = self.volume_name()
            lines.append("Volume Name:       %s" % (vol if vol else "(none)"))
            capacity = ci.sector_count * 512
            lines.append("Capacity:          %s" % (
                "%.1f MiB / %.2f GiB" % (capacity / 1048576.0,
                                         capacity / 1073741824.0)
                if capacity else "n/a"))
            if ci.cluster_count > 0 and ci.free_clusters > 0:
                cluster = ((capacity // ci.cluster_count + 256) // 512) * 512
                lines.append("Free space:        %s" % (
                    "%.1f MiB / %.2f GiB" % (
                        ci.free_clusters * cluster / 1048576.0,
                        ci.free_clusters * cluster / 1073741824.0)))
            elif ci.free_clusters == 0:
                lines.append("Free space:        unknown")
            else:
                lines.append("Free space:        n/a")
        else:
            lines.extend(["Filesystem:        n/a",
                          "Volume Name:       n/a",
                          "Capacity:          n/a",
                          "Free space:        n/a"])
        lines.append("I2C address:       0x%02X" % self.address)
        lines.append("I2C speed:         n/a")
        hz = self.module_clock_hz()
        lines.append("Module Clock:      %s" % ("%d Hz" % hz if hz else "n/a"))
        names = self.pin_names()
        modes = self.pin_modes()
        for name in names:
            mode = modes.get(name)
            if mode is None:
                label = "absent"
            elif 0 <= mode < len(_PIN_MODE_LABELS):
                label = _PIN_MODE_LABELS[mode]
            else:
                label = "unknown"
            lines.append("PIN %s:           %s" % (name, label))
        lines.append("Communication:     %s" % (
            "OK" if st is not None and st.error == 0 else "CHECK"))
        self.last_error = preserved
        return "\n".join(lines)

    # ---- housekeeping ------------------------------------------------------------
    def set_clock(self, year, month, day, hour, minute, second):
        """Set the module's software RTC used for FAT file timestamps.

        The wire carries six bytes ``[year-2000, month, day, hour, minute,
        second]``. Out-of-range fields are rejected locally with ``INVALID``
        and no bus traffic. Returns True on ACK."""
        values = (year, month, day, hour, minute, second)
        if not all(isinstance(v, int) and not isinstance(v, bool)
                   for v in values):
            self.last_error = MicroSDExpError.INVALID
            return False
        if not (2000 <= year <= 2255 and 1 <= month <= 12 and 1 <= day <= 31
                and 0 <= hour <= 23 and 0 <= minute <= 59
                and 0 <= second <= 59):
            self.last_error = MicroSDExpError.INVALID
            return False
        ok = self._write(CMD_CLOCK,
                         bytes([year - 2000, month, day, hour, minute, second]))
        self.last_error = MicroSDExpError.OK if ok else MicroSDExpError.NO_MODULE
        return ok

    def set_clock_time(self, year, month, day, hour, minute, second):
        """Deprecated alias of set_clock()."""
        return self.set_clock(year, month, day, hour, minute, second)

    def read_clock(self):
        """Return (year, month, day, hour, minute, second), or None on error."""
        b = self._read(CMD_CLOCK, 6)
        if b is None or len(b) < 6:
            self.last_error = MicroSDExpError.INVALID
            return None
        self.last_error = MicroSDExpError.OK
        return (b[0] + 2000, b[1], b[2], b[3], b[4], b[5])

    def set_address(self, addr):
        """Switch the driver to another module address (live, no traffic)."""
        self.address = addr

    def change_address(self, addr):
        """Alias of set_address()."""
        return self.set_address(addr)

    def format(self, mode=0):
        """Explicit-only format (DESTRUCTIVE; no token in this port).

        ``mode`` is 0 (auto: FAT16/FAT32 up to 32 GiB, exFAT above), 1 (force
        FAT) or 2 (force exFAT). Any other value, including a negative one, is
        refused with INVALID before any bus traffic.
        """
        if (not isinstance(mode, int) or isinstance(mode, bool)
                or mode not in (0, 1, 2)):
            # A negative mode used to pass ``mode > 1`` and reach the wire as
            # 0xFF. Only the three documented modes are sent.
            self.last_error = MicroSDExpError.INVALID
            return False
        done_before = self._op_done_before()
        if done_before is None:
            return False
        if not self._write(CMD_FORMAT, bytes([mode])):
            return False
        # A full FAT rebuild takes tens of seconds on a large card.
        err = self._wait_op(done_before, FORMAT_TIMEOUT_MS)
        if err != 0:
            self.last_error = (MicroSDExpError.TIMEOUT if err == -1
                               else MicroSDExpError.CARD_ERR)
            return False
        self.last_error = MicroSDExpError.OK
        return True

    # ---- expansion pins + bit-bang engine -----------------------------------------
    def set_pin_mode(self, pin, mode):
        """Put an expansion pin in ``mode`` (0 = digital output).

        Applies immediately in RAM. Modes persist to the module EEPROM only on
        an explicit :meth:`save_pin_mode`. Redundant applies are library-side
        no-ops. A mode the pin does not advertise is rejected with no bus
        transaction.
        """
        cmd = _PIN_MODE_CMD.get(pin)
        if (cmd is None or not isinstance(mode, int) or isinstance(mode, bool)
                or not (0 <= mode < len(_PIN_MODE_LABELS))
                or not self.pin_supports_mode(pin, mode)):
            self.last_error = MicroSDExpError.INVALID
            return False
        if self._pin_last_mode.get(pin) == mode:
            self.last_error = MicroSDExpError.OK  # the no-op is still a success
            return True
        if not self._write(cmd, bytes([mode])):
            return False
        # Cache only a confirmed ACK. A NACK (busy bit-bang engine, bus glitch,
        # module rebooting) must leave the cache alone so the next call retries.
        self._pin_last_mode[pin] = mode
        return True

    def save_pin_mode(self):
        """Persist the configured pin modes + I2C address to module EEPROM."""
        return self._write(CMD_SAVEEEPROM)

    def write_pin(self, pin, value):
        """Drive an output-mode expansion pin.

        In digital mode zero is low and any nonzero value is high. In PWM mode
        the same byte is the duty; prefer ``pwm_write`` for that.
        """
        cmd = _PIN_CONTROL_CMD.get(pin)
        if cmd is None:
            self.last_error = MicroSDExpError.INVALID
            return False
        return self._write(cmd, bytes([value & 0xFF]))

    def pwm_write(self, pin, duty):
        """Set PWM duty 0..255 on a pin already in PWM mode.

        PWM is valid only where the capability frame advertises mode 1: PA5,
        PA1 and PA4 on the six-pin layout (PA6/PA7 have no PWM), and PA5,
        PB2 and PB3 on the three-pin layout (PB3 is threshold-only).
        """
        if (pin not in _PIN_CONTROL_CMD
                or not self.pin_supports_mode(pin, PIN_MODE_PWM_OUTPUT)
                or not isinstance(duty, int) or isinstance(duty, bool)
                or not (0 <= duty <= 255)):
            self.last_error = MicroSDExpError.INVALID
            return False
        return self._write(_PIN_CONTROL_CMD[pin], bytes([duty]))

    def bitbang_set_mode(self, pin):
        """Select the bit-bang engine's data pin (ID 5, 2 or 3).

        ID 5 is PA5; IDs 2 and 3 are PB2/PB3 on the three-pin layout and
        PA6/PA7 on the six-pin layout. This only selects the pin; set its
        direction with set_pin_mode(). A pin the engine cannot drive is
        refused with INVALID and no bus traffic.
        """
        if pin not in _BITBANG_PINS:
            self.last_error = MicroSDExpError.INVALID
            return False
        return self._write(CMD_BITBANG_SET_MODE, bytes([pin]))

    def bitbang_buffer(self, offset, data, length=None):
        """Copy bytes into the module's 256 B workspace at ``offset``."""
        if not data:
            self.last_error = MicroSDExpError.INVALID
            return False
        buf = bytes(data)
        count = len(buf) if length is None else min(int(length), len(buf))
        if (count <= 0 or offset < 0
                or offset >= BITBANG_WORKSPACE_SIZE
                or (offset + count) > BITBANG_WORKSPACE_SIZE):
            self.last_error = MicroSDExpError.INVALID
            return False
        sent = 0
        while sent < count:
            chunk = count - sent
            if chunk > BITBANG_MAX:
                chunk = BITBANG_MAX
            at = offset + sent
            data = bytes([at & 0xFF, (at >> 8) & 0xFF, chunk])
            if not self._write(CMD_BITBANG_BUFFER, data + buf[sent:sent + chunk]):
                return False
            sent += chunk
        return True

    def bitbang_execute(self, profile):
        """Run a bit-bang profile (BITBANG_PROFILE_NEOPIXEL or _SCRIPT)."""
        return self._write(CMD_BITBANG_EXECUTE, bytes([profile & 0xFF]))

    def bitbang_clear(self):
        """Zero the workspace and the module's buffered-length mark.

        Returns True on ACK, False on NACK (the workspace may then still hold
        the previous frame)."""
        return self._write(CMD_BITBANG_CLEAR)

    def show_neopixels(self, pin, grb, pixel_count=None):
        """Push a WS2812B frame (raw GRB triplets) and latch it.

        ``grb`` holds three bytes per pixel; ``pixel_count`` defaults to
        ``len(grb) // 3``. The pin must be a digital output already."""
        if not grb:
            self.last_error = MicroSDExpError.INVALID
            return False
        buf = bytes(grb)
        count = len(buf) // 3 if pixel_count is None else int(pixel_count)
        if count <= 0 or count * 3 > 255:
            self.last_error = MicroSDExpError.INVALID
            return False
        if not self.bitbang_set_mode(pin):
            return False
        if not self.bitbang_buffer(0, buf[:count * 3]):
            return False
        return self.bitbang_execute(BITBANG_PROFILE_NEOPIXEL)

    # ---- non-blocking API (no sleeps; call from your loop) ---------------------
    def _async_submit_open(self, cmd, path, op, kind):
        if self._async_pending or not self.valid_path(path):
            return False
        before = self.read_status()
        if before is None:
            self.last_error = MicroSDExpError.NO_MODULE
            return False
        if not self._write(cmd, self._path_bytes(path)):
            return False
        op.done_before = before.op_done
        op.kind = kind
        self._async_pending = True
        self._append_mode = False
        self._read_started = False
        self._written = 0
        self._file_open = kind in (OP_OPEN_WRITE, OP_OPEN_READ)
        self.last_error = MicroSDExpError.OK
        return True

    def begin_open_write(self, path, op):
        """Submit OPEN_WRITE without waiting; poll with poll_op()."""
        return self._async_submit_open(CMD_OPEN_WRITE, path, op, OP_OPEN_WRITE)

    def begin_open_read(self, path, op):
        """Submit OPEN_READ without waiting; poll with poll_op()."""
        return self._async_submit_open(CMD_OPEN_READ, path, op, OP_OPEN_READ)

    def begin_close(self, op):
        """Submit CLOSE_FLUSH without waiting; poll with poll_op()."""
        if self._async_pending or not self._file_open:
            return False
        before = self.read_status()
        if before is None:
            self.last_error = MicroSDExpError.NO_MODULE
            return False
        if not self._write(CMD_CLOSE_FLUSH):
            return False
        op.done_before = before.op_done
        op.kind = OP_CLOSE
        self._async_pending = True
        return True

    def begin_format(self, mode, op):
        """Submit FORMAT without waiting (destructive).

        ``mode`` is 0 (auto), 1 (force FAT) or 2 (force exFAT).
        """
        if (not isinstance(mode, int) or isinstance(mode, bool)
                or mode not in (0, 1, 2) or self._async_pending):
            self.last_error = MicroSDExpError.INVALID
            return False
        before = self.read_status()
        if before is None:
            self.last_error = MicroSDExpError.NO_MODULE
            return False
        if not self._write(CMD_FORMAT, bytes([mode])):
            return False
        op.done_before = before.op_done
        op.kind = OP_FORMAT
        self._async_pending = True
        return True

    def begin_query(self, cmd, path, op):
        """Submit a queued command (optionally with a path) without waiting."""
        if self._async_pending:
            return False
        before = self.read_status()
        if before is None:
            self.last_error = MicroSDExpError.NO_MODULE
            return False
        if path and not self._write(CMD_FILENAME, self._path_bytes(path)):
            return False
        if not self._write(cmd):
            return False
        op.done_before = before.op_done
        op.kind = OP_QUERY
        self._async_pending = True
        return True

    def poll_op(self, op):
        """One STATUS read: ASYNC_BUSY, ASYNC_OK, a module error, ASYNC_IOERR.

        The frame that finishes an operation is latched on the token, so a
        token is single-consumer: polling it again returns the same code and
        reads no further frame, and a later operation's status cannot be
        reported for this one. A STATUS read that fails leaves the operation
        pending, so the next poll can still see it finish.
        """
        if op.complete:
            return op.result
        st = self.read_status()
        if st is None:
            return ASYNC_IOERR
        if st.op_done == op.done_before:
            return ASYNC_BUSY
        op.complete = True
        if not self._async_pending:
            # The token was already released (begin, reboot or a reset), so
            # this frame answers no live operation of ours.
            op.result = ASYNC_OK
            return ASYNC_OK
        self._async_pending = False
        if st.error != 0 and op.kind in (OP_OPEN_WRITE, OP_OPEN_READ):
            # The submit path set _file_open optimistically. Undo it when the
            # OPEN fails, and never prime a stream on a file that never opened.
            self._reset_file_state()
        elif op.kind == OP_OPEN_WRITE:
            self._base_written = st.result
        elif op.kind == OP_OPEN_READ:
            self._base_written = st.result
            if not self._write(CMD_READ):
                # A NACKed prime is not a primed stream. Release the module's
                # one open file and report the failure -- never ASYNC_OK.
                self._write(CMD_CLOSE_FLUSH)
                self._reset_file_state()
                self.last_error = MicroSDExpError.NO_FILE
                op.result = ASYNC_IOERR
                return ASYNC_IOERR
            self._read_started = True
        elif op.kind == OP_CLOSE:
            self._reset_file_state()
        if st.error == 0:
            self.last_error = MicroSDExpError.OK
        else:
            self.last_error = (MicroSDExpError.OPEN_FAIL
                               if st.error == ST_ERR_OPEN
                               else MicroSDExpError.CARD_ERR)
        op.result = st.error
        return st.error

    def write_now(self, data):
        """Push at most one chunk if RX has room now; returns bytes accepted."""
        if not data or not self._file_open or self._async_pending:
            if not self._file_open:
                self.last_error = MicroSDExpError.NO_FILE
            return 0
        if self._read_started:
            self.last_error = MicroSDExpError.INVALID  # read handle is write-only
            return 0
        if self._append_mode:
            self.last_error = MicroSDExpError.INVALID
            return 0
        chunk = bytes(data[:CHUNK])
        st = self.read_status()
        if st is None:
            self.last_error = MicroSDExpError.NO_MODULE
            return 0
        if st.state == ST_ERROR:
            self.last_error = MicroSDExpError.CARD_ERR
            self._reset_file_state()
            return 0
        if st.rx_free < len(chunk):
            return 0  # would block
        if not self._write(CMD_WRITE, chunk):
            return 0
        self._written += len(chunk)
        self.last_error = MicroSDExpError.OK
        return len(chunk)

    def read_now(self, n):
        """Drain only what is staged right now; b"" means try again.

        A negative or non-integer count is refused with INVALID before any bus
        traffic.
        """
        if not isinstance(n, int) or isinstance(n, bool) or n < 0:
            self.last_error = MicroSDExpError.INVALID
            return b""
        if (n == 0 or not self._file_open or not self._read_started
                or self._async_pending):
            return b""
        st = self.read_status()
        if st is None:
            self.last_error = MicroSDExpError.NO_MODULE
            return b""
        if st.state == ST_ERROR:
            self.last_error = MicroSDExpError.CARD_ERR
            self._reset_file_state()
            return b""
        if st.tx_avail == 0:
            return b""
        data = self._read(CMD_READ, min(st.tx_avail, n, self._read_chunk))
        if not data:
            return b""
        self.last_error = MicroSDExpError.OK
        return data

    def committed_bytes(self):
        """Committed byte count from one STATUS read (0 on I/O error)."""
        st = self.read_status()
        return st.result if st is not None else 0

    # ---- append (legacy 0x04 flow-paced) -----------------------------------------
    def open_append(self, path):
        """Legacy append: each 64 B chunk of write() is one APPEND transaction,
        committed before the next chunk. A multi-chunk write is not a
        transaction."""
        if not self.valid_path(path):
            return False
        self._append_path = path
        self._append_mode = True
        self._file_open = True
        self._read_started = False
        self._written = 0
        self.last_error = MicroSDExpError.OK
        return True

    def _append_chunk(self, data):
        done_before = self._op_done_before()
        if done_before is None:
            return False
        if not self._write(CMD_FILENAME, self._path_bytes(self._append_path)):
            return False
        if not self._write(CMD_APPEND_FILE, bytes(data)):
            return False
        err = self._wait_op(done_before)
        if err != 0:
            self.last_error = (MicroSDExpError.TIMEOUT if err == -1
                               else MicroSDExpError.CARD_ERR)
            return False
        self.last_error = MicroSDExpError.OK
        return True

    # ---- file-style helpers --------------------------------------------------------
    def open(self, path, mode="r"):
        """open(path, "r"|"w"|"a") -> MicroSDExpFile or None.

        Any other mode, including a non-string, is refused with INVALID and no
        bus traffic instead of returning None silently.
        """
        if not isinstance(mode, str) or mode[:1].lower() not in ("r", "w", "a"):
            self.last_error = MicroSDExpError.INVALID
            return None
        m = mode[:1].lower()
        if m == "w":
            ok = self.open_write(path)
        elif m == "a":
            ok = self.open_append(path)
        elif m == "r":
            ok = self.open_read(path)
        else:
            return None
        if not ok:
            return None
        return MicroSDExpFile(self, mode_code={"r": 0, "w": 1, "a": 2}.get(m, 0))


class MicroSDExpFile:
    """Single-file handle (the module supports one open file at a time)."""

    def __init__(self, microSDexp, mode_code=0):
        self._microSDexp = microSDexp
        self._open = True
        self.mode = mode_code  # 0=r, 1=w, 2=a

    @property
    def microSDexp(self):
        return self._microSDexp

    @property
    def is_open(self):
        return self._open

    def write(self, data):
        if not self._open or self._microSDexp is None:
            return 0
        return self._microSDexp.write(bytes(data))

    def read(self, n):
        if not self._open or self._microSDexp is None:
            return b""
        return self._microSDexp.read(n)

    def sync(self):
        if not self._open or self._microSDexp is None:
            return False
        return self._microSDexp.sync()

    def close(self):
        if not self._open or self._microSDexp is None:
            return False
        ok = self._microSDexp.close()
        self._open = False
        return ok

    def __enter__(self):
        return self

    def __exit__(self, *args):
        if self._open:
            self.close()
        return False


def open_file(microSDexp, path, mode="r"):
    """Module helper mirroring the other ports' openFile()."""
    return microSDexp.open(path, mode)
