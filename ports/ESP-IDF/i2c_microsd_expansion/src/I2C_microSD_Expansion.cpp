// I2C_microSD_Expansion.cpp — native ESP-IDF port. Transport uses
// driver/i2c_master.h (IDF 5.2+). Zero heap, fixed buffers, LE via shifts.
#include "I2C_microSD_Expansion.h"

#include <string.h>

#include "driver/i2c_master.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "i2c_microsd";
static const int I2C_TRANSFER_TIMEOUT_MS = 2000;

static uint32_t msNow() {
  return (uint32_t)(esp_timer_get_time() / 1000);
}

static void delayMs(uint32_t ms) {
  if (ms == 0) return;
  if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
    vTaskDelay(pdMS_TO_TICKS(ms));
  } else {
    esp_rom_delay_us(ms * 1000);
  }
}

#if I2CMICROSD_GLOBAL_STATE
// Legacy shared state (smallest RAM, single-instance builds only). By default
// these live on each I2CmicroSD instance instead — see I2CMICROSD_GLOBAL_STATE.
uint8_t I2CmicroSD::_scratch[I2CMICROSD_SCRATCH_BYTES];
MicroSDExpFile I2CmicroSD::_activeFile;
#endif

// Cheap plausibility check for the CMD_VERSION identification answer; avoids
// string.h. The banner always contains a '.' and a digit (e.g. "v1.0.0"),
// which is enough to reject an unrelated device answering the address probe.
#if !defined(Tinyi2cStorage) && !defined(I2CSDMODULE_MINIMAL)
static bool hasVersionToken(const char *s) {
  bool dot = false;
  bool digit = false;
  for (; *s; ++s) {
    if (*s == '.') dot = true;
    if (*s >= '0' && *s <= '9') digit = true;
  }
  return dot && digit;
}
#endif  // !Tinyi2cStorage && !I2CSDMODULE_MINIMAL


I2CmicroSD::I2CmicroSD()
    : _caps{},
      _capsOk(false),
      _capsAttempted(false),
      _addr(I2CMICROSD_DEFAULT_ADDRESS),
      _sclHz(0),
      _pollMs(I2CMICROSD_POLL_MS),
      _flowPollMs(I2CMICROSD_FLOW_POLL_MS),
      _readChunk(I2CMICROSD_READ_CHUNK_BYTES),
      _lastError(MICROSDEXP_OK),
      _fileOpen(false),
      _appendMode(false),
      _readStarted(false),
      _readOnly(false),
      _readWrite(false),
      _cursorValid(false),
      _cursor(0),
      _cursorMs(0),
      _wireBegun(false),
      _wireErrLast(0),
      _bus(nullptr),
      _dev(nullptr),
      _busOwned(false),
      _pendingTxLen(0),
      _baseWritten(0),
      _written(0),
      _lastActiveMs(0) {
  for (int i = 0; i < 8; i++) {
    _pinLastMode[i] = 0xFF;  // 0xFF = "unknown"; first real apply is never a no-op
  }
#if !I2CMICROSD_GLOBAL_STATE
  _activeFile.open = 0;
  _activeFile.error = 0;
  _activeFile.mode = 0;
  _activeFile._pad = 0;
  _activeFile.len = 0;
  _activeFile.dummy = 0;
  _activeFile.microSDexp = nullptr;
#endif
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
         (cmd >= MICROSDEXP_CMD_SEEK && cmd <= MICROSDEXP_CMD_FILE_SIZE64) ||
         cmd == 0x28 || cmd == 0x29 || cmd == 0x30 || cmd == 0x31;
}

// Module STATUS.error value -> normalized host error.
static MicroSDExpError opErrorToLocal(int opErr) {
  switch (opErr) {
    case 0: return MICROSDEXP_OK;
    case 1: return MICROSDEXP_NO_FILE;
    case 2: return MICROSDEXP_OPEN_FAIL;
    case 3: return MICROSDEXP_CARD_ERR;
    case 4: return MICROSDEXP_QUEUE_FULL;
    case 5: return MICROSDEXP_INVALID;
    case 6: return MICROSDEXP_OVERFLOW;
    default: return MICROSDEXP_CARD_ERR;
  }
}

// ESP-IDF errors are mapped onto the normalized codes the rest of
// the protocol core already normalizes: 0 OK, 1 too long, 2 NACK addr,
// 3 NACK data, 4 other, 5 timeout.
static uint8_t espToWireErr(esp_err_t err) {
  switch (err) {
    case ESP_OK: return 0;
    case ESP_ERR_TIMEOUT: return 5;
    case ESP_ERR_INVALID_ARG: return 1;
    case ESP_FAIL: return 3;              // slave NACK
    case ESP_ERR_INVALID_STATE: return 4;
    default: return 4;
  }
}

bool I2CmicroSD::cardPresentRaw() {
  if (!_dev) return true;  // unknown: don't mislabel
  uint8_t cmd = MICROSDEXP_CMD_CARD_PRESENT;
  uint8_t present = 0;
  esp_err_t err = i2c_master_transmit_receive(_dev, &cmd, 1, &present, 1,
                                              I2C_TRANSFER_TIMEOUT_MS);
  if (err != ESP_OK) return true;
  return present != 0;
}

uint8_t I2CmicroSD::sendCmd(uint8_t cmd, const uint8_t *data, size_t len, bool stop) {
  _lastActiveMs = msNow();
  if (!_dev) {
    _wireErrLast = 2;
    _lastError = MICROSDEXP_NO_MODULE;
    return 2;
  }
  size_t total = 1 + len;
  if (total > sizeof(_wireTx)) {
    _wireErrLast = 1;
    _lastError = MICROSDEXP_OVERFLOW;
    return 1;
  }
  _wireTx[0] = cmd;
  if (len != 0) memcpy(_wireTx + 1, data, len);

  if (!stop) {
    // A following receiveBytes() performs the combined write+read (repeated
    // START). The module discards a command if a STOP follows it.
    _pendingTxLen = total;
    _wireErrLast = 0;
    _lastError = MICROSDEXP_OK;
    return 0;
  }
  esp_err_t err = i2c_master_transmit(_dev, _wireTx, total,
                                      I2C_TRANSFER_TIMEOUT_MS);
  _pendingTxLen = 0;
  uint8_t wireErr = espToWireErr(err);
  _wireErrLast = wireErr;
  if (wireErr != 0 && cmd != MICROSDEXP_CMD_CARD_PRESENT &&
      isCardCommand(cmd) && !cardPresentRaw()) {
    _lastError = MICROSDEXP_NO_CARD;
  } else {
    _lastError = normalizeWire(wireErr);
  }
  return wireErr;
}

size_t I2CmicroSD::receiveBytes(uint8_t *buf, size_t len) {
  if (!_dev || buf == nullptr || len == 0) return 0;
  esp_err_t err;
  if (_pendingTxLen != 0) {
    err = i2c_master_transmit_receive(_dev, _wireTx, _pendingTxLen,
                                      buf, len, I2C_TRANSFER_TIMEOUT_MS);
    _pendingTxLen = 0;
  } else {
    err = i2c_master_receive(_dev, buf, len, I2C_TRANSFER_TIMEOUT_MS);
  }
  uint8_t wireErr = espToWireErr(err);
  _wireErrLast = wireErr;
  if (wireErr != 0) {
    _lastError = normalizeWire(wireErr);
    return 0;
  }
  return len;
}

uint8_t I2CmicroSD::sendPathCmd(uint8_t cmd, const char *path) {
  if (path == nullptr) {
    _lastError = MICROSDEXP_INVALID;
    return 2;
  }
  uint8_t payload[I2CMICROSD_PATH_MAX];
  size_t n = 0;
  while (path[n] != '\0' && n < sizeof(payload) - 1) {
    payload[n] = (uint8_t)path[n];
    n++;
  }
  payload[n++] = 0;
  return sendCmd(cmd, payload, n, true);
}

// Transport error normalization (see espToWireErr above).
MicroSDExpError I2CmicroSD::normalizeWire(uint8_t wireErr) const {
  switch (wireErr) {
    case 0: return MICROSDEXP_OK;
    case 2: return MICROSDEXP_NO_MODULE;
    case 3: return MICROSDEXP_INVALID;
    case 1: return MICROSDEXP_OVERFLOW;
    case 5: return MICROSDEXP_TIMEOUT;
    case 4: return MICROSDEXP_CARD_ERR;
    default: return MICROSDEXP_CARD_ERR;
  }
}

// Timeout scaling: base x 100000/sclHz, never below base. Module processing
// time (SPI, FAT mount) does not track the bus clock; scale up only below
// 100 kHz, force >=2x below 50 kHz, and cap at 120 s.
uint32_t I2CmicroSD::scaleTimeout(uint32_t base) const {
  if (_sclHz == 0) return base;
  uint64_t scaled = (uint64_t)base * 100000UL / (uint64_t)_sclHz;
  if (scaled < (uint64_t)base) scaled = (uint64_t)base;
  if (_sclHz < 50000UL) {
    uint64_t dbl = (uint64_t)base << 1;
    if (scaled < dbl) scaled = dbl;
  }
  if (scaled > 120000UL) scaled = 120000UL;
  return (uint32_t)scaled;
}

// Best-effort recovery: re-create the device handle, which resets the IDF I2C
// master state machine. Not called by begin(); call explicitly on a stuck bus.
void I2CmicroSD::recoverBus() {
  if (!_bus || !_dev) return;
  i2c_master_bus_rm_device(_dev);
  _dev = nullptr;
  i2c_device_config_t dcfg = {};
  dcfg.device_address = _addr;
  dcfg.scl_speed_hz = _sclHz;
  if (i2c_master_bus_add_device(_bus, &dcfg, &_dev) != ESP_OK) {
    _dev = nullptr;
    _lastError = MICROSDEXP_NO_MODULE;
  }
}

bool I2CmicroSD::begin(int sdaPin, int sclPin, uint8_t address, uint32_t clockHz,
                       i2c_port_t port) {
  if (_bus != nullptr) return false;  // call end() before re-binding a new bus
  i2c_master_bus_config_t cfg = {};
  cfg.i2c_port = port;
  cfg.sda_io_num = (gpio_num_t)sdaPin;
  cfg.scl_io_num = (gpio_num_t)sclPin;
  cfg.clk_source = I2C_CLK_SRC_DEFAULT;
  cfg.glitch_ignore_cnt = 7;
  cfg.flags.enable_internal_pullup = 1;
  esp_err_t err = i2c_new_master_bus(&cfg, &_bus);
  if (err != ESP_OK || _bus == nullptr) {
    _bus = nullptr;
    _lastError = MICROSDEXP_NO_MODULE;
    return false;
  }
  _busOwned = true;
  if (!begin(_bus, address, clockHz)) {
    end();
    return false;
  }
  return true;
}

bool I2CmicroSD::begin(i2c_master_bus_handle_t bus, uint8_t address, uint32_t clockHz) {
  if (bus == nullptr) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  _bus = bus;
  _addr = address;
  _sclHz = clockHz != 0 ? clockHz : 400000;

  auto addDevice = [&](uint8_t addr) -> bool {
    i2c_device_config_t dcfg = {};
    dcfg.device_address = addr;
    dcfg.scl_speed_hz = _sclHz;
    return i2c_master_bus_add_device(_bus, &dcfg, &_dev) == ESP_OK;
  };
  if (!addDevice(address)) {
    _lastError = MICROSDEXP_NO_MODULE;
    return false;
  }
  _wireBegun = true;
#if !I2CMICROSD_NO_ASYNC
  resetAsyncState();
#endif
  for (int i = 0; i < 8; i++) _pinLastMode[i] = 0xFF;

  StatusFrame st;
  if (readStatus(st)) {
    _lastError = MICROSDEXP_OK;
    MicroSDExpError saved = _lastError;
    _capsOk = readCapabilitiesRaw(&_caps);
    _capsAttempted = true;
    _lastError = saved;
    return true;
  }

  // A re-addressed module answers on 0x6A-0x6F. Rebind the device handle for
  // each candidate address (the handle's address is immutable).
  for (uint8_t addr = 0x6A; addr <= 0x6F; addr++) {
    if (addr == address) continue;
    if (_dev != nullptr) i2c_master_bus_rm_device(_dev);
    _dev = nullptr;
    if (!addDevice(addr)) continue;
    _addr = addr;
    bool plausible = readStatus(st) && st.rev == 2 &&
                     st.state <= MICROSDEXP_ST_OVERFLOW &&
                     st.error <= MICROSDEXP_ERR_OVERFLOW;
    if (plausible) {
      char ver[I2CMICROSD_VERSION_BANNER_BYTES];
      plausible = version(ver, sizeof(ver)) > 0 && hasVersionToken(ver);
    }
    if (plausible) {
      _lastError = MICROSDEXP_OK;
      MicroSDExpError saved = _lastError;
      _capsOk = readCapabilitiesRaw(&_caps);
      _capsAttempted = true;
      _lastError = saved;
      return true;
    }
  }
  _lastError = MICROSDEXP_NO_MODULE;
  return false;
}

void I2CmicroSD::end() {
  if (_dev != nullptr) {
    i2c_master_bus_rm_device(_dev);
    _dev = nullptr;
  }
  if (_busOwned && _bus != nullptr) {
    i2c_del_master_bus(_bus);
    _bus = nullptr;
    _busOwned = false;
  }
  _wireBegun = false;
  _fileOpen = false;
  _readStarted = false;
  _readOnly = false;
  _readWrite = false;
  _cursorValid = false;
  _pendingTxLen = 0;
}

I2CmicroSD::~I2CmicroSD() {
  end();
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

// Capability frame: CRC-16/CCITT-FALSE over bytes 0..29.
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
  c.pinNameScheme = 1;
  bool anyMask = false;
  for (uint8_t i = 0; i < 6; ++i) {
    c.pinValidModes[i] = _scratch[24 + i] & 0x1F;
    if (c.pinValidModes[i] != 0) anyMask = true;
  }
  if (!anyMask) {
    // Pre-extension frame: derive the board layout from the pin count.
    if (c.expansionPinCount == 6) {
      static const uint8_t six[6] = {0x1F, 0x1D, 0x1D, 0x0D, 0x0F, 0x1F};
      for (uint8_t i = 0; i < 6; ++i) c.pinValidModes[i] = six[i];
    } else {
      for (uint8_t i = 0; i < 6; ++i) c.pinValidModes[i] = 0;
    }
  }
  if (out) *out = c;
  _lastError = MICROSDEXP_OK;
  return true;
#endif
}

bool I2CmicroSD::capabilities(Capabilities *out) {
  if (!_capsOk) {
    _capsAttempted = true;
    if (!readCapabilitiesRaw(&_caps)) return false;
    _capsOk = true;
  }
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

static uint8_t logicalPinSlot(uint8_t pin) {
  switch (pin) {
    case MICROSDEXP_PIN_PA5: return 0;
    case MICROSDEXP_PIN_PA6: return 1;
    case MICROSDEXP_PIN_PA7: return 2;
    case MICROSDEXP_PIN_PA0: return 3;
    case MICROSDEXP_PIN_PA1: return 4;
    case MICROSDEXP_PIN_PA4: return 5;
    default: return 0xFF;
  }
}

void I2CmicroSD::ensureCapsAttempted() {
  if (_capsOk || _capsAttempted) return;
  _capsAttempted = true;
  MicroSDExpError saved = _lastError;
  _capsOk = readCapabilitiesRaw(&_caps);
  _lastError = saved;
}

const char *I2CmicroSD::pinSlotName(uint8_t slot) const {
  if (slot >= 6) return nullptr;
  static const char *const names[6] = {"PA5", "PA6", "PA7", "PA0", "PA1", "PA4"};
  return names[slot];
}

const char *I2CmicroSD::pinName(uint8_t pin) const {
  uint8_t slot = logicalPinSlot(pin);
  return slot == 0xFF ? nullptr : pinSlotName(slot);
}

uint8_t I2CmicroSD::pinModeMask(uint8_t pin) const {
  uint8_t slot = logicalPinSlot(pin);
  if (slot == 0xFF) return 0;
  if (!_capsOk) return 0x1F;  // no capability frame: keep the baseline usable
  return _caps.pinValidModes[slot] & 0x1F;
}

bool I2CmicroSD::pinSupportsMode(uint8_t pin, uint8_t mode) const {
  if (mode > MICROSDEXP_PIN_MODE_ANALOG_INPUT) return false;
  uint8_t mask = pinModeMask(pin);
  return mask != 0 && (mask & (1u << mode)) != 0;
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
    if (i < 3) delayMs(_pollMs);
  }
  _lastError = MICROSDEXP_NO_MODULE;
  return false;
}
int I2CmicroSD::waitForOpComplete(uint8_t doneBefore, uint32_t timeoutMs, bool scale) {
  uint32_t start = msNow();
  uint32_t limit = scale ? scaleTimeout(timeoutMs) : timeoutMs;
  while ((msNow() - start) < limit) {
    StatusFrame st;
    if (!readStatus(st)) {
      delayMs(_pollMs);
      continue;
    }
    if (st.opDone != doneBefore &&
        (st.state == MICROSDEXP_ST_TX_READY ||
         st.state == MICROSDEXP_ST_COMPLETE ||
         st.state == MICROSDEXP_ST_ERROR)) {
      _lastError = MICROSDEXP_OK;
      return (int)st.error;  // 0 = COMPLETE
    }
    delayMs(_pollMs);
  }
  _lastError = MICROSDEXP_TIMEOUT;
  return -1;
}

bool I2CmicroSD::waitForCommitted(uint32_t target, uint32_t timeoutMs) {
  uint32_t start = msNow();
  uint32_t limit = scaleTimeout(timeoutMs);
  while ((msNow() - start) < limit) {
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
    delayMs(_pollMs);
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
  uint32_t gap = msNow() - _lastActiveMs;
  if (gap > 4000UL) (void)barrierCloseFlush();
}

// ---- Legacy helpers ----------

// Path table: the module's filesystem handles case/`/`/LFN; the library only
// length-checks (no silent truncation). Valid: "DIR/FILE", "/DIR", trailing
// "/" (directory), LFN <=259. Invalid: NULL/empty/overlong (no I2C sent).
// Tinyi2cStorage: strict 8.3 only (FILENAME.EXT or DIR/FILENAME.EXT, one '/'
// max, each component <=12 chars (8+dot+3), path <=24 incl. NUL=25).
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
#if defined(Tinyi2cStorage)
  // Strict 8.3, one '/' maximum, leading '/' rejected.
  if (path[0] == '/') {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  uint8_t slashes = 0;
  uint8_t compLen = 0;
  uint8_t dotSeen = 0;
  for (size_t i = 0; i < n; i++) {
    char c = path[i];
    if (c == '/') {
      if (compLen == 0) {
        _lastError = MICROSDEXP_INVALID;
        return false;  // empty component
      }
      slashes++;
      if (slashes > 1) {
        _lastError = MICROSDEXP_INVALID;
        return false;  // more than one '/'
      }
      compLen = 0;
      dotSeen = 0;
    } else if (c == '.') {
      compLen++;
      dotSeen++;
      if (compLen > 12 || dotSeen > 1) {
        _lastError = MICROSDEXP_INVALID;
        return false;
      }
    } else {
      compLen++;
      if (compLen > 12) {
        _lastError = MICROSDEXP_INVALID;
        return false;  // 8.3 component too long (8+dot+3)
      }
    }
  }
#endif
  return true;
}

// Store path via 0x01 (consumed by the next operation command).
bool I2CmicroSD::submitFilename(const char *path) {
  uint8_t err = sendPathCmd(MICROSDEXP_CMD_FILENAME, path);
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
  if (err != 0) {
    _lastError = (err == MICROSDEXP_ERR_OPEN) ? MICROSDEXP_OPEN_FAIL : MICROSDEXP_CARD_ERR;
  } else {
    _lastError = MICROSDEXP_OK;
  }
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
  if (metadataQueryBlocked()) { _lastError = MICROSDEXP_INVALID; return false; }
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

#ifndef Tinyi2cStorage
bool I2CmicroSD::isDirectory(const char *path, bool *out) {
  if (out) *out = false;
  if (metadataQueryBlocked()) { _lastError = MICROSDEXP_INVALID; return false; }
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
#endif

bool I2CmicroSD::fileSize(const char *path, uint32_t *out) {
  if (out) *out = 0;
  if (metadataQueryBlocked()) { _lastError = MICROSDEXP_INVALID; return false; }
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

#if !defined(Tinyi2cStorage) && !defined(I2CSDMODULE_MINIMAL)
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
  uint8_t index = logicalPinSlot(pin);
  if (index == 0xFF) {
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
  uint8_t cmd;
  switch (pin) {
    case MICROSDEXP_PIN_PA5: cmd = MICROSDEXP_CMD_ADC_READ_PA5; break;
    case MICROSDEXP_PIN_PA4: cmd = MICROSDEXP_CMD_ADC_READ_PA4; break;
    default:
      _lastError = MICROSDEXP_INVALID;
      return 0xFFFF;
  }
  ensureCapsAttempted();
  if (!pinSupportsMode(pin, MICROSDEXP_PIN_MODE_ANALOG_INPUT)) {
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
  _fileOpen = false;
  _readStarted = false;
  _readOnly = false;
  _readWrite = false;
  _cursorValid = false;
  _cursor = 0;
  _capsOk = false;        // a reset invalidates the cached capability frame
  _capsAttempted = false; // let the next pin validation try once
  _lastError = normalizeWire(err);
}

bool I2CmicroSD::format(uint8_t mode) {
  if (!fileModeAllowed()) return false;
#if !I2CMICROSD_NO_ASYNC
  if (_asyncPending) { _lastError = MICROSDEXP_INVALID; return false; }
#endif
  if (mode > MICROSDEXP_FORMAT_EXFAT) {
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
  _fileOpen = false;
  _appendMode = false;
  _readStarted = false;
  _readOnly = false;
  _readWrite = false;
  _cursorValid = false;
  _cursor = 0;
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
  uint32_t start = msNow();
  uint32_t limit = scaleTimeout(I2CMICROSD_COMMIT_TIMEOUT_MS);
  while (!finished) {
    if ((msNow() - start) >= limit) {
      _lastError = MICROSDEXP_TIMEOUT;
      break;
    }
    StatusFrame st;
    if (!readStatus(st)) {
      delayMs(_pollMs);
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
#if defined(__AVR__) && !defined(Tinyi2cStorage)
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
              // Ensure NUL for short names:
              if (nameIdx < 64) out[count].name[nameIdx] = '\0';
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
    delayMs(_pollMs);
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
#endif  // !Tinyi2cStorage && !I2CSDMODULE_MINIMAL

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
  if (mode > MICROSDEXP_PIN_MODE_ANALOG_INPUT) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  // Reject a mode the board does not support before any bus traffic.
  ensureCapsAttempted();
  if (!pinSupportsMode(pin, mode)) {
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
  // deliberately left alone). Check the capability mask before sending.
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
  ensureCapsAttempted();
  if (!pinSupportsMode(pin, MICROSDEXP_PIN_MODE_PWM_OUTPUT)) {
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
  _fileOpen = true;
  _readStarted = false;
  _readOnly = false;
  _readWrite = false;
  _cursorValid = false;
  _written = 0;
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
  _readOnly = false;
  _readWrite = false;
  for (int attempt = 0; attempt < 6; attempt++) {
    (void)barrierCloseFlush();
    uint8_t doneBefore = 0;
    if (!readOpDone(doneBefore)) return false;

    uint8_t err = sendPathCmd(MICROSDEXP_CMD_OPEN_WRITE, path);
    _wireErrLast = err;
    _lastError = normalizeWire(err);
    if (err != 0) {
      _fileOpen = false;
      delayMs(200);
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
      _cursorValid = true;
      _cursor = 0;
      _cursorMs = msNow();
      _lastError = MICROSDEXP_OK;
      return true;
    }
    if (opErr == -1) _lastError = MICROSDEXP_TIMEOUT;
    else _lastError = opErrorToLocal(opErr);
    delayMs(200);
  }
  _fileOpen = false;
  return false;
}

// OPEN_READ no longer primes the stream here: the first read() sends CMD_READ,
// so openRead() -> seek() -> read() works. The module's OPEN_READ resets the
// cursor to 0.
bool I2CmicroSD::openRead(const char *path) {
  if (!fileModeAllowed()) return false;
#if !I2CMICROSD_NO_ASYNC
  if (_asyncPending) { _lastError = MICROSDEXP_INVALID; return false; }
#endif
  if (!validPath(path)) return false;
  _appendMode = false;
  _readOnly = false;
  _readWrite = false;
  for (int attempt = 0; attempt < 6; attempt++) {
    (void)barrierCloseFlush();
    uint8_t doneBefore = 0;
    if (!readOpDone(doneBefore)) return false;

    uint8_t err = sendPathCmd(MICROSDEXP_CMD_OPEN_READ, path);
    _wireErrLast = err;
    _lastError = normalizeWire(err);
    if (err != 0) {
      _fileOpen = false;
      delayMs(200);
      continue;
    }
    int opErr = waitForOpComplete(doneBefore, I2CMICROSD_OP_TIMEOUT_MS);
    if (opErr == 0) {
      StatusFrame after;
      if (readStatus(after)) _baseWritten = after.result;
      _written = 0;
      _fileOpen = true;
      _readStarted = false;
      _readOnly = true;
      _cursorValid = true;
      _cursor = 0;
      _cursorMs = msNow();
      _lastError = MICROSDEXP_OK;
      return true;
    }
    _lastError = (opErr == -1) ? MICROSDEXP_TIMEOUT : opErrorToLocal(opErr);
    delayMs(200);
  }
  _fileOpen = false;
  _readOnly = false;
  return false;
}

// OPEN_RDWR: open read/write without truncating. Same-path resume restores
// the module cursor (clamped to file size), so the host cache starts invalid.
bool I2CmicroSD::openReadWrite(const char *path) {
  if (!fileModeAllowed()) return false;
#if !I2CMICROSD_NO_ASYNC
  if (_asyncPending) { _lastError = MICROSDEXP_INVALID; return false; }
#endif
  if (!validPath(path)) return false;
  if (_capsOk && (_caps.featuresA & MICROSDEXP_CAP_SEEK) == 0) {
    _lastError = MICROSDEXP_UNSUPPORTED;
    return false;
  }
  _appendMode = false;
  _readOnly = false;
  _readWrite = false;
  for (int attempt = 0; attempt < 6; attempt++) {
    (void)barrierCloseFlush();
    uint8_t doneBefore = 0;
    if (!readOpDone(doneBefore)) return false;

    uint8_t err = sendPathCmd(MICROSDEXP_CMD_OPEN_RDWR, path);
    _wireErrLast = err;
    _lastError = normalizeWire(err);
    if (err != 0) {
      _fileOpen = false;
      delayMs(200);
      continue;
    }
    int opErr = waitForOpComplete(doneBefore, I2CMICROSD_OP_TIMEOUT_MS);
    if (opErr == 0) {
      StatusFrame st;
      if (readStatus(st)) _baseWritten = st.result;
      _written = 0;
      _fileOpen = true;
      _readStarted = false;
      _readWrite = true;
      _cursorValid = false;
      _cursor = 0;
      _cursorMs = msNow();
      _lastError = MICROSDEXP_OK;
      return true;
    }
    _lastError = (opErr == -1) ? MICROSDEXP_TIMEOUT : opErrorToLocal(opErr);
    delayMs(200);
  }
  _fileOpen = false;
  return false;
}

// Flow-paced push: only when rxFree >= len, poll 2 ms
// while waiting, 0 blind sleeps. 400 attempts, 1 ms NACK retry.
bool I2CmicroSD::pushWriteBlock(const uint8_t *data, size_t len) {
  uint16_t maxAttempts = (_sclHz != 0 && _sclHz < 50000UL) ? 1200 : 400;
  for (uint16_t attempt = 0; attempt < maxAttempts; attempt++) {
    StatusFrame st;
    if (!readStatus(st)) {
      delayMs(_flowPollMs);
      continue;
    }
    if (st.state == MICROSDEXP_ST_ERROR) {
      _lastError = MICROSDEXP_CARD_ERR;
      return false;
    }
    if (st.rxFree < (uint16_t)len) {
      delayMs(_flowPollMs);
      continue;
    }
    uint8_t err = sendCmd(MICROSDEXP_CMD_WRITE, data, len, true);
    if (err == 0) return true;
    // rxFree indicated space but the transfer was NACKed (split across buffers):
    // count and re-check flow control instead of sleeping blind.
    delayMs(1);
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
  if (_readOnly || _readStarted) { _lastError = MICROSDEXP_INVALID; return 0; }  // read handle
  // Append mode: each ≤64 B chunk is one atomic legacy APPEND (0x04).
  if (_appendMode) {
    size_t off = 0;
    while (off < len) {
      size_t chunk = (len - off) > I2CMICROSD_CHUNK_BYTES ? I2CMICROSD_CHUNK_BYTES : (len - off);
      if (!appendChunk(buf + off, chunk)) {
        _written += (uint32_t)off;
        return off;
      }
      off += chunk;
    }
    _written += (uint32_t)off;
    _lastError = MICROSDEXP_OK;
    return off;
  }
  size_t off = 0;
  while (off < len) {
    size_t chunk = (len - off) > I2CMICROSD_CHUNK_BYTES ? I2CMICROSD_CHUNK_BYTES : (len - off);
    if (!pushWriteBlock(buf + off, chunk)) {
      _written += (uint32_t)off;
      if (_cursorValid) { _cursor += (uint64_t)off; _cursorMs = msNow(); }
      return off;  // partial accept reported; caller syncs/closes
    }
    off += chunk;
  }
  _written += (uint32_t)off;
  if (_cursorValid) { _cursor += (uint64_t)off; _cursorMs = msNow(); }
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
  if (_appendMode || (!_readOnly && !_readWrite)) {
    _lastError = MICROSDEXP_INVALID;  // append or write-only handle
    return 0;
  }
  if (!_readStarted) {
    // Lazy prime: send the first READ now so openRead()/openReadWrite() can
    // be followed by seek() before any stream is active.
    uint8_t perr = sendCmd(MICROSDEXP_CMD_READ, nullptr, 0, true);
    if (perr != 0) {
      (void)sendCmd(MICROSDEXP_CMD_CLOSE_FLUSH, nullptr, 0, true);
      _fileOpen = false;
      _readStarted = false;
      _readOnly = false;
      _readWrite = false;
      _lastError = MICROSDEXP_NO_FILE;
      return 0;
    }
    _readStarted = true;
  }
  _cursorValid = false;  // read prefetch moves the module cursor
  size_t got = 0;
  uint32_t start = msNow();
  uint32_t limit = scaleTimeout(I2CMICROSD_COMMIT_TIMEOUT_MS);
  while (got < len) {
    if ((msNow() - start) >= limit) {
      _lastError = MICROSDEXP_TIMEOUT;
      return got;
    }
    StatusFrame st;
    if (!readStatus(st)) {
      delayMs(_pollMs);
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
      // Cap each drain at the configured chunk so the caller's buffer can
      // always hold a full transfer. Raise it with setReadChunkBytes() when
      // the buffer you pass in is correspondingly large.
      if (want > _readChunk) want = _readChunk;
      if (want == 0) continue;
      size_t n = receiveBytes(buf + got, want);
      got += n;
      continue;
    }
    if (st.state == MICROSDEXP_ST_COMPLETE) {
      break;  // EOF
    }
    delayMs(_pollMs);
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
  if (_readOnly) return true;  // read-only handle needs no commit wait
  if (_readStarted && _written == 0) return true;  // pure read stream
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
    _readStarted = false;
    _readOnly = false;
    _readWrite = false;
    _lastError = MICROSDEXP_OK;
    return true;
  }
  bool ok = sync();
  uint8_t db = 0;
  if (!readOpDone(db)) {
    _fileOpen = false;
    _readStarted = false;
    _readOnly = false;
    _readWrite = false;
    return false;
  }
  uint8_t err = sendCmd(MICROSDEXP_CMD_CLOSE_FLUSH, nullptr, 0, true);
  if (err != 0) {
    _lastError = MICROSDEXP_CARD_ERR;
    _fileOpen = false;
    _readStarted = false;
    _readOnly = false;
    _readWrite = false;
    return false;
  }
  int cw = waitForOpComplete(db, I2CMICROSD_OP_TIMEOUT_MS);
  _fileOpen = false;
  _readStarted = false;
  _readOnly = false;
  _readWrite = false;
  if (cw != 0) {
    _lastError = (cw == -1) ? MICROSDEXP_TIMEOUT : MICROSDEXP_CARD_ERR;
    ok = false;
  } else {
    _lastError = MICROSDEXP_OK;
  }
  return ok;
}

// ---- Positioning and 64-bit size -----------------------------------------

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
  if (_appendMode) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  if (_capsOk && (_caps.featuresA & MICROSDEXP_CAP_SEEK) == 0) {
    _lastError = MICROSDEXP_UNSUPPORTED;
    return false;
  }
  uint8_t db = 0;
  if (!readOpDone(db)) return false;
  uint8_t payload[9];
  for (int i = 0; i < 8; i++) payload[i] = (uint8_t)(offset >> (8 * i));
  payload[8] = origin;
  uint8_t err = sendCmd(MICROSDEXP_CMD_SEEK, payload, sizeof(payload), true);
  _wireErrLast = err;
  if (err != 0) {
    _lastError = normalizeWire(err);
    return false;
  }
  int opErr = waitForOpComplete(db, I2CMICROSD_OP_TIMEOUT_MS);
  if (opErr == 0) {
    _readStarted = false;
    _cursorValid = true;
    _cursor = offset;
    _cursorMs = msNow();
    _lastError = MICROSDEXP_OK;
    return true;
  }
  _lastError = (opErr == -1) ? MICROSDEXP_TIMEOUT : opErrorToLocal(opErr);
  return false;
}

bool I2CmicroSD::tell(uint64_t *cursor) {
  if (!cursor) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  if (!fileModeAllowed()) return false;
  if (_capsOk && (_caps.featuresA & MICROSDEXP_CAP_TELL) == 0) {
    _lastError = MICROSDEXP_UNSUPPORTED;
    return false;
  }
  if (sendCmd(MICROSDEXP_CMD_TELL, nullptr, 0, false) != 0) return false;
  uint8_t raw[8];
  if (receiveBytes(raw, sizeof(raw)) != sizeof(raw)) {
    if (_lastError == MICROSDEXP_OK) _lastError = MICROSDEXP_INVALID;
    return false;
  }
  uint64_t v = 0;
  for (int i = 0; i < 8; i++) v |= ((uint64_t)raw[i] << (8 * i));
  *cursor = v;
  _cursor = v;
  _cursorValid = true;
  _cursorMs = msNow();
  _lastError = MICROSDEXP_OK;
  return true;
}

uint64_t I2CmicroSD::position() {
  if (!fileModeAllowed()) return 0;
  if (_cursorValid && (msNow() - _cursorMs) <= 5000UL) return _cursor;
  uint64_t v = 0;
  if (tell(&v)) return v;
  return _cursorValid ? _cursor : 0;
}

bool I2CmicroSD::fileSize64(const char *path, uint64_t *out) {
  if (out) *out = 0;
  if (metadataQueryBlocked()) { _lastError = MICROSDEXP_INVALID; return false; }
  if (!fileModeAllowed()) return false;
  if (!validPath(path)) return false;
  if (_capsOk && (_caps.featuresA & MICROSDEXP_CAP_SEEK) == 0) {
    _lastError = MICROSDEXP_UNSUPPORTED;
    return false;
  }
  uint8_t db = 0;
  if (!readOpDone(db)) return false;
  uint8_t err = sendPathCmd(MICROSDEXP_CMD_FILE_SIZE64, path);
  _wireErrLast = err;
  if (err != 0) {
    _lastError = normalizeWire(err);
    return false;
  }
  int opErr = waitForOpComplete(db, I2CMICROSD_OP_TIMEOUT_MS);
  if (opErr != 0) {
    _lastError = (opErr == -1) ? MICROSDEXP_TIMEOUT : opErrorToLocal(opErr);
    return false;
  }
  if (sendCmd(MICROSDEXP_CMD_FILE_SIZE64, nullptr, 0, false) != 0) return false;
  uint8_t raw[8];
  if (receiveBytes(raw, sizeof(raw)) != sizeof(raw)) {
    if (_lastError == MICROSDEXP_OK) _lastError = MICROSDEXP_INVALID;
    return false;
  }
  uint64_t v = 0;
  for (int i = 0; i < 8; i++) v |= ((uint64_t)raw[i] << (8 * i));
  if (out) *out = v;
  _lastError = MICROSDEXP_OK;
  return true;
}

uint64_t I2CmicroSD::fileSize64(const char *path) {
  uint64_t size = 0;
  (void)fileSize64(path, &size);
  return size;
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
  if (!ok) return nullptr;
  MicroSDExpFile *f = b->activeFile();
  f->open = 1;
  f->error = 0;
  f->mode = mCode;
  f->_pad = 0;
  f->len = 0;
  f->dummy = 0;
  f->microSDexp = b;
  return f;
}

extern "C" size_t fileWrite(MicroSDExpFile *f, const uint8_t *buf, size_t len) {
  if (!f || !f->open || !f->microSDexp) return 0;
  size_t n = f->microSDexp->write(buf, len);
  f->error = (n == len) ? 0 : (uint8_t)f->microSDexp->lastError();
  return n;
}

extern "C" size_t fileRead(MicroSDExpFile *f, uint8_t *buf, size_t len) {
  if (!f || !f->open || !f->microSDexp) return 0;
  size_t n = f->microSDexp->read(buf, len);
  f->error = (uint8_t)f->microSDexp->lastError();
  return n;
}

extern "C" bool fileSync(MicroSDExpFile *f) {
  if (!f || !f->open || !f->microSDexp) return false;
  return f->microSDexp->sync();
}

extern "C" bool fileClose(MicroSDExpFile *f) {
  if (!f || !f->open || !f->microSDexp) return false;
  bool ok = f->microSDexp->close();
  f->open = 0;
  return ok;
}


// ---- diagnostics -----------------------------------------------------------
namespace {

// Fixed, caller-owned output for the one-page report. No heap, no Print.
struct DiagOut {
  char *buf;
  size_t cap;
  size_t len;
  DiagOut(char *b, size_t c) : buf(b), cap(c), len(0) { if (cap) buf[0] = 0; }
  void ch(char c) { if (len + 1 < cap) buf[len++] = c; buf[len] = 0; }
  void str(const char *v) { while (*v) ch(*v++); }
  void dec(uint64_t v) {
    char tmp[24];
    uint8_t n = 0;
    if (v == 0) tmp[n++] = '0';
    while (v != 0) { tmp[n++] = (char)('0' + (v % 10)); v /= 10; }
    while (n != 0) ch(tmp[--n]);
  }
  void dec1(uint64_t tenths) { dec(tenths / 10); ch('.'); dec(tenths % 10); }
  void pad2(uint8_t v) { if (v < 10) ch('0'); dec(v); }
  void year(uint16_t y) {
    if (y < 10) ch('0');
    if (y < 100) ch('0');
    if (y < 1000) ch('0');
    dec(y);
  }
  void hex2(uint8_t v) {
    const char *digits = "0123456789ABCDEF";
    ch(digits[(v >> 4) & 0xF]);
    ch(digits[v & 0xF]);
  }
  void bytes(uint64_t n) {
    if (n >= (1024ULL * 1024ULL * 1024ULL)) {
      dec1((n * 10 + (512ULL * 1024ULL * 1024ULL)) / (1024ULL * 1024ULL * 1024ULL));
      str(" GiB");
    } else if (n >= (1024ULL * 1024ULL)) {
      dec1((n * 10 + 512ULL * 1024ULL) / (1024ULL * 1024ULL));
      str(" MiB");
    } else if (n >= 1024ULL) {
      dec1((n * 10 + 512ULL) / 1024ULL);
      str(" KiB");
    } else {
      dec(n);
      str(" B");
    }
  }
  void pinLine(const char *name, uint8_t mode, bool known) {
    str("PIN "); str(name); str(":           ");
    if (!known || mode == MICROSDEXP_PIN_MODE_INVALID) {
      str("absent"); ch('\n'); return;
    }
    static const char *modes[6] = {"DIGITAL_OUTPUT", "PWM_OUTPUT", "DIGITAL_INPUT",
                                   "INPUT_PULLUP", "ANALOG_INPUT", "INVALID"};
    str(modes[mode < 6 ? mode : 5]);
    ch('\n');
  }
};

}  // namespace

size_t I2CmicroSD::diagnostics(char *buf, size_t len) {
  if (buf == nullptr || len < 64) return 0;
  DiagOut o(buf, len);
  o.str("I2C microSD Expansion\n---------------------\n");

  StatusFrame st;
  bool statusOk = readStatus(st);
  o.str("Module detected:   "); o.str(statusOk ? "yes\n" : "no\n");

  o.str("Current Date/Time: ");
  uint16_t yr = 0;
  uint8_t mo = 0, da = 0, hr = 0, mi = 0, se = 0;
  if (statusOk && readClock(&yr, &mo, &da, &hr, &mi, &se)) {
    o.year(yr); o.ch('-'); o.pad2(mo); o.ch('-'); o.pad2(da);
    o.ch(' '); o.pad2(hr); o.ch(':'); o.pad2(mi); o.ch(':'); o.pad2(se);
    o.ch('\n');
  } else {
    o.str("n/a\n");
  }

  o.str("Protocol version:  ");
  if (statusOk) o.dec(st.rev); else o.str("n/a");
  o.ch('\n');

  char ver[I2CMICROSD_VERSION_BANNER_BYTES];
  uint8_t vlen = version(ver, sizeof(ver));
  o.str("Firmware version:  ");
  if (vlen != 0) {
    for (uint8_t i = 0; i < vlen; i++) o.ch(ver[i]);
    if (ver[vlen - 1] != '\n' && ver[vlen - 1] != '\r') o.ch('\n');
  } else {
    o.str("unknown\n");
  }

  CardInfo ci;
  bool cardOk = statusOk && cardInfo(&ci);
  o.str("SD card detected:  "); o.str((cardOk && ci.mounted) ? "yes\n" : "no\n");

  o.str("Filesystem:        ");
  if (cardOk) {
    switch (ci.fatType) {
      case 12: o.str("FAT12\n"); break;
      case 16: o.str("FAT16\n"); break;
      case 32: o.str("FAT32\n"); break;
      case 64: o.str("exFAT\n"); break;
      default: o.str("unknown\n"); break;
    }
  } else {
    o.str("n/a\n");
  }

  o.str("Volume Name:       ");
  char label[16];
  if (cardOk && volumeName(label, sizeof(label)) && label[0] != '\0') {
    o.str(label);
  } else {
    o.str("(none)");
  }
  o.ch('\n');

  uint64_t capacityBytes = cardOk ? (uint64_t)ci.sectorCount * 512ULL : 0;
  o.str("Capacity:          ");
  if (cardOk) { o.bytes(capacityBytes); o.ch('\n'); } else { o.str("n/a\n"); }

  o.str("Free space:        ");
  if (cardOk && ci.clusterCount > 0 && ci.freeClusters > 0) {
    uint64_t approx = capacityBytes / ci.clusterCount;
    uint64_t clusterBytes = ((approx + 256) / 512) * 512;
    o.bytes((uint64_t)ci.freeClusters * clusterBytes);
    o.ch('\n');
  } else if (cardOk && ci.freeClusters == 0) {
    o.str("unknown\n");
  } else {
    o.str("n/a\n");
  }

  o.str("I2C address:       0x"); o.hex2(_addr); o.ch('\n');
  o.str("I2C speed:         "); o.dec(_sclHz / 1000UL); o.str(" kHz (configured)\n");

  uint32_t mhz = moduleClockHz();
  o.str("Module Clock:      ");
  if (mhz != 0) { o.dec(mhz); o.str(" Hz\n"); } else { o.str("n/a\n"); }

  uint8_t modes[6];
  bool modesOk = readAllPinModes(modes);
  for (uint8_t i = 0; i < 6; ++i) {
    const char *name = pinSlotName(i);
    o.pinLine(name ? name : "?", modesOk ? modes[i] : MICROSDEXP_PIN_MODE_INVALID, modesOk);
  }

  o.str("Communication:     ");
  o.str((statusOk && st.error == MICROSDEXP_ERR_NONE) ? "OK\n" : "CHECK\n");
  return o.len;
}

void I2CmicroSD::logDiagnostics() {
  char report[768];
  if (diagnostics(report, sizeof(report)) != 0) {
    ESP_LOGI(TAG, "%s", report);
  }
}


// ---- Non-blocking submit/poll API -----------------------------------------
#if !I2CMICROSD_NO_ASYNC
void I2CmicroSD::resetAsyncState() {
  // A reboot (or re-begin) wipes the module's RAM: any op we optimistically
  // tracked at submit time is gone and must not survive as a phantom file.
  _asyncPending = false;
  _fileOpen = false;
  _readStarted = false;
  _readOnly = false;
  _readWrite = false;
  _appendMode = false;
  _cursorValid = false;
  _cursor = 0;
  _cursorMs = 0;
  _written = 0;
  _baseWritten = 0;
}

bool I2CmicroSD::submitOpenCmd(uint8_t cmd, const char *path,
                               MicroSDExpOp &op, uint8_t kind) {
  if (!fileModeAllowed()) return false;
  if (_asyncPending) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  if (!validPath(path)) return false;
  uint8_t db = 0;
  if (!readOpDone(db)) return false;     // bounded (~4 STATUS reads), no long wait

  uint8_t err = sendPathCmd(cmd, path);
  _wireErrLast = err;
  _lastError = normalizeWire(err);
  if (err != 0) return false;

  op.doneBefore = db;
  op.kind = kind;
  op.complete = 0;
  op.result = MICROSDEXP_ASYNC_OK;
  _asyncPending = true;
  _appendMode = false;
  _readStarted = false;
  _readOnly = (kind == MICROSDEXP_OP_OPEN_READ);
  _readWrite = false;
  _cursor = 0;
  _cursorValid = (kind == MICROSDEXP_OP_OPEN_READ || kind == MICROSDEXP_OP_OPEN_WRITE);
  _cursorMs = msNow();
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
  if (_asyncPending) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  if (_appendMode) {  // append chunks are atomic; no module op to wait for
    _fileOpen = false;
    _appendMode = false;
    _readStarted = false;
    _readOnly = false;
    _readWrite = false;
    _lastError = MICROSDEXP_OK;
    return false;
  }
  if (!_fileOpen) return false;
  uint8_t db = 0;
  if (!readOpDone(db)) return false;
  uint8_t err = sendCmd(MICROSDEXP_CMD_CLOSE_FLUSH, nullptr, 0, true);
  if (err != 0) { _lastError = normalizeWire(err); return false; }
  op.doneBefore = db;
  op.kind = MICROSDEXP_OP_CLOSE;
  op.complete = 0;
  op.result = MICROSDEXP_ASYNC_OK;
  _asyncPending = true;
  return true;
}

bool I2CmicroSD::beginFormat(uint8_t mode, MicroSDExpOp &op) {
  if (!fileModeAllowed()) return false;
  if (mode > MICROSDEXP_FORMAT_EXFAT || _asyncPending) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  uint8_t db = 0;
  if (!readOpDone(db)) return false;
  uint8_t m = mode;
  uint8_t err = sendCmd(MICROSDEXP_CMD_FORMAT, &m, 1, true);
  if (err != 0) { _lastError = normalizeWire(err); return false; }
  op.doneBefore = db;
  op.kind = MICROSDEXP_OP_FORMAT;
  op.complete = 0;
  op.result = MICROSDEXP_ASYNC_OK;
  _asyncPending = true;
  return true;
}

bool I2CmicroSD::beginQuery(uint8_t cmd, const char *path, MicroSDExpOp &op) {
  if (!fileModeAllowed()) return false;
  if (_asyncPending) {
    _lastError = MICROSDEXP_INVALID;
    return false;
  }
  uint8_t db = 0;
  if (!readOpDone(db)) return false;
  if (path && path[0] != '\0' && !submitFilename(path)) return false;
  if (sendCmd(cmd, nullptr, 0, true) != 0) return false;
  op.doneBefore = db;
  op.kind = MICROSDEXP_OP_QUERY;
  op.complete = 0;
  op.result = MICROSDEXP_ASYNC_OK;
  _asyncPending = true;
  return true;
}

int I2CmicroSD::pollOp(MicroSDExpOp &op) {
  if (op.complete) return (int)op.result;
  StatusFrame st;
  if (!readStatus(st)) return MICROSDEXP_ASYNC_IOERR;
  if (st.opDone == op.doneBefore) return MICROSDEXP_ASYNC_BUSY;
  if (!_asyncPending) {  // no live operation of ours: release the token cleanly
    op.complete = 1;
    op.result = (int8_t)MICROSDEXP_ASYNC_OK;
    return MICROSDEXP_ASYNC_OK;
  }
  _asyncPending = false;
  if (st.error != 0 &&
      (op.kind == MICROSDEXP_OP_OPEN_WRITE || op.kind == MICROSDEXP_OP_OPEN_READ)) {
    // submitOpenCmd() set _fileOpen optimistically at submission time. An OPEN
    // that fails at completion must not leave a phantom file behind.
    _fileOpen = false;
    _readStarted = false;
    _readOnly = false;
  } else {
    switch (op.kind) {
      case MICROSDEXP_OP_OPEN_WRITE:
        _baseWritten = st.result;
        break;
      case MICROSDEXP_OP_OPEN_READ:
        // The stream primes on the first read()/readNow() (lazy prime).
        _baseWritten = st.result;
        _readStarted = false;
        break;
      case MICROSDEXP_OP_CLOSE:
        _fileOpen = false;
        _readStarted = false;
        _readOnly = false;
        _readWrite = false;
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
  op.complete = 1;
  op.result = (int8_t)st.error;
  return (int)st.error;
}

size_t I2CmicroSD::writeNow(const uint8_t *buf, size_t len) {
  if (!buf || len == 0 || !_fileOpen || _asyncPending) {
    _lastError = MICROSDEXP_NO_FILE;
    return 0;
  }
  if (_readOnly || _readStarted) { _lastError = MICROSDEXP_INVALID; return 0; }  // read handle
  if (_appendMode) { _lastError = MICROSDEXP_INVALID; return 0; }
  if (len > I2CMICROSD_CHUNK_BYTES) len = I2CMICROSD_CHUNK_BYTES;
  StatusFrame st;
  if (!readStatus(st)) { _lastError = MICROSDEXP_NO_MODULE; return 0; }
  if (st.state == MICROSDEXP_ST_ERROR) { _lastError = MICROSDEXP_CARD_ERR; return 0; }
  if (st.rxFree < (uint16_t)len) return 0;   // would block: try again next pass
  uint8_t err = sendCmd(MICROSDEXP_CMD_WRITE, buf, len, true);
  if (err != 0) { _lastError = normalizeWire(err); return 0; }
  _written += (uint32_t)len;
  if (_cursorValid) { _cursor += (uint64_t)len; _cursorMs = msNow(); }
  _lastError = MICROSDEXP_OK;
  return len;
}

size_t I2CmicroSD::readNow(uint8_t *buf, size_t len) {
  if (!buf || len == 0 || !_fileOpen || _asyncPending) {
    if (!_fileOpen) _lastError = MICROSDEXP_NO_FILE;
    return 0;
  }
  if (_appendMode || (!_readOnly && !_readWrite)) {
    _lastError = MICROSDEXP_INVALID;
    return 0;
  }
  if (!_readStarted) {
    // Lazy prime on the first readNow(); the module stages data asynchronously.
    if (sendCmd(MICROSDEXP_CMD_READ, nullptr, 0, true) != 0) {
      (void)sendCmd(MICROSDEXP_CMD_CLOSE_FLUSH, nullptr, 0, true);
      _fileOpen = false;
      _readStarted = false;
      _readOnly = false;
      _readWrite = false;
      _lastError = MICROSDEXP_NO_FILE;
      return 0;
    }
    _readStarted = true;
  }
  _cursorValid = false;
  StatusFrame st;
  if (!readStatus(st)) { _lastError = MICROSDEXP_NO_MODULE; return 0; }
  if (st.state == MICROSDEXP_ST_ERROR) { _lastError = MICROSDEXP_CARD_ERR; return 0; }
  if (st.txAvail == 0) return 0;             // nothing staged right now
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
