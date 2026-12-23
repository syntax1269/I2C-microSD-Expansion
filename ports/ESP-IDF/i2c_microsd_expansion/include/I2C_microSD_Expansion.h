#ifndef I2C_MICROSD_EXPANSION_H
#define I2C_MICROSD_EXPANSION_H
// I2C_microSD_Expansion.h — public header for the native ESP-IDF component.
// Native ESP-IDF component: the I²C transport uses driver/i2c_master.h
// (ESP-IDF 5.2+). Zero heap, fixed buffers, no String, no console output
// unless you ask for it. One open file per module at a time, by design.
// Each instance owns its file handle and I/O buffer by default
// (I2CMICROSD_GLOBAL_STATE=1 restores the legacy shared state for one
// instance). Instances share the physical bus and clock. Not reentrant,
// interrupt-safe or thread-safe: call from one context, never from an ISR.
#include <stddef.h>
#include <stdint.h>

#include "driver/i2c_master.h"
#include "esp_err.h"
#include "protocol.h"
#include "I2C_microSD_Expansion_Config.h"

// Card/volume snapshot returned by cardInfo().
typedef CardInfoFrame CardInfo;

// Normalized error codes returned by lastError().
typedef enum {
  MICROSDEXP_OK = 0,          // No error
  MICROSDEXP_NO_MODULE,       // module not responding on I2C
  MICROSDEXP_NO_FILE,         // No file open for read/write
  MICROSDEXP_OPEN_FAIL,       // File open was rejected
  MICROSDEXP_CARD_ERR,        // SD card or filesystem error
  MICROSDEXP_QUEUE_FULL,      // module request queue full
  MICROSDEXP_INVALID,         // Invalid argument (bad path, etc.)
  MICROSDEXP_OVERFLOW,        // module RX buffers full
  MICROSDEXP_TIMEOUT,         // Operation timed out
  MICROSDEXP_NO_CARD,         // No card inserted
  MICROSDEXP_UNSUPPORTED,     // Module does not implement the command
  MICROSDEXP_WRONG_MODE       // Cached capability mode does not permit this operation
} MicroSDExpError;

// ---- Capability discovery ------------------------------------------------
// Fields are PARSED from frame bytes 0..29 (not overlaid on the wire buffer),
// so no packing attributes are required. Bytes 30..31 hold the frame CRC16.
struct Capabilities {
  uint8_t  rev, fwMajor, fwMinor, fwPatch;
  uint32_t featuresA, featuresB;
  uint16_t maxPath, rxBlockBytes, txBlockBytes;
  uint8_t  expansionPinCount, cardDetectPresent, maxOpenFiles;
  uint8_t  currentStorageMode;  // 0 = file mode, 1 = raw block mode
  uint8_t  maxFileName;         // per-component limit for VFS statvfs.f_namemax
  uint8_t  pinNameScheme;       // always 1: PA5/PA6/PA7/PA0/PA1/PA4
  uint8_t  pinValidModes[6];    // per wire slot: bit m = mode m valid (0 = absent)
};

// Bitmap A (wire commands). Reserved bits read 0 and must be ignored.
// supports() is the legacy mask helper: bits 0..15 select bitmap A, and bits
// 16..31 select bitmap B shifted down by 16. Bitmap A bits 16..31 therefore
// cannot be passed as plain masks (they collide with bitmap B's low bits);
// they are named by CapABit and read with supportsA(). New code should use
// supportsA()/supportsB() and the typed CapABit/CapBBit enumerations.
enum : uint32_t {
  MICROSDEXP_CAP_RENAME          = (1UL << 0),
  MICROSDEXP_CAP_ATOMIC_REPLACE  = (1UL << 1),
  MICROSDEXP_CAP_SEEK            = (1UL << 2),
  MICROSDEXP_CAP_TELL            = (1UL << 3),
  MICROSDEXP_CAP_CRC16           = (1UL << 4)
};

// Bitmap A bits 16..31, in wire numbering. The type exists so one of these
// cannot be handed to supports() or supportsB(), which would answer from the
// wrong bitmap.
enum class CapABit : uint32_t {
  CARD_PRESENT      = (1UL << 24),  // CMD 0x39
  FILE_CRC32_BEGIN  = (1UL << 25),  // CMD 0x54
  FILE_CRC32_RESULT = (1UL << 26),  // CMD 0x55
  COPY_PROGRESS     = (1UL << 27)   // CMD 0x56
};

// Bitmap B (algorithms / modes / features, not commands), in wire numbering.
// Pass these only to supportsB(); the parameter type stops a CapBBit value
// from reaching supports()/supportsA() and stops a legacy CAPB_* value from
// reaching supportsB().
enum class CapBBit : uint32_t {
  PKT_CRC16          = (1UL << 0),
  FILE_CRC32         = (1UL << 1),
  BLOCK_MODE_PERSIST = (1UL << 4),
  BLOCK_ERASE_IOCTL  = (1UL << 5),  // reserved: not advertised
  UTF8_NAMES         = (1UL << 6),  // reserved: no firmware sets it yet
  TWO_OPEN_FILES     = (1UL << 7),
  EXFAT              = (1UL << 8),
  NEO_LOOP           = (1UL << 10)  // bit-bang NeoPixel loop profile (0x03)
};

// Legacy shifted masks for supports(): bitmap B bit N is (1UL << (16 + N)).
// Kept for existing code; use CapBBit with supportsB() in new code.
enum : uint32_t {
  MICROSDEXP_CAPB_PKT_CRC16          = (1UL << 16),  // B0
  MICROSDEXP_CAPB_FILE_CRC32         = (1UL << 17),  // B1
  MICROSDEXP_CAPB_BLOCK_MODE_PERSIST = (1UL << 20),  // B4
  MICROSDEXP_CAPB_BLOCK_ERASE_IOCTL  = (1UL << 21),  // B5
  MICROSDEXP_CAPB_UTF8_NAMES         = (1UL << 22),  // B6, reserved
  MICROSDEXP_CAPB_TWO_OPEN_FILES     = (1UL << 23),  // B7
  MICROSDEXP_CAPB_EXFAT              = (1UL << 24),  // B8
  MICROSDEXP_CAPB_NEO_LOOP           = (1UL << 26)   // B10
};

// File handle returned by openFile(). One active file per I2CmicroSD instance.
// Declared before the host class so it can be held as a per-instance member.
class I2CmicroSD;  // forward declaration for the owner pointer

struct MicroSDExpFile {
  uint8_t  open;
  uint8_t  error;
  uint8_t  mode;  // 0 = "r", 1 = "w", 2 = "a"
  uint8_t  _pad;
  uint16_t len;
  int8_t   dummy;  // alignment padding
  I2CmicroSD *microSDexp;
};

// ---- Non-blocking API types ----------------------------------------------
// A token returned by a begin*() call; pass it to pollOp() from loop().
// A finished token is latched: pollOp() records the result and returns it on
// later calls without reading another STATUS frame.
struct MicroSDExpOp {
  uint8_t doneBefore;   // opDone captured before the command was submitted
  uint8_t kind;         // one of MICROSDEXP_OP_* (informational)
  uint8_t complete;     // 1 once result is latched
  int8_t  result;       // latched module error code, 0 = MICROSDEXP_ASYNC_OK
};

typedef enum {
  MICROSDEXP_OP_NONE = 0,
  MICROSDEXP_OP_OPEN_WRITE,
  MICROSDEXP_OP_OPEN_READ,
  MICROSDEXP_OP_CLOSE,
  MICROSDEXP_OP_FORMAT,
  MICROSDEXP_OP_QUERY
} MicroSDExpOpKind;

// pollOp() result. 0 = completed OK, 1..6 = module error (MICROSDEXP_ERR_*),
// -1 = still busy, -2 = STATUS read failed (I2C error).
typedef enum {
  MICROSDEXP_ASYNC_IOERR = -2,
  MICROSDEXP_ASYNC_BUSY = -1,
  MICROSDEXP_ASYNC_OK = 0
} MicroSDExpAsync;

// Main host class. One instance per module on the I2C bus. By default every
// instance owns its file handle and I/O buffer, so multiple modules can be
// driven independently. Define I2CMICROSD_GLOBAL_STATE=1 for the legacy single
// shared handle/buffer (smallest RAM, single-instance builds only).
class I2CmicroSD {
 public:
  I2CmicroSD();
  ~I2CmicroSD();

  // Bus ownership: either create a bus on the given SDA/SCL pins (this
  // instance owns and frees it in end()/the destructor), or add a device to
  // a caller-owned i2c_master_bus_handle_t. Both return true when the module
  // answers STATUS.
  //
  // The bus clock is shared controller state. On a caller-owned bus, clockHz
  // sets this device's transactions (the ESP-IDF master driver applies the
  // rate per device) and its timeout scaling; keep it equal to the rate the
  // rest of the bus uses, or pass 0 for the 400 kHz default.
  bool begin(int sdaPin, int sclPin,
             uint8_t address = I2CMICROSD_DEFAULT_ADDRESS,
             uint32_t clockHz = 400000,
             i2c_port_t port = I2C_NUM_0);  // controller for the new bus
  bool begin(i2c_master_bus_handle_t bus,
             uint8_t address = I2CMICROSD_DEFAULT_ADDRESS,
             uint32_t clockHz = 400000);
  void end();  // remove device; delete bus if this instance created it
  uint8_t address() const;  // address actually bound by begin()
  void setPollInterval(uint16_t ms);
  // Bytes requested per READ drain, clamped to 1..I2CMICROSD_READ_CHUNK_MAX.
  // The caller's buffer must hold a full chunk; raise it only when it does.
  // Defaults to I2CMICROSD_READ_CHUNK_BYTES.
  void setReadChunkBytes(size_t n);
  size_t readChunkBytes() const;

  // ---- Low-level transport (advanced use) ----
  // Best-effort recovery for a stuck bus. Sends 9 general-call writes to
  // address 0x00, which other general-call-capable slaves may respond to;
  // cores that reject 0x00 simply report errors. NOT called by begin().
  // A true 9-clock + STOP recovery needs raw SDA/SCL pin control that the
  // IDF master driver does not expose. Call only when the bus is stuck.
  void recoverBus();
  bool readStatus(StatusFrame &out);
  // Capability frame. Cached by begin(); a module that does not implement it
  // is non-fatal and reports MICROSDEXP_UNSUPPORTED (not INVALID).
  bool capabilities(Capabilities *out);
  bool supports(uint32_t featureBit) const;  // legacy: A bits 0..15, B as 1<<(16+N)
  bool supportsA(CapABit bit) const;         // bitmap A 16..31 (wire numbering)
  bool supportsB(CapBBit bit) const;         // bitmap B 0..15 (wire numbering)
  // Pin layout from CAPABILITIES bytes 23..29. pinSlotName() takes wire slot
  // 0..5 (PA5, ID 2, ID 3, PA0, PA1, PA4); pinName() takes a logical pin ID.
  // pinModeMask() returns the effective valid-mode bitmask, and
  // pinSupportsMode() tests it. A frame with all masks zero uses the layout
  // fallback: count 6 uses the six-pin table, and any other count reports
  // every pin absent. Without a frame, scheme 1 and mask 0x1F on every slot
  // allow modes 0..4 locally.
  const char *pinSlotName(uint8_t slot) const;      // nullptr if slot > 5
  const char *pinName(uint8_t pin) const;           // nullptr if unknown pin ID
  uint8_t pinModeMask(uint8_t pin) const;           // 0 = absent / unknown pin
  bool pinSupportsMode(uint8_t pin, uint8_t mode) const;
  // Raw card-detect query used only to classify a failed command; does not
  // touch _lastError (so it cannot recurse through sendCmd()). Declared in
  // every build because sendCmd() calls it even in minimal/Tiny builds.
  bool cardPresentRaw();
  // scale=false uses timeoutMs verbatim (FORMAT's dedicated 300 s budget must
  // bypass the 120 s cap in scaleTimeout()).
  int waitForOpComplete(uint8_t doneBefore, uint32_t timeoutMs = I2CMICROSD_OP_TIMEOUT_MS,
                        bool scale = true);
  bool waitForCommitted(uint32_t target, uint32_t timeoutMs = I2CMICROSD_COMMIT_TIMEOUT_MS);

  // ---- Async file core ----
  bool openWrite(const char *path);   // create/truncate and open for write
  bool openRead(const char *path);    // open for read (stream primes on first read)
  // OPEN_RDWR (0x3E): open read/write without truncating; creates a missing
  // file. Opening the same path as the previously closed file resumes the
  // module's saved cursor (clamped to the file size); a different path starts
  // at 0. Both read() and write() are allowed on the handle.
  bool openReadWrite(const char *path);
  // Append mode commits each 64 B chunk as its own operation; a multi-chunk
  // call is not transactional and can leave a committed prefix on failure.
  bool openAppend(const char *path);
  size_t write(const uint8_t *buf, size_t len);
  size_t read(uint8_t *buf, size_t len);
  // With a writable handle and zero bytes written in the session, sync()
  // returns true without polling and keeps a latched error.
  bool sync();                        // wait until all writes are committed to card
  bool close();                       // close the open file

  // ---- Positioning and 64-bit size (firmware v19.12+) ----
  // SEEK (0x3C): move the cursor to `offset` from the start of the active
  // file. Only origin 0 is defined; any other origin value fails locally with
  // MICROSDEXP_INVALID. A closed handle fails locally with MICROSDEXP_NO_FILE
  // and an append handle with MICROSDEXP_INVALID. The module refuses a seek
  // while a read stream has unread data or has not reached EOF, a seek past
  // EOF on a write or read/write handle (`offset == file size` is allowed),
  // and a seek past EOF on a read handle is permitted (the next read reports
  // EOF with 0 bytes). On success the cursor cache is set to `offset` and any
  // active read stream is forgotten so the next read primes a fresh stream.
  bool seek(uint64_t offset, uint8_t origin = MICROSDEXP_SEEK_ORIGIN_START);
  // TELL (0x3D): read the module's 8-byte little-endian cursor. Always
  // queries the module. Valid with no file open (returns the last cursor).
  // `cursor` must be non-null. Returns false on a failed or short reply with
  // lastError() set.
  bool tell(uint64_t *cursor);
  // Cached cursor: no bus traffic while the cache is fresh (<= 5 s). After an
  // idle gap of more than 5 s, or when the cache is invalid, it refreshes with
  // TELL and returns the cached value if the query fails. Returns 0 when the
  // cursor is unknown. The module is authoritative; after a read the cache is
  // invalid because read prefetch advances the module cursor.
  uint64_t position();
  // FILE_SIZE64 (0x3F): 64-bit file size for FAT and exFAT; 0 for a missing
  // file (same convention as fileSize(0x05)). The checked variant returns
  // true only when the query completed and leaves *out at 0 on failure.
  // fileSize(0x05) stays available as a deprecated 32-bit query.
  uint64_t fileSize64(const char *path);
  bool fileSize64(const char *path, uint64_t *out);

  // One-shot helpers: open, write, commit and close in a single call. The
  // text forms take a NUL-terminated string (no length argument needed).
  // Streaming stays available through openWrite/openAppend/write/read/close.
  bool writeText(const char *path, const char *text);   // create/truncate
  bool writeFile(const char *path, const uint8_t *data, size_t len);
  bool appendText(const char *path, const char *text);  // whole row if it fits one chunk
  bool appendFile(const char *path, const uint8_t *data, size_t len);

  // ---- Directory and query operations ----
#ifndef I2CSDMODULE_MINIMAL
  bool mkdir(const char *path);       // create directory
  bool rmdir(const char *path);       // remove empty directory
  bool remove(const char *path);      // delete file
#endif
  bool exists(const char *path);      // true if path exists
  // Checked variant: return true only when the command succeeded; the answer
  // is written through `out`. Use when "not found" must be distinct from an
  // I2C/card error. The one-argument form keeps its sentinel behavior.
  bool exists(const char *path, bool *out);
  uint32_t fileSize(const char *path); // size in bytes, 0 if not found
  bool fileSize(const char *path, uint32_t *out);  // checked variant

#if !defined(Tinyi2cStorage) && !defined(I2CSDMODULE_MINIMAL)
  bool isDirectory(const char *path);                 // true if path is a dir
  bool isDirectory(const char *path, bool *out);      // checked variant
  // List a directory into `out` (max `outCap` entries). A return value equal
  // to `outCap` means POSSIBLY TRUNCATED, not an exact fit — raise outCap or
  // page through the directory when you need to know.
  uint8_t listDir(const char *path, DirEntry *out, uint8_t outCap);
  // CMD_VERSION identification banner: a NUL-terminated 3-line
  // answer with NO clock, e.g.
  //   "v1.0.0\nI2C microSD Expansion\n"
  //   "Copyright (C) 2026 syntax1269@gmail.com\n"
  // version() is kept for source compatibility but now returns the WHOLE
  // banner (not a dotted token) and its length. Returns 0 with INVALID when
  // buflen cannot hold the full banner (about 72 bytes + NUL); use a 96-byte
  // buffer, or firmwareBanner() for a truncating read.
  uint8_t version(char *buf, uint8_t buflen);
  uint8_t firmwareBanner(char *buf, uint8_t buflen);  // full CMD_VERSION answer (truncating)
  // Deprecated: parse the old clock line out of the banner. The clock is no
  // longer in CMD_VERSION; use moduleClockHz() (CMD_MODULE_CLOCK, 0x1B).
  // Kept as a working alias of moduleClockHz().
  uint32_t firmwareClockHz();
  uint32_t moduleClockHz();                           // measured CPU Hz, 0 on error (0x1B)
  // Current mode of the six expansion pins (CMD_PIN_MODE_READ, 0x1E).
  // Response order is wire slots 0..5: PA5, ID 2, ID 3, PA0, PA1, PA4.
  // ID 2/3 are PA6/PA7; pinSlotName() resolves the name. Each byte is 0..4 (see
  // MICROSDEXP_PIN_MODE_*) or 0xFF = pin absent on this board.
  // readPinMode() maps the logical pin ID (MICROSDEXP_PIN_*) to its slot;
  // unknown pins return false and *mode = MICROSDEXP_PIN_MODE_INVALID.
  bool readPinMode(uint8_t pin, uint8_t *mode);
  bool readAllPinModes(uint8_t modes[6]);
  // NUL-terminated FAT volume label (CMD_VOLUME_NAME, 0x1F): reads 16 bytes
  // and copies at most buflen-1 chars into buf. False on I2C error.
  bool volumeName(char *buf, uint8_t buflen);
  uint16_t temperatureK();                            // whole kelvin, 0xFFFF on error
  uint16_t adcPA5();                                  // raw 12-bit ADC; 0xFFFF on error/n/a
  // Generic ADC read by logical pin ID: PA5 (5) and PA4 (4) are ADC-capable;
  // other IDs report 0xFFFF / INVALID.
  uint16_t adcPin(uint8_t pin);
  bool cardInfo(CardInfo *out);                       // card/volume snapshot
  bool cardPresent();                                 // true while a card is inserted
  // A software RTC used for FAT file timestamps; it keeps advancing once set.
  // Set it at startup (e.g. from a host RTC) for correct FAT timestamps.
  // setClock() writes 6 bytes [year-2000, month, day, hour, minute, second];
  // years outside 2000..2255 are rejected with MICROSDEXP_INVALID.
  // readClock() reads the same 6 bytes and converts year-2000 back to a full
  // year. Returns false with MICROSDEXP_INVALID on a short frame; NULL output
  // pointers are simply skipped. Present in every ESP-IDF build.
  bool setClock(uint16_t year, uint8_t month, uint8_t day,
                uint8_t hour, uint8_t minute, uint8_t second);
  bool readClock(uint16_t *year, uint8_t *month, uint8_t *day,
                 uint8_t *hour, uint8_t *minute, uint8_t *second);
  void setClockTime(uint8_t y, uint8_t mo, uint8_t d, uint8_t h, uint8_t mi, uint8_t s);
  void reboot();                                      // reboot the module
  // Format card (destructive): 0 = auto, 1 = force FAT, 2 = force exFAT.
  // Any other mode is rejected with MICROSDEXP_INVALID before bus traffic.
  bool format(uint8_t mode = 0);
#elif defined(I2CSDMODULE_MINIMAL)
  bool isDirectory(const char *path);
  bool isDirectory(const char *path, bool *out);
  // Compatibility fallbacks kept for source parity with the small-host
  // ports; ESP-IDF builds never define the guard that selects this branch.
  uint32_t moduleClockHz();                           // 0
  uint32_t firmwareClockHz();                         // 0 (deprecated alias)
  bool readPinMode(uint8_t pin, uint8_t *mode);        // false, *mode = 0xFF
  bool readAllPinModes(uint8_t modes[6]);              // false, all 0xFF
  bool volumeName(char *buf, uint8_t buflen);          // false, buf[0] = '\0'
#endif

  // ---- NeoPixel (WS2812B) output ----
  // The module bit-bangs a data pin to drive a WS2812B strip. Frames are
  // pushed as raw GRB bytes (one byte per channel, green first).
  bool bitbangSetMode(uint8_t pin);                                  // CMD_BITBANG_SET_MODE
  bool bitbangBuffer(uint16_t offset, const uint8_t *data, uint8_t len); // CMD_BITBANG_BUFFER
  bool bitbangExecute(uint8_t profile);                              // CMD_BITBANG_EXECUTE
  void bitbangClear();                                               // CMD_BITBANG_CLEAR
  // Convenience: push a whole GRB frame and latch it in one call.
  bool showNeoPixels(uint8_t pin, const uint8_t *grb, uint16_t pixelCount);
  // Expansion-pin control (digital out / PWM on the module's spare pins).
  bool setPinMode(uint8_t pin, uint8_t mode);
  bool writePin(uint8_t pin, uint8_t value);
  // PWM output: put the pin in MICROSDEXP_PIN_MODE_PWM_OUTPUT first, then send
  // duty 0..255 as the raw Control byte (0 = off, 255 = full). A pin whose
  // capability mask has no PWM bit (PA0, or PA6/PA7 on the six-pin layout) is
  // rejected with MICROSDEXP_INVALID before bus traffic. On PA7 mode 1 is a
  // threshold output, not true timer PWM (see the wiki).
  bool pwmWrite(uint8_t pin, uint8_t duty);

  // Persist the current expansion-pin modes + I2C address to the module's
  // EEPROM. Pin modes take effect immediately via setPinMode() (in RAM only);
  // this writes them to EEPROM so they survive a power loss / reset. The
  // command is explicit-only: the library never persists on its own, so call
  // savePINMode() once when configuration is final (e.g. at teardown) to avoid
  // wearing the EEPROM on dev-loop churn. A redundant call is a no-op when
  // nothing changed since the last save.
  void savePINMode();

  MicroSDExpError lastError() const;   // result of the most recent call
  bool lastCallOk() const { return _lastError == MICROSDEXP_OK; }
  MicroSDExpError stickyError() const; // first failure since clearError()
  void clearError();                   // reset lastError() and stickyError()
  // One-page health report into a caller-owned buffer (NUL-terminated).
  // Returns the number of chars written, or 0 if buf/len is too small.
  // Safe to call even when begin() failed — unreadable fields show as n/a.
  size_t diagnostics(char *buf, size_t len);
  // Same report via ESP_LOGI (tag "i2c_microsd"). Uses a 512-byte stack buffer.
  void logDiagnostics();
  bool fileOpen() const;
  // Handle used by openFile()/fileWrite()/fileRead()/fileClose(). Points at
  // this instance's active file (the shared handle in GLOBAL_STATE builds).
  MicroSDExpFile *activeFile();
#if !I2CMICROSD_NO_ASYNC
  // ---- Non-blocking API (never sleeps; call from loop) --------------------
  // Each begin*() submits one command and returns immediately; pollOp() reads
  // STATUS while busy and returns the latched result once it completes. Only
  // one async operation may be pending at a time. While an async operation is
  // pending, synchronous queries and listDir() are refused locally with
  // MICROSDEXP_INVALID and send no bus traffic.
  bool beginOpenWrite(const char *path, MicroSDExpOp &op);
  bool beginOpenRead(const char *path, MicroSDExpOp &op);
  bool beginClose(MicroSDExpOp &op);
  bool beginFormat(uint8_t mode, MicroSDExpOp &op);
  bool beginQuery(uint8_t cmd, const char *path, MicroSDExpOp &op);
  /// STATUS poll for the operation `op` names. Never sleeps.
  ///
  /// @param op token from a begin*() on this instance; the library writes its
  ///        completion latch
  /// @return BUSY (-1) while running, OK (0) or a module error code once
  ///         finished, IOERR (-2) when the STATUS read failed (the operation
  ///         stays pending)
  /// @note A finished token keeps returning its latched result without another
  ///       STATUS read, so a later operation's frame cannot answer it.
  int  pollOp(MicroSDExpOp &op);
  // Move only what the module can accept right now (no waiting).
  size_t writeNow(const uint8_t *buf, size_t len);
  size_t readNow(uint8_t *buf, size_t len);
  // Committed byte count from one STATUS read (compare with expected target).
  uint32_t committedBytes();
#endif

 private:
  bool readCapabilitiesRaw(Capabilities *out);
  void ensureCapsAttempted();
  Capabilities _caps;
  bool _capsOk;
  bool _capsAttempted;
  bool readOpDone(uint8_t &opDone);
#if !I2CMICROSD_NO_ASYNC
  // Clear an abandoned op plus the optimistic file state set at submit time.
  // Called by begin() and reboot() so a stale token cannot wedge the instance.
  void resetAsyncState();
  bool submitOpenCmd(uint8_t cmd, const char *path, MicroSDExpOp &op, uint8_t kind);
  bool _asyncPending;
#endif
  // True when the cached capability frame does not report raw block mode.
  // Sets MICROSDEXP_WRONG_MODE and returns false otherwise; no bus traffic.
  bool fileModeAllowed();
  // True while a writable streaming handle owns STATUS.result as the commit
  // counter; metadata queries then refuse locally with MICROSDEXP_INVALID.
  bool metadataQueryBlocked() const {
    return _fileOpen && !_appendMode && !_readOnly &&
           !(_readStarted && _written == 0);
  }
  // Mutating housekeeping commands must not disturb an open file or an op.
  bool housekeepingAllowed();
  uint8_t  _addr;
  uint32_t _sclHz;
  uint16_t _pollMs;
  uint16_t _flowPollMs;
  size_t   _readChunk;
  // Last result plus the first failure since clearError(). Internal
  // calls can overwrite lastError(), but cannot hide a real fault here.
  struct ErrorSlot {
    MicroSDExpError last;
    MicroSDExpError sticky;
    explicit ErrorSlot(MicroSDExpError e) : last(e), sticky(e) {}
    ErrorSlot &operator=(MicroSDExpError e) {
      last = e;
      if (e != MICROSDEXP_OK) sticky = e;
      return *this;
    }
    operator MicroSDExpError() const { return last; }
  };
  ErrorSlot _lastError;
  bool _fileOpen;
#if I2CMICROSD_GLOBAL_STATE
  // Legacy: one handle + one I/O buffer for all instances (smallest RAM).
  static uint8_t _scratch[I2CMICROSD_SCRATCH_BYTES];
  static MicroSDExpFile _activeFile;
#else
  // Per-instance state: multiple modules stay independent.
  uint8_t _scratch[I2CMICROSD_SCRATCH_BYTES];
  MicroSDExpFile _activeFile;
#endif
  bool _appendMode;
  bool _readStarted;      // read stream primed (CMD_READ sent)
  bool _readOnly;         // handle opened by openRead(): writes are refused
  bool _readWrite;        // handle opened by openReadWrite(): reads allowed
  bool _cursorValid;      // cached cursor below is usable
  uint64_t _cursor;
  uint32_t _cursorMs;     // msNow() at the last cursor update
  bool _wireBegun;
  uint8_t _wireErrLast;
  i2c_master_bus_handle_t _bus;   // NULL unless begin() created the bus
  i2c_master_dev_handle_t _dev;   // NULL until begin() adds the device
  bool _busOwned;                 // true when this instance created _bus
  uint8_t _wireTx[I2CMICROSD_WIRE_TX_BYTES];  // command + payload for one transaction
  size_t _pendingTxLen;           // non-zero after a no-STOP sendCmd()
  uint32_t _baseWritten;
  uint32_t _written;
  uint32_t _lastActiveMs;
  char _appendPath[I2CMICROSD_PATH_MAX];
  // Last mode applied per expansion pin (0xFF = "none yet"), so a redundant
  // setPinMode(pin, same) is a library-side no-op: no bus transaction, no
  // module EEPROM write. Indexed by MICROSDEXP_PIN_* value.
  uint8_t _pinLastMode[8];

  uint8_t sendCmd(uint8_t cmd, const uint8_t *data, size_t len, bool stop);
  uint8_t sendPathCmd(uint8_t cmd, const char *path);
  size_t receiveBytes(uint8_t *buf, size_t len);
  uint32_t scaleTimeout(uint32_t base) const;
  MicroSDExpError normalizeWire(uint8_t wireErr) const;
  bool barrierCloseFlush();
  void barrierIfGap();
  bool pushWriteBlock(const uint8_t *data, size_t len);
  bool submitFilename(const char *path);
  int legacyOp(uint8_t cmd, const char *path, uint32_t *resultOut);
  bool validPath(const char *path);
  bool appendChunk(const uint8_t *data, size_t len);
};

// C-style file API (mirrors the stdio FILE pattern).
extern "C" {
MicroSDExpFile *openFile(I2CmicroSD *b, const char *path, const char *mode);  // "r" | "w" | "a"
size_t fileWrite(MicroSDExpFile *f, const uint8_t *buf, size_t len);
size_t fileRead(MicroSDExpFile *f, uint8_t *buf, size_t len);
bool fileSync(MicroSDExpFile *f);
bool fileClose(MicroSDExpFile *f);
}

#endif  // I2C_MICROSD_EXPANSION_H


