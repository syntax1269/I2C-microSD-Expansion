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
try:
    from io import IOBase as _IOBase
except ImportError:
    _IOBase = object

__version__ = "1.0.25"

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
CMD_SEEK          = 0x3C  # write: 8 B LE offset + 1 B origin (0 = start)
CMD_TELL          = 0x3D  # read: 8 B LE cursor snapshot
CMD_OPEN_RDWR     = 0x3E  # write: path; open read/write without truncating
CMD_FILE_SIZE64   = 0x3F  # write path, wait op, read 8 B LE size
CMD_RAW_READ_SECTOR = 0x50  # raw mode: 4 B LE LBA -> 512 B TX drain
CMD_RAW_WRITE_SECTOR = 0x51 # raw mode: 516 B payload [4 B LE LBA + 512 B]
CMD_BLOCK_MODE    = 0x53  # 1 B target (0=file, 1=raw); persists + reboot

# Capability-frame feature bits used by the file-positioning API.
CAP_FEAT_SEEK = 1 << 2               # bitmap A bit 2: SEEK/OPEN_RDWR/FILE_SIZE64
CAP_FEAT_TELL = 1 << 3               # bitmap A bit 3: TELL
SEEK_ORIGIN_START = 0

# Capability-frame feature bits used by the raw block interface.
CAP_FEAT_RAW_READ = 1 << 20          # bitmap A bit 20
CAP_FEAT_RAW_WRITE = 1 << 21         # bitmap A bit 21
CAP_FEAT_BLOCK_MODE = 1 << 23        # bitmap A bit 23
CAP_FEAT_BLOCK_MODE_PERSIST = 1 << 4 # bitmap B bit 4
RAW_SECTOR_SIZE = 512
RAW_WRITE_LBA_BYTES = 4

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
CMD_PA6_SET_MODE  = 0x12
CMD_PA6_CONTROL   = 0x13
CMD_PA7_SET_MODE  = 0x14
CMD_PA7_CONTROL   = 0x15
CMD_I2C_SET_ADDR  = 0x16
CMD_TEMP_READ     = 0x17
CMD_ADC_READ_PA5  = 0x18
CMD_ADC_READ_PA7  = 0x19  # always 0xFF: no ADC read command for ID 3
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
PIN_PA6 = 2
PIN_PA7 = 3
PIN_PF7 = 7  # reserved

# Pin modes accepted by SET_MODE / reported by PIN_MODE_READ (0x1E).
PIN_MODE_DIGITAL_OUTPUT = 0
PIN_MODE_PWM_OUTPUT = 1
PIN_MODE_DIGITAL_INPUT = 2
PIN_MODE_INPUT_PULLUP = 3
PIN_MODE_ANALOG_INPUT = 4
# CAPABILITIES byte 23 (pin label scheme; always six-pin PA6/PA7 names).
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
_OP_DONE_STATES = (ST_TX_READY, ST_COMPLETE, ST_ERROR)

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
# Largest payload per WRITE transaction this driver uses. The capability
# frame advertises the module RX block size; writes use min(this ceiling,
# advertised RX block), so a 516 B block uses 512 B payloads and older
# firmware with a smaller block stays inside its advertised limit.
WRITE_CHUNK_MAX = 512
# Largest READ drain. The module has two TX ping-pong buffers and reports
# both in txAvail; with 512 B blocks that is 1024 B staged, so the automatic
# chunk is min(READ_CHUNK_MAX, 2 * tx_block_bytes).
READ_CHUNK_MAX = 1024
# Pause while the module stages the next READ block (1 ms matches the
# direct-file bench; the old 10 ms poll was most of the read overhead).
READ_POLL_MS = 1
# Pause after a write NACK while both RX blocks are still draining.
FLOW_POLL_MS = 1
# position() refreshes its cached cursor with TELL after this idle gap (ms).
POSITION_IDLE_MS = 5000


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
    WRONG_MODE = 11   # cached capability mode does not permit this operation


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
        self.pin_name_scheme = PIN_NAME_SCHEME_PA6_PA7
        if not advertised:
            if self.expansion_pin_count == 6:
                self.pin_valid_modes = _PIN_MODE_MASKS_SIX
            else:
                self.pin_valid_modes = (0, 0, 0, 0, 0, 0)
        else:
            self.pin_valid_modes = raw

    def pin_names(self):
        """Pin names in PIN_MODE_READ wire order (six slots)."""
        return _PIN_MODE_NAMES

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


def _le64(b, off):
    return (_le32(b, off) | (_le32(b, off + 4) << 32))


# Pin mapping tables (mirror the CircuitPython/Qwiic ports).
_PIN_IDS = (PIN_PA0, PIN_PA1, PIN_PA4, PIN_PA5, PIN_PA6, PIN_PA7)
# Wire order of the 6-byte CMD_PIN_MODE_READ (0x1E) answer.
_PIN_MODE_READ_ORDER = (PIN_PA5, PIN_PA6, PIN_PA7, PIN_PA0, PIN_PA1,
                        PIN_PA4)
_PIN_MODE_NAMES = ("PA5", "PA6", "PA7", "PA0", "PA1", "PA4")
_PIN_MODE_LABELS = ("DIGITAL_OUTPUT", "PWM_OUTPUT", "DIGITAL_INPUT",
                    "INPUT_PULLUP", "ANALOG_INPUT")
_PIN_ABSENT = 0xFF
# Valid-mode masks for the six-pin layout and the permissive baseline used
# when the module does not implement CAPABILITIES.
_PIN_MODE_MASKS_SIX = (0x1F, 0x1D, 0x1D, 0x0D, 0x0F, 0x1F)
_PIN_MODE_MASKS_BASELINE = (0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F)
# Pins the bit-bang engine can drive: IDs 5, 2 and 3 (PA5, PA6, PA7).
_BITBANG_PINS = frozenset((PIN_PA5, PIN_PA6, PIN_PA7))

_PIN_MODE_CMD = {
    PIN_PA5: CMD_PA5_SET_MODE,
    PIN_PA6: CMD_PA6_SET_MODE,
    PIN_PA7: CMD_PA7_SET_MODE,
    PIN_PA0: CMD_PA0_SET_MODE,
    PIN_PA1: CMD_PA1_SET_MODE,
    PIN_PA4: CMD_PA4_SET_MODE,
}
_PIN_CONTROL_CMD = {
    PIN_PA5: CMD_PA5_CONTROL,
    PIN_PA6: CMD_PA6_CONTROL,
    PIN_PA7: CMD_PA7_CONTROL,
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

    def __init__(self, i2c, address=DEFAULT_ADDRESS, poll_ms=10,
                 flow_poll_ms=FLOW_POLL_MS):
        self.i2c = i2c
        self.address = address
        self.poll_ms = poll_ms
        self.flow_poll_ms = flow_poll_ms
        self.last_error = MicroSDExpError.OK
        self._write_chunk = CHUNK
        self._write_chunk_user = False
        self._read_chunk_user = False
        self._wbuf = None
        self._wbuf_mv = None
        self._rbuf = None
        self._rbuf_mv = None
        self._caps = None
        self._caps_ok = False
        self._sector_count_cache = None
        self._file_open = False
        self._base_written = 0
        self._written = 0
        self._read_started = False
        self._read_only = False
        self._can_read = False
        # Cursor cache: advisory only, the module is authoritative.
        self._cursor = 0
        self._cursor_valid = False
        self._cursor_ms = 0
        # None = undetermined, True = use readfrom_mem (hardware I2C path),
        # False = use explicit writeto(stop=False)+readfrom (SoftI2C path).
        self._mem_reads = None
        # Async (non-blocking) file API state.
        self._async_pending = False
        self._append_mode = False
        self._append_path = ""
        # Bytes requested per READ drain (raised on capability query).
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
                into = getattr(self.i2c, "readfrom_mem_into", None)
                if into is not None:
                    buf = self._rbuf
                    if buf is None or len(buf) < n:
                        buf = bytearray(n)
                        self._rbuf = buf
                        self._rbuf_mv = memoryview(buf)
                    into(self.address, cmd, self._rbuf_mv[:n], addrsize=8)
                    self._mem_reads = True
                    self.last_error = MicroSDExpError.OK
                    return bytes(self._rbuf_mv[:n])
                data = self.i2c.readfrom_mem(self.address, cmd, n, addrsize=8)
                self._mem_reads = True
                self.last_error = MicroSDExpError.OK
                if len(data) == n:
                    return data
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
        if not self._write_chunk_user:
            block = getattr(self._caps, "rx_block_bytes", 0)
            if block:
                self._write_chunk = min(WRITE_CHUNK_MAX, block)
        if not self._read_chunk_user:
            txb = getattr(self._caps, "tx_block_bytes", 0)
            if txb:
                self._read_chunk = min(READ_CHUNK_MAX, txb * 2)
        self._sector_count_cache = None  # refresh geometry after mode/reboot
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
        return _PIN_MODE_NAMES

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
        """True if a bitmap-B bit is set, by its own wire bit number.

        supports_b(1 << 8) is EXFAT and supports_b(1 << 10) is NEO_LOOP - no
        1<<16 offset, which is what supports() applies to reach bitmap B.
        Masks at or above 1<<16 are rejected (False), so a shifted supports()
        constant cannot silently test a reserved bitmap-B bit.
        """
        if not self._caps_ok and not self._query_capabilities():
            return False
        if bit >= 0x10000:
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
        self._cursor = 0
        self._cursor_valid = False
        self._caps_ok = False     # a power cycle invalidates the cache
        self._sector_count_cache = None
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
                return st.error if st.error else ST_ERR_CARD
            if st.op_done != done_before and st.state in _OP_DONE_STATES:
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
        self._read_only = False
        self._can_read = False
        self._written = 0
        self._base_written = 0
        self._append_path = ""
        # The cursor cache is kept: CLOSE and idle auto-close preserve the
        # module cursor. Operations that reset it update the cache explicitly.

    def _reject_pending_async(self):
        """Refuse a synchronous call while an async operation is pending."""
        if self._async_pending:
            self.last_error = MicroSDExpError.INVALID
            return True
        return False

    def _module_error(self, code):
        """Map a STATUS.error byte to the public MicroSDExpError code."""
        if code == ST_ERR_NO_FILE:
            return MicroSDExpError.NO_FILE
        if code == ST_ERR_OPEN:
            return MicroSDExpError.OPEN_FAIL
        if code == ST_ERR_QUEUE:
            return MicroSDExpError.QUEUE_FULL
        if code == ST_ERR_INVALID:
            return MicroSDExpError.INVALID
        if code == ST_ERR_OVERFLOW:
            return MicroSDExpError.OVERFLOW
        return MicroSDExpError.CARD_ERR

    def _feature_ready(self, bit):
        """True when the cached frame advertises the optional command bit."""
        caps = self._ensure_caps()
        if caps is None or not (caps.features_a & bit):
            self.last_error = MicroSDExpError.UNSUPPORTED
            return False
        return True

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
    def _barrier_close_flush(self):
        done_before = self._op_done_before()
        if done_before is None:
            return False
        if not self._write(CMD_CLOSE_FLUSH, None, True):
            return False
        return self._wait_op(done_before) == 0

    def _open_via_cmd(self, cmd, path):
        if self._reject_pending_async():
            return False
        self._reset_file_state()
        payload = self._path_bytes(path)
        if payload is None:
            return False
        for _attempt in range(6):
            self._barrier_close_flush()
            before = self.read_status()
            if before is None:
                time.sleep_ms(200)
                continue
            if not self._write(cmd, payload, True):
                time.sleep_ms(200)
                continue
            err = self._wait_op(before.op_done)
            if err == 0:
                st2 = self.read_status()
                self._base_written = st2.result if st2 is not None else before.result
                self._file_open = True
                self._read_started = False
                self._read_only = (cmd == CMD_OPEN_READ)
                self._can_read = cmd in (CMD_OPEN_READ, CMD_OPEN_RDWR)
                self._written = 0
                if cmd == CMD_OPEN_RDWR:
                    # Same path resumes from the preserved cursor, a different
                    # path starts at 0: query TELL when the caller asks.
                    self._cursor_valid = False
                else:
                    self._cursor = 0
                    self._cursor_valid = True
                    self._cursor_ms = time.ticks_ms()
                self.last_error = MicroSDExpError.OK
                return True
            self.last_error = (MicroSDExpError.TIMEOUT if err == -1
                               else MicroSDExpError.OPEN_FAIL)
            time.sleep_ms(200)
        self._reset_file_state()
        return False

    def open_write(self, path):
        if self._reject_pending_async():
            return False
        if self._reject_raw_mode():
            return False
        return self._open_via_cmd(CMD_OPEN_WRITE, path)

    def open_read(self, path):
        """Open a file for reading; the first read() primes the stream.

        Open completes without sending READ, so seek() may run before the
        first read. A NACKed prime releases the handle with NO_FILE.
        """
        if self._reject_pending_async():
            return False
        if self._reject_raw_mode():
            return False
        return self._open_via_cmd(CMD_OPEN_READ, path)

    def open_read_write(self, path):
        """Open a path read/write without truncating it (OPEN_RDWR, 0x3E).

        A missing file is created. When the path matches the last open file
        the module restores the preserved cursor, clamped to the file size;
        a different path starts at offset 0. The handle accepts both
        ``read()`` and ``write()``; the first ``read()`` primes the stream.
        """
        if self._reject_pending_async():
            return False
        if self._reject_raw_mode():
            return False
        if not self._feature_ready(CAP_FEAT_SEEK):
            return False
        return self._open_via_cmd(CMD_OPEN_RDWR, path)

    def seek(self, offset, origin=SEEK_ORIGIN_START):
        """Move the active file cursor to ``offset`` bytes from the start.

        Only origin 0 (START) is defined. Returns True on completion. The
        module refuses a seek while a read stream is active, while TX data is
        staged and on an append handle with INVALID; a write or read/write
        handle cannot seek past EOF, while a read handle may (the next read
        returns b""). Call ``close()`` or drain the stream before seeking.
        """
        if self._reject_pending_async():
            return False
        if self._reject_raw_mode():
            return False
        if (not isinstance(offset, int) or isinstance(offset, bool)
                or offset < 0 or offset > 0xFFFFFFFFFFFFFFFF):
            self.last_error = MicroSDExpError.INVALID
            return False
        if (not isinstance(origin, int) or isinstance(origin, bool)
                or origin != SEEK_ORIGIN_START):
            self.last_error = MicroSDExpError.INVALID
            return False
        if not self._file_open:
            self.last_error = MicroSDExpError.NO_FILE
            return False
        if self._append_mode:
            self.last_error = MicroSDExpError.INVALID
            return False
        if not self._feature_ready(CAP_FEAT_SEEK):
            return False
        done_before = self._op_done_before()
        if done_before is None:
            return False
        payload = (bytes([(offset >> (8 * i)) & 0xFF for i in range(8)])
                   + bytes([origin]))
        if not self._write(CMD_SEEK, payload, True):
            return False
        err = self._wait_op(done_before)
        if err != 0:
            self.last_error = (MicroSDExpError.TIMEOUT if err == -1
                               else self._module_error(err))
            return False
        # The module accepted the seek, so no read stream is active any more.
        self._read_started = False
        self._cursor = offset
        self._cursor_valid = True
        self._cursor_ms = time.ticks_ms()
        self.last_error = MicroSDExpError.OK
        return True

    def tell(self):
        """Cursor position in bytes from TELL (0x3D), or None on error.

        Always queries the module; the answer is valid with no file open (the
        last cursor). The cursor includes read-ahead bytes staged in the TX
        buffers, so it can be ahead of bytes the host has drained.
        """
        if self._reject_raw_mode():
            return None
        if not self._feature_ready(CAP_FEAT_TELL):
            return None
        b = self._read(CMD_TELL, 8)
        if b is None or len(b) != 8:
            self.last_error = (MicroSDExpError.INVALID if b is not None
                               else MicroSDExpError.NO_MODULE)
            return None
        cursor = _le64(b, 0)
        self._cursor = cursor
        self._cursor_valid = True
        self._cursor_ms = time.ticks_ms()
        self.last_error = MicroSDExpError.OK
        return cursor

    def position(self):
        """Cached cursor position; refresh with TELL when stale or unknown.

        The cache stays valid for 5 s of idle time and is refreshed on demand
        after that gap. Returns the last known value if the refresh fails.
        """
        now = time.ticks_ms()
        if self._cursor_valid and time.ticks_diff(now, self._cursor_ms) <= POSITION_IDLE_MS:
            return self._cursor
        cursor = self.tell()
        if cursor is not None:
            return cursor
        return self._cursor

    def write(self, data):
        if not data:
            return 0
        if not self._file_open:
            self.last_error = MicroSDExpError.NO_FILE
            return 0
        if self._read_only or self._read_started:
            self.last_error = MicroSDExpError.INVALID  # read handle is write-only
            return 0
        if not isinstance(data, bytes):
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
        sent = self._push_write_bytes(data, 0, len(data))
        self._written += sent
        if sent and self._cursor_valid:
            self._cursor += sent
            self._cursor_ms = time.ticks_ms()
        if sent == len(data) and self._last_error_value != MicroSDExpError.OK:
            self._last_error_value = MicroSDExpError.OK
        return sent

    def _push_write_bytes(self, data, off, count):
        """ACK-paced write: push full chunks; on NACK check STATUS and retry."""
        sent = 0
        fails = 0
        stall = 0
        hz = self.bus_hz()
        max_fails = 1200 if 0 < hz < 50000 else 400
        i2c = self.i2c
        addr = self.address
        buf = self._wbuf
        if buf is None:
            buf = bytearray(WRITE_CHUNK_MAX + 1)
            self._wbuf = buf
            self._wbuf_mv = memoryview(buf)
            mv = self._wbuf_mv
        else:
            mv = self._wbuf_mv
        dmv = memoryview(data)
        while sent < count:
            n = self._write_chunk
            if n > count - sent:
                n = count - sent
            n1 = n + 1
            buf[0] = CMD_WRITE
            if n:
                buf[1:n1] = dmv[off + sent:off + sent + n]
            try:
                i2c.writeto(addr, mv[:n1], True)
                sent += n
                fails = 0
                stall = 0
                continue
            except OSError:
                self.last_error = MicroSDExpError.NO_MODULE
            fails += 1
            if fails > max_fails:
                self.last_error = MicroSDExpError.TIMEOUT
                return sent
            st = self.read_status()
            if st is not None:
                if st.state == ST_ERROR:
                    self.last_error = MicroSDExpError.CARD_ERR
                    return sent
                if st.rx_free > 0:
                    if sent == 0 and n > CHUNK and st.rx_free >= n:
                        stall += 1
                        if stall >= 4:
                            self._write_chunk = max(CHUNK, n // 2)
                            stall = 0
                    else:
                        stall = 0
                    continue
            time.sleep_ms(self.flow_poll_ms)
        return sent

    def _prime_read(self):
        """Prime the read stream; on NACK release and report NO_FILE."""
        if self._read_started:
            return True
        if not self._write(CMD_READ, None, True):
            self._write(CMD_CLOSE_FLUSH, None, True)
            self._reset_file_state()
            self.last_error = MicroSDExpError.NO_FILE
            return False
        self._read_started = True
        self._cursor_valid = False  # prefetch advances the module cursor
        return True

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
        if not self._prime_read():
            return b""
        out = None
        total = 0
        failed = False
        deadline = 0
        first = True
        read_limit_ms = self.scale_timeout(OP_TIMEOUT_MS)
        chunk_max = self._read_chunk
        i2c = self.i2c
        addr = self.address
        use_mem = self._mem_reads is not False
        into = getattr(i2c, "readfrom_mem_into", None) if use_mem else None
        rmv = self._rbuf_mv
        while total < n:
            if not first:
                if deadline == 0:
                    deadline = time.ticks_ms() + read_limit_ms
                elif time.ticks_diff(deadline, time.ticks_ms()) <= 0:
                    break
            first = False
            if use_mem:
                try:
                    b = i2c.readfrom_mem(addr, CMD_STATUS, 12, addrsize=8)
                except (AttributeError, TypeError):
                    self._mem_reads = False
                    use_mem = False
                    into = None
                    b = self._read(CMD_STATUS, 12)
                except OSError:
                    b = self._read(CMD_STATUS, 12)
            else:
                b = self._read(CMD_STATUS, 12)
            if b is None or len(b) != 12:
                time.sleep_ms(self.poll_ms)
                continue
            state = b[1]
            if state == ST_ERROR:
                self.last_error = MicroSDExpError.CARD_ERR
                self._reset_file_state()
                failed = True
                break
            tx_avail = b[6] | (b[7] << 8)
            want = n - total
            if want > tx_avail:
                want = tx_avail
            if want > chunk_max:
                want = chunk_max
            if want <= 0:
                if state == ST_COMPLETE:
                    break
                time.sleep_ms(READ_POLL_MS)
                continue
            if use_mem and into is not None:
                buf = self._rbuf
                if buf is None or len(buf) < want:
                    buf = bytearray(want)
                    self._rbuf = buf
                    rmv = memoryview(buf)
                    self._rbuf_mv = rmv
                try:
                    into(addr, CMD_READ, rmv[:want], addrsize=8)
                    chunk = bytes(rmv[:want])
                except (AttributeError, TypeError):
                    into = None
                    chunk = self._read(CMD_READ, want)
                except OSError:
                    chunk = self._read(CMD_READ, want)
            else:
                chunk = self._read(CMD_READ, want)
            if chunk is None or not chunk:
                failed = True
                break
            chunk_len = len(chunk)
            total += chunk_len
            if out is None:
                if total >= n:
                    if self._last_error_value != MicroSDExpError.OK:
                        self._last_error_value = MicroSDExpError.OK
                    return chunk
                out = bytearray(chunk)
            else:
                out += chunk
        if out is None:
            return b""
        if not failed and self._last_error_value != MicroSDExpError.OK:
            self._last_error_value = MicroSDExpError.OK
        return bytes(out)

    def sync(self):
        """Wait for committed bytes without closing.

        Returns ``True`` when committed. With a writable streaming handle and
        zero bytes written in this session, a latched error is kept and
        ``True`` is returned without polling. While an async operation is
        pending, returns ``False`` with ``INVALID`` and sends no transaction.
        """
        if self._reject_pending_async():
            return False
        if (self._file_open and not self._append_mode and not self._read_only
                and not self._read_started and self._written == 0
                and self.last_error != MicroSDExpError.OK):
            return True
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
        if self._reject_pending_async():
            return False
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
        self._sector_count_cache = None
        ok = self._write(CMD_REBOOT, None, True)
        self._reset_file_state()
        self._cursor = 0
        self._cursor_valid = False
        self.last_error = MicroSDExpError.OK if ok else MicroSDExpError.NO_MODULE
        return ok

    # ---- storage mode and raw block device (firmware 0x50/0x51/0x53) ----
    def _raw_ready(self, feature_bit):
        """True only in raw mode, with the raw feature bit advertised and no
        host file/async session occupying the single slot."""
        caps = self.capabilities()
        if caps is None:
            return False
        if caps.current_storage_mode != 1:
            self.last_error = MicroSDExpError.WRONG_MODE
            return False
        if not (caps.features_a & feature_bit):
            self.last_error = MicroSDExpError.UNSUPPORTED
            return False
        if self._file_open or self._async_pending:
            self.last_error = MicroSDExpError.INVALID
            return False
        return True

    def _raw_sector_count(self):
        if self._sector_count_cache:
            return self._sector_count_cache
        ci = self.card_info()
        if ci is None or ci.sector_count == 0:
            self.last_error = MicroSDExpError.CARD_ERR
            return 0
        self._sector_count_cache = ci.sector_count
        return self._sector_count_cache

    def _wait_raw_op(self, done_before, timeout_ms=None):
        """Return 0 on success, the firmware STATUS error code, or -1 on
        timeout/STATUS failure."""
        if timeout_ms is None:
            timeout_ms = self.scale_timeout(OP_TIMEOUT_MS)
        start = time.ticks_ms()
        while time.ticks_diff(time.ticks_ms(), start) < timeout_ms:
            st = self.read_status()
            if st is None:
                time.sleep_ms(self.poll_ms)
                continue
            if st.op_done != done_before and st.state in _OP_DONE_STATES:
                return st.error if st.error else 0
            if st.state == ST_ERROR:
                return st.error if st.error else ST_ERR_INVALID
            time.sleep_ms(self.poll_ms)
        return -1

    def _map_raw_error(self, err):
        if err == -1:
            self.last_error = MicroSDExpError.TIMEOUT
        elif err == ST_ERR_INVALID:
            self.last_error = MicroSDExpError.INVALID
        else:
            self.last_error = MicroSDExpError.CARD_ERR

    def set_block_mode(self, mode):
        """Persist file (0) or raw block (1) mode via 0x53 and refresh caps.

        The firmware flushes/closes an open file, writes EEPROM slot 7 with a
        bounded wait and reboots only on success. The driver waits for the
        rebooted module, then refreshes the cached capability frame. When the
        module already reports the requested mode, the call is a no-op and
        leaves an open file open. While raw mode is active the module file API
        is disabled and the host owns the card; only one side owns the
        filesystem at a time. Switch back to file mode only after unmounting
        and syncing any host filesystem, or when none was mounted.
        """
        if (not isinstance(mode, int) or isinstance(mode, bool)
                or mode not in (0, 1)):
            self.last_error = MicroSDExpError.INVALID
            return False
        caps = self.capabilities()
        if caps is None:
            return False
        if not (caps.features_a & CAP_FEAT_BLOCK_MODE) or not (
                caps.features_b & CAP_FEAT_BLOCK_MODE_PERSIST):
            self.last_error = MicroSDExpError.UNSUPPORTED
            return False
        if self._reject_pending_async():
            return False
        if caps.current_storage_mode == mode:
            self.last_error = MicroSDExpError.OK
            return True
        if self._file_open:
            if not self.close():
                return False
        if self.read_status() is None:
            self.last_error = MicroSDExpError.NO_MODULE
            return False
        if not self._write(CMD_BLOCK_MODE, bytes((mode,)), True):
            return False
        # The module resets within milliseconds; boot re-reads slot 7 and
        # rebuilds the capability frame before I2C answers again.
        time.sleep_ms(3000)
        deadline = time.ticks_ms() + 12000
        while time.ticks_diff(deadline, time.ticks_ms()) > 0:
            if self._query_capabilities():
                if self._caps.current_storage_mode == mode:
                    self._reset_file_state()
                    self._cursor = 0
                    self._cursor_valid = False
                    self.last_error = MicroSDExpError.OK
                    return True
                self.last_error = MicroSDExpError.CARD_ERR
                return False
            time.sleep_ms(200)
        self.last_error = MicroSDExpError.TIMEOUT
        return False

    set_storage_mode = set_block_mode

    def _raw_lba_bytes(self, lba):
        if (not isinstance(lba, int) or isinstance(lba, bool)
                or not (0 <= lba <= 0xFFFFFFFF)):
            self.last_error = MicroSDExpError.INVALID
            return None
        return bytes((lba & 0xFF, (lba >> 8) & 0xFF,
                      (lba >> 16) & 0xFF, (lba >> 24) & 0xFF))

    def raw_read_sector(self, lba):
        """Read one 512-byte raw sector (raw mode only). Returns bytes or None."""
        lba_bytes = self._raw_lba_bytes(lba)
        if lba_bytes is None:
            return None
        if not self._raw_ready(CAP_FEAT_RAW_READ):
            return None
        sectors = self._raw_sector_count()
        if sectors == 0:
            return None
        if lba >= sectors:
            self.last_error = MicroSDExpError.INVALID
            return None
        done_before = self._op_done_before()
        if done_before is None:
            return None
        if not self._write(CMD_RAW_READ_SECTOR, lba_bytes, True):
            return None
        err = self._wait_raw_op(done_before)
        if err != 0:
            self._map_raw_error(err)
            return None
        out = bytearray()
        deadline = time.ticks_ms() + self.scale_timeout(OP_TIMEOUT_MS)
        while len(out) < RAW_SECTOR_SIZE and time.ticks_diff(deadline, time.ticks_ms()) > 0:
            st = self.read_status()
            if st is None:
                time.sleep_ms(self.poll_ms)
                continue
            if st.state == ST_ERROR:
                self.last_error = MicroSDExpError.CARD_ERR
                return None
            want = min(st.tx_avail, RAW_SECTOR_SIZE - len(out), 128)
            if want <= 0:
                time.sleep_ms(self.poll_ms)
                continue
            chunk = self._read(CMD_READ, want)
            if not chunk:
                break
            out += chunk
        if len(out) != RAW_SECTOR_SIZE:
            self.last_error = MicroSDExpError.TIMEOUT
            return None
        self.last_error = MicroSDExpError.OK
        return bytes(out)

    def raw_write_sector(self, lba, data):
        """Write one 512-byte raw sector (raw mode only). Returns True/False."""
        lba_bytes = self._raw_lba_bytes(lba)
        if lba_bytes is None:
            return False
        if isinstance(data, str):
            self.last_error = MicroSDExpError.INVALID
            return False
        try:
            payload_data = bytes(data)
        except (TypeError, ValueError):
            self.last_error = MicroSDExpError.INVALID
            return False
        if len(payload_data) != RAW_SECTOR_SIZE:
            self.last_error = MicroSDExpError.INVALID
            return False
        if not self._raw_ready(CAP_FEAT_RAW_WRITE):
            return False
        sectors = self._raw_sector_count()
        if sectors == 0:
            return False
        if lba >= sectors:
            self.last_error = MicroSDExpError.INVALID
            return False
        done_before = self._op_done_before()
        if done_before is None:
            return False
        if not self._write(CMD_RAW_WRITE_SECTOR, lba_bytes + payload_data, True):
            return False
        err = self._wait_raw_op(done_before)
        if err != 0:
            self._map_raw_error(err)
            return False
        self.last_error = MicroSDExpError.OK
        return True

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
        """Bytes requested per READ drain, clamped to 1..READ_CHUNK_MAX."""
        if n < 1:
            n = 1
        if n > READ_CHUNK_MAX:
            n = READ_CHUNK_MAX
        self._read_chunk = n
        self._read_chunk_user = True

    def read_chunk_bytes(self):
        return self._read_chunk

    def set_write_chunk_bytes(self, n):
        """Payload bytes per WRITE transaction, clamped to 1..512."""
        if n < 1:
            n = 1
        if n > WRITE_CHUNK_MAX:
            n = WRITE_CHUNK_MAX
        self._write_chunk = n
        self._write_chunk_user = True

    def write_chunk_bytes(self):
        return self._write_chunk

    # ---- paths -----------------------------------------------------------------
    def valid_path(self, path):
        """Length-gate only (the module handles LFN semantics).

        Invalid: None, empty, non-string or overlong (> ``PATH_MAX`` bytes).
        Rejected before any I2C traffic, never truncated.
        """
        return self._path_bytes(path) is not None

    def _legacy_op(self, cmd, path, want_result=False):
        """Legacy op: FILENAME write, cmd write, poll until opDone advances."""
        if self._reject_pending_async():
            return (104, 0)   # local refusal: async operation pending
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

    def _cached_raw_mode(self):
        caps = self._caps if self._caps_ok else None
        return caps is not None and getattr(caps, "current_storage_mode", 0) != 0

    def _reject_raw_mode(self):
        if self._cached_raw_mode():
            self.last_error = MicroSDExpError.WRONG_MODE
            return True
        return False

    # ---- directories -------------------------------------------------------------
    def mkdir(self, path):
        if self._reject_raw_mode():
            return False
        if not self._guard_single_handle() or not self.valid_path(path):
            return False
        return self._legacy_op(CMD_MAKE_DIR, path)[0] == 0

    def rmdir(self, path):
        if self._reject_raw_mode():
            return False
        if not self._guard_single_handle() or not self.valid_path(path):
            return False
        return self._legacy_op(CMD_REMOVE_DIR, path)[0] == 0

    def remove(self, path):
        if self._reject_raw_mode():
            return False
        if not self._guard_single_handle() or not self.valid_path(path):
            return False
        return self._legacy_op(CMD_REMOVE_FILE, path)[0] == 0

    def _reject_metadata_query_during_write(self):
        """Refuse metadata queries while a writable stream owns the latch."""
        if (self._file_open and not self._append_mode
                and not self._read_only
                and not (self._read_started and self._written == 0)):
            self.last_error = MicroSDExpError.INVALID
            return True
        return False

    def exists_checked(self, path):
        """Return (ok, exists). ok is False on I2C/card/path error."""
        if self._reject_metadata_query_during_write():
            return (False, False)
        if self._reject_raw_mode():
            return (False, False)
        if not self.valid_path(path):
            return (False, False)
        err, res = self._legacy_op(CMD_FILE_EXISTS, path, want_result=True)
        return (err == 0, err == 0 and res == 1)

    def exists(self, path):
        """True if the path exists; False on error (check last_ok)."""
        return self.exists_checked(path)[1]

    def file_size_checked(self, path):
        """Return (ok, size_bytes); ok distinguishes 0 bytes from an error."""
        if self._reject_metadata_query_during_write():
            return (False, 0)
        if self._reject_raw_mode():
            return (False, 0)
        if not self.valid_path(path):
            return (False, 0)
        err, res = self._legacy_op(CMD_FILE_SIZE, path, want_result=True)
        return (err == 0, res if err == 0 else 0)

    def file_size(self, path):
        """Size in bytes; 0 on not-found or error (check last_ok)."""
        return self.file_size_checked(path)[1]

    def file_size64_checked(self, path):
        """Return (ok, size_bytes) from FILE_SIZE64 (0x3F).

        The 64-bit size is authoritative and reports exFAT files at or above
        4 GiB. A missing file returns size 0 like FILE_SIZE (0x05); ``ok``
        distinguishes that from a bus or protocol error. The file does not
        need to be open.
        """
        if self._reject_metadata_query_during_write():
            return (False, 0)
        if self._reject_raw_mode():
            return (False, 0)
        if self._reject_pending_async():
            return (False, 0)
        payload = self._path_bytes(path)
        if payload is None:
            return (False, 0)
        if not self._feature_ready(CAP_FEAT_SEEK):
            return (False, 0)
        done_before = self._op_done_before()
        if done_before is None:
            return (False, 0)
        if not self._write(CMD_FILE_SIZE64, payload, True):
            return (False, 0)
        err = self._wait_op(done_before)
        if err != 0:
            self.last_error = (MicroSDExpError.TIMEOUT if err == -1
                               else self._module_error(err))
            return (False, 0)
        b = self._read(CMD_FILE_SIZE64, 8)
        if b is None or len(b) != 8:
            self.last_error = (MicroSDExpError.INVALID if b is not None
                               else MicroSDExpError.NO_MODULE)
            return (False, 0)
        self.last_error = MicroSDExpError.OK
        return (True, _le64(b, 0))

    def file_size64(self, path):
        """64-bit size in bytes; 0 on not-found or error (check last_ok)."""
        return self.file_size64_checked(path)[1]

    def is_directory_checked(self, path):
        """Return (ok, is_directory). ok is False on error."""
        if self._reject_metadata_query_during_write():
            return (False, False)
        if self._reject_raw_mode():
            return (False, False)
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
        if self._reject_raw_mode():
            return []
        if self._reject_pending_async():
            return []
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
        self._sector_count_cache = None
        out.sector_count = _le32(b, 4)
        if out.sector_count:
            self._sector_count_cache = out.sector_count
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
        if self._reject_pending_async():
            return False
        if self._reject_raw_mode():
            return False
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
        self._cursor = 0
        self._cursor_valid = True
        self._cursor_ms = time.ticks_ms()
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
        PA1 and PA4. PA6, PA7 and PA0 have no PWM.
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

        ID 5 is PA5; IDs 2 and 3 are PA6 and PA7. This only selects the pin;
        set its direction with set_pin_mode(). A pin the engine cannot drive is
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
        if self._reject_raw_mode():
            return False
        if self._async_pending:
            self.last_error = MicroSDExpError.INVALID
            return False
        if not self.valid_path(path):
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
        self._read_only = (kind == OP_OPEN_READ)
        self._can_read = kind == OP_OPEN_READ
        if kind == OP_OPEN_WRITE:
            self._cursor = 0
            self._cursor_valid = True
            self._cursor_ms = time.ticks_ms()
        else:
            self._cursor_valid = False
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
        if self._reject_raw_mode():
            return False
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
        if self._reject_raw_mode():
            return False
        if self._async_pending:
            return False
        payload = None
        if path:
            payload = self._path_bytes(path)
            if payload is None:
                return False
        before = self.read_status()
        if before is None:
            self.last_error = MicroSDExpError.NO_MODULE
            return False
        if path and not self._write(CMD_FILENAME, payload):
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
        pending, so the next poll can still see it finish. An OP_OPEN_READ
        completion leaves the read stream unprimed so seek() can run before
        the first read; read() or read_now() primes it, and a NACKed prime
        releases the handle with NO_FILE.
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
            self._cursor = 0
            self._cursor_valid = True
            self._cursor_ms = time.ticks_ms()
        elif op.kind == OP_OPEN_READ:
            # The stream is primed by the first read()/read_now(), not here,
            # so seek() can run between open completion and the first read.
            self._base_written = st.result
            self._read_only = True
            self._can_read = True
            self._read_started = False
            self._cursor = 0
            self._cursor_valid = True
            self._cursor_ms = time.ticks_ms()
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
        if self._read_only or self._read_started:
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
        if self._cursor_valid:
            self._cursor += len(chunk)
            self._cursor_ms = time.ticks_ms()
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
        if (n == 0 or not self._file_open or not self._can_read
                or self._async_pending):
            return b""
        if not self._prime_read():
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
        self._cursor_valid = False
        self.last_error = MicroSDExpError.OK
        return data

    def committed_bytes_checked(self):
        """Return (ok, committed_bytes) from one STATUS read.

        ok is False when the STATUS read fails or is short; last_error is
        NO_MODULE then. Use this form when the count decides durability.
        """
        st = self.read_status()
        if st is None:
            self.last_error = MicroSDExpError.NO_MODULE
            return (False, 0)
        self.last_error = MicroSDExpError.OK
        return (True, st.result)

    def committed_bytes(self):
        """Committed byte count from one STATUS read (0 on I/O error).

        Kept for compatibility; committed_bytes_checked() returns (ok, count)
        so a failed read is not mistaken for zero committed bytes.
        """
        st = self.read_status()
        if st is None:
            self.last_error = MicroSDExpError.NO_MODULE
            return 0
        self.last_error = MicroSDExpError.OK
        return st.result

    # ---- append (legacy 0x04 flow-paced) -----------------------------------------
    def open_append(self, path):
        """Legacy append: each 64 B chunk of write() is one APPEND transaction,
        committed before the next chunk. A multi-chunk write is not a
        transaction."""
        if self._reject_raw_mode():
            return False
        if not self.valid_path(path):
            return False
        self._append_path = path
        self._append_mode = True
        self._file_open = True
        self._read_started = False
        self._read_only = False
        self._can_read = False
        self._cursor_valid = False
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

    def seek(self, offset, origin=0):
        """Move the file cursor; see I2CmicroSD.seek()."""
        if not self._open or self._microSDexp is None:
            return False
        return self._microSDexp.seek(offset, origin)

    def tell(self):
        """Cursor position from TELL, or None on error."""
        if not self._open or self._microSDexp is None:
            return None
        return self._microSDexp.tell()

    def position(self):
        """Cached cursor position (refreshed after an idle gap)."""
        if not self._open or self._microSDexp is None:
            return 0
        return self._microSDexp.position()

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

# ---- Native MicroPython VFS adapter ----------------------------------------
_VFS_ENOENT = 2
_VFS_EIO = 5
_VFS_EINVAL = 22
_VFS_EMFILE = 24
_VFS_EROFS = 30
_VFS_ENOTSUP = 95
_VFS_S_IFDIR = 0x4000
_VFS_S_IFREG = 0x8000


class _VfsFile(_IOBase):
    """File-like object returned by I2CmicroSDVfs.open()."""

    def __init__(self, vfs, inner, path, mode, size=None):
        self._vfs = vfs
        self._inner = inner
        self._path = path
        self._mode = mode
        self._readable = mode in ("r", "rb")
        self._writable = mode in ("w", "wb", "a", "ab")
        self._closed = False
        self._size = size
        self._pos = 0

    @property
    def closed(self):
        return self._closed

    @property
    def name(self):
        return self._path

    @property
    def mode(self):
        return self._mode

    def _check_open(self):
        if self._closed:
            raise OSError(_VFS_EINVAL)

    def readable(self):
        return self._readable and not self._closed

    def writable(self):
        return self._writable and not self._closed

    def read(self, size=-1):
        if self._closed or not self._readable:
            if self._closed:
                self._check_open()
            raise OSError(9)
        if size is not None and size < 0:
            size = -1
        if self._size is not None:
            remaining = self._size - self._pos
            if remaining <= 0:
                return b""
            if size is None or size < 0 or size > remaining:
                size = remaining
        if size == 0:
            return b""
        if size is None or size < 0:
            chunks = []
            while True:
                part = self._inner.read(256)
                if not part:
                    break
                chunks.append(bytes(part))
                self._pos += len(part)
            return b"".join(chunks)
        data = self._inner.read(size)
        if not data:
            # The module auto-closes an open file after about 5 s of bus
            # silence. A read with known bytes remaining must not look like a
            # clean EOF: release the host guard and report an error.
            self._abort_stale_read()
        self._pos += len(data)
        return data

    def _abort_stale_read(self):
        self._closed = True
        try:
            self._inner.close()
        except Exception:
            pass
        finally:
            self._vfs._file_in_use = False
            self._vfs._open_kind = None
        raise OSError(_VFS_EIO)

    def readinto(self, buf):
        data = self.read(len(buf))
        n = len(data)
        buf[:n] = data
        return n

    def write(self, data):
        self._check_open()
        if not self._writable:
            raise OSError(9)
        if isinstance(data, str):
            data = data.encode("utf-8")
        data = bytes(data)
        if not data:
            return 0
        n = self._inner.write(data)
        if n != len(data):
            raise OSError(_VFS_EIO)
        return len(data)

    def flush(self):
        self._check_open()
        if self._writable and self._mode[0] != "a":
            if not self._inner.sync():
                self._closed = True
                try:
                    self._inner.close()
                except Exception:
                    pass
                finally:
                    self._vfs._file_in_use = False
                    self._vfs._open_kind = None
                raise OSError(_VFS_EIO)

    def ioctl(self, op, arg=0):
        # MicroPython stream protocol (io.IOBase): close, flush, poll, buffer.
        if op == 4:  # MP_STREAM_CLOSE
            try:
                self.close()
            except OSError:
                return -1
            return 0
        if op == 1:  # MP_STREAM_FLUSH
            try:
                self.flush()
            except OSError:
                return -1
            return 0
        if op == 3:  # MP_STREAM_POLL
            if self._closed:
                return 0x0020
            mask = 0
            if self._readable:
                mask |= 0x0001
            if self._writable:
                mask |= 0x0004
            return (mask & arg) if arg else mask
        if op == 11:  # MP_STREAM_GET_BUFFER_SIZE
            return 256
        return -1

    def close(self):
        if self._closed:
            return
        self._closed = True
        try:
            ok = self._inner.close()
        finally:
            self._vfs._file_in_use = False
            self._vfs._open_kind = None
        if not ok:
            raise OSError(_VFS_EIO)

    def __enter__(self):
        return self

    def __exit__(self, exc_type, exc_value, traceback):
        self.close()
        return False


class I2CmicroSDVfs:
    """VFS-style wrapper around an I2CmicroSD in file mode.

    Pass an instance to ``vfs.mount(sd_vfs, "/sd")`` on MicroPython, or call
    its methods directly. The driver must be initialized with ``begin()``.
    """

    def __init__(self, microsd_dev):
        self.dev = microsd_dev
        self._file_in_use = False
        self._open_kind = None
        self._readonly = False

    def mount(self, readonly=False, mkfs=False):
        if mkfs:
            raise OSError(_VFS_ENOTSUP)
        if self._file_in_use:
            raise OSError(_VFS_EMFILE)
        self._check_file_mode()
        self._readonly = bool(readonly)
        return None

    def umount(self):
        if self._file_in_use or getattr(self.dev, "file_open", False):
            try:
                self.dev.close()
            finally:
                self._file_in_use = False
                self._open_kind = None

    def _check_file_mode(self):
        caps = getattr(self.dev, "_caps", None)
        if caps is not None and getattr(caps, "current_storage_mode", 0) != 0:
            raise OSError(_VFS_EINVAL)

    def _norm(self, path):
        if path is None:
            raise OSError(_VFS_EINVAL)
        if isinstance(path, bytes):
            path = path.decode("utf-8")
        if not isinstance(path, str):
            raise OSError(_VFS_EINVAL)
        p = path.replace("\\", "/")
        while "//" in p:
            p = p.replace("//", "/")
        if not p.startswith("/"):
            p = "/" + p
        if len(p) > 1 and p.endswith("/"):
            p = p[:-1]
        return p

    def _parse_mode(self, mode):
        if not isinstance(mode, str):
            raise OSError(_VFS_EINVAL)
        m = mode.lower()
        if m not in ("r", "rb", "w", "wb", "a", "ab"):
            raise OSError(_VFS_EINVAL)
        if self._readonly and m not in ("r", "rb"):
            raise OSError(_VFS_EROFS)
        return m

    def open(self, path, mode="r"):
        m = self._parse_mode(mode)
        if (self._file_in_use or getattr(self.dev, "file_open", False)
                or getattr(self.dev, "_async_pending", False)):
            raise OSError(_VFS_EMFILE)
        self._check_file_mode()
        p = self._norm(path)
        read_size = None
        if m[0] == "r" and p != "/":
            ok, exists = self.dev.exists_checked(p)
            if not ok:
                self._raise_io_error()
            if not exists:
                raise OSError(_VFS_ENOENT)
            ok, read_size = self.dev.file_size_checked(p)
            if not ok:
                self._raise_io_error()
        if m[0] == "r":
            inner = self.dev.open_read(p)
        elif m[0] == "w":
            inner = self.dev.open_write(p)
        else:
            inner = self.dev.open_append(p)
        if not inner:
            if m[0] == "r":
                raise OSError(_VFS_ENOENT)
            self._raise_io_error()
        self._file_in_use = True
        self._open_kind = m[0]
        return _VfsFile(self, self.dev, p, m, read_size)

    def ilistdir(self, path="/"):
        p = self._norm(path)
        self._check_file_mode()
        for entry in self.dev.list_dir(p):
            ftype = _VFS_S_IFDIR if entry.is_dir else _VFS_S_IFREG
            yield (entry.name, ftype, 0, 0 if entry.is_dir else entry.size)

    def listdir(self, path="/"):
        return [entry[0] for entry in self.ilistdir(path)]

    def stat(self, path="/"):
        p = self._norm(path)
        self._check_file_mode()
        if p == "/":
            return (_VFS_S_IFDIR, 0, 0, 1, 0, 0, 0, 0, 0, 0)
        ok, exists = self.dev.exists_checked(p)
        if not ok:
            raise OSError(_VFS_EIO, "exists query failed")
        if not exists:
            raise OSError(_VFS_ENOENT)
        ok, is_dir = self.dev.is_directory_checked(p)
        if not ok:
            raise OSError(_VFS_EIO, "directory query failed")
        size = 0
        if not is_dir:
            ok, size = self.dev.file_size_checked(p)
            if not ok:
                raise OSError(_VFS_EIO, "size query failed")
        mode = _VFS_S_IFDIR if is_dir else _VFS_S_IFREG
        return (mode, 0, 0, 1, 0, 0, size, 0, 0, 0)

    def statvfs(self, path="/"):
        self._check_file_mode()
        info = self.dev.card_info()
        if info is None or not getattr(info, "mounted", 0):
            raise OSError(_VFS_EIO)
        sector_count = int(getattr(info, "sector_count", 0) or 0)
        free_clusters = int(getattr(info, "free_clusters", 0) or 0)
        cluster_count = int(getattr(info, "cluster_count", 0) or 0)
        bsize = 512
        blocks = sector_count
        bfree = 0
        if sector_count > 0 and cluster_count > 0 and free_clusters > 0:
            cluster_bytes = (((sector_count * bsize) // cluster_count + 256) // 512) * 512
            if cluster_bytes < bsize:
                cluster_bytes = bsize
            bfree = free_clusters * (cluster_bytes // bsize)
        namemax = 255
        try:
            caps = self.dev.capabilities()
        except Exception:
            caps = None
        if caps is not None and getattr(caps, "max_file_name", 0) > 0:
            namemax = caps.max_file_name
        return (bsize, bsize, blocks, bfree, bfree, 0, 0, 0, 0, namemax)

    def mkdir(self, path):
        p = self._norm(path)
        self._check_file_mode()
        if not self.dev.mkdir(p):
            self._raise_io_error()
        return None

    def remove(self, path):
        p = self._norm(path)
        self._check_file_mode()
        if not self.dev.remove(p):
            self._raise_io_error()
        return None

    def rmdir(self, path):
        p = self._norm(path)
        self._check_file_mode()
        if not self.dev.rmdir(p):
            self._raise_io_error()
        return None

    def rename(self, old_path, new_path):
        raise OSError(_VFS_ENOTSUP)

    def sync(self):
        self._check_file_mode()
        if self._open_kind == "w" and getattr(self.dev, "file_open", False):
            if not self.dev.sync():
                self._raise_io_error()
        return None

    def ioctl(self, op, arg=0):
        if op == 1:
            self._check_file_mode()
            return 0
        if op == 2:
            self.umount()
            return 0
        if op == 3:
            self.sync()
            return 0
        raise OSError(_VFS_ENOTSUP)

    def _raise_io_error(self):
        err = getattr(self.dev, "last_error", None)
        if err in (MicroSDExpError.INVALID, MicroSDExpError.WRONG_MODE):
            raise OSError(_VFS_EINVAL)
        if err == MicroSDExpError.NO_CARD:
            raise OSError(_VFS_ENOENT)
        raise OSError(_VFS_EIO)


class I2CSDBlockDev:
    """MicroPython block device over the module's raw sector interface.

    Use with ``vfs.VfsLfs2`` or ``os.VfsFat`` in raw storage mode. The device
    is a full-card window by default; pass ``start_block`` and ``block_count``
    to expose a bounded partition/scratch window. Every call is gated on the
    cached capability mode (1), the raw feature bits and LBA bounds. While raw
    mode is active the module file API is disabled and the host owns the card;
    only one side owns the filesystem at a time. Unmount and sync a host
    filesystem before calling ``set_block_mode(0)``.
    """

    def __init__(self, microsd_dev, start_block=0, block_count=None):
        if (not isinstance(start_block, int) or isinstance(start_block, bool)
                or start_block < 0 or start_block > 0xFFFFFFFF):
            raise ValueError("invalid start_block")
        if block_count is not None:
            if (not isinstance(block_count, int) or isinstance(block_count, bool)
                    or block_count <= 0):
                raise ValueError("invalid block_count")
        self.dev = microsd_dev
        self.start_block = start_block
        self._window_blocks = block_count
        self._cached_total = None

    def _total_blocks(self):
        if self._window_blocks is not None:
            return self._window_blocks
        if self._cached_total is None:
            ci = self.dev.card_info()
            if ci is None or ci.sector_count == 0:
                self._cached_total = 0
            else:
                self._cached_total = ci.sector_count
        return self._cached_total

    def _check(self, block_num, offset, length, need_bit):
        if (not isinstance(block_num, int) or isinstance(block_num, bool)
                or block_num < 0 or not isinstance(offset, int)
                or isinstance(offset, bool) or offset < 0):
            self.dev.last_error = MicroSDExpError.INVALID
            return False
        if not self.dev._raw_ready(need_bit):
            return False
        total = self._total_blocks()
        if total == 0:
            return False
        if length == 0:
            return True
        first = block_num + offset // RAW_SECTOR_SIZE
        last = block_num + (offset + length - 1) // RAW_SECTOR_SIZE
        if first < 0 or last >= total:
            self.dev.last_error = MicroSDExpError.INVALID
            return False
        return True

    def readblocks(self, block_num, buf, offset=0):
        """Simple (block_num, buf) and extended (block_num, buf, offset)."""
        length = len(buf)
        if not self._check(block_num, offset, length, CAP_FEAT_RAW_READ):
            return -22
        if length == 0:
            return None
        pos = 0
        while pos < length:
            abs_pos = offset + pos
            block_idx = block_num + abs_pos // RAW_SECTOR_SIZE
            sector_off = abs_pos % RAW_SECTOR_SIZE
            chunk = min(RAW_SECTOR_SIZE - sector_off, length - pos)
            sector = self.dev.raw_read_sector(self.start_block + block_idx)
            if sector is None:
                return -5
            buf[pos:pos + chunk] = sector[sector_off:sector_off + chunk]
            pos += chunk
        return None

    def writeblocks(self, block_num, buf, offset=None):
        """Simple (block_num, buf) and extended (block_num, buf, offset)."""
        length = len(buf)
        if offset is None:
            if length % RAW_SECTOR_SIZE != 0:
                self.dev.last_error = MicroSDExpError.INVALID
                return -22
            offset = 0
        if not self._check(block_num, offset, length, CAP_FEAT_RAW_WRITE):
            return -22
        if length == 0:
            return None
        pos = 0
        while pos < length:
            abs_pos = offset + pos
            block_idx = block_num + abs_pos // RAW_SECTOR_SIZE
            sector_off = abs_pos % RAW_SECTOR_SIZE
            chunk = min(RAW_SECTOR_SIZE - sector_off, length - pos)
            if sector_off == 0 and chunk == RAW_SECTOR_SIZE:
                sector = bytes(buf[pos:pos + chunk])
            else:
                base = self.dev.raw_read_sector(self.start_block + block_idx)
                if base is None:
                    return -5
                sector = bytearray(base)
                sector[sector_off:sector_off + chunk] = bytes(buf[pos:pos + chunk])
            if not self.dev.raw_write_sector(self.start_block + block_idx, sector):
                return -5
            pos += chunk
        return None

    def ioctl(self, op, arg=0):
        if op in (1, 2):
            # VfsFat/FatFs calls ioctl(1) init and ioctl(2) deinit; a zero
            # return is required or the filesystem reports FR_NOT_READY.
            return 0 if self.dev._raw_ready(CAP_FEAT_RAW_READ) else -1
        if op == 4:
            if not self.dev._raw_ready(CAP_FEAT_RAW_READ):
                return 0
            return self._total_blocks()
        if op == 5:
            if not self.dev._raw_ready(CAP_FEAT_RAW_READ):
                return 0
            return RAW_SECTOR_SIZE
        if op == 6:
            # SD accepts whole-sector overwrite; erase is a documented no-op.
            return 0 if self.dev._raw_ready(CAP_FEAT_RAW_WRITE) else -1
        if op == 3:
            return 0 if self.sync() is None else -1
        return -1

    def sync(self):
        if not self.dev._raw_ready(CAP_FEAT_RAW_WRITE):
            return -1
        st = self.dev.read_status()
        if st is None or st.state == ST_ERROR:
            return -1
        return None
