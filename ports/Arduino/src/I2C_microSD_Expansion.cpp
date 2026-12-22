// I2C_microSD_Expansion.cpp — protocol core for the I²C microSD Expansion
// Arduino host library. Transport: repeated-START reads, self-paced writes,
// CLOSE_FLUSH barrier on open after any gap. Zero heap, fixed buffers,
// LE via shifts. Library never calls Serial — sketch owns output.
#include "I2C_microSD_Expansion.h"

// Exactly one implementation is built for a given configuration: this full
// protocol core, or the reduced Tinyi2cStorage file core in
// I2C_microSD_Expansion_Tiny.cpp. Keeping them in separate translation units
// means the full build carries no tiny-only branches and the tiny build links
// none of this code.
#if !defined(Tinyi2cStorage)

#define I2C_BUS Wire

// One I2C controller, one clock: this is bus state, not module state. begin()
// and configureBus() are the only writers, so timeout scaling in every
// instance always matches the rate the bus is actually running at.
uint32_t I2CmicroSD::_busHz = 0;

#if I2CMICROSD_GLOBAL_STATE
// Legacy shared state (smallest RAM, single-instance builds only). By default
// these live on each I2CmicroSD instance instead — see I2CMICROSD_GLOBAL_STATE.
uint8_t I2CmicroSD::_scratch[I2CMICROSD_SCRATCH_BYTES];
MicroSDExpFile I2CmicroSD::_activeFile;
#endif

// Cheap plausibility check for the CMD_VERSION identification answer; avoids
// string.h. The banner always contains a '.' and a digit (e.g. "v1.0.0"),
// which is enough to reject an unrelated device answering the address probe.
#if !defined(I2CSDMODULE_MINIMAL)
static bool hasVersionToken(const char *s) {
  bool dot = false;
  bool digit = false;
  for (; *s; ++s) {
    if (*s == '.') dot = true;
    if (*s >= '0' && *s <= '9') digit = true;
  }
  return dot && digit;
}
#endif  // !I2CSDMODULE_MINIMAL


I2CmicroSD::I2CmicroSD()
    : _capsOk(false),
      _addr(I2CMICROSD_DEFAULT_ADDRESS),
      _pollMs(I2CMICROSD_POLL_MS),
      _readChunk(I2CMICROSD_READ_CHUNK_BYTES),
      _lastError(MICROSDEXP_OK),
      _fileOpen(false),
      _appendMode(false),
      _readMode(false),
      _readStarted(false),
      _wireBegun(false),
      _wireErrLast(0),
      _baseWritten(0),
      _written(0),
      _lastActiveMs(0),
      _cursorPos(0),
      _cursorValid(false),
      _cursorAtMs(0) {
  for (int i = 0; i < 8; i++) {
    _pinLastMode[i] = 0xFF;  // 0xFF = "unknown"; first real apply is never a no-op
  }
  _activeFile.reset();
}

// The handle is private state: sketches get the pointer from openFile() and
// must not read or write its fields (see src/detail/MicroSDExpFile.h).
void MicroSDExpFile::reset() {
  open_ = 0;
  error_ = 0;
  mode_ = 0;
  len_ = 0;
  owner_ = nullptr;
}

void MicroSDExpFile::bind(I2CmicroSD *owner, uint8_t mode) {
  open_ = 1;
  error_ = 0;
  mode_ = mode;
  len_ = 0;
  owner_ = owner;
}

MicroSDExpFile *I2CmicroSD::activeFile() {
  return &_activeFile;
}

uint8_t I2CmicroSD::address() const {
  return _addr;
}

void I2CmicroSD::setPollInterval(uint16_t ms) {
  _pollMs = ms;
}

void I2CmicroSD::setReadChunkBytes(size_t n) {
  if (n == 0) n = 1;
  if (n > I2CMICROSD_READ_CHUNK_MAX) n = I2CMICROSD_READ_CHUNK_MAX;
  _readChunk = n;
}

size_t I2CmicroSD::readChunkBytes() const {
  return _readChunk;
}

MicroSDExpError I2CmicroSD::lastError() const {
  return _lastError;
}

MicroSDExpError I2CmicroSD::stickyError() const {
  return _lastError.sticky;
}

void I2CmicroSD::clearError() {
  _lastError = MICROSDEXP_OK;
  _lastError.sticky = MICROSDEXP_OK;
}

bool I2CmicroSD::fileOpen() const {
  return _fileOpen;
}

// ---- Transport ----------

// Card commands that cannot succeed without an inserted card.
static bool isCardCommand(uint8_t cmd) {
  return (cmd >= 0x02 && cmd <= 0x0B) ||
         (cmd >= 0x21 && cmd <= 0x25) ||
         cmd == 0x28 || cmd == 0x29 || cmd == 0x30 || cmd == 0x31;
}

bool I2CmicroSD::cardPresentRaw() {
  I2C_BUS.beginTransmission(_addr);
  I2C_BUS.write(MICROSDEXP_CMD_CARD_PRESENT);
  if (I2C_BUS.endTransmission(false) != 0) return true;  // unknown: don't mislabel
  uint8_t present = 0;
  if (receiveBytes(&present, 1) < 1) return true;
  return present != 0;
}

uint8_t I2CmicroSD::sendCmd(uint8_t cmd, const uint8_t *data, size_t len, bool stop) {
  _lastActiveMs = millis();
  I2C_BUS.beginTransmission(_addr);
  I2C_BUS.write(cmd);
  for (size_t i = 0; i < len; i++) {
    I2C_BUS.write(data[i]);
  }
  uint8_t err = I2C_BUS.endTransmission(stop);
  _wireErrLast = err;
  // The module NACKs card commands when no card is inserted. Report that as
  // the dedicated NO_CARD error rather than a generic card/bus error.
  if (err != 0 && cmd != MICROSDEXP_CMD_CARD_PRESENT &&
      isCardCommand(cmd) && !cardPresentRaw()) {
    _lastError = MICROSDEXP_NO_CARD;
  } else {
    _lastError = normalizeWire(err);
  }
  return err;
}

size_t I2CmicroSD::receiveBytes(uint8_t *buf, size_t len) {
  size_t got = I2C_BUS.requestFrom((int)_addr, (int)len);
  // Some cores (notably ESP32) clamp requestFrom() to the Wire receive
  // buffer and return 0 when the ask is larger than bufferSize. Fall back to
  // the always-safe 128 once so a mis-sized host degrades instead of
  // spinning until the read timeout.
  if (got == 0 && len > 128) {
    got = I2C_BUS.requestFrom((int)_addr, 128);
  }
  size_t n = 0;
  while (I2C_BUS.available() && n < len && n < got) {
    buf[n++] = (uint8_t)I2C_BUS.read();
  }
  return n;
}

// Wire error normalization. AVR/Pico/SAMD/esp core codes:
// 0=OK, 1=data too long, 2=NACK address, 3=NACK data, 4=other, 5=bus timeout.
MicroSDExpError I2CmicroSD::normalizeWire(uint8_t wireErr) const {
  switch (wireErr) {
    case 0:
      return MICROSDEXP_OK;
    case 2:
      return MICROSDEXP_NO_MODULE;  // NACK on address
    case 3:
      return MICROSDEXP_INVALID;    // NACK on data (command rejected / no space)
    case 1:
      return MICROSDEXP_OVERFLOW;   // data too long
    case 5:
      return MICROSDEXP_TIMEOUT;    // bus timeout
    case 4:
      return MICROSDEXP_CARD_ERR;   // other bus error
    default:
      return MICROSDEXP_CARD_ERR;
  }
}

static MicroSDExpError opErrorToLocal(int opErr) {
  switch (opErr) {
    case 0: return MICROSDEXP_OK;
    case MICROSDEXP_ERR_NO_FILE: return MICROSDEXP_NO_FILE;
    case MICROSDEXP_ERR_OPEN: return MICROSDEXP_OPEN_FAIL;
    case MICROSDEXP_ERR_CARD: return MICROSDEXP_CARD_ERR;
    case MICROSDEXP_ERR_QUEUE: return MICROSDEXP_QUEUE_FULL;
    case MICROSDEXP_ERR_INVALID: return MICROSDEXP_INVALID;
    case MICROSDEXP_ERR_OVERFLOW: return MICROSDEXP_OVERFLOW;
    default: return MICROSDEXP_CARD_ERR;
  }
}

// Timeout scaling: base x 100000/busHz, but never below base.
// Module processing time (SPI, FAT mount) does not track the I2C clock: at 1 MHz the
// host still waits 15 s fixed. Scale *up* only below 100 kHz; below 50 kHz
// Sm force >=2x base, cap 120 s. busHz is shared, so every instance agrees
// even if another instance reconfigured the controller.
uint32_t I2CmicroSD::scaleTimeout(uint32_t base) const {
  uint32_t busHz = busClockHz();
  if (busHz == 0) return base;
  uint64_t scaled = (uint64_t)base * 100000UL / (uint64_t)busHz;
  if (scaled < (uint64_t)base) scaled = (uint64_t)base;
  if (busHz < 50000UL) {
    uint64_t dbl = (uint64_t)base << 1;
    if (scaled < dbl) scaled = dbl;
  }
  if (scaled > 120000UL) scaled = 120000UL;
  return (uint32_t)scaled;
}

// Best-effort bus recovery. NOT called by begin(): these are I2C general-call
// writes to 0x00, which other slaves may answer and some cores reject outright.
// A real 9-clock + STOP recovery needs direct SDA/SCL pin control that Wire
// cannot express; begin()'s read-only address probe already clears the common
// stuck-bus case. Call this explicitly only when you know the bus is stuck.
void I2CmicroSD::recoverBus() {
  for (uint8_t i = 0; i < 9; i++) {
    I2C_BUS.beginTransmission(0x00);
    I2C_BUS.endTransmission(true);
  }
}

void I2CmicroSD::configureBus(uint32_t clockHz) {
  if (clockHz == 0) return;  // 0 = "leave the bus as it is"
  _busHz = clockHz;
  // TinyWireM has no setClock in v1.1.4 (USI fixed); normal: use it. begin()
  // re-applies this after Wire.begin(), which can reset the divider.
  I2C_BUS.setClock(clockHz);
}

uint32_t I2CmicroSD::busClockHz() {
  return _busHz;
}

bool I2CmicroSD::begin(uint8_t address) {
  return begin(address, 0);
}

bool I2CmicroSD::begin(uint8_t address, uint32_t clockHz) {
  _addr = address;
#if !I2CMICROSD_NO_ASYNC
  resetAsyncState();  // a re-begin follows a power cycle / reconnect
#endif
  // The module's preserved cursor is not trusted after a reconnect.
  _cursorPos = 0;
  _cursorValid = false;

  // Write-pacing counters belong to one begin() session; a re-begin starts
  // them at zero. The adaptive wait (_adaptSleepMs/_adaptDrainMs) is kept.
  _writePushes = 0;
  _writeNacks = 0;
  _pushAttempts = 0;

  // A re-begin may follow a module power cycle or reconnect: the module's RAM
  // pin modes are unknown again, so invalidate the dedup cache.
  for (int i = 0; i < 8; i++) {
    _pinLastMode[i] = 0xFF;
  }

  if (!_wireBegun) {
    // Pin selection is owned by the sketch: call Wire.begin(sda,scl) before
    // microSDexp.begin() on boards that differ from the core defaults (e.g.
    // ESP-01S SDA0/SCL2). Core Wire preserves those pins on re-begin;
    // this fallback keeps default-pin boards (ESP32 21/22, Uno, ...) working.
    I2C_BUS.begin();
    _wireBegun = true;
  }
  // The clock is a controller property, not a module property. An explicit
  // clockHz reconfigures the shared bus; the one-argument begin() keeps the
  // configured rate, applying 400 kHz only on a bus nobody has set up yet.
  if (clockHz != 0) {
    configureBus(clockHz);
  } else if (busClockHz() == 0) {
    configureBus(400000);
  }
  if (busClockHz() != 0) {
    I2C_BUS.setClock(busClockHz());  // Wire.begin() may have reset the divider
  }

  // Address scan probe: configured address first, then 0x6A-0x6F (I2C_SET_ADDR
  // live range per wiring doc). Keeps sketches honest about the default 0x6E.
  StatusFrame st;
  if (readStatus(st) && st.rev == 2 &&
      st.state <= MICROSDEXP_ST_OVERFLOW &&
      st.error <= MICROSDEXP_ERR_OVERFLOW) {
    _lastError = MICROSDEXP_OK;
    // Capability discovery: query opportunistically. A NACK from older firmware
    // is expected and must not make begin() fail.
    {
      MicroSDExpError saved = _lastError;
      _capsOk = readCapabilitiesRaw(&_caps);
      _lastError = saved;
    }
    return true;
  }
  // Fallback for re-addressed modules only. A bare 12-byte STATUS reply is not
  // enough to adopt an address: require a rev-2 STATUS frame with bounded
  // state/error, and (in builds with the version API) a plausible identification
  // banner.
  for (uint8_t addr = 0x6A; addr <= 0x6F; addr++) {
    if (addr == address) continue;
    uint8_t saved = _addr;
    _addr = addr;
    bool plausible = readStatus(st) && st.rev == 2 &&
                     st.state <= MICROSDEXP_ST_OVERFLOW &&
                     st.error <= MICROSDEXP_ERR_OVERFLOW;
#if !defined(I2CSDMODULE_MINIMAL)
    if (plausible) {
      char ver[I2CMICROSD_VERSION_BANNER_BYTES];
      plausible = version(ver, sizeof(ver)) > 0 && hasVersionToken(ver);
    }
#endif
    if (plausible) {
      _lastError = MICROSDEXP_OK;
      {
        MicroSDExpError saved = _lastError;
        _capsOk = readCapabilitiesRaw(&_caps);
        _lastError = saved;
      }
      return true;                     // _addr stays on the confirmed address
    }
    _addr = saved;
  }
  _lastError = MICROSDEXP_NO_MODULE;
  return false;
}

bool I2CmicroSD::readStatus(StatusFrame &out) {
  // Repeated-START: endTransmission(false) then requestFrom (never STOP
  // between command and read — the module discards the command on STOP).
  uint8_t err = sendCmd(MICROSDEXP_CMD_STATUS, nullptr, 0, false);
  if (err != 0) return false;
  size_t n = receiveBytes(_scratch, 12);
  if (n < 12) return false;
  out.rev = _scratch[0];
  out.state = _scratch[1];
  out.opDone = _scratch[2];
  out.error = _scratch[3];
  out.rxFree = (uint16_t)_scratch[4] | ((uint16_t)_scratch[5] << 8);
  out.txAvail = (uint16_t)_scratch[6] | ((uint16_t)_scratch[7] << 8);
  out.result = (uint32_t)_scratch[8] | ((uint32_t)_scratch[9] << 8) |
               ((uint32_t)_scratch[10] << 16) | ((uint32_t)_scratch[11] << 24);
  return true;
}

// CRC-16/CCITT-FALSE over capability frame bytes 0..29.
static uint16_t capsCrc16(const uint8_t *p, uint8_t len) {
  uint16_t crc = 0xFFFF;
  while (len--) {
    crc ^= (uint16_t)(*p++) << 8;
    for (uint8_t bit = 0; bit < 8; bit++) {
      crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
    }
  }
  return crc;
}

bool I2CmicroSD::readCapabilitiesRaw(Capabilities *out) {
#if I2CMICROSD_SCRATCH_BYTES < 32
  // Tiny builds with a smaller staging buffer cannot hold the 32-byte frame.
  _lastError = MICROSDEXP_UNSUPPORTED;
  return false;
#else
  uint8_t err = sendCmd(MICROSDEXP_CMD_CAPABILITIES, nullptr, 0, false);
  if (err != 0) {
    _lastError = MICROSDEXP_UNSUPPORTED;   // old firmware NACKs 0x45
    return false;
  }
  size_t n = receiveBytes(_scratch, 32);
  if (n < 32) {
    _lastError = MICROSDEXP_INVALID;      // short frame
    return false;
  }
  uint16_t crc = capsCrc16(_scratch, 30);
  uint16_t wireCrc = (uint16_t)_scratch[30] | ((uint16_t)_scratch[31] << 8);
  if (_scratch[0] != 2 || crc != wireCrc || _scratch[21] > 1 || _scratch[22] == 0) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  // Parse bytes 0..29; never overlay the struct on the wire buffer.
  Capabilities c;
  c.rev = _scratch[0];
  c.fwMajor = _scratch[1];
  c.fwMinor = _scratch[2];
  c.fwPatch = _scratch[3];
  c.featuresA = (uint32_t)_scratch[4] | ((uint32_t)_scratch[5] << 8) |
                ((uint32_t)_scratch[6] << 16) | ((uint32_t)_scratch[7] << 24);
  c.featuresB = (uint32_t)_scratch[8] | ((uint32_t)_scratch[9] << 8) |
                ((uint32_t)_scratch[10] << 16) | ((uint32_t)_scratch[11] << 24);
  c.maxPath = (uint16_t)_scratch[12] | ((uint16_t)_scratch[13] << 8);
  c.rxBlockBytes = (uint16_t)_scratch[14] | ((uint16_t)_scratch[15] << 8);
  c.txBlockBytes = (uint16_t)_scratch[16] | ((uint16_t)_scratch[17] << 8);
  c.expansionPinCount = _scratch[18];
  c.cardDetectPresent = _scratch[19];
  c.maxOpenFiles = _scratch[20];
  c.currentStorageMode = _scratch[21];
  c.maxFileName = _scratch[22];
  c.pinNameScheme = MICROSDEXP_PIN_NAME_SCHEME_PA6_PA7;
  for (uint8_t i = 0; i < 6; ++i) {
    c.pinValidModes[i] = _scratch[24 + i];
  }
  if (out) *out = c;
  _lastError = MICROSDEXP_OK;
  return true;
#endif
}

bool I2CmicroSD::capabilities(Capabilities *out) {
  if (!_capsOk && !readCapabilitiesRaw(&_caps)) return false;
  _capsOk = true;
  if (out) *out = _caps;
  return true;
}

// Legacy helper. The mask decides the bitmap: below 1<<16 it is bitmap A, at or
// above it is bitmap B with a 1<<16 offset. That is why bitmap A bits 16..31
// cannot be asked here - their values ARE bitmap B's 8..11 - and why they have
// supportsA() and a type of their own.
bool I2CmicroSD::supports(uint32_t featureBit) const {
  return _capsOk && ((featureBit < 0x10000UL)
                     ? ((_caps.featuresA & featureBit) != 0)
                     : ((_caps.featuresB & (featureBit >> 16)) != 0));
}

bool I2CmicroSD::supportsA(CapABit bit) const {
  return _capsOk && ((_caps.featuresA & static_cast<uint32_t>(bit)) != 0);
}

bool I2CmicroSD::supportsB(CapBBit bit) const {
  return _capsOk && ((_caps.featuresB & static_cast<uint32_t>(bit)) != 0);
}

// Map a logical pin ID to its wire slot (0..5) in PIN_MODE_READ and
// CAPABILITIES bytes 24..29: PA5, PA6, PA7, PA0, PA1, PA4.
static bool pinSlotOf(uint8_t pin, uint8_t *slot) {
  switch (pin) {
    case MICROSDEXP_PIN_PA5: *slot = 0; return true;
    case MICROSDEXP_PIN_PA6: *slot = 1; return true;
    case MICROSDEXP_PIN_PA7: *slot = 2; return true;
    case MICROSDEXP_PIN_PA0: *slot = 3; return true;
    case MICROSDEXP_PIN_PA1: *slot = 4; return true;
    case MICROSDEXP_PIN_PA4: *slot = 5; return true;
    default: return false;
  }
}

// True when the frame advertises at least one pin mode in bytes 24..29.
// All-zero masks mark a pre-extension frame that needs the count fallback.
static bool capsAdvertisesPinModes(const Capabilities &c) {
  for (uint8_t i = 0; i < 6; ++i) {
    if ((c.pinValidModes[i] & MICROSDEXP_PIN_VALID_MASK) != 0) return true;
  }
  return false;
}

static uint8_t fallbackPinModeMask(uint8_t pinCount, uint8_t slot) {
  if (pinCount == 6) {
    switch (slot) {
      case 0: return 0x1F;  // PA5: all modes
      case 1: return 0x1D;  // PA6: digital + analog input, no PWM
      case 2: return 0x1D;  // PA7: digital + analog input, no PWM
      case 3: return 0x0D;  // PA0: digital only
      case 4: return 0x0F;  // PA1: digital + PWM
      case 5: return 0x1F;  // PA4: all modes
      default: return 0;
    }
  }
  return 0;
}

static uint8_t resolvedPinScheme(bool capsOk, const Capabilities &c) {
  (void)capsOk;
  (void)c;
  return MICROSDEXP_PIN_NAME_SCHEME_PA6_PA7;
}

static uint8_t resolvedPinModeMask(bool capsOk, const Capabilities &c, uint8_t slot) {
  if (slot > 5) return 0;
  if (!capsOk) return 0x1F;  // no frame: keep the baseline 0..4 behavior
  if (capsAdvertisesPinModes(c)) {
    return c.pinValidModes[slot] & MICROSDEXP_PIN_VALID_MASK;
  }
  return fallbackPinModeMask(c.expansionPinCount, slot);
}

// Build a 3-letter name plus NUL into a caller buffer of at least 4 bytes.
// Slots follow PIN_MODE_READ order: PA5, PA6, PA7, PA0, PA1, PA4.
static void writeSlotPinName(uint8_t slot, char *buf) {
  static const char *const names[6] = {"PA5", "PA6", "PA7", "PA0", "PA1", "PA4"};
  const char *name = names[slot < 6 ? slot : 0];
  buf[0] = name[0];
  buf[1] = name[1];
  buf[2] = name[2];
  buf[3] = '\0';
}

bool I2CmicroSD::pinName(uint8_t pin, char *buf, uint8_t buflen) {
  uint8_t slot;
  if (!buf || buflen < 4 || !pinSlotOf(pin, &slot)) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  (void)resolvedPinScheme(_capsOk, _caps);
  writeSlotPinName(slot, buf);
  _lastError = MICROSDEXP_OK;
  return true;
}

uint8_t I2CmicroSD::pinModeMask(uint8_t pin) const {
  uint8_t slot;
  if (!pinSlotOf(pin, &slot)) return 0;
  return resolvedPinModeMask(_capsOk, _caps, slot);
}

bool I2CmicroSD::pinSupportsMode(uint8_t pin, uint8_t mode) const {
  if (mode > MICROSDEXP_PIN_MODE_ANALOG_INPUT) return false;
  uint8_t mask = pinModeMask(pin);
  return (mask & MICROSDEXP_PIN_MODE_MASK(mode)) != 0;
}

// Bounded pre-read of opDone. Every wait loop captures the completion
// counter BEFORE submitting its command; a failed read must never fall back
// to 0, because any nonzero opDone would then look like a fresh completion.
bool I2CmicroSD::readOpDone(uint8_t &opDone) {
  StatusFrame st;
  for (int i = 0; i < 4; i++) {
    if (readStatus(st)) {
      opDone = st.opDone;
      return true;
    }
    if (i < 3) delay(_pollMs);
  }
  _lastError = MICROSDEXP_NO_MODULE;
  return false;
}
int I2CmicroSD::waitForOpComplete(uint8_t doneBefore, uint32_t timeoutMs, bool scale) {
  uint32_t start = millis();
  uint32_t limit = scale ? scaleTimeout(timeoutMs) : timeoutMs;
  while ((millis() - start) < limit) {
    StatusFrame st;
    if (!readStatus(st)) {
      delay(_pollMs);
      continue;
    }
    if (st.opDone != doneBefore &&
        (st.state == MICROSDEXP_ST_TX_READY ||
         st.state == MICROSDEXP_ST_COMPLETE ||
         st.state == MICROSDEXP_ST_ERROR)) {
      _lastError = MICROSDEXP_OK;
      return (int)st.error;  // 0 = COMPLETE
    }
    delay(_pollMs);
  }
  _lastError = MICROSDEXP_TIMEOUT;
  return -1;
}

bool I2CmicroSD::waitForCommitted(uint32_t target, uint32_t timeoutMs) {
  uint32_t start = millis();
  uint32_t limit = scaleTimeout(timeoutMs);
  while ((millis() - start) < limit) {
    StatusFrame st;
    if (readStatus(st)) {
      if (st.state == MICROSDEXP_ST_ERROR) {
        _lastError = MICROSDEXP_CARD_ERR;
        return false;
      }
      if (st.result >= target) {
        return true;
      }
    }
    delay(_pollMs);
  }
  _lastError = MICROSDEXP_TIMEOUT;
  return false;
}

// ---- Async file core ----------

bool I2CmicroSD::barrierCloseFlush() {
  uint8_t db = 0;
  if (!readOpDone(db)) return false;
  uint8_t err = sendCmd(MICROSDEXP_CMD_CLOSE_FLUSH, nullptr, 0, true);
  if (err != 0) return false;
  return waitForOpComplete(db, I2CMICROSD_OP_TIMEOUT_MS) == 0;
}

// Barrier only after a bus gap (abrupt host loss): if no successful I2C for >4 s the
// module idle-flushes and advances opDone, so the first wait would be
// mis-tracked. Normal back-to-back opens skip it (queue stays shallow at 1 MHz).
void I2CmicroSD::barrierIfGap() {
  uint32_t gap = millis() - _lastActiveMs;
  if (gap > 4000UL) (void)barrierCloseFlush();
}

// ---- Legacy helpers ----------

// Path table: the module's filesystem handles case/`/`/LFN; the library only
// length-checks (no silent truncation). Valid: "DIR/FILE", "/DIR", trailing
// "/" (directory), LFN <=259. Invalid: NULL/empty/overlong (no I2C sent).
bool I2CmicroSD::validPath(const char *path) {
  if (!path || path[0] == '\0') {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  size_t n = 0;
  while (path[n] != '\0') {
    n++;
    if (n >= (size_t)I2CMICROSD_PATH_MAX) {
      _lastError = MICROSDEXP_INVALID;
      return false;
    }
  }
  return true;
}

// Store path via 0x01 (consumed by the next operation command).
bool I2CmicroSD::submitFilename(const char *path) {
  I2C_BUS.beginTransmission(_addr);
  I2C_BUS.write(MICROSDEXP_CMD_FILENAME);
  size_t i = 0;
  while (path[i] != '\0' && i < (size_t)(I2CMICROSD_PATH_MAX - 1)) {
    I2C_BUS.write((uint8_t)path[i]);
    i++;
  }
  I2C_BUS.write((uint8_t)0);
  uint8_t err = I2C_BUS.endTransmission(true);
  _wireErrLast = err;
  _lastError = normalizeWire(err);
  return err == 0;
}

// Legacy sync op: doneBefore -> 0x01 -> cmd ->
// waitForOpComplete -> STATUS.result latch read after completion.
int I2CmicroSD::legacyOp(uint8_t cmd, const char *path, uint32_t *resultOut) {
  if (!fileModeAllowed()) { if (resultOut) *resultOut = 0; return -2; }
#if !I2CMICROSD_NO_ASYNC
  if (_asyncPending) {
    _lastError = MICROSDEXP_INVALID;
    if (resultOut) *resultOut = 0;
    return -2;
  }
#endif
  uint8_t doneBefore = 0;
  if (!readOpDone(doneBefore)) { if (resultOut) *resultOut = 0; return 102; }
  if (!submitFilename(path)) return 100;
  if (sendCmd(cmd, nullptr, 0, true) != 0) return 101;
  int err = waitForOpComplete(doneBefore, I2CMICROSD_OP_TIMEOUT_MS);
  if (err < 0) {
    _lastError = MICROSDEXP_TIMEOUT;
    return err;
  }
  if (resultOut) {
    StatusFrame st;
    if (readStatus(st)) *resultOut = st.result;
    else *resultOut = 0;
  }
  _lastError = opErrorToLocal(err);
  return err;
}

// False when the cached capability frame reports raw block mode (byte 21 != 0).
// File-tier calls then fail with WRONG_MODE before any bus traffic; builds
// without a capability frame keep their old behaviour.
bool I2CmicroSD::fileModeAllowed() {
  if (_capsOk && _caps.currentStorageMode != 0) {
    _lastError = MICROSDEXP_WRONG_MODE;
    return false;
  }
  return true;
}

#ifndef I2CSDMODULE_MINIMAL
bool I2CmicroSD::housekeepingAllowed() {
  if (!fileModeAllowed()) return false;
  if (_fileOpen) {
    _lastError = MICROSDEXP_INVALID;  // one handle at a time: close first
    return false;
  }
#if !I2CMICROSD_NO_ASYNC
  if (_asyncPending) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
#endif
  return true;
}

bool I2CmicroSD::mkdir(const char *path) {
  if (!housekeepingAllowed()) return false;
  if (!validPath(path)) return false;
  return legacyOp(MICROSDEXP_CMD_MAKE_DIR, path, nullptr) == 0;
}

bool I2CmicroSD::rmdir(const char *path) {
  if (!housekeepingAllowed()) return false;
  if (!validPath(path)) return false;
  return legacyOp(MICROSDEXP_CMD_REMOVE_DIR, path, nullptr) == 0;
}

bool I2CmicroSD::remove(const char *path) {
  if (!housekeepingAllowed()) return false;
  if (!validPath(path)) return false;
  return legacyOp(MICROSDEXP_CMD_REMOVE_FILE, path, nullptr) == 0;
}
#endif

bool I2CmicroSD::exists(const char *path, bool *out) {
  if (out) *out = false;
  if (writeCommitActive()) { _lastError = MICROSDEXP_INVALID; return false; }
  if (!fileModeAllowed()) return false;
  if (!validPath(path)) return false;
  uint32_t res = 0;
  if (legacyOp(MICROSDEXP_CMD_FILE_EXISTS, path, &res) != 0) return false;
  if (out) *out = (res == 1);
  return true;
}

bool I2CmicroSD::exists(const char *path) {
  bool found = false;
  (void)exists(path, &found);
  return found;
}

bool I2CmicroSD::isDirectory(const char *path, bool *out) {
  if (out) *out = false;
  if (writeCommitActive()) { _lastError = MICROSDEXP_INVALID; return false; }
  if (!fileModeAllowed()) return false;
  if (!validPath(path)) return false;
  uint32_t res = 0;
  if (legacyOp(MICROSDEXP_CMD_IS_DIRECTORY, path, &res) != 0) return false;
  if (out) *out = (res == 1);
  return true;
}

bool I2CmicroSD::isDirectory(const char *path) {
  bool isdir = false;
  (void)isDirectory(path, &isdir);
  return isdir;
}

bool I2CmicroSD::fileSize(const char *path, uint32_t *out) {
  if (out) *out = 0;
  if (writeCommitActive()) { _lastError = MICROSDEXP_INVALID; return false; }
  if (!fileModeAllowed()) return false;
  if (!validPath(path)) return false;
  uint32_t res = 0;
  if (legacyOp(MICROSDEXP_CMD_FILE_SIZE, path, &res) != 0) return false;
  if (out) *out = res;
  return true;
}

uint32_t I2CmicroSD::fileSize(const char *path) {
  uint32_t size = 0;
  (void)fileSize(path, &size);
  return size;
}

// 64-bit size query (CMD_FILE_SIZE64 0x3F): path + STOP enqueues the query;
// after opDone advances, the command byte alone is read as 8 B LE.
bool I2CmicroSD::fileSize64(const char *path, uint64_t *out) {
  if (out) *out = 0;
  if (writeCommitActive()) { _lastError = MICROSDEXP_INVALID; return false; }
  if (!fileModeAllowed()) return false;
  if (!validPath(path)) return false;
  if (_capsOk && !supports(MICROSDEXP_CAP_SEEK)) {
    _lastError = MICROSDEXP_UNSUPPORTED;
    return false;
  }
#if !I2CMICROSD_NO_ASYNC
  if (_asyncPending) { _lastError = MICROSDEXP_INVALID; return false; }
#endif
  uint8_t doneBefore = 0;
  if (!readOpDone(doneBefore)) return false;
  I2C_BUS.beginTransmission(_addr);
  I2C_BUS.write(MICROSDEXP_CMD_FILE_SIZE64);
  size_t i = 0;
  while (path[i] != '\0' && i < (size_t)(I2CMICROSD_PATH_MAX - 1)) {
    I2C_BUS.write((uint8_t)path[i]);
    i++;
  }
  I2C_BUS.write((uint8_t)0);
  uint8_t err = I2C_BUS.endTransmission(true);
  _wireErrLast = err;
  _lastError = normalizeWire(err);
  if (err != 0) return false;
  int opErr = waitForOpComplete(doneBefore, I2CMICROSD_OP_TIMEOUT_MS);
  if (opErr == -1) { _lastError = MICROSDEXP_TIMEOUT; return false; }
  if (opErr != 0) {
    _lastError = opErrorToLocal(opErr);
    return false;
  }
  if (sendCmd(MICROSDEXP_CMD_FILE_SIZE64, nullptr, 0, false) != 0) return false;
  uint8_t raw[8];
  if (receiveBytes(raw, sizeof(raw)) < sizeof(raw)) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  uint64_t size = 0;
  for (uint8_t b = 0; b < 8; b++) {
    size |= ((uint64_t)raw[b]) << (8 * b);
  }
  if (out) *out = size;
  _lastError = MICROSDEXP_OK;
  return true;
}

uint64_t I2CmicroSD::fileSize64(const char *path) {
  uint64_t size = 0;
  (void)fileSize64(path, &size);
  return size;
}

// Move the active file's cursor (CMD_SEEK 0x3C): 9-byte payload, STOP enqueues
// the seek. Origin 0 (start) only. A successful seek clears the host's primed
// read flag so the next read() starts a fresh stream at the new offset.
bool I2CmicroSD::seek(uint64_t offset, uint8_t origin) {
  if (!fileModeAllowed()) return false;
#if !I2CMICROSD_NO_ASYNC
  if (_asyncPending) { _lastError = MICROSDEXP_INVALID; return false; }
#endif
  if (origin != MICROSDEXP_SEEK_ORIGIN_START) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  if (!_fileOpen) {
    _lastError = MICROSDEXP_NO_FILE;
    return false;
  }
  if (_appendMode) {  // legacy append handle has no seekable cursor here
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  if (_capsOk && !supports(MICROSDEXP_CAP_SEEK)) {
    _lastError = MICROSDEXP_UNSUPPORTED;
    return false;
  }
  uint8_t doneBefore = 0;
  if (!readOpDone(doneBefore)) return false;
  uint8_t payload[9];
  for (uint8_t i = 0; i < 8; i++) {
    payload[i] = (uint8_t)((offset >> (8 * i)) & 0xFF);
  }
  payload[8] = origin;
  if (sendCmd(MICROSDEXP_CMD_SEEK, payload, sizeof(payload), true) != 0) {
    return false;
  }
  int opErr = waitForOpComplete(doneBefore, I2CMICROSD_OP_TIMEOUT_MS);
  if (opErr == -1) { _lastError = MICROSDEXP_TIMEOUT; return false; }
  if (opErr != 0) {
    if (opErr == MICROSDEXP_ERR_NO_FILE) _lastError = MICROSDEXP_NO_FILE;
    else if (opErr == MICROSDEXP_ERR_INVALID) _lastError = MICROSDEXP_INVALID;
    else if (opErr == MICROSDEXP_ERR_OPEN) _lastError = MICROSDEXP_OPEN_FAIL;
    else _lastError = MICROSDEXP_CARD_ERR;
    return false;
  }
  _readStarted = false;  // module accepted the seek: no read stream is active
  _cursorPos = offset;
  _cursorValid = true;
  _cursorAtMs = millis();
  _lastError = MICROSDEXP_OK;
  return true;
}

// Read the module's 64-bit cursor (CMD_TELL 0x3D): command byte, repeated
// START, 8 B LE. Valid with no file open (returns the last cursor).
bool I2CmicroSD::tell(uint64_t *cursor) {
  if (!cursor) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  if (!fileModeAllowed()) return false;
#if !I2CMICROSD_NO_ASYNC
  if (_asyncPending) { _lastError = MICROSDEXP_INVALID; return false; }
#endif
  if (_capsOk && !supports(MICROSDEXP_CAP_TELL)) {
    _lastError = MICROSDEXP_UNSUPPORTED;
    return false;
  }
  if (sendCmd(MICROSDEXP_CMD_TELL, nullptr, 0, false) != 0) return false;
  uint8_t raw[8];
  if (receiveBytes(raw, sizeof(raw)) < sizeof(raw)) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  uint64_t pos = 0;
  for (uint8_t b = 0; b < 8; b++) {
    pos |= ((uint64_t)raw[b]) << (8 * b);
  }
  *cursor = pos;
  _cursorPos = pos;
  _cursorValid = true;
  _cursorAtMs = millis();
  _lastError = MICROSDEXP_OK;
  return true;
}

uint64_t I2CmicroSD::position() {
  if (!fileModeAllowed()) return 0;
  if (_cursorValid && (uint32_t)(millis() - _cursorAtMs) <= 5000UL) {
    return _cursorPos;
  }
  uint64_t pos = 0;
  if (tell(&pos)) return pos;
  return _cursorPos;  // keep the last known value when a refresh fails
}

#if !defined(I2CSDMODULE_MINIMAL)
uint8_t I2CmicroSD::firmwareBanner(char *buf, uint8_t buflen) {
  if (!buf || buflen < 2) {
    _lastError = MICROSDEXP_INVALID;
    return 0;
  }
  // The module answers with a NUL-terminated 3-line identification banner.
  // There is no clock in it. Truncate to the caller's buffer.
  size_t want = (size_t)buflen - 1;
  if (want > I2CMICROSD_VERSION_BANNER_BYTES) want = I2CMICROSD_VERSION_BANNER_BYTES;
  uint8_t err = sendCmd(MICROSDEXP_CMD_VERSION, nullptr, 0, false);
  if (err != 0) {
    buf[0] = '\0';
    return 0;
  }
  size_t n = receiveBytes((uint8_t *)buf, want);
  size_t out = 0;
  while (out < n && buf[out] != '\0') out++;
  buf[out] = '\0';
  _lastError = MICROSDEXP_OK;
  return (uint8_t)out;
}

uint8_t I2CmicroSD::version(char *buf, uint8_t buflen) {
  if (!buf || buflen < 2) {
    _lastError = MICROSDEXP_INVALID;
    return 0;
  }
  // CMD_VERSION is now identification only: a NUL-terminated 3-line banner
  // with NO clock. Read the whole answer first so a short caller buffer is
  // reported as INVALID instead of silently returning a truncated fragment.
  char banner[I2CMICROSD_VERSION_BANNER_BYTES];
  uint8_t n = firmwareBanner(banner, sizeof(banner));
  if (n == 0) return 0;                 // firmwareBanner() set the error
  if ((size_t)n + 1 > (size_t)buflen) {
    buf[0] = '\0';
    _lastError = MICROSDEXP_INVALID;
    return 0;
  }
  for (uint8_t i = 0; i <= n; ++i) buf[i] = banner[i];  // include the NUL
  _lastError = MICROSDEXP_OK;
  return n;
}

uint32_t I2CmicroSD::moduleClockHz() {
  // CMD_MODULE_CLOCK (0x1B): measured CPU clock as 4 raw LE bytes.
  uint8_t err = sendCmd(MICROSDEXP_CMD_MODULE_CLOCK, nullptr, 0, false);
  if (err != 0) {
    _lastError = normalizeWire(err);
    return 0;
  }
  if (receiveBytes(_scratch, 4) < 4) {
    _lastError = MICROSDEXP_INVALID;
    return 0;
  }
  _lastError = MICROSDEXP_OK;
  return (uint32_t)_scratch[0] |
         ((uint32_t)_scratch[1] << 8) |
         ((uint32_t)_scratch[2] << 16) |
         ((uint32_t)_scratch[3] << 24);
}

uint32_t I2CmicroSD::firmwareClockHz() {
  // Deprecated: the banner no longer carries a clock. Kept as a working alias
  // of the dedicated CMD_MODULE_CLOCK query (0x1B).
  return moduleClockHz();
}

bool I2CmicroSD::readPinMode(uint8_t pin, uint8_t *mode) {
  if (!mode) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  // Map the logical pin ID to its slot in the 6-byte answer.
  uint8_t index;
  switch (pin) {
    case MICROSDEXP_PIN_PA5: index = 0; break;
    case MICROSDEXP_PIN_PA6: index = 1; break;
    case MICROSDEXP_PIN_PA7: index = 2; break;
    case MICROSDEXP_PIN_PA0: index = 3; break;
    case MICROSDEXP_PIN_PA1: index = 4; break;
    case MICROSDEXP_PIN_PA4: index = 5; break;
    default:
      *mode = MICROSDEXP_PIN_MODE_INVALID;
      _lastError = MICROSDEXP_INVALID;
      return false;
  }
  uint8_t modes[6];
  if (!readAllPinModes(modes)) {
    *mode = MICROSDEXP_PIN_MODE_INVALID;
    return false;
  }
  *mode = modes[index];
  return true;
}

bool I2CmicroSD::readAllPinModes(uint8_t modes[6]) {
  if (!modes) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  uint8_t err = sendCmd(MICROSDEXP_CMD_PIN_MODE_READ, nullptr, 0, false);
  if (err != 0) {
    _lastError = normalizeWire(err);
  } else if (receiveBytes(modes, 6) < 6) {
    _lastError = MICROSDEXP_INVALID;
  } else {
    _lastError = MICROSDEXP_OK;
    return true;
  }
  // Do not leave partial mode data behind after a failed read.
  for (uint8_t i = 0; i < 6; ++i) modes[i] = MICROSDEXP_PIN_MODE_INVALID;
  return false;
}

bool I2CmicroSD::volumeName(char *buf, uint8_t buflen) {
  if (!buf || buflen < 1) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  buf[0] = '\0';
  uint8_t err = sendCmd(MICROSDEXP_CMD_VOLUME_NAME, nullptr, 0, false);
  if (err != 0) {
    _lastError = normalizeWire(err);
    return false;
  }
  uint8_t raw[16];
  if (receiveBytes(raw, sizeof(raw)) < sizeof(raw)) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  uint8_t n = 0;
  while (n < sizeof(raw) && raw[n] != 0) ++n;   // label length (max 11)
  if ((size_t)n > (size_t)buflen - 1) n = (uint8_t)(buflen - 1);
  for (uint8_t i = 0; i < n; ++i) buf[i] = (char)raw[i];
  buf[n] = '\0';
  _lastError = MICROSDEXP_OK;
  return true;
}

uint16_t I2CmicroSD::temperatureK() {
  uint8_t err = sendCmd(MICROSDEXP_CMD_TEMP_READ, nullptr, 0, false);
  if (err != 0) {
    _lastError = normalizeWire(err);
    return 0xFFFF;
  }
  if (receiveBytes(_scratch, 2) < 2) {
    _lastError = MICROSDEXP_INVALID;
    return 0xFFFF;
  }
  _lastError = MICROSDEXP_OK;
  return (uint16_t)_scratch[0] | ((uint16_t)_scratch[1] << 8);
}

uint16_t I2CmicroSD::adcPin(uint8_t pin) {
  if (!pinSupportsMode(pin, MICROSDEXP_PIN_MODE_ANALOG_INPUT)) {
    _lastError = MICROSDEXP_INVALID;
    return 0xFFFF;
  }
  uint8_t cmd;
  switch (pin) {
    case MICROSDEXP_PIN_PA5: cmd = MICROSDEXP_CMD_ADC_READ_PA5; break;
    case MICROSDEXP_PIN_PA4: cmd = MICROSDEXP_CMD_ADC_READ_PA4; break;
    default:
      _lastError = MICROSDEXP_INVALID;
      return 0xFFFF;
  }
  uint8_t err = sendCmd(cmd, nullptr, 0, false);
  if (err != 0) {
    _lastError = normalizeWire(err);
    return 0xFFFF;
  }
  if (receiveBytes(_scratch, 2) < 2) {
    _lastError = MICROSDEXP_INVALID;
    return 0xFFFF;
  }
  // 0xFF/0xFF marks an unavailable channel on this part.
  if (_scratch[0] == 0xFF && _scratch[1] == 0xFF) {
    _lastError = MICROSDEXP_INVALID;
    return 0xFFFF;
  }
  _lastError = MICROSDEXP_OK;
  return (uint16_t)_scratch[0] | ((uint16_t)_scratch[1] << 8);
}

uint16_t I2CmicroSD::adcPA5() {
  return adcPin(MICROSDEXP_PIN_PA5);
}

bool I2CmicroSD::cardPresent() {
  uint8_t err = sendCmd(MICROSDEXP_CMD_CARD_PRESENT, nullptr, 0, false);
  if (err != 0) {
    _lastError = normalizeWire(err);
    return false;
  }
  uint8_t present = 0;
  if (receiveBytes(&present, 1) < 1) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  _lastError = present ? MICROSDEXP_OK : MICROSDEXP_NO_CARD;
  return present != 0;
}

bool I2CmicroSD::cardInfo(CardInfo *out) {
  if (!out) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  uint8_t err = sendCmd(MICROSDEXP_CMD_CARD_INFO, nullptr, 0, false);
  if (err != 0) return false;
  if (receiveBytes(_scratch, 24) < 24) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  out->mounted = _scratch[0];
  out->fatType = _scratch[1];
  out->cardType = _scratch[2];
  out->rsvd = _scratch[3];
  out->sectorCount = (uint32_t)_scratch[4] | ((uint32_t)_scratch[5] << 8) | ((uint32_t)_scratch[6] << 16) | ((uint32_t)_scratch[7] << 24);
  out->freeClusters = (uint32_t)_scratch[8] | ((uint32_t)_scratch[9] << 8) | ((uint32_t)_scratch[10] << 16) | ((uint32_t)_scratch[11] << 24);
  out->errCode = (uint16_t)_scratch[12] | ((uint16_t)_scratch[13] << 8);
  out->errData = (uint16_t)_scratch[14] | ((uint16_t)_scratch[15] << 8);
  out->clusterCount = (uint32_t)_scratch[16] | ((uint32_t)_scratch[17] << 8) | ((uint32_t)_scratch[18] << 16) | ((uint32_t)_scratch[19] << 24);
  out->sckHz = (uint32_t)_scratch[20] | ((uint32_t)_scratch[21] << 8) | ((uint32_t)_scratch[22] << 16) | ((uint32_t)_scratch[23] << 24);
  _lastError = MICROSDEXP_OK;
  return true;
}

void I2CmicroSD::setClockTime(uint8_t y, uint8_t mo, uint8_t d, uint8_t h, uint8_t mi, uint8_t s) {
  _scratch[0] = y; _scratch[1] = mo; _scratch[2] = d;
  _scratch[3] = h; _scratch[4] = mi; _scratch[5] = s;
  uint8_t err = sendCmd(MICROSDEXP_CMD_CLOCK_SET, _scratch, 6, true);
  // No read-back; firmware applies STOP (silently ignores wrong length).
  if (err != 0) _lastError = normalizeWire(err);
  else _lastError = MICROSDEXP_OK;
}

// Date/time: CMD_CLOCK writes the six bytes on
// STOP and answers those same six bytes when read with a repeated START.
// Year is stored as a single byte (year-2000), so 2000..2255 is the valid
// host-side range; anything else is rejected before touching the bus.
bool I2CmicroSD::setClock(uint16_t year, uint8_t month, uint8_t day,
                          uint8_t hour, uint8_t minute, uint8_t second) {
  if (year < 2000U || year > 2255U) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  _scratch[0] = (uint8_t)(year - 2000U);
  _scratch[1] = month;
  _scratch[2] = day;
  _scratch[3] = hour;
  _scratch[4] = minute;
  _scratch[5] = second;
  // sendCmd() already normalized the bus error into _lastError on failure.
  if (sendCmd(MICROSDEXP_CMD_CLOCK, _scratch, 6, true) != 0) return false;
  _lastError = MICROSDEXP_OK;
  return true;
}

bool I2CmicroSD::readClock(uint16_t *year, uint8_t *month, uint8_t *day,
                           uint8_t *hour, uint8_t *minute, uint8_t *second) {
  uint8_t err = sendCmd(MICROSDEXP_CMD_CLOCK, nullptr, 0, false);
  if (err != 0) {
    _lastError = normalizeWire(err);
    return false;
  }
  if (receiveBytes(_scratch, 6) < 6) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  // Convert the wire's year-2000 byte back to a full year. Output pointers
  // are optional: a caller may request only the fields it cares about.
  if (year)   *year   = (uint16_t)2000U + (uint16_t)_scratch[0];
  if (month)  *month  = _scratch[1];
  if (day)    *day    = _scratch[2];
  if (hour)   *hour   = _scratch[3];
  if (minute) *minute = _scratch[4];
  if (second) *second = _scratch[5];
  _lastError = MICROSDEXP_OK;
  return true;
}

void I2CmicroSD::reboot() {
  uint8_t err = sendCmd(MICROSDEXP_CMD_REBOOT, nullptr, 0, true);
#if !I2CMICROSD_NO_ASYNC
  // The module drops every in-flight op on reset; an abandoned async token
  // must not leave _asyncPending set forever (it would reject all later ops).
  resetAsyncState();
#endif
  _capsOk = false;   // the capability frame is invalidated by a reset
  _cursorPos = 0;    // the module's preserved cursor is lost on reboot
  _cursorValid = false;
  _lastError = normalizeWire(err);
}

bool I2CmicroSD::format(uint8_t mode) {
  if (!fileModeAllowed()) return false;
#if !I2CMICROSD_NO_ASYNC
  if (_asyncPending) { _lastError = MICROSDEXP_INVALID; return false; }
#endif
  if (mode > 2) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  // Explicit-only (no token); guards live in sketch/UI.
  uint8_t doneBefore = 0;
  if (!readOpDone(doneBefore)) return false;
  _scratch[0] = mode;
  if (sendCmd(MICROSDEXP_CMD_FORMAT, _scratch, 1, true) != 0) return false;
  // Unscaled: a large-card FAT rebuild genuinely needs the full 300 s budget;
  // scaleTimeout() would clamp this to 120 s (see the scale flag).
  int err = waitForOpComplete(doneBefore, I2CMICROSD_FORMAT_TIMEOUT_MS, false);
  if (err != 0) {
    _lastError = (err == -1) ? MICROSDEXP_TIMEOUT : MICROSDEXP_CARD_ERR;
    return false;
  }
  _cursorPos = 0;      // FORMAT resets the module's preserved cursor
  _cursorValid = false;
  _lastError = MICROSDEXP_OK;
  return true;
}

// listDir enumeration (0x08 TX-stream).
// Stream: 'F'/'D' + NUL basename + 4 B size LE; 0xFF terminates. The OP
// completes at stream start (like READ_FILE); drained via STATUS.txAvail +
// 0x23 repeated-START. Names capped at 63 chars (DirEntry.name[64]).
uint8_t I2CmicroSD::listDir(const char *path, DirEntry *out, uint8_t outCap) {
  if (!fileModeAllowed()) return 0;
#if !I2CMICROSD_NO_ASYNC
  if (_asyncPending) {
    _lastError = MICROSDEXP_INVALID;
    return 0;
  }
#endif
  if (!validPath(path) || !out || outCap == 0) {
    if (!path) _lastError = MICROSDEXP_INVALID;
    return 0;
  }
  // The module latches an error and clears it by consuming the next operation,
  // throwing that operation's result away. A listing submitted straight
  // after a failed open therefore returns nothing although the directory is
  // fine, so report the refusal instead of a false empty directory. A throwaway
  // listing would read better, but on the ATmega328P harness it can block for
  // tens of seconds waiting for an operation the module already swallowed, so
  // the caller retries once it has run any other successful operation.
  {
    StatusFrame stAck;
    if (readStatus(stAck) && stAck.state == MICROSDEXP_ST_ERROR) {
      _lastError = MICROSDEXP_OPEN_FAIL;
      return 0;
    }
  }
  uint8_t doneBefore = 0;
  if (!readOpDone(doneBefore)) return 0;
  if (!submitFilename(path)) return 0;
  if (sendCmd(MICROSDEXP_CMD_LIST_DIR, nullptr, 0, true) != 0) return 0;
  int opErr = waitForOpComplete(doneBefore, I2CMICROSD_OP_TIMEOUT_MS);
  if (opErr != 0) {
    MicroSDExpError e = (opErr == -1) ? MICROSDEXP_TIMEOUT : MICROSDEXP_OPEN_FAIL;
    (void)barrierCloseFlush();
    _lastError = e;
    return 0;
  }
  // module signals missing/file-as-dir as ST_ERROR with ERR_NONE (0): the
  // wait returned 0 but the state latched ERROR — treat as open-fail.
  {
    StatusFrame stchk;
    if (readStatus(stchk) && stchk.state == MICROSDEXP_ST_ERROR) {
      (void)barrierCloseFlush();
      _lastError = MICROSDEXP_OPEN_FAIL;
      return 0;
    }
  }
  // Drain + parse (streaming state machine, single shared buffer).
  enum : uint8_t { P_TYPE = 0, P_NAME = 1, P_SIZE = 2, P_END = 3 };
  uint8_t pstate = P_TYPE;
  uint8_t isDir = 0;
  uint32_t szAcc = 0;
  uint8_t szIdx = 0;
  uint8_t nameIdx = 0;
  bool overflow = false;
  uint8_t count = 0;
  bool finished = false;
  uint32_t start = millis();
  uint32_t limit = scaleTimeout(I2CMICROSD_COMMIT_TIMEOUT_MS);
  while (!finished) {
    if ((millis() - start) >= limit) {
      _lastError = MICROSDEXP_TIMEOUT;
      break;
    }
    StatusFrame st;
    if (!readStatus(st)) {
      delay(_pollMs);
      continue;
    }
    if (st.state == MICROSDEXP_ST_ERROR) {
      _lastError = MICROSDEXP_CARD_ERR;
      count = 0;
      break;
    }
    if (st.txAvail > 0) {
      if (sendCmd(MICROSDEXP_CMD_READ, nullptr, 0, false) != 0) {
        _lastError = MICROSDEXP_CARD_ERR;
        count = 0;
        break;
      }
      size_t want = st.txAvail > I2CMICROSD_SCRATCH_BYTES ? I2CMICROSD_SCRATCH_BYTES : st.txAvail;
#if defined(__AVR__)
      if (want > 32) want = 32;
#endif
      size_t n = receiveBytes(_scratch, want);
      for (size_t i = 0; i < n && !finished; i++) {
        uint8_t cb = _scratch[i];
        if (pstate == P_TYPE) {
          if (cb == 0xFF) {
            finished = true;  // end of stream
          } else if (cb == 'F' || cb == 'D') {
            isDir = (cb == 'D') ? 1 : 0;
            nameIdx = 0;
            szAcc = 0;
            szIdx = 0;
            pstate = P_NAME;
          } else {
            overflow = true;  // corrupt stream
            finished = true;
          }
        } else if (pstate == P_NAME) {
          if (cb == 0x00) {
            // Terminate the DirEntry name; overflow keeps counting.
            if (!overflow && count < outCap) {
              out[count].isDir = isDir;
              // name[] already accumulated; NUL written below.
            }
            pstate = P_SIZE;
            szIdx = 0;
          } else {
            if (!overflow && count < outCap) {
              if (nameIdx < 63) {
                out[count].name[nameIdx++] = (char)cb;
              } else {
                // Long LFN (<=259) truncated to 63; entry still counted.
                // Mark by keeping nameIdx at 63 and ignoring further bytes.
              }
            } else {
              // Beyond outCap: keep consuming the stream, don't store.
            }
          }
        } else if (pstate == P_SIZE) {
          szAcc |= ((uint32_t)cb) << (8 * szIdx);
          szIdx++;
          if (szIdx >= 4) {
            if (!overflow && count < outCap) {
              out[count].size = isDir ? 0 : szAcc;
              out[count].name[nameIdx < 64 ? nameIdx : 63] = '\0';
              count++;
            } else if (!overflow && count >= outCap) {
              // Stream has more entries than outCap: keep counting to end
              // but report outCap (contract: returns capped count).
              count++;
            }
            pstate = P_TYPE;
          }
        }
      }
      // NUL-terminate current entry name if we're mid-name at chunk end
      // (harmless; overwritten as name grows).
      if (!overflow && count < outCap && (pstate == P_NAME)) {
        if (nameIdx < 64) out[count].name[nameIdx] = '\0';
      }
      continue;
    }
    if (st.state == MICROSDEXP_ST_COMPLETE && pstate != P_END) {
      // Stream sealed (0xFF drained) or empty (single 0xFF).
      break;
    }
    delay(_pollMs);
  }
  // Barrier (CLOSE_FLUSH) to re-sync opDone after listing.
  // Preserve a drain error across the barrier (barrier resets lastError).
  MicroSDExpError preserved = _lastError;
  (void)barrierCloseFlush();
  if (overflow) {
    _lastError = MICROSDEXP_INVALID;
    return 0;
  }
  _lastError = preserved;
  if (count > outCap) count = outCap;
  return count;
}
#endif  // !I2CSDMODULE_MINIMAL

#if defined(I2CSDMODULE_MINIMAL)
// Minimal builds have no room for these query commands. Keep the names
// linkable (see the header) and report "unavailable" without using the bus.
uint32_t I2CmicroSD::moduleClockHz() { return 0; }
uint32_t I2CmicroSD::firmwareClockHz() { return 0; }

bool I2CmicroSD::readPinMode(uint8_t pin, uint8_t *mode) {
  (void)pin;
  if (mode) *mode = MICROSDEXP_PIN_MODE_INVALID;
  _lastError = MICROSDEXP_INVALID;
  return false;
}

bool I2CmicroSD::readAllPinModes(uint8_t modes[6]) {
  if (modes) {
    for (uint8_t i = 0; i < 6; ++i) modes[i] = MICROSDEXP_PIN_MODE_INVALID;
  }
  _lastError = MICROSDEXP_INVALID;
  return false;
}

bool I2CmicroSD::volumeName(char *buf, uint8_t buflen) {
  if (buf && buflen > 0) buf[0] = '\0';
  _lastError = MICROSDEXP_INVALID;
  return false;
}
#endif  // I2CSDMODULE_MINIMAL

// ---- Bit-bang / NeoPixel (WS2812B) ----
//
// The module drives a WS2812B strip from one of its expansion pins: the
// host pushes raw GRB bytes into the module's frame workspace (0x2C) and
// then triggers the blit (0x2D). Frames are plain GRB triplets — one byte
// per channel, green first — so the host keeps full control of the colour
// order without pulling in an LED library.
//
// A 0x2C command is 1 command byte + 3 header bytes (offset LSB, offset
// MSB, payload length) + payload. The module counts the payload bytes of
// that command and rejects any extra byte, so a command never carries more
// payload than it announces, and the header plus the payload must travel
// in the same bus transaction (the module reads them as one command). The
// payload of a command is therefore capped by the host's I2C transmit
// buffer (I2CMICROSD_BITBANG_MAX); a longer write is split into several
// commands that continue at the next workspace offset.
bool I2CmicroSD::bitbangBuffer(uint16_t offset, const uint8_t *data, uint8_t len) {
  if (!data || len == 0) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  // The module's workspace is 256 bytes. Reject out-of-range writes locally
  // instead of relying on the module to NACK or silently drop the extra bytes.
  if ((uint32_t)offset + (uint32_t)len > I2CMICROSD_BITBANG_WORKSPACE) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  uint16_t sent = 0;
  while (sent < len) {
    uint8_t chunk = (uint8_t)(len - sent);
    if (chunk > I2CMICROSD_BITBANG_MAX) chunk = I2CMICROSD_BITBANG_MAX;
    uint16_t off = (uint16_t)(offset + sent);
    _scratch[0] = (uint8_t)(off & 0xFF);
    _scratch[1] = (uint8_t)((off >> 8) & 0xFF);
    _scratch[2] = chunk;
    for (uint8_t i = 0; i < chunk; i++) _scratch[3 + i] = data[sent + i];
    // Header and payload go out together: one command, one transaction.
    if (sendCmd(MICROSDEXP_CMD_BITBANG_BUFFER, _scratch, (size_t)3 + chunk, true) != 0) return false;
    sent = (uint16_t)(sent + chunk);
  }
  return true;
}

bool I2CmicroSD::bitbangSetMode(uint8_t pin) {
  _scratch[0] = pin;
  return sendCmd(MICROSDEXP_CMD_BITBANG_SET_MODE, _scratch, 1, true) == 0;
}

bool I2CmicroSD::bitbangExecute(uint8_t profile) {
  _scratch[0] = profile;
  return sendCmd(MICROSDEXP_CMD_BITBANG_EXECUTE, _scratch, 1, true) == 0;
}

void I2CmicroSD::bitbangClear() {
  // 0x2E takes no payload: the module zeroes its workspace on STOP.
  (void)sendCmd(MICROSDEXP_CMD_BITBANG_CLEAR, nullptr, 0, true);
}

// Convenience wrapper: set the data pin, push the whole GRB frame, latch it.
bool I2CmicroSD::showNeoPixels(uint8_t pin, const uint8_t *grb, uint16_t pixelCount) {
  if (!grb || pixelCount == 0) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  uint32_t bytes = (uint32_t)pixelCount * 3u;  // 3 bytes per pixel (GRB)
  if (bytes > 255u) {                        // frame length field is 1 byte
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  if (!bitbangSetMode(pin)) return false;
  // The frame length field of a workspace write is one byte, so a long
  // frame goes out as several writes that continue at the next offset.
  uint32_t sent = 0;
  while (sent < bytes) {
    uint8_t chunk = (uint8_t)((bytes - sent) > 255u ? 255u : (bytes - sent));
    if (!bitbangBuffer((uint16_t)sent, grb + sent, chunk)) return false;
    sent += chunk;
  }
  return bitbangExecute(MICROSDEXP_BITBANG_PROFILE_NEOPIXEL);
}

// Expansion-pin control: the mode/control command pair depends on the pin,
// so an unknown pin has no command to send.
bool I2CmicroSD::setPinMode(uint8_t pin, uint8_t mode) {
  uint8_t cmd;
  switch (pin) {
    case MICROSDEXP_PIN_PA5: cmd = MICROSDEXP_CMD_PA5_SET_MODE; break;
    case MICROSDEXP_PIN_PA6: cmd = MICROSDEXP_CMD_PA6_SET_MODE; break;
    case MICROSDEXP_PIN_PA7: cmd = MICROSDEXP_CMD_PA7_SET_MODE; break;
    case MICROSDEXP_PIN_PA0: cmd = MICROSDEXP_CMD_PA0_SET_MODE; break;
    case MICROSDEXP_PIN_PA1: cmd = MICROSDEXP_CMD_PA1_SET_MODE; break;
    case MICROSDEXP_PIN_PA4: cmd = MICROSDEXP_CMD_PA4_SET_MODE; break;
    default:
      _lastError = MICROSDEXP_INVALID;
      return false;
  }
  if (mode > MICROSDEXP_PIN_MODE_ANALOG_INPUT || !pinSupportsMode(pin, mode)) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  // Dedup: the value only applies in place once and only persists on an
  // explicit savePINMode(), so a redundant apply writes nothing and never
  // churns the module EEPROM (no auto-persist contract).
  if ((pin < 8) && (_pinLastMode[pin] == mode)) {
    return true;
  }
  _scratch[0] = mode;
  if (sendCmd(cmd, _scratch, 1, true) != 0) return false;
  // Cache only a confirmed ACK. A NACK (busy bit-bang engine, bus glitch,
  // module rebooting) must leave the cache alone so the next call retries.
  if (pin < 8) {
    _pinLastMode[pin] = mode;
  }
  return true;
}

// Persist the currently-configured pin modes + I2C address to the module's
// EEPROM (CMD_SAVEEEPROM, 0x1A). The module applies mode changes in place and
// only writes EEPROM on this explicit command, so a redundant save (nothing
// changed since the last save) is a harmless no-op on the board.
void I2CmicroSD::savePINMode() {
  sendCmd(MICROSDEXP_CMD_SAVEEEPROM, nullptr, 0, true);
}

bool I2CmicroSD::writePin(uint8_t pin, uint8_t value) {
  uint8_t cmd;
  switch (pin) {
    case MICROSDEXP_PIN_PA5: cmd = MICROSDEXP_CMD_PA5_CONTROL; break;
    case MICROSDEXP_PIN_PA6: cmd = MICROSDEXP_CMD_PA6_CONTROL; break;
    case MICROSDEXP_PIN_PA7: cmd = MICROSDEXP_CMD_PA7_CONTROL; break;
    case MICROSDEXP_PIN_PA0: cmd = MICROSDEXP_CMD_PA0_CONTROL; break;
    case MICROSDEXP_PIN_PA1: cmd = MICROSDEXP_CMD_PA1_CONTROL; break;
    case MICROSDEXP_PIN_PA4: cmd = MICROSDEXP_CMD_PA4_CONTROL; break;
    default:
      _lastError = MICROSDEXP_INVALID;
      return false;
  }
  _scratch[0] = value;
  return sendCmd(cmd, _scratch, 1, true) == 0;
}

bool I2CmicroSD::pwmWrite(uint8_t pin, uint8_t duty) {
  // The module interprets the Control byte as a duty cycle when the pin is in
  // PWM mode; pass it through unchanged (writePin's digital-only contract is
  // deliberately left alone). Reject a pin whose valid-mode mask has no PWM.
  if (!pinSupportsMode(pin, MICROSDEXP_PIN_MODE_PWM_OUTPUT)) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  uint8_t cmd;
  switch (pin) {
    case MICROSDEXP_PIN_PA5: cmd = MICROSDEXP_CMD_PA5_CONTROL; break;
    case MICROSDEXP_PIN_PA6: cmd = MICROSDEXP_CMD_PA6_CONTROL; break;
    case MICROSDEXP_PIN_PA7: cmd = MICROSDEXP_CMD_PA7_CONTROL; break;
    case MICROSDEXP_PIN_PA1: cmd = MICROSDEXP_CMD_PA1_CONTROL; break;
    case MICROSDEXP_PIN_PA4: cmd = MICROSDEXP_CMD_PA4_CONTROL; break;
    default:
      _lastError = MICROSDEXP_INVALID;
      return false;
  }
  _scratch[0] = duty;
  return sendCmd(cmd, _scratch, 1, true) == 0;
}

bool I2CmicroSD::openAppend(const char *path) {
  if (!fileModeAllowed()) return false;
#if !I2CMICROSD_NO_ASYNC
  if (_asyncPending) { _lastError = MICROSDEXP_INVALID; return false; }
#endif
  if (!validPath(path)) return false;
  // Legacy append 0x04 (MUST-have, all tiers): no module OPEN is issued now;
  // each fileWrite() is a separate atomic APPEND transaction (0x01 + 0x04 +
  // payload; the module opens, appends and closes the file).
  size_t i = 0;
  while (path[i] != '\0' && i + 1 < sizeof(_appendPath)) {
    _appendPath[i] = path[i];
    i++;
  }
  _appendPath[i] = '\0';
  _appendMode = true;
  _readMode = false;
  _fileOpen = true;
  _readStarted = false;
  _written = 0;
  _cursorValid = false;  // legacy append does not track the module cursor
  _lastError = MICROSDEXP_OK;
  return true;
}

// One legacy append chunk: 0x01 path + 0x04 + payload (≤64 B), atomic.
bool I2CmicroSD::appendChunk(const uint8_t *data, size_t len) {
  if (!fileModeAllowed()) return false;
  uint8_t doneBefore = 0;
  if (!readOpDone(doneBefore)) return false;
  if (!submitFilename(_appendPath)) return false;
  if (sendCmd(MICROSDEXP_CMD_APPEND_FILE, data, len, true) != 0) return false;
  int err = waitForOpComplete(doneBefore, I2CMICROSD_OP_TIMEOUT_MS);
  if (err != 0) {
    _lastError = (err == -1) ? MICROSDEXP_TIMEOUT : MICROSDEXP_CARD_ERR;
    return false;
  }
  _lastError = MICROSDEXP_OK;
  return true;
}

bool I2CmicroSD::openWrite(const char *path) {
  if (!fileModeAllowed()) return false;
#if !I2CMICROSD_NO_ASYNC
  if (_asyncPending) { _lastError = MICROSDEXP_INVALID; return false; }
#endif
  if (!validPath(path)) return false;
  _appendMode = false;
  _readMode = false;
  for (int attempt = 0; attempt < 6; attempt++) {
    (void)barrierCloseFlush();
    uint8_t doneBefore = 0;
    if (!readOpDone(doneBefore)) return false;

    I2C_BUS.beginTransmission(_addr);
    I2C_BUS.write(MICROSDEXP_CMD_OPEN_WRITE);
    size_t i = 0;
    while (path[i] != '\0' && i < (size_t)(I2CMICROSD_PATH_MAX - 1)) {
      I2C_BUS.write((uint8_t)path[i]);
      i++;
    }
    I2C_BUS.write((uint8_t)0);
    uint8_t err = I2C_BUS.endTransmission(true);
    _wireErrLast = err;
    _lastError = normalizeWire(err);
    if (err != 0) {
      _fileOpen = false;
      delay(200);
      continue;
    }
    int opErr = waitForOpComplete(doneBefore, I2CMICROSD_OP_TIMEOUT_MS);
    if (opErr == 0) {
      StatusFrame st;
      // A failed post-open STATUS leaves the frame unset; do not seed the
      // commit baseline from stack bytes.
      if (readStatus(st)) _baseWritten = st.result;
      _written = 0;
      _fileOpen = true;
      _readStarted = false;
      _cursorPos = 0;
      _cursorValid = true;
      _cursorAtMs = millis();
      _lastError = MICROSDEXP_OK;
      return true;
    }
    if (opErr == -1) _lastError = MICROSDEXP_TIMEOUT;
    else _lastError = MICROSDEXP_OPEN_FAIL;
    delay(200);
  }
  _fileOpen = false;
  _readMode = false;
  return false;
}

bool I2CmicroSD::openRead(const char *path) {
  if (!fileModeAllowed()) return false;
#if !I2CMICROSD_NO_ASYNC
  if (_asyncPending) { _lastError = MICROSDEXP_INVALID; return false; }
#endif
  if (!validPath(path)) return false;
  _appendMode = false;
  _readMode = true;
  for (int attempt = 0; attempt < 6; attempt++) {
    (void)barrierCloseFlush();
    StatusFrame before;
    uint8_t doneBefore = 0;
    if (!readOpDone(doneBefore)) return false;

    I2C_BUS.beginTransmission(_addr);
    I2C_BUS.write(MICROSDEXP_CMD_OPEN_READ);
    size_t i = 0;
    while (path[i] != '\0' && i < (size_t)(I2CMICROSD_PATH_MAX - 1)) {
      I2C_BUS.write((uint8_t)path[i]);
      i++;
    }
    I2C_BUS.write((uint8_t)0);
    uint8_t err = I2C_BUS.endTransmission(true);
    _wireErrLast = err;
    _lastError = normalizeWire(err);
    if (err != 0) {
      _fileOpen = false;
      delay(200);
      continue;
    }
    int opErr = waitForOpComplete(doneBefore, I2CMICROSD_OP_TIMEOUT_MS);
    if (opErr == 0) {
      // Lazy prime: the first read() sends CMD_READ, so seek() can run
      // between openRead() and the first read.
      _readStarted = false;
      _fileOpen = true;
      _written = 0;
      if (readStatus(before)) _baseWritten = before.result;
      _cursorPos = 0;
      _cursorValid = true;
      _cursorAtMs = millis();
      _lastError = MICROSDEXP_OK;
      return true;
    }
    _lastError = (opErr == -1) ? MICROSDEXP_TIMEOUT : MICROSDEXP_OPEN_FAIL;
    delay(200);
  }
  _fileOpen = false;
  _readMode = false;
  return false;
}

// Open read/write without truncating (CMD_OPEN_RDWR 0x3E). Same path-and-STOP
// flow as openWrite; a missing file is created and an existing path resumes at
// the module's preserved cursor (clamped to the file size). Reads are primed
// lazily by the first read(), so seek() may run right after the open.
bool I2CmicroSD::openReadWrite(const char *path) {
  if (!fileModeAllowed()) return false;
#if !I2CMICROSD_NO_ASYNC
  if (_asyncPending) { _lastError = MICROSDEXP_INVALID; return false; }
#endif
  if (!validPath(path)) return false;
  if (_capsOk && !supports(MICROSDEXP_CAP_SEEK)) {
    _lastError = MICROSDEXP_UNSUPPORTED;
    return false;
  }
  _appendMode = false;
  _readMode = false;
  for (int attempt = 0; attempt < 6; attempt++) {
    (void)barrierCloseFlush();
    uint8_t doneBefore = 0;
    if (!readOpDone(doneBefore)) return false;

    I2C_BUS.beginTransmission(_addr);
    I2C_BUS.write(MICROSDEXP_CMD_OPEN_RDWR);
    size_t i = 0;
    while (path[i] != '\0' && i < (size_t)(I2CMICROSD_PATH_MAX - 1)) {
      I2C_BUS.write((uint8_t)path[i]);
      i++;
    }
    I2C_BUS.write((uint8_t)0);
    uint8_t err = I2C_BUS.endTransmission(true);
    _wireErrLast = err;
    _lastError = normalizeWire(err);
    if (err != 0) {
      _fileOpen = false;
      delay(200);
      continue;
    }
    int opErr = waitForOpComplete(doneBefore, I2CMICROSD_OP_TIMEOUT_MS);
    if (opErr == 0) {
      StatusFrame st;
      // Seed the commit baseline the same way openWrite() does; a failed
      // post-open STATUS leaves the frame unset.
      if (readStatus(st)) _baseWritten = st.result;
      _written = 0;
      _fileOpen = true;
      _readStarted = false;
      _cursorPos = 0;       // advisory only: the module may have resumed
      _cursorValid = false; // position() asks TELL for the real value
      _lastError = MICROSDEXP_OK;
      return true;
    }
    _lastError = (opErr == -1) ? MICROSDEXP_TIMEOUT : MICROSDEXP_OPEN_FAIL;
    delay(200);
  }
  _fileOpen = false;
  _readMode = false;
  return false;
}

// Self-paced push (AIMD): retry wait carried across blocks. It starts from the
// wait the last block learned, is seeded from the measured drain time, grows on
// a NACK and shrinks on every accepted push, so a long write settles on the
// module's drain time instead of polling STATUS for every block. A STATUS read
// every 16 attempts still reports ST_ERROR.
bool I2CmicroSD::pushWriteBlock(const uint8_t *data, size_t len) {
  uint32_t busHz = busClockHz();
  uint16_t maxAttempts = (busHz != 0 && busHz < 50000UL) ? 1200 : 400;
  uint32_t waitMs = _adaptSleepMs;
  uint32_t lastWait = 0;
  bool waited = false;
  const uint32_t start = millis();
  const uint32_t limit = scaleTimeout(I2CMICROSD_COMMIT_TIMEOUT_MS);
  for (uint16_t attempt = 0; attempt < maxAttempts; attempt++) {
    if ((millis() - start) >= limit) break;
    // One STATUS read per 16 pushes, not per push: on attempt 0 it ran for
    // every 64 B block and cost about 0.3-0.6 ms of the block's budget.
    if ((_pushAttempts++ & 0x0F) == 0) {
      StatusFrame st;
      if (readStatus(st) && st.state == MICROSDEXP_ST_ERROR) {
        _lastError = MICROSDEXP_CARD_ERR;
        return false;
      }
    }
    uint8_t err = sendCmd(MICROSDEXP_CMD_WRITE, data, len, true);
    if (err == 0) {
      _writePushes++;
      // Shrink from the wait that worked, not from the grown value: the growth
      // step applies to the next retry, not to this one.
      uint32_t worked = lastWait ? lastWait : waitMs;
      if (waited && lastWait > 0) _adaptDrainMs = (uint16_t)lastWait;
      _adaptSleepMs = (uint16_t)(worked > 1 ? worked - 1 : 1);
      if (_adaptDrainMs > 1) _adaptDrainMs--;
      return true;
    }
    _writeNacks++;
    if (!waited) {
      waited = true;
      if (_adaptDrainMs > waitMs) waitMs = _adaptDrainMs;  // seed from the measurement
    } else if (waitMs < 100) {
      waitMs += 2;  // grow on NACK
      if (waitMs > 100) waitMs = 100;
    }
    lastWait = waitMs;
    uint32_t elapsed = millis() - start;
    if (elapsed >= limit) break;
    uint32_t remaining = limit - elapsed;
    delay(waitMs < remaining ? waitMs : remaining);
  }
  _lastError = MICROSDEXP_TIMEOUT;
  return false;
}

size_t I2CmicroSD::write(const uint8_t *buf, size_t len) {
  if (len == 0) { _lastError = MICROSDEXP_OK; return 0; }  // safe no-op
#if !I2CMICROSD_NO_ASYNC
  if (_asyncPending) { _lastError = MICROSDEXP_INVALID; return 0; }
#endif
  if (!buf || !_fileOpen) {
    _lastError = MICROSDEXP_NO_FILE;
    return 0;
  }
  if (_readMode || _readStarted) {  // read-only handle or active read stream
    _lastError = MICROSDEXP_INVALID;
    return 0;
  }
  // Append mode: each ≤64 B chunk is one atomic legacy APPEND (0x04).
  if (_appendMode) {
    size_t off = 0;
    while (off < len) {
      size_t chunk = (len - off) > I2CMICROSD_CHUNK_BYTES ? I2CMICROSD_CHUNK_BYTES : (len - off);
      if (!appendChunk(buf + off, chunk)) {
        _written += (uint32_t)off;
        _cursorValid = false;
        return off;
      }
      off += chunk;
    }
    _written += (uint32_t)off;
    _cursorValid = false;  // legacy append does not track the module cursor
    _lastError = MICROSDEXP_OK;
    return off;
  }
  size_t off = 0;
  while (off < len) {
    size_t chunk = (len - off) > I2CMICROSD_CHUNK_BYTES ? I2CMICROSD_CHUNK_BYTES : (len - off);
    if (!pushWriteBlock(buf + off, chunk)) {
      _written += (uint32_t)off;
      if (_cursorValid) {
        _cursorPos += (uint64_t)off;
        _cursorAtMs = millis();
      }
      return off;  // partial accept reported; caller syncs/closes
    }
    off += chunk;
  }
  _written += (uint32_t)off;
  if (_cursorValid) {
    _cursorPos += (uint64_t)off;
    _cursorAtMs = millis();
  }
  _lastError = MICROSDEXP_OK;
  return off;
}

// Drain loop: STATUS -> txAvail -> repeated-START drain.
// Ends on requested length, COMPLETE (EOF), or ERROR.
size_t I2CmicroSD::read(uint8_t *buf, size_t len) {
  if (len == 0) { _lastError = MICROSDEXP_OK; return 0; }  // safe no-op
#if !I2CMICROSD_NO_ASYNC
  if (_asyncPending) { _lastError = MICROSDEXP_INVALID; return 0; }
#endif
  if (!buf || !_fileOpen) {
    if (!_fileOpen) _lastError = MICROSDEXP_NO_FILE;
    return 0;
  }
  if (_appendMode) {
    _lastError = MICROSDEXP_INVALID;  // append handle is write-only
    return 0;
  }
  if (!_readStarted) {
    // Prime on the first read so seek() can run between open and read.
    if (sendCmd(MICROSDEXP_CMD_READ, nullptr, 0, true) != 0) {
      // No stream was primed: release the module's file and fail the read so
      // a handle here cannot read as an empty file with no error.
      (void)sendCmd(MICROSDEXP_CMD_CLOSE_FLUSH, nullptr, 0, true);
      _fileOpen = false;
      _readMode = false;
      _readStarted = false;
      _lastError = MICROSDEXP_NO_FILE;
      return 0;
    }
    _readStarted = true;
  }
  _cursorValid = false;  // read prefetch moves the module cursor ahead of the host
  size_t got = 0;
  uint32_t start = millis();
  uint32_t limit = scaleTimeout(I2CMICROSD_COMMIT_TIMEOUT_MS);
  while (got < len) {
    if ((millis() - start) >= limit) {
      _lastError = MICROSDEXP_TIMEOUT;
      return got;
    }
    StatusFrame st;
    if (!readStatus(st)) {
      delay(_pollMs);
      continue;
    }
    if (st.state == MICROSDEXP_ST_ERROR) {
      _lastError = MICROSDEXP_CARD_ERR;
      return got;
    }
    if (st.txAvail > 0) {
      uint8_t err = sendCmd(MICROSDEXP_CMD_READ, nullptr, 0, false);
      if (err != 0) {
        _lastError = MICROSDEXP_CARD_ERR;
        return got;
      }
      size_t want = st.txAvail;
      size_t remain = len - got;
      if (want > remain) want = remain;
      // STATUS txAvail reports the total staged in both
      // ping-pong buffers (up to 256), not just the oldest (up to 128).
      // Cap each drain at the configured chunk so the host's Wire receive
      // buffer (requestFrom() clamps to bufferSize, default 128) can hold it.
      // Raise with setReadChunkBytes() after enlarging that buffer; the
      // config header keeps AVR/Tiny at 32/16 regardless.
      if (want > _readChunk) want = _readChunk;
      if (want == 0) continue;
      size_t n = receiveBytes(buf + got, want);
      got += n;
      continue;
    }
    if (st.state == MICROSDEXP_ST_COMPLETE) {
      _readStarted = false;  // stream ended; a later read() re-primes
      break;  // EOF
    }
    delay(_pollMs);
  }
  _lastError = MICROSDEXP_OK;
  return got;                       // read length is the return value; _written is write-only
}

bool I2CmicroSD::sync() {
#if !I2CMICROSD_NO_ASYNC
  if (_asyncPending) { _lastError = MICROSDEXP_INVALID; return false; }
#endif
  if (!_fileOpen) return true;  // nothing open
  if (_appendMode) return true;  // append already committed per chunk
  if (_readMode || (_readStarted && _written == 0)) return true;  // read handles or pure read stream need no commit wait
  if (_written == 0 && _lastError != MICROSDEXP_OK) return true;  // keep latch
  // Wait until every pushed byte is committed (result >= base + written).
  uint32_t target = _baseWritten + _written;
  bool ok = waitForCommitted(target, I2CMICROSD_COMMIT_TIMEOUT_MS);
  if (ok) {
    _lastError = MICROSDEXP_OK;
  } else if (_lastError == MICROSDEXP_OK) {
    _lastError = MICROSDEXP_TIMEOUT;
  }
  return ok;
}

bool I2CmicroSD::close() {
#if !I2CMICROSD_NO_ASYNC
  if (_asyncPending) { _lastError = MICROSDEXP_INVALID; return false; }
#endif
  if (!_fileOpen) return true;  // idempotent
  if (_appendMode) {
    // Each append chunk already opened+closed on the module; nothing to flush.
    _fileOpen = false;
    _appendMode = false;
    _readMode = false;
    _readStarted = false;
    _lastError = MICROSDEXP_OK;
    return true;
  }
  bool ok = sync();
  uint8_t db = 0;
  if (!readOpDone(db)) {
    _fileOpen = false;
    _readMode = false;
    _readStarted = false;
    return false;
  }
  uint8_t err = sendCmd(MICROSDEXP_CMD_CLOSE_FLUSH, nullptr, 0, true);
  if (err != 0) {
    _lastError = MICROSDEXP_CARD_ERR;
    _fileOpen = false;
    _readMode = false;
    _readStarted = false;
    return false;
  }
  int cw = waitForOpComplete(db, I2CMICROSD_OP_TIMEOUT_MS);
  _fileOpen = false;
  _readMode = false;
  _readStarted = false;
  if (cw != 0) {
    _lastError = (cw == -1) ? MICROSDEXP_TIMEOUT : MICROSDEXP_CARD_ERR;
    ok = false;
  } else {
    _lastError = MICROSDEXP_OK;
  }
  return ok;
}

// One-shot convenience helpers. close() already waits for commit before it
// closes (and is a no-op for append, which commits each chunk as it is sent),
// so there is no separate sync() step here.
bool I2CmicroSD::writeFile(const char *path, const uint8_t *data, size_t len) {
  if (!path || !data) { _lastError = MICROSDEXP_INVALID; return false; }
  if (!openWrite(path)) return false;
  if (len != 0 && write(data, len) != len) {
    close();  // release the handle even on a short/partial write
    return false;
  }
  return close();  // syncs and commits before returning
}

bool I2CmicroSD::appendFile(const char *path, const uint8_t *data, size_t len) {
  if (!path || !data) { _lastError = MICROSDEXP_INVALID; return false; }
  if (!openAppend(path)) return false;
  if (len != 0 && write(data, len) != len) {
    close();
    return false;
  }
  return close();  // each chunk was already committed atomically
}

static size_t textLength(const char *s) {
  size_t n = 0;
  while (s[n]) n++;  // no string.h dependency
  return n;
}

bool I2CmicroSD::writeText(const char *path, const char *text) {
  if (!text) { _lastError = MICROSDEXP_INVALID; return false; }
  return writeFile(path, reinterpret_cast<const uint8_t *>(text), textLength(text));
}

bool I2CmicroSD::appendText(const char *path, const char *text) {
  if (!text) { _lastError = MICROSDEXP_INVALID; return false; }
  return appendFile(path, reinterpret_cast<const uint8_t *>(text), textLength(text));
}

// ---- File API (extern "C") ----------

extern "C" MicroSDExpFile *openFile(I2CmicroSD *b, const char *path, const char *mode) {
  if (!b || !path || !mode) return nullptr;
  char m = mode[0];
  bool ok = false;
  uint8_t mCode = 0;
  if (m == 'w' || m == 'W') {
    ok = b->openWrite(path);
    mCode = 1;
  } else if (m == 'a' || m == 'A') {
    // MUST-have: File::open(p,"a") -> legacy append 0x04 (never OPEN_WRITE).
    ok = b->openAppend(path);
    mCode = 2;
  } else if (m == 'r' || m == 'R') {
    ok = b->openRead(path);
    mCode = 0;
  } else {
    return nullptr;
  }
  if (!ok) {
    // A failed open leaves no file on this instance, so the handle is closed:
    // a pointer taken earlier cannot report isOpen() for a file that is not
    // there.
    b->activeFile()->markClosed();
    return nullptr;
  }
  MicroSDExpFile *f = b->activeFile();
  f->bind(b, mCode);
  return f;
}

extern "C" size_t fileWrite(MicroSDExpFile *f, const uint8_t *buf, size_t len) {
  if (!f || !f->isOpen() || !f->owner()) return 0;
  I2CmicroSD *dev = f->owner();
  size_t n = dev->write(buf, len);
  f->setError((n == len) ? 0 : (uint8_t)dev->lastError());
  f->addLength((uint32_t)n);  // count accepted bytes, not the request
  return n;
}

extern "C" size_t fileRead(MicroSDExpFile *f, uint8_t *buf, size_t len) {
  if (!f || !f->isOpen() || !f->owner()) return 0;
  I2CmicroSD *dev = f->owner();
  size_t n = dev->read(buf, len);
  f->setError((uint8_t)dev->lastError());
  f->addLength((uint32_t)n);  // count received bytes, not the request
  return n;
}

extern "C" bool fileSync(MicroSDExpFile *f) {
  if (!f || !f->isOpen() || !f->owner()) return false;
  return f->owner()->sync();
}

extern "C" bool fileClose(MicroSDExpFile *f) {
  if (!f || !f->isOpen() || !f->owner()) return false;
  I2CmicroSD *dev = f->owner();
  bool ok = dev->close();
  f->setError((uint8_t)dev->lastError());
  f->markClosed();
  return ok;
}


// ---- diagnostics -----------------------------------------------------------
// Format a byte count like the module's diagnostics report: "X MiB / Y GiB".
#if !defined(I2CSDMODULE_MINIMAL)
static void diagPrintBytes (Print &out, uint64_t bytes) {
  // Integer math only: float printing is large on AVR. Round to the printed
  // digit, as the float print did.
  uint64_t mib10 = (bytes * 10ULL + 52429ULL) / 1048576ULL;
  out.print((unsigned long)(mib10 / 10ULL));
  out.print('.');
  out.print((unsigned long)(mib10 % 10ULL));
  out.print(F(" MiB / "));
  uint64_t gib100 = (bytes * 100ULL + 5368709ULL) / 1073741824ULL;
  unsigned long frac = (unsigned long)(gib100 % 100ULL);
  out.print((unsigned long)(gib100 / 100ULL));
  out.print('.');
  if (frac < 10UL) out.print('0');
  out.print(frac);
  out.print(F(" GiB"));
}

// Fixed-width decimal, no snprintf/String: used by the date/time row.
static void diagPrintPad2 (Print &out, uint8_t v) {
  if (v < 10) out.print('0');
  out.print((unsigned int)v);
}

static void diagPrintYear (Print &out, uint16_t y) {
  if (y < 10) out.print(F("000"));
  else if (y < 100) out.print(F("00"));
  else if (y < 1000) out.print('0');
  out.print((unsigned int)y);
}

static void diagPrintPinLine (Print &out, const char *name, uint8_t mode, bool known) {
  // Each label is padded to the common 19-column prefix used by every field.
  out.print(F("PIN "));
  out.print(name);
  out.print(F(":           "));
  if (!known) {
    out.println(F("n/a"));
    return;
  }
  switch (mode) {
    case MICROSDEXP_PIN_MODE_DIGITAL_OUTPUT: out.println(F("DIGITAL_OUTPUT")); break;
    case MICROSDEXP_PIN_MODE_PWM_OUTPUT:     out.println(F("PWM_OUTPUT")); break;
    case MICROSDEXP_PIN_MODE_DIGITAL_INPUT:  out.println(F("DIGITAL_INPUT")); break;
    case MICROSDEXP_PIN_MODE_INPUT_PULLUP:   out.println(F("INPUT_PULLUP")); break;
    case MICROSDEXP_PIN_MODE_ANALOG_INPUT:   out.println(F("ANALOG_INPUT")); break;
    case MICROSDEXP_PIN_MODE_INVALID:        out.println(F("absent")); break;
    default:                                 out.println(F("unknown")); break;
  }
}
#endif  // !I2CSDMODULE_MINIMAL


void I2CmicroSD::diagnostics (Print &out) {
  out.println(F("I2C microSD Expansion"));
  out.println(F("---------------------"));

  StatusFrame st;
  bool statusOk = readStatus(st);
  out.print(F("Module detected:   "));
  out.println(statusOk ? F("yes") : F("no"));

  out.print(F("Current Date/Time: "));
#if !defined(I2CSDMODULE_MINIMAL)
  {
    uint16_t yr = 0;
    uint8_t mo = 0, da = 0, hr = 0, mi = 0, se = 0;
    if (statusOk && readClock(&yr, &mo, &da, &hr, &mi, &se)) {
      diagPrintYear(out, yr);
      out.print('-'); diagPrintPad2(out, mo);
      out.print('-'); diagPrintPad2(out, da);
      out.print(' '); diagPrintPad2(out, hr);
      out.print(':'); diagPrintPad2(out, mi);
      out.print(':'); diagPrintPad2(out, se);
      out.println();
    } else {
      out.println(F("n/a"));
    }
  }
#else
  // CMD_CLOCK is compiled out of these flavors, like the other query APIs.
  out.println(F("n/a"));
#endif

  out.print(F("Protocol version:  "));
  if (statusOk) out.println((unsigned int)st.rev);
  else out.println(F("n/a"));

#if !defined(I2CSDMODULE_MINIMAL)
  char ver[I2CMICROSD_VERSION_BANNER_BYTES];
  uint8_t vlen = version(ver, sizeof(ver));
  out.print(F("Firmware version:  "));
  if (vlen > 0) {
    // The banner is three NUL-terminated lines and already ends in '\n',
    // so print it as-is: no extra prefix on the following lines, no blank row.
    out.print(ver);
    if (ver[vlen - 1] != '\n' && ver[vlen - 1] != '\r') out.println();
  } else {
    out.println(F("unknown"));
  }

  CardInfo ci;
  bool cardOk = statusOk && cardInfo(&ci);
  out.print(F("SD card detected:  "));
  out.println((cardOk && ci.mounted) ? F("yes") : F("no"));

  out.print(F("Filesystem:        "));
  if (cardOk) {
    switch (ci.fatType) {
      case 12: out.println(F("FAT12")); break;
      case 16: out.println(F("FAT16")); break;
      case 32: out.println(F("FAT32")); break;
      case 64: out.println(F("exFAT")); break;
      default: out.println(F("unknown")); break;
    }
  } else {
    out.println(F("n/a"));
  }

  out.print(F("Volume Name:       "));
  char label[16];
  if (cardOk && volumeName(label, sizeof(label)) && label[0] != '\0') {
    out.println(label);
  } else {
    out.println(F("(none)"));
  }

  uint64_t capacityBytes = cardOk ? (uint64_t)ci.sectorCount * 512ULL : 0;
  out.print(F("Capacity:          "));
  if (cardOk) {
    diagPrintBytes(out, capacityBytes);
    out.println();
  } else {
    out.println(F("n/a"));
  }

  out.print(F("Free space:        "));
  if (cardOk && ci.clusterCount > 0 && ci.freeClusters > 0) {
    // CARD_INFO carries no cluster size: derive it from the volume geometry,
    // snapped to the 512 B sector (as on other host ports).
    uint64_t approx = capacityBytes / ci.clusterCount;
    uint64_t clusterBytes = ((approx + 256) / 512) * 512;
    diagPrintBytes(out, (uint64_t)ci.freeClusters * clusterBytes);
    out.println();
  } else if (cardOk && ci.freeClusters == 0) {
    out.println(F("unknown")); // 0 = scan pending / card full
  } else {
    out.println(F("n/a"));
  }
#else
  out.println(F("Firmware version:  n/a (build flavor)"));
  out.println(F("SD card detected:  n/a (build flavor)"));
  out.println(F("Filesystem:        n/a (build flavor)"));
  out.println(F("Volume Name:       n/a (build flavor)"));
  out.println(F("Capacity:          n/a (build flavor)"));
  out.println(F("Free space:        n/a (build flavor)"));
#endif

  out.print(F("I2C address:       0x"));
  if (_addr < 0x10) out.print('0');
  out.println((unsigned int)_addr, HEX);

  out.print(F("I2C speed:         "));
  out.print(busClockHz() / 1000UL);
  out.println(F(" kHz (shared bus)"));

#if !defined(I2CSDMODULE_MINIMAL)
  uint32_t mhz = moduleClockHz();
  out.print(F("Module Clock:      "));
  if (mhz != 0) {
    out.print(mhz);
    out.println(F(" Hz"));
  } else {
    out.println(F("n/a"));
  }

  uint8_t modes[6];
  bool modesOk = readAllPinModes(modes);
  for (uint8_t i = 0; i < 6; ++i) {
    char pinName[4];
    writeSlotPinName(i, pinName);
    diagPrintPinLine(out, pinName, modesOk ? modes[i] : MICROSDEXP_PIN_MODE_INVALID, modesOk);
  }
#else
  out.println(F("Module Clock:      n/a (build flavor)"));
  for (uint8_t i = 0; i < 6; ++i) {
    char pinName[4];
    writeSlotPinName(i, pinName);
    out.print(F("PIN "));
    out.print(pinName);
    out.println(F(":           n/a (build flavor)"));
  }
#endif

  out.print(F("Communication:     "));
  out.println((statusOk && st.error == MICROSDEXP_ERR_NONE) ? F("OK") : F("CHECK"));
}


// ---- Non-blocking submit/poll API -----------------------------------------
#if !I2CMICROSD_NO_ASYNC
void I2CmicroSD::resetAsyncState() {
  // A reboot (or re-begin) wipes the module's RAM: any op we optimistically
  // tracked at submit time is gone and must not survive as a phantom file.
  _asyncPending = false;
  _fileOpen = false;
  _readMode = false;
  _readStarted = false;
  _appendMode = false;
  _written = 0;
  _baseWritten = 0;
  _cursorPos = 0;
  _cursorValid = false;
}

bool I2CmicroSD::submitOpenCmd(uint8_t cmd, const char *path,
                               MicroSDExpOp &op, uint8_t kind) {
  if (!fileModeAllowed()) return false;
  if (!validPath(path)) return false;
  if (_asyncPending) { _lastError = MICROSDEXP_INVALID; return false; }
  uint8_t db = 0;
  if (!readOpDone(db)) return false;     // bounded (~4 STATUS reads), no long wait

  I2C_BUS.beginTransmission(_addr);
  I2C_BUS.write(cmd);
  size_t i = 0;
  while (path[i] != '\0' && i < (size_t)(I2CMICROSD_PATH_MAX - 1)) {
    I2C_BUS.write((uint8_t)path[i]);
    i++;
  }
  I2C_BUS.write((uint8_t)0);
  uint8_t err = I2C_BUS.endTransmission(true);
  _wireErrLast = err;
  _lastError = normalizeWire(err);
  if (err != 0) return false;

  op.set(db, kind);
  _asyncPending = true;
  _appendMode = false;
  _readMode = (kind == MICROSDEXP_OP_OPEN_READ);
  _readStarted = false;
  _written = 0;
  _fileOpen = (kind == MICROSDEXP_OP_OPEN_WRITE || kind == MICROSDEXP_OP_OPEN_READ);
  return true;
}

bool I2CmicroSD::beginOpenWrite(const char *path, MicroSDExpOp &op) {
  return submitOpenCmd(MICROSDEXP_CMD_OPEN_WRITE, path, op, MICROSDEXP_OP_OPEN_WRITE);
}

bool I2CmicroSD::beginOpenRead(const char *path, MicroSDExpOp &op) {
  return submitOpenCmd(MICROSDEXP_CMD_OPEN_READ, path, op, MICROSDEXP_OP_OPEN_READ);
}

bool I2CmicroSD::beginClose(MicroSDExpOp &op) {
  if (_asyncPending) { _lastError = MICROSDEXP_INVALID; return false; }
  if (_appendMode) {  // append chunks are atomic; no module op to wait for
    _fileOpen = false;
    _appendMode = false;
    _readStarted = false;
    _lastError = MICROSDEXP_OK;
    return false;
  }
  if (!_fileOpen) return false;
  uint8_t db = 0;
  if (!readOpDone(db)) return false;
  uint8_t err = sendCmd(MICROSDEXP_CMD_CLOSE_FLUSH, nullptr, 0, true);
  if (err != 0) { _lastError = normalizeWire(err); return false; }
  op.set(db, MICROSDEXP_OP_CLOSE);
  _asyncPending = true;
  return true;
}

bool I2CmicroSD::beginFormat(uint8_t mode, MicroSDExpOp &op) {
  if (!fileModeAllowed()) return false;
  if (mode > 2 || _asyncPending) { _lastError = MICROSDEXP_INVALID; return false; }
  uint8_t db = 0;
  if (!readOpDone(db)) return false;
  uint8_t m = mode;
  uint8_t err = sendCmd(MICROSDEXP_CMD_FORMAT, &m, 1, true);
  if (err != 0) { _lastError = normalizeWire(err); return false; }
  op.set(db, MICROSDEXP_OP_FORMAT);
  _asyncPending = true;
  return true;
}

bool I2CmicroSD::beginQuery(uint8_t cmd, const char *path, MicroSDExpOp &op) {
  if (!fileModeAllowed()) return false;
  if (_asyncPending) { _lastError = MICROSDEXP_INVALID; return false; }
  uint8_t db = 0;
  if (!readOpDone(db)) return false;
  if (path && path[0] != '\0' && !submitFilename(path)) return false;
  if (sendCmd(cmd, nullptr, 0, true) != 0) return false;
  op.set(db, MICROSDEXP_OP_QUERY);
  _asyncPending = true;
  return true;
}

MicroSDExpOpStatus I2CmicroSD::pollOp(MicroSDExpOp &op) {
  if (op._complete) {
    return (MicroSDExpOpStatus)op._result;
  }
  StatusFrame st;
  if (!readStatus(st)) return MicroSDExpOpStatus::IoError;
  if (st.opDone == op._doneBefore) return MicroSDExpOpStatus::Busy;
  if (!_asyncPending) {  // no live operation of ours: release the token cleanly
    op._complete = 1;
    op._result = (int8_t)MicroSDExpOpStatus::Ok;
    return MicroSDExpOpStatus::Ok;
  }
  _asyncPending = false;
  if (st.error != 0 &&
      (op._kind == MICROSDEXP_OP_OPEN_WRITE || op._kind == MICROSDEXP_OP_OPEN_READ)) {
    // submitOpenCmd() set _fileOpen optimistically at submission time. An OPEN
    // that fails at completion must not leave a phantom file behind.
    _fileOpen = false;
    _readMode = false;
    _readStarted = false;
  } else {
    switch (op._kind) {
      case MICROSDEXP_OP_OPEN_WRITE:
        _baseWritten = st.result;
        _readMode = false;
        _cursorPos = 0;
        _cursorValid = true;
        _cursorAtMs = millis();
        break;
      case MICROSDEXP_OP_OPEN_READ:
        // Lazy prime: the first read()/readNow() sends CMD_READ.
        _baseWritten = st.result;
        _readMode = true;
        _readStarted = false;
        _cursorPos = 0;
        _cursorValid = true;
        _cursorAtMs = millis();
        break;
      case MICROSDEXP_OP_CLOSE:
        _fileOpen = false;
        _readMode = false;
        _readStarted = false;
        break;
      case MICROSDEXP_OP_FORMAT:
        _cursorPos = 0;
        _cursorValid = false;
        break;
      default:
        break;
    }
  }
  if (st.error == 0) {
    _lastError = MICROSDEXP_OK;
  } else {
    _lastError = (st.error == MICROSDEXP_ERR_OPEN) ? MICROSDEXP_OPEN_FAIL
                                                   : MICROSDEXP_CARD_ERR;
  }
  MicroSDExpOpStatus result = (st.error == 0) ? MicroSDExpOpStatus::Ok
                                              : MicroSDExpOpStatus::Failed;
  op._complete = 1;
  op._result = (int8_t)result;
  return result;
}

size_t I2CmicroSD::writeNow(const uint8_t *buf, size_t len) {
  if (!buf || len == 0 || !_fileOpen || _asyncPending) {
    _lastError = MICROSDEXP_NO_FILE;
    return 0;
  }
  if (_readMode || _readStarted) {  // read-only handle or active read stream
    _lastError = MICROSDEXP_INVALID;
    return 0;
  }
  if (_appendMode) { _lastError = MICROSDEXP_INVALID; return 0; }
  if (len > I2CMICROSD_CHUNK_BYTES) len = I2CMICROSD_CHUNK_BYTES;
  StatusFrame st;
  if (!readStatus(st)) { _lastError = MICROSDEXP_NO_MODULE; return 0; }
  if (st.state == MICROSDEXP_ST_ERROR) { _lastError = MICROSDEXP_CARD_ERR; return 0; }
  if (st.rxFree < (uint16_t)len) return 0;   // would block: try again next pass
  uint8_t err = sendCmd(MICROSDEXP_CMD_WRITE, buf, len, true);
  if (err != 0) { _lastError = normalizeWire(err); return 0; }
  _written += (uint32_t)len;
  if (_cursorValid) {
    _cursorPos += (uint64_t)len;
    _cursorAtMs = millis();
  }
  _lastError = MICROSDEXP_OK;
  return len;
}

size_t I2CmicroSD::readNow(uint8_t *buf, size_t len) {
  if (!buf || len == 0 || !_fileOpen || _asyncPending) {
    if (!_fileOpen) _lastError = MICROSDEXP_NO_FILE;
    return 0;
  }
  if (_appendMode) { _lastError = MICROSDEXP_INVALID; return 0; }
  if (!_readStarted) {
    // Prime lazily on the first readNow() call.
    if (sendCmd(MICROSDEXP_CMD_READ, nullptr, 0, true) != 0) {
      // No stream was primed: release the module's file and drop the handle,
      // as a failed blocking read() does.
      (void)sendCmd(MICROSDEXP_CMD_CLOSE_FLUSH, nullptr, 0, true);
      _fileOpen = false;
      _readMode = false;
      _readStarted = false;
      _lastError = MICROSDEXP_NO_FILE;
      return 0;
    }
    _readStarted = true;
  }
  _cursorValid = false;
  StatusFrame st;
  if (!readStatus(st)) { _lastError = MICROSDEXP_NO_MODULE; return 0; }
  if (st.state == MICROSDEXP_ST_ERROR) { _lastError = MICROSDEXP_CARD_ERR; return 0; }
  if (st.txAvail == 0) {
    if (st.state == MICROSDEXP_ST_COMPLETE) _readStarted = false;  // EOF
    return 0;                                // nothing staged right now
  }
  uint8_t err = sendCmd(MICROSDEXP_CMD_READ, nullptr, 0, false);
  if (err != 0) { _lastError = MICROSDEXP_CARD_ERR; return 0; }
  size_t want = st.txAvail;
  if (want > len) want = len;
  if (want > _readChunk) want = _readChunk;
  if (want == 0) return 0;
  size_t n = receiveBytes(buf, want);
  _lastError = MICROSDEXP_OK;
  return n;
}

uint32_t I2CmicroSD::committedBytes() {
  StatusFrame st;
  if (!readStatus(st)) return 0;
  return st.result;
}
#endif  // !I2CMICROSD_NO_ASYNC

#endif  // !Tinyi2cStorage
