// I2C_microSD_Expansion_Tiny.cpp — the reduced file-core build: TinyWireM on
// the ATtiny USI parts, or Wire when I2CMICROSD_TINY_TRANSPORT_WIRE=1.
//
// This is a separate, deliberately small implementation rather than the full
// protocol core with pieces switched off. On an 8 KB part every hundred bytes
// is a feature budget, and a tiny host only needs the file core: open a file
// for read, write or append, move bytes, close it, and ask whether a name
// exists or how big it is. Everything else in the library — capability
// discovery, directory listing, diagnostics, the pin/bit-bang/PWM block, the
// clock, format, reboot, the non-blocking API — is outside this build.
//
// The wire protocol is the same as the full build: repeated-START reads, an
// opDone baseline captured before every command, the CLOSE_FLUSH barrier, a
// commit-byte target before close returns, and NO_CARD classification of a
// NACK from a card command. The differences are deliberate:
//
//   * fixed poll budgets instead of millis()-scaled timeouts. The USI runs at
//     one fixed clock and TinyWireM has no setClock(), so a wall-clock scaler
//     would be dead weight; one poll is one STATUS transaction (~1.4 ms at
//     100 kHz), and the budgets in the config header are counted in polls.
//   * 16-byte chunks and strict 8.3 names (TinyWireM's 32-byte buffer).
//   * no millis()/micros() in the library at all: a tiny sketch that never
//     blinks does not drag the timer interrupt in with it.
//   * one transport object for both host classes: TinyWireM where the part has
//     USI, Wire when I2CMICROSD_TINY_TRANSPORT_WIRE=1 (Nano/Uno, ESP8266,
//     ESP32). The core is identical; only the object and its error codes differ.
//
// Tinyi2cStorage must be defined for the whole build (-DTinyi2cStorage), not
// just in the sketch: the header and both implementation files must agree, or
// the link fails (by design — see the header).
#include "I2C_microSD_Expansion.h"

#if defined(Tinyi2cStorage)

// The tiny core drives one I2C object. Both libraries expose the same
// begin/beginTransmission/write/endTransmission/requestFrom/available/read
// surface, with one difference that matters: Wire's requestFrom() returns the
// byte count (0 = failure) and TinyWireM's returns a USI state code (0 =
// success). requestFromOk() and normalizeWire() keep that split in one place.
#if I2CMICROSD_TINY_TRANSPORT_WIRE
#define I2C_BUS Wire
#else
#define I2C_BUS TinyWireM
#endif

#if I2CMICROSD_GLOBAL_STATE
// Shared state layout, when a single instance is all a build ever has.
uint8_t I2CmicroSD::_scratch[I2CMICROSD_SCRATCH_BYTES];
MicroSDExpFile I2CmicroSD::_activeFile;
#endif

namespace {

// Card commands are NACKed while no card is inserted; sendCmd() turns that
// into MICROSDEXP_NO_CARD instead of a generic bus failure.
bool isCardCommandTiny(uint8_t cmd) {
  return (cmd >= 0x02 && cmd <= 0x0B) ||
         (cmd >= 0x21 && cmd <= 0x25) ||
         cmd == 0x28 || cmd == 0x29 || cmd == 0x30 || cmd == 0x31;
}

size_t textLengthTiny(const char *s) {
  size_t n = 0;
  while (s[n]) n++;
  return n;
}

// True when the module answered a read request: Wire's requestFrom() returns
// a byte count (0 = nothing arrived), TinyWireM's a state code (0 = the
// transfer succeeded). This is the one place the two are reconciled.
bool requestFromOk(uint8_t addr, uint8_t len) {
#if I2CMICROSD_TINY_TRANSPORT_WIRE
  return I2C_BUS.requestFrom((int)addr, (int)len) != 0;
#else
  return I2C_BUS.requestFrom(addr, len) == 0;
#endif
}

}  // namespace

I2CmicroSD::I2CmicroSD()
    : _addr(I2CMICROSD_DEFAULT_ADDRESS),
      _lastError(MICROSDEXP_OK),
      _fileOpen(false),
      _appendMode(false),
      _readMode(false),
      _readStarted(false),
      _wireBegun(false),
      _wireErrLast(0),
      _baseWritten(0),
      _written(0) {
  _activeFile.reset();
}

bool I2CmicroSD::begin(uint8_t address) {
  _addr = address;
  if (!_wireBegun) {
    I2C_BUS.begin();
    _wireBegun = true;
  }
  StatusFrame st;
  if (readStatus(st)) {
    _lastError = MICROSDEXP_OK;
    return true;
  }
  // Re-addressed modules only: adopt an address in the I2C_SET_ADDR range if
  // it presents a rev-2 STATUS frame with bounded state/error bytes. A bare
  // 12-byte reply is not enough to adopt an arbitrary device.
  for (uint8_t addr = 0x6A; addr <= 0x6F; addr++) {
    if (addr == address) continue;
    uint8_t saved = _addr;
    _addr = addr;
    bool plausible = readStatus(st) && st.rev == 2 &&
                     st.state <= MICROSDEXP_ST_OVERFLOW &&
                     st.error <= MICROSDEXP_ERR_OVERFLOW;
    if (plausible) {
      _lastError = MICROSDEXP_OK;
      return true;  // _addr stays on the confirmed address
    }
    _addr = saved;
  }
  _lastError = MICROSDEXP_NO_MODULE;
  return false;
}

// The tiny core has no bus configuration on either transport: the clock
// argument keeps the same call shape as the full build and is ignored here.
// On a Wire board call Wire.setClock() yourself before begin() if you need a
// rate other than the core's default.
bool I2CmicroSD::begin(uint8_t address, uint32_t clockHz) {
  (void)clockHz;
  return begin(address);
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

// ---- Transport ------------------------------------------------------------

bool I2CmicroSD::cardPresentRaw() {
  I2C_BUS.beginTransmission(_addr);
  I2C_BUS.write(MICROSDEXP_CMD_CARD_PRESENT);
  if (I2C_BUS.endTransmission(false) != 0) return true;  // unknown: don't mislabel
  uint8_t present = 0;
  if (receiveBytes(&present, 1) < 1) return true;
  return present != 0;
}

uint8_t I2CmicroSD::sendCmd(uint8_t cmd, const uint8_t *data, size_t len, bool stop) {
  I2C_BUS.beginTransmission(_addr);
  I2C_BUS.write(cmd);
  for (size_t i = 0; i < len; i++) {
    I2C_BUS.write(data[i]);
  }
  uint8_t err = I2C_BUS.endTransmission(stop);
  _wireErrLast = err;
  if (err != 0 && cmd != MICROSDEXP_CMD_CARD_PRESENT &&
      isCardCommandTiny(cmd) && !cardPresentRaw()) {
    _lastError = MICROSDEXP_NO_CARD;
  } else {
    _lastError = normalizeWire(err);
  }
  return err;
}

// Drain the answer in I2CMICROSD_READ_CHUNK_BYTES requests: the tiny flavor is
// buffer-safe only at 16 bytes, on either transport. Stop on no progress.
size_t I2CmicroSD::receiveBytes(uint8_t *buf, size_t len) {
  size_t n = 0;
  while (n < len) {
    size_t remaining = len - n;
    uint8_t req = (remaining > I2CMICROSD_READ_CHUNK_BYTES)
                      ? (uint8_t)I2CMICROSD_READ_CHUNK_BYTES
                      : (uint8_t)remaining;
    if (!requestFromOk(_addr, req)) break;
    size_t before = n;
    while (I2C_BUS.available() > 0) {
      if (n >= len) break;
      buf[n++] = (uint8_t)I2C_BUS.read();
    }
    if (n == before) break;  // short bus response
  }
  return n;
}

// The two libraries number their failures differently, so the table follows the
// transport that produced the code.
MicroSDExpError I2CmicroSD::normalizeWire(uint8_t wireErr) const {
#if I2CMICROSD_TINY_TRANSPORT_WIRE
  switch (wireErr) {  // Wire/TwoWire endTransmission() status
    case 0:
      return MICROSDEXP_OK;
    case 2:
      return MICROSDEXP_NO_MODULE;  // NACK on address
    case 3:
      return MICROSDEXP_INVALID;    // NACK on data (command rejected / no space)
    case 1:
      return MICROSDEXP_OVERFLOW;   // data too long for the TX buffer
    case 5:
      return MICROSDEXP_TIMEOUT;    // bus timeout
    default:
      return MICROSDEXP_CARD_ERR;
  }
#else
  switch (wireErr) {  // USI_TWI_Master.h state codes (renumbered from Atmel's)
    case 0:
      return MICROSDEXP_OK;
    case 1:
      return MICROSDEXP_NO_MODULE;  // USI_TWI_NO_ACK_ON_ADDRESS
    case 2:
      return MICROSDEXP_INVALID;    // USI_TWI_NO_ACK_ON_DATA
    case 5:
      return MICROSDEXP_TIMEOUT;    // data collision, the bus was lost
    default:
      // 3/4 started or stopped uncleanly, 8/9 staging-buffer state. Keeping
      // these out of the jump table matters on an 8 KB part.
      return MICROSDEXP_CARD_ERR;
  }
#endif
}

bool I2CmicroSD::readStatus(StatusFrame &out) {
  // Repeated START: no STOP between the command byte and the read, or the
  // module discards the command.
  if (sendCmd(MICROSDEXP_CMD_STATUS, nullptr, 0, false) != 0) return false;
  if (receiveBytes(_scratch, 12) < 12) return false;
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

// Capture opDone BEFORE submitting a command. A failed pre-read must not fall
// back to 0: any nonzero opDone would then look like a fresh completion.
bool I2CmicroSD::readOpDone(uint8_t &opDone) {
  StatusFrame st;
  for (uint8_t i = 0; i < 4; i++) {
    if (readStatus(st)) {
      opDone = st.opDone;
      return true;
    }
  }
  _lastError = MICROSDEXP_NO_MODULE;
  return false;
}

// Both wait functions take the same arguments as the full build and ignore the
// millisecond budgets: on this host a poll is one STATUS transaction, so the
// budget is counted in polls (I2CMICROSD_TINY_*_POLLS).
int I2CmicroSD::waitForOpComplete(uint8_t doneBefore, uint32_t timeoutMs, bool scale) {
  (void)timeoutMs;
  (void)scale;
  for (uint16_t poll = 0; poll < I2CMICROSD_TINY_OP_POLLS; poll++) {
    StatusFrame st;
    if (!readStatus(st)) continue;  // bus-paced retry, no sleep
    if (st.opDone != doneBefore &&
        (st.state == MICROSDEXP_ST_TX_READY ||
         st.state == MICROSDEXP_ST_COMPLETE ||
         st.state == MICROSDEXP_ST_ERROR)) {
      _lastError = MICROSDEXP_OK;
      return (int)st.error;  // 0 = COMPLETE
    }
  }
  _lastError = MICROSDEXP_TIMEOUT;
  return -1;
}

bool I2CmicroSD::waitForCommitted(uint32_t target, uint32_t timeoutMs) {
  (void)timeoutMs;
  for (uint16_t poll = 0; poll < I2CMICROSD_TINY_COMMIT_POLLS; poll++) {
    StatusFrame st;
    if (!readStatus(st)) continue;
    if (st.state == MICROSDEXP_ST_ERROR) {
      _lastError = MICROSDEXP_CARD_ERR;
      return false;
    }
    if (st.result >= target) {
      return true;
    }
  }
  _lastError = MICROSDEXP_TIMEOUT;
  return false;
}

// Idle-flush barrier: if no I2C has happened for ~5 s the module closes the
// file itself and advances opDone, so the next wait would be mis-tracked.
bool I2CmicroSD::barrierCloseFlush() {
  uint8_t db = 0;
  if (!readOpDone(db)) return false;
  if (sendCmd(MICROSDEXP_CMD_CLOSE_FLUSH, nullptr, 0, true) != 0) return false;
  return waitForOpComplete(db, I2CMICROSD_OP_TIMEOUT_MS) == 0;
}

// ---- Paths ----------------------------------------------------------------

// Strict 8.3: FILENAME.EXT or DIR/FILENAME.EXT, one '/' maximum, each
// component <= 12 chars (8 + dot + 3), path <= 24 characters plus NUL.
bool I2CmicroSD::validPath(const char *path) {
  if (!path || path[0] == '\0' || path[0] == '/') {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  uint8_t slashes = 0;
  uint8_t compLen = 0;
  uint8_t dotSeen = 0;
  for (size_t i = 0; path[i] != '\0'; i++) {
    if (i >= (size_t)(I2CMICROSD_PATH_MAX - 1)) {
      _lastError = MICROSDEXP_INVALID;
      return false;
    }
    char c = path[i];
    if (c == '/') {
      if (compLen == 0 || ++slashes > 1) {
        _lastError = MICROSDEXP_INVALID;
        return false;
      }
      compLen = 0;
      dotSeen = 0;
    } else if (c == '.') {
      if (++compLen > 12 || ++dotSeen > 1) {
        _lastError = MICROSDEXP_INVALID;
        return false;
      }
    } else if (++compLen > 12) {
      _lastError = MICROSDEXP_INVALID;
      return false;
    }
  }
  return true;
}

// Store path via 0x01; the next operation command consumes it.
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

// 0x01 path -> query command -> opDone wait -> latched STATUS.result.
int I2CmicroSD::legacyOp(uint8_t cmd, const char *path, uint32_t *resultOut) {
  uint8_t doneBefore = 0;
  if (!readOpDone(doneBefore)) {
    if (resultOut) *resultOut = 0;
    return 102;
  }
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
  if (err != 0) {
    _lastError = (err == MICROSDEXP_ERR_OPEN) ? MICROSDEXP_OPEN_FAIL : MICROSDEXP_CARD_ERR;
  } else {
    _lastError = MICROSDEXP_OK;
  }
  return err;
}

bool I2CmicroSD::housekeepingAllowed() {
  if (_fileOpen) {
    _lastError = MICROSDEXP_INVALID;  // one handle at a time: close first
    return false;
  }
  return true;
}

// ---- File core ------------------------------------------------------------

bool I2CmicroSD::openWrite(const char *path) {
  if (!validPath(path)) return false;
  _appendMode = false;
  _readMode = false;
  for (uint8_t attempt = 0; attempt < 6; attempt++) {
    (void)barrierCloseFlush();
    uint8_t doneBefore = 0;
    if (!readOpDone(doneBefore)) return false;

    I2C_BUS.beginTransmission(_addr);
    I2C_BUS.write(MICROSDEXP_CMD_OPEN_WRITE);
    for (size_t i = 0; path[i] != '\0' && i < (size_t)(I2CMICROSD_PATH_MAX - 1); i++) {
      I2C_BUS.write((uint8_t)path[i]);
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
      _lastError = MICROSDEXP_OK;
      return true;
    }
    _lastError = (opErr == -1) ? MICROSDEXP_TIMEOUT : MICROSDEXP_OPEN_FAIL;
    delay(200);
  }
  _fileOpen = false;
  return false;
}

bool I2CmicroSD::openRead(const char *path) {
  if (!validPath(path)) return false;
  _appendMode = false;
  _readMode = true;
  for (uint8_t attempt = 0; attempt < 6; attempt++) {
    (void)barrierCloseFlush();
    uint8_t doneBefore = 0;
    if (!readOpDone(doneBefore)) return false;

    I2C_BUS.beginTransmission(_addr);
    I2C_BUS.write(MICROSDEXP_CMD_OPEN_READ);
    for (size_t i = 0; path[i] != '\0' && i < (size_t)(I2CMICROSD_PATH_MAX - 1); i++) {
      I2C_BUS.write((uint8_t)path[i]);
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
      if (sendCmd(MICROSDEXP_CMD_READ, nullptr, 0, true) != 0) {
        // No stream was primed. Close the module's file and fail the open: a
        // handle here would read as an empty file with no error.
        (void)sendCmd(MICROSDEXP_CMD_CLOSE_FLUSH, nullptr, 0, true);
        _fileOpen = false;
        _readStarted = false;
        _lastError = MICROSDEXP_NO_FILE;
        return false;
      }
      _readStarted = true;
      _fileOpen = true;
      _written = 0;
      StatusFrame st;
      if (readStatus(st)) _baseWritten = st.result;
      _lastError = MICROSDEXP_OK;
      return true;
    }
    _lastError = (opErr == -1) ? MICROSDEXP_TIMEOUT : MICROSDEXP_OPEN_FAIL;
    delay(200);
  }
  _fileOpen = false;
  return false;
}

#if I2CMICROSD_TINY_APPEND
bool I2CmicroSD::openAppend(const char *path) {
  if (!validPath(path)) return false;
  // No module OPEN is issued: each write() is one atomic APPEND (0x01 + 0x04
  // + payload), so the module opens, appends and closes on its own.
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
  _lastError = MICROSDEXP_OK;
  return true;
}

bool I2CmicroSD::appendChunk(const uint8_t *data, size_t len) {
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
#endif  // I2CMICROSD_TINY_APPEND

// Flow-paced push: only send when the module reports room for the whole chunk.
bool I2CmicroSD::pushWriteBlock(const uint8_t *data, size_t len) {
  for (uint16_t attempt = 0; attempt < I2CMICROSD_TINY_FLOW_POLLS; attempt++) {
    StatusFrame st;
    if (!readStatus(st)) continue;
    if (st.state == MICROSDEXP_ST_ERROR) {
      _lastError = MICROSDEXP_CARD_ERR;
      return false;
    }
    if (st.rxFree < (uint16_t)len) continue;
    if (sendCmd(MICROSDEXP_CMD_WRITE, data, len, true) == 0) return true;
    // rxFree said there was room but the transfer was NACKed (split across
    // buffers): re-check flow control rather than sleeping blind.
  }
  _lastError = MICROSDEXP_TIMEOUT;
  return false;
}

size_t I2CmicroSD::write(const uint8_t *buf, size_t len) {
  if (len == 0) {
    _lastError = MICROSDEXP_OK;
    return 0;
  }
  if (!buf || !_fileOpen) {
    _lastError = MICROSDEXP_NO_FILE;
    return 0;
  }
  if (_readMode) {
    _lastError = MICROSDEXP_INVALID;  // read handle is write-only
    return 0;
  }
  size_t off = 0;
  while (off < len) {
    size_t chunk = (len - off) > I2CMICROSD_CHUNK_BYTES ? I2CMICROSD_CHUNK_BYTES : (len - off);
#if I2CMICROSD_TINY_APPEND
    bool ok = _appendMode ? appendChunk(buf + off, chunk) : pushWriteBlock(buf + off, chunk);
#else
    bool ok = pushWriteBlock(buf + off, chunk);
#endif
    if (!ok) {
      _written += (uint32_t)off;
      return off;  // partial accept reported; caller syncs/closes
    }
    off += chunk;
  }
  _written += (uint32_t)off;
  _lastError = MICROSDEXP_OK;
  return off;
}

// STATUS -> txAvail -> repeated-START drain; ends on length, COMPLETE (EOF)
// or ERROR.
size_t I2CmicroSD::read(uint8_t *buf, size_t len) {
  if (len == 0) {
    _lastError = MICROSDEXP_OK;
    return 0;
  }
  if (!buf || !_fileOpen) {
    _lastError = MICROSDEXP_NO_FILE;
    return 0;
  }
  if (_appendMode) {
    _lastError = MICROSDEXP_INVALID;  // append handle is write-only
    return 0;
  }
  size_t got = 0;
  bool complete = false;
  for (uint16_t poll = 0; poll < I2CMICROSD_TINY_COMMIT_POLLS && got < len; poll++) {
    StatusFrame st;
    if (!readStatus(st)) continue;
    if (st.state == MICROSDEXP_ST_ERROR) {
      _lastError = MICROSDEXP_CARD_ERR;
      return got;
    }
    if (st.txAvail > 0) {
      if (sendCmd(MICROSDEXP_CMD_READ, nullptr, 0, false) != 0) {
        _lastError = MICROSDEXP_CARD_ERR;
        return got;
      }
      size_t want = st.txAvail;
      size_t remain = len - got;
      if (want > remain) want = remain;
      if (want > I2CMICROSD_READ_CHUNK_BYTES) want = I2CMICROSD_READ_CHUNK_BYTES;
      if (want == 0) continue;
      got += receiveBytes(buf + got, want);
      continue;
    }
    if (st.state == MICROSDEXP_ST_COMPLETE) {
      complete = true;
      break;  // EOF
    }
  }
  if (!complete && got < len) {
    // The poll budget ran out before the module said COMPLETE: this is a
    // truncated read, not a short file. The bytes already copied stay valid.
    _lastError = MICROSDEXP_TIMEOUT;
    return got;
  }
  _lastError = MICROSDEXP_OK;
  return got;  // read length is the return value
}

bool I2CmicroSD::sync() {
  if (!_fileOpen) return true;     // nothing open
  if (_appendMode) return true;    // append committed per chunk
  if (_readStarted) return true;   // reads need no commit wait
  if (_written == 0 && _lastError != MICROSDEXP_OK) return true;  // keep latch
  bool ok = waitForCommitted(_baseWritten + _written, I2CMICROSD_COMMIT_TIMEOUT_MS);
  if (ok) {
    _lastError = MICROSDEXP_OK;
  } else if (_lastError == MICROSDEXP_OK) {
    _lastError = MICROSDEXP_TIMEOUT;
  }
  return ok;
}

bool I2CmicroSD::close() {
  if (!_fileOpen) return true;  // idempotent
  if (_appendMode) {
    _fileOpen = false;
    _appendMode = false;
    _readStarted = false;
    _lastError = MICROSDEXP_OK;
    return true;
  }
  bool ok = sync();
  uint8_t db = 0;
  if (!readOpDone(db)) {
    _fileOpen = false;
    _readStarted = false;
    return false;
  }
  if (sendCmd(MICROSDEXP_CMD_CLOSE_FLUSH, nullptr, 0, true) != 0) {
    _lastError = MICROSDEXP_CARD_ERR;
    _fileOpen = false;
    _readStarted = false;
    return false;
  }
  int cw = waitForOpComplete(db, I2CMICROSD_OP_TIMEOUT_MS);
  _fileOpen = false;
  _readStarted = false;
  if (cw != 0) {
    _lastError = (cw == -1) ? MICROSDEXP_TIMEOUT : MICROSDEXP_CARD_ERR;
    ok = false;
  } else {
    _lastError = MICROSDEXP_OK;
  }
  return ok;
}

// ---- Queries --------------------------------------------------------------

bool I2CmicroSD::exists(const char *path, bool *out) {
  if (out) *out = false;
  if (writeCommitActive()) { _lastError = MICROSDEXP_INVALID; return false; }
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

bool I2CmicroSD::fileSize(const char *path, uint32_t *out) {
  if (out) *out = 0;
  if (writeCommitActive()) { _lastError = MICROSDEXP_INVALID; return false; }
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

bool I2CmicroSD::remove(const char *path) {
  if (!housekeepingAllowed()) return false;
  if (!validPath(path)) return false;
  return legacyOp(MICROSDEXP_CMD_REMOVE_FILE, path, nullptr) == 0;
}

// ---- One-shot helpers -----------------------------------------------------

bool I2CmicroSD::writeFile(const char *path, const uint8_t *data, size_t len) {
  if (!path || !data) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  if (!openWrite(path)) return false;
  if (len != 0 && write(data, len) != len) {
    close();
    return false;
  }
  return close();  // syncs and commits before returning
}

#if I2CMICROSD_TINY_APPEND
bool I2CmicroSD::appendFile(const char *path, const uint8_t *data, size_t len) {
  if (!path || !data) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  if (!openAppend(path)) return false;
  if (len != 0 && write(data, len) != len) {
    close();
    return false;
  }
  return close();  // each chunk was already committed atomically
}
#endif  // I2CMICROSD_TINY_APPEND

bool I2CmicroSD::writeText(const char *path, const char *text) {
  if (!text) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  return writeFile(path, reinterpret_cast<const uint8_t *>(text), textLengthTiny(text));
}

#if I2CMICROSD_TINY_APPEND
bool I2CmicroSD::appendText(const char *path, const char *text) {
  if (!text) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  return appendFile(path, reinterpret_cast<const uint8_t *>(text), textLengthTiny(text));
}
#endif  // I2CMICROSD_TINY_APPEND

// ---- C-style file API -----------------------------------------------------

extern "C" MicroSDExpFile *openFile(I2CmicroSD *b, const char *path, const char *mode) {
  if (!b || !path || !mode) return nullptr;
  char m = mode[0];
  bool ok = false;
  uint8_t mCode = 0;
  if (m == 'w' || m == 'W') {
    ok = b->openWrite(path);
    mCode = 1;
  }
#if I2CMICROSD_TINY_APPEND
  else if (m == 'a' || m == 'A') {
    ok = b->openAppend(path);
    mCode = 2;
  }
#endif
  else if (m == 'r' || m == 'R') {
    ok = b->openRead(path);
    mCode = 0;
  }
  else {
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

// ---- Expansion pins -------------------------------------------------------
// The module drives its six spare pins itself: the host sends only a mode and
// a control byte, so a tiny sketch can blink an LED without spending one of
// its own five GPIO pins. Opt-in with -DI2CMICROSD_TINY_PINS=1.
#if I2CMICROSD_TINY_PINS

// No per-pin mode cache: the tiny flavor has no RAM to spare and no EEPROM
// concern (the module applies modes in RAM until savePINMode()).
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
  if (mode > MICROSDEXP_PIN_MODE_ANALOG_INPUT) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  _scratch[0] = mode;
  return sendCmd(cmd, _scratch, 1, true) == 0;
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

// PA0 has no PWM mode; the module NACKs it, so it is rejected here instead.
bool I2CmicroSD::pwmWrite(uint8_t pin, uint8_t duty) {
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

void I2CmicroSD::savePINMode() {
  sendCmd(MICROSDEXP_CMD_SAVEEEPROM, nullptr, 0, true);
}

#endif  // I2CMICROSD_TINY_PINS

#undef I2C_BUS

#endif  // Tinyi2cStorage
