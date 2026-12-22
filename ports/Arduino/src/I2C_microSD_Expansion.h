#ifndef I2C_MICROSD_EXPANSION_H
#define I2C_MICROSD_EXPANSION_H
// I2C_microSD_Expansion.h — public header for the I²C microSD Expansion
// Arduino host library. Zero heap, fixed buffers, no String, no Serial.
// One open file per module at a time, by design. Each instance owns its file
// handle and I/O buffer by default (I2CMICROSD_GLOBAL_STATE=1 restores the
// legacy shared state for one instance, smallest RAM). Modules share the
// physical Wire bus and its clock. Not reentrant, interrupt-safe or
// thread-safe: call from one context and do not call from an ISR.
#include <Arduino.h>
#include "protocol.h"
#include "I2C_microSD_Expansion_Config.h"
// Private layout of the file handle. Included for the per-instance storage in
// I2CmicroSD only; nothing here is part of the public contract.
#include "detail/MicroSDExpFile.h"

// ---- Transport ------------------------------------------------------------
// The flavor names the transport, because the tiny core drives the bus through
// whichever I2C object this header includes. The ATtiny USI parts need
// TinyWireM; a board whose core already supplies Wire (Nano/Uno, ESP8266,
// ESP32) can still build the tiny file core with
// -DI2CMICROSD_TINY_TRANSPORT_WIRE=1. A flag on a target with no USI stops
// here with the reason, instead of a bare missing-header error from a driver.
//
// The TinyWireM include stays unconditional on USI parts: arduino-cli decides
// which libraries to compile by preprocessing this header, so a has_include()
// guard around it would hide the dependency and the library would never reach
// the include path. On a USI part without TinyWireM installed, the compiler
// reports the missing header itself.
#if defined(Tinyi2cStorage) && I2CMICROSD_TINY_TRANSPORT_WIRE
#include <Wire.h>
#elif defined(Tinyi2cStorage)
#if !defined(USIDR)
#error Tinyi2cStorage drives the bus with TinyWireM, which needs a USI AVR (ATtiny85 or ATtiny84). For a Wire board such as the Nano, ESP8266 or ESP32 build with -DI2CMICROSD_TINY_TRANSPORT_WIRE=1; for the full API instead, drop Tinyi2cStorage.
#endif
#include <TinyWireM.h>
#else
#include <Wire.h>
#endif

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
  MICROSDEXP_UNSUPPORTED,     // Module does not implement the command (older firmware)
  MICROSDEXP_WRONG_MODE       // Cached capability mode does not permit this operation
} MicroSDExpError;

// ---- Capability discovery (full builds only) -----------------------------
// The Tiny build is the reduced file-core implementation and has no room for
// discovery; it is compiled out of that flavor entirely.
#if !defined(Tinyi2cStorage)
// Fields are PARSED from frame bytes 0..29 (not overlaid on the wire buffer),
// so no packing attributes are required. Bytes 30..31 hold the frame CRC16.
struct Capabilities {
  uint8_t  rev, fwMajor, fwMinor, fwPatch;
  uint32_t featuresA, featuresB;
  uint16_t maxPath, rxBlockBytes, txBlockBytes;
  uint8_t  expansionPinCount, cardDetectPresent, maxOpenFiles;
  uint8_t  currentStorageMode;  // 0 = file mode, 1 = raw block mode
  uint8_t  maxFileName;         // per-component limit for VFS statvfs.f_namemax
  uint8_t  pinNameScheme;       // byte 23: name scheme (always 1, PA6/PA7 names)
  uint8_t  pinValidModes[6];    // bytes 24..29: valid-mode mask per wire slot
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
// Kept for existing sketches; use CapBBit with supportsB() in new code.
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
#endif  // !Tinyi2cStorage

// File handle returned by openFile(). One active file per I2CmicroSD instance.
// The layout is private (src/detail/MicroSDExpFile.h) and may change in any
// release: treat the pointer as an opaque token. The instance owns it, so do
// not delete it, keep a copy of the fields, or use it after close() or after
// the same instance opens another file. Read state through isOpen(),
// lastError() and length() instead; length() counts the bytes this handle
// moved (accepted writes plus received reads) and is 32-bit.

// ---- Non-blocking API types ----------------------------------------------
// Name of the operation behind a token. Informational: pollOp() acts on the
// token itself, never on this value.
typedef enum {
  MICROSDEXP_OP_NONE = 0,
  MICROSDEXP_OP_OPEN_WRITE,
  MICROSDEXP_OP_OPEN_READ,
  MICROSDEXP_OP_CLOSE,
  MICROSDEXP_OP_FORMAT,
  MICROSDEXP_OP_QUERY
} MicroSDExpOpKind;

/// A token returned by a begin*() call; pass it to pollOp() from loop().
///
/// The caller owns the storage (declare it once, outside loop()) but not the
/// contents: only the library writes the token, so a sketch cannot forge or
/// retarget an operation. kind() reports which operation the token names.
/// A finished token is latched: pollOp() writes its Ok or Failed result on the
/// token and returns that result on later calls without another STATUS read.
class MicroSDExpOp {
 public:
  MicroSDExpOp() = default;
  /// Operation named by this token, or MICROSDEXP_OP_NONE when unused.
  MicroSDExpOpKind kind() const { return (MicroSDExpOpKind)_kind; }

 private:
  friend class I2CmicroSD;
  // Library-only: stamp the token the moment a command is accepted.
  void set(uint8_t doneBefore, uint8_t kind) {
    _doneBefore = doneBefore;
    _kind = kind;
    _complete = 0;
    _result = 0;
  }
  uint8_t _doneBefore = 0;  // STATUS opDone captured before the submit
  uint8_t _kind = MICROSDEXP_OP_NONE;
  uint8_t _complete = 0;    // latched: completion result is valid
  int8_t _result = 0;       // latched MicroSDExpOpStatus value
};

/// Result of a pollOp() call.
///
/// While the operation runs, a poll does one STATUS read; once it finishes,
/// the result is latched on the token and later polls return it without another
/// STATUS read. The values are disjoint: BUSY and IOERR report the poll itself,
/// one of OK or FAILED reports the operation. A module error code is never
/// returned here; after FAILED, lastError() carries the mapped code.
enum class MicroSDExpOpStatus : int8_t {
  Busy = -1,    ///< Not finished; call pollOp() again on a later pass.
  IoError = -2, ///< The STATUS read failed; the module did not answer.
  Ok = 0,       ///< The operation finished and the module reported success.
  Failed = 1    ///< The operation finished with an error; see lastError().
};

// Names from the earlier int-returning pollOp(). They alias the enum values
// above, so a sketch that compares against them still compiles and reads the
// same. New code should use the MicroSDExpOpStatus enumerators.
constexpr MicroSDExpOpStatus MICROSDEXP_ASYNC_BUSY = MicroSDExpOpStatus::Busy;
constexpr MicroSDExpOpStatus MICROSDEXP_ASYNC_IOERR = MicroSDExpOpStatus::IoError;
constexpr MicroSDExpOpStatus MICROSDEXP_ASYNC_OK = MicroSDExpOpStatus::Ok;
constexpr MicroSDExpOpStatus MICROSDEXP_ASYNC_FAILED = MicroSDExpOpStatus::Failed;

// Main host class. One instance per module on the I2C bus. By default every
// instance owns its file handle and I/O buffer, so multiple modules can be
// driven independently. Define I2CMICROSD_GLOBAL_STATE=1 for the legacy single
// shared handle/buffer (smallest RAM, single-instance builds only).
//
// The I2C clock belongs to the controller (Wire), not to a module: one
// setClock() changes the timing of every device on the bus. Configure the bus
// once with configureBus(), then begin() each module. All instances read the
// same bus rate for timeout scaling.
//
// The Tinyi2cStorage flavor is the reduced file core implemented in
// I2C_microSD_Expansion_Tiny.cpp: no bus configuration, no capability
// discovery, no non-blocking API, and fixed poll budgets in place of the
// millisecond timeouts, because the USI runs at one fixed clock.
class I2CmicroSD {
 public:
  I2CmicroSD();

#if !defined(Tinyi2cStorage)
  // ---- Bus configuration (shared by every instance) ----
  // Set the I2C clock for the whole bus and remember it for timeout scaling.
  // Call once when more than one device shares the bus, or let the first
  // begin() apply the 400 kHz default. Safe before Wire.begin(): begin()
  // re-applies the stored rate once the bus is up.
  static void configureBus(uint32_t clockHz);
  // Clock last configured through this library (0 = never configured).
  static uint32_t busClockHz();
#endif

  // Probe the module at the given I2C address. Keeps the bus clock already
  // set by configureBus(), or applies 400 kHz when none has been configured
  // yet. Returns true when the module answers STATUS.
  bool begin(uint8_t address = I2CMICROSD_DEFAULT_ADDRESS);
  // Probe AND set the shared bus clock to clockHz. Every device on the bus is
  // affected; use configureBus() + begin(address) for multiple modules.
  bool begin(uint8_t address, uint32_t clockHz);
  uint8_t address() const;  // address actually bound by begin() (incl. fallback)
#if !defined(Tinyi2cStorage)
  void setPollInterval(uint16_t ms);
  // Bytes requested per READ drain, clamped to 1..I2CMICROSD_READ_CHUNK_MAX.
  // Raise to 256 only after the host Wire receive buffer is enlarged
  // (e.g. Wire.setBufferSize(256) before Wire.begin()) and the caller's
  // buffer holds a full chunk. Defaults to I2CMICROSD_READ_CHUNK_BYTES.
  void setReadChunkBytes(size_t n);
  size_t readChunkBytes() const;
#endif

  // ---- Low-level transport (advanced use) ----
#if !defined(Tinyi2cStorage)
  // Best-effort recovery for a stuck bus. Sends 9 general-call writes to
  // address 0x00, which other general-call-capable slaves may respond to;
  // cores that reject 0x00 simply report errors. NOT called by begin().
  // A true 9-clock + STOP recovery needs raw SDA/SCL pin control that Wire
  // does not expose. Call only when you know the bus is stuck.
  void recoverBus();
#endif
  bool readStatus(StatusFrame &out);
#if !defined(Tinyi2cStorage)
  // Capability frame. Cached by begin(); a NACK from older firmware is
  // non-fatal and reports MICROSDEXP_UNSUPPORTED (not INVALID).
  bool capabilities(Capabilities *out);
  bool supports(uint32_t featureBit) const;  // legacy: A bits 0..15, B as 1<<(16+N)
  bool supportsA(CapABit bit) const;         // bitmap A 16..31 (wire numbering)
  bool supportsB(CapBBit bit) const;         // bitmap B 0..15 (wire numbering)
  // Board pin name and valid-mode mask, resolved from CAPABILITIES bytes 23..29.
  // pinName() writes "PA5"-style text and needs a buffer of at least 4 bytes.
  // When the frame leaves bytes 23..29 zero, the pin-count fallback applies:
  // count 6 uses the six-pin table and any other count reports every pin
  // absent. Without a capability frame, scheme 1 and mask 0x1F on every slot
  // allow modes 0..4 locally.
  // pinModeMask() returns 0 for absent/unknown pins.
  bool pinName(uint8_t pin, char *buf, uint8_t buflen);
  uint8_t pinModeMask(uint8_t pin) const;
  bool pinSupportsMode(uint8_t pin, uint8_t mode) const;
#endif
  // Raw card-detect query used only to classify a failed command; does not
  // touch _lastError (so it cannot recurse through sendCmd()). Declared in
  // every build because sendCmd() calls it even in minimal/Tiny builds.
  bool cardPresentRaw();
  // scale=false uses timeoutMs verbatim (FORMAT's dedicated 300 s budget must
  // bypass the 120 s cap in scaleTimeout()). The Tinyi2cStorage flavor ignores
  // both budgets and polls a fixed number of STATUS transactions instead, since
  // the USI runs at one clock (see I2CMICROSD_TINY_*_POLLS).
  int waitForOpComplete(uint8_t doneBefore, uint32_t timeoutMs = I2CMICROSD_OP_TIMEOUT_MS,
                        bool scale = true);
  bool waitForCommitted(uint32_t target, uint32_t timeoutMs = I2CMICROSD_COMMIT_TIMEOUT_MS);

  // ---- File core ----
  // Present in every build. The tiny flavor can drop append with
  // -DI2CMICROSD_TINY_APPEND=0 (see the switches in the config header).
  //
  // Path rules for every call below: NUL-terminated, 1..I2CMICROSD_PATH_MAX-1
  // bytes, no embedded NUL, not empty. A path that breaks them fails with
  // false and MICROSDEXP_INVALID before anything reaches the bus.
  //
  // Storage-mode guard: when the cached CAPABILITIES frame reports raw block
  // mode (byte 21 != 0), every file, directory, query, format and positioning
  // call fails with MICROSDEXP_WRONG_MODE before bus traffic. This port has no
  // raw-sector API; another host or a firmware reset must return the module to
  // file mode (BLOCK_MODE 0). Older firmware without the frame is unchanged.

  /// Create or truncate `path` and open it for writing.
  /// @return true when the module opened the file; false otherwise, with
  ///         lastError() set (OPEN_FAIL, CARD_ERR, NO_CARD, NO_MODULE).
  /// @post On success fileOpen() is true and a previous handle is replaced.
  bool openWrite(const char *path);
  /// Open an existing `path` for reading. Fails with OPEN_FAIL when it is
  /// missing; the module does not create it. The read stream is primed by
  /// the first read(), so seek() can be called between openRead() and read().
  bool openRead(const char *path);
#if !defined(Tinyi2cStorage)
  /// Open `path` for reading and writing WITHOUT truncating (creates it when
  /// missing). A path that matches the previous file resumes the module's
  /// preserved cursor, clamped to the file size; a different path starts at
  /// offset 0. Reading is primed lazily by the first read(), and write() is
  /// accepted on the same handle. Needs firmware with the SEEK/TELL
  /// capability bits (v19.12+); when the cached capability frame lacks them
  /// the call fails with MICROSDEXP_UNSUPPORTED before bus traffic.
  bool openReadWrite(const char *path);

  /// Move the open file's cursor to `offset` bytes from the start.
  ///
  /// Only origin 0 (MICROSDEXP_SEEK_ORIGIN_START) is defined; any other origin
  /// fails with MICROSDEXP_INVALID before bus traffic. A read handle may seek
  /// past EOF (the next read returns 0 bytes); a write or read/write handle
  /// may seek at most to the file size. An append handle, an active read
  /// stream or a closed handle is refused. On success the cursor becomes
  /// `offset` and position() reflects it.
  bool seek(uint64_t offset, uint8_t origin = MICROSDEXP_SEEK_ORIGIN_START);

  /// Read the module's 64-bit cursor position into `cursor` (CMD_TELL 0x3D).
  /// Updates the cache used by position(). Returns false with lastError() set
  /// on a NULL pointer, unsupported firmware, or a bus/short read.
  bool tell(uint64_t *cursor);

  /// Last known cursor position in bytes. Uses the cached value while it is
  /// fresh (5 s); refreshes it with tell() when the cache is invalid (after
  /// openReadWrite()) or stale. Returns the last known value if a refresh
  /// fails.
  uint64_t position();
#endif
#if I2CMICROSD_TINY_APPEND
  /// Open `path` for append, creating it when it does not exist.
  /// Append mode commits each chunk as its own operation; a multi-chunk call
  /// is not transactional and can leave a committed prefix on failure.
  bool openAppend(const char *path);
#endif

  /// Write `len` bytes from `buf` to the open write handle.
  ///
  /// Blocks (polls STATUS) until the bytes are accepted or the timeout
  /// expires, so it may take several milliseconds per chunk.
  /// @param len bytes to send; `len == 0` is a success that moves nothing
  ///        and returns 0. A NULL `buf` with a nonzero `len` fails with
  ///        MICROSDEXP_INVALID.
  /// @return bytes accepted, `0` on failure. A short count is a partial
  ///         write: the returned bytes are already in the module and the
  ///         rest are not sent. Check the count, not only lastError().
  /// @pre A write handle is open (openWrite()); not a read or append handle.
  size_t write(const uint8_t *buf, size_t len);

  /// Read up to `len` bytes from the open read handle into `buf`.
  ///
  /// Blocks on STATUS like write().
  /// @param len bytes wanted; `len == 0` returns 0 and moves nothing.
  /// @return bytes read, `0` at end of file, on a NULL buffer, or on error
  ///         (see lastError()). A short count is a normal partial read, not a
  ///         failure: call again to continue.
  /// @pre A read handle is open (openRead()).
  size_t read(uint8_t *buf, size_t len);

  /// Wait until every byte written so far is committed to the card without
  /// closing. With a writable streaming handle and zero bytes written in this
  /// session, a latched error is kept and true is returned without polling.
  /// While an async operation is pending, returns false with INVALID and sends
  /// no transaction.
  /// @return true when the module reports the commit complete.
  /// @pre A write handle is open.
  bool sync();

  /// Close the open file. For an append handle this is a no-op success:
  /// each chunk was already committed and closed on the module.
  /// @post File state is cleared, so write()/read() report NO_FILE after it.
  bool close();

  // One-shot helpers: open, write, commit and close in a single call. The
  // text forms take a NUL-terminated string (no length argument needed).
  // Streaming stays available through openWrite/openAppend/write/read/close.
  // `len == 0` succeeds: the file is created or truncated and left empty.

  /// Create or truncate `path`, write `text`, commit and close.
  /// @pre `text` is a NUL-terminated string, not NULL.
  bool writeText(const char *path, const char *text);
  /// Create or truncate `path`, write `len` bytes, commit and close.
  /// @return false on any failure; the file may then hold a partial prefix.
  bool writeFile(const char *path, const uint8_t *data, size_t len);
#if I2CMICROSD_TINY_APPEND
  /// Append `text` to `path` (created when missing), then close.
  /// Only whole rows that fit one chunk are guaranteed on failure paths.
  bool appendText(const char *path, const char *text);
  /// Append `len` bytes to `path`, one chunk per APPEND operation.
  /// @return false on failure, possibly after an already-committed prefix:
  ///         a multi-chunk append is not transactional.
  bool appendFile(const char *path, const uint8_t *data, size_t len);
#endif

  // ---- Directory and query operations ----
#if !defined(Tinyi2cStorage) && !defined(I2CSDMODULE_MINIMAL)
  bool mkdir(const char *path);       // create directory
  bool rmdir(const char *path);       // remove empty directory
#endif
#ifndef I2CSDMODULE_MINIMAL
  bool remove(const char *path);      // delete file
#endif
  bool exists(const char *path);      // true if path exists
  // Checked variant: return true only when the command succeeded; the answer
  // is written through `out`. Use when "not found" must be distinct from an
  // I2C/card error. The one-argument form keeps its sentinel behavior.
  bool exists(const char *path, bool *out);
  uint32_t fileSize(const char *path); // size in bytes, 0 if not found
  bool fileSize(const char *path, uint32_t *out);  // checked variant
#if !defined(Tinyi2cStorage)
  /// 64-bit file size through FILE_SIZE64 (0x3F). Authoritative for files at
  /// or above 4 GiB; a missing file reports 0 with a successful return. `out`
  /// may be NULL. Returns false with lastError() set on a path/bus/query
  /// error. fileSize() stays as the deprecated 32-bit query.
  bool fileSize64(const char *path, uint64_t *out);
  uint64_t fileSize64(const char *path);  // 0 if not found or on error
#endif

#if !defined(Tinyi2cStorage) && !defined(I2CSDMODULE_MINIMAL)
  bool isDirectory(const char *path);                 // true if path is a dir
  bool isDirectory(const char *path, bool *out);      // checked variant
  // List a directory into `out` (max `outCap` entries). A return value equal
  // to `outCap` means POSSIBLY TRUNCATED, not an exact fit — raise outCap or
  // page through the directory when you need to know.
  uint8_t listDir(const char *path, DirEntry *out, uint8_t outCap);
  // CMD_VERSION identification banner: a NUL-terminated 3-line
  // answer with NO clock, e.g.
  //   "v<version>\nI2C microSD Expansion\n"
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
  // Response order is wire slots 0..5 (PA5, ID 2, ID 3, PA0, PA1, PA4);
  // use pinName() for the board labels (PA6/PA7). Each byte is
  // 0..4 (see MICROSDEXP_PIN_MODE_*) or 0xFF = pin absent on this board.
  // readPinMode() maps the logical pin ID (MICROSDEXP_PIN_*) to its slot;
  // unknown pins return false and *mode = MICROSDEXP_PIN_MODE_INVALID.
  bool readPinMode(uint8_t pin, uint8_t *mode);
  bool readAllPinModes(uint8_t modes[6]);
  // NUL-terminated FAT volume label (CMD_VOLUME_NAME, 0x1F): reads 16 bytes
  // and copies at most buflen-1 chars into buf. False on I2C error.
  bool volumeName(char *buf, uint8_t buflen);
  uint16_t temperatureK();                            // whole kelvin, 0xFFFF on error
  uint16_t adcPA5();                                  // raw 12-bit ADC; 0xFFFF on error/n/a
  // Generic ADC read by logical pin ID: PA5 (5) and PA4 (4) are ADC-capable
  // ; other IDs report 0xFFFF / INVALID.
  uint16_t adcPin(uint8_t pin);
  bool cardInfo(CardInfo *out);                       // card/volume snapshot
  bool cardPresent();                                 // true while a card is inserted
  // A software RTC used for FAT file timestamps; it keeps advancing once set.
  // Set it at startup (e.g. from a host RTC) for correct FAT timestamps.
  // setClock() writes 6 bytes [year-2000, month, day, hour, minute, second];
  // years outside 2000..2255 are rejected with MICROSDEXP_INVALID.
  // readClock() reads the same 6 bytes and converts year-2000 back to a full
  // year. Returns false with MICROSDEXP_INVALID on a short frame; NULL output
  // pointers are simply skipped. Full builds only (compiled out in minimal /
  // Tinyi2cStorage builds, like setClockTime()).
  bool setClock(uint16_t year, uint8_t month, uint8_t day,
                uint8_t hour, uint8_t minute, uint8_t second);
  bool readClock(uint16_t *year, uint8_t *month, uint8_t *day,
                 uint8_t *hour, uint8_t *minute, uint8_t *second);
  void setClockTime(uint8_t y, uint8_t mo, uint8_t d, uint8_t h, uint8_t mi, uint8_t s);
  void reboot();                                      // reboot the module
  bool format(uint8_t mode = 0);                      // format card (destructive)
#elif defined(I2CSDMODULE_MINIMAL)
  bool isDirectory(const char *path);
  bool isDirectory(const char *path, bool *out);
  // No-op fallbacks so sketches using these names still compile in the
  // minimal build. They report "unavailable" (false / 0 / empty / INVALID)
  // without touching the bus; diagnostics() prints "n/a (build flavor)".
  uint32_t moduleClockHz();                           // 0
  uint32_t firmwareClockHz();                         // 0 (deprecated alias)
  bool readPinMode(uint8_t pin, uint8_t *mode);        // false, *mode = 0xFF
  bool readAllPinModes(uint8_t modes[6]);              // false, all 0xFF
  bool volumeName(char *buf, uint8_t buflen);          // false, buf[0] = '\0'
#endif

#if !defined(Tinyi2cStorage)
  // ---- NeoPixel (WS2812B) output ----
  // The module bit-bangs a data pin to drive a WS2812B strip. Frames are
  // pushed as raw GRB bytes (one byte per channel, green first).
  bool bitbangSetMode(uint8_t pin);                                  // CMD_BITBANG_SET_MODE
  bool bitbangBuffer(uint16_t offset, const uint8_t *data, uint8_t len); // CMD_BITBANG_BUFFER
  bool bitbangExecute(uint8_t profile);                              // CMD_BITBANG_EXECUTE
  void bitbangClear();                                               // CMD_BITBANG_CLEAR
  // Convenience: push a whole GRB frame and latch it in one call.
  bool showNeoPixels(uint8_t pin, const uint8_t *grb, uint16_t pixelCount);
#endif  // !Tinyi2cStorage

  // Expansion-pin control (digital out / PWM on the module's spare pins).
  // Always present outside the tiny flavor; in the tiny flavor it is opt-in
  // with -DI2CMICROSD_TINY_PINS=1.
#if I2CMICROSD_TINY_PINS
  bool setPinMode(uint8_t pin, uint8_t mode);
  bool writePin(uint8_t pin, uint8_t value);
  // PWM output: put the pin in MICROSDEXP_PIN_MODE_PWM_OUTPUT first, then send
  // duty 0..255 as the raw Control byte (0 = off, 255 = full). The pin's valid
  // mode mask is checked first; PA0 and the six-pin PA6/PA7 have no PWM.
  bool pwmWrite(uint8_t pin, uint8_t duty);

  // Persist the current expansion-pin modes + I2C address to the module's
  // EEPROM. Pin modes take effect immediately via setPinMode() (in RAM only);
  // this writes them to EEPROM so they survive a power loss / reset. The
  // command is explicit-only: the library never persists on its own, so call
  // savePINMode() once when configuration is final (e.g. at teardown) to avoid
  // wearing the EEPROM on dev-loop churn. A redundant call is a no-op when
  // nothing changed since the last save.
  void savePINMode();
#endif  // I2CMICROSD_TINY_PINS

  MicroSDExpError lastError() const;   // result of the most recent call
  bool lastCallOk() const { return _lastError == MICROSDEXP_OK; }

  /// Accepted WRITE pushes since the most recent begin(). One push carries one
  /// chunk (I2CMICROSD_CHUNK_BYTES), so this counts chunks, not write() calls.
  /// Append-mode writes are not counted. Reset by begin().
  uint32_t writePushes() const { return _writePushes; }
  /// WRITE pushes the module NACKed since the most recent begin(). Each one
  /// was retried, so the pacing cost shows up here and the byte count never
  /// changes. Append-mode writes are not counted. Reset by begin(). Stays 0 in
  /// the tiny flavor, which does not pace its pushes.
  uint32_t writeNacks() const { return _writeNacks; }
  MicroSDExpError stickyError() const; // first failure since clearError()
  void clearError();                   // reset lastError() and stickyError()
  // One-page health report for troubleshooting. Writes to any Print stream
  // (Serial, a file, ...): no String, no Serial dependency. Safe to call even
  // when begin() failed — fields that could not be read show up as n/a.
#if !defined(Tinyi2cStorage)
  void diagnostics(Print &out);
#endif
  bool fileOpen() const;
  /// Advanced: this instance's active file handle.
  ///
  /// The handle belongs to the instance and is opaque: the C-style
  /// openFile()/fileWrite()/fileRead()/fileSync()/fileClose() helpers are the
  /// supported way to use it. Prefer those helpers, or the streaming calls on
  /// this class. Never delete the pointer or read its fields.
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
  /// @param op token from a begin*() call on this instance; the library writes
  ///        its completion latch
  /// @return Busy while the module still runs the operation, IoError when the
  ///         STATUS read failed, Ok when it finished well, Failed when it
  ///         finished with an error (lastError() then holds the mapped code)
  /// @pre `op` came from a successful begin*() on this instance.
  /// @note A finished token keeps returning its Ok or Failed result without a
  ///       STATUS read, so a later operation's frame cannot answer it. A failed
  ///       STATUS read leaves the operation pending.
  MicroSDExpOpStatus pollOp(MicroSDExpOp &op);
  // Move only what the module can accept right now (no waiting).
  size_t writeNow(const uint8_t *buf, size_t len);
  size_t readNow(uint8_t *buf, size_t len);
  // Committed byte count from one STATUS read (compare with expected target).
  uint32_t committedBytes();
#endif

 private:
#if !defined(Tinyi2cStorage)
  bool readCapabilitiesRaw(Capabilities *out);
  Capabilities _caps;
  bool _capsOk;
#endif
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
  // Mutating housekeeping commands must not disturb an open file or an op.
  bool housekeepingAllowed();
  // Writable streaming handle owns STATUS.result as the commit counter;
  // metadata queries then refuse locally with MICROSDEXP_INVALID.
  bool writeCommitActive() const {
    return _fileOpen && !_appendMode && !_readMode &&
           !(_readStarted && _written == 0);
  }
  uint8_t  _addr;
  uint32_t _writePushes = 0;
  uint32_t _writeNacks = 0;
  uint16_t _pushAttempts = 0;   // total push attempts, paces the STATUS check
#if !defined(Tinyi2cStorage)
  static uint32_t _busHz;  // shared controller clock, 0 = not configured yet
  uint16_t _pollMs;
  // Adaptive write pacing (AIMD), kept across blocks: the retry wait in ms and
  // the drain time measured on the last block that needed a wait.
  uint16_t _adaptSleepMs = 2;
  uint16_t _adaptDrainMs = 0;
  size_t   _readChunk;
#endif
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
  bool _readMode;
  bool _readStarted;
  bool _wireBegun;
  uint8_t _wireErrLast;
  uint32_t _baseWritten;
  uint32_t _written;
#if I2CMICROSD_TINY_APPEND
  char _appendPath[I2CMICROSD_PATH_MAX];
#endif
#if !defined(Tinyi2cStorage)
  uint32_t _lastActiveMs;
  // File-position cache: advisory only, TELL is authoritative. Updated by
  // seek(), tell(), open and accepted writes; invalidated by reads.
  uint64_t _cursorPos;
  bool _cursorValid;
  uint32_t _cursorAtMs;
  // Last mode applied per expansion pin (0xFF = "none yet"), so a redundant
  // setPinMode(pin, same) is a library-side no-op: no bus transaction, no
  // module EEPROM write. Indexed by MICROSDEXP_PIN_* value.
  uint8_t _pinLastMode[8];
  uint32_t scaleTimeout(uint32_t base) const;
  void barrierIfGap();
#endif

  uint8_t sendCmd(uint8_t cmd, const uint8_t *data, size_t len, bool stop);
  size_t receiveBytes(uint8_t *buf, size_t len);
  MicroSDExpError normalizeWire(uint8_t wireErr) const;
  bool barrierCloseFlush();
  bool pushWriteBlock(const uint8_t *data, size_t len);
  bool submitFilename(const char *path);
  int legacyOp(uint8_t cmd, const char *path, uint32_t *resultOut);
  bool validPath(const char *path);
  bool appendChunk(const uint8_t *data, size_t len);
};

// ---- C-style file API (Arduino File pattern) ------------------------------
// A thin convenience layer for sketches that prefer C calls to member calls.
// It adds no state and no heap use: every function acts on the handle the
// I2CmicroSD instance already owns.
//
// Ownership and lifetime:
//  * The instance owns the handle. These calls never allocate or free, and the
//    caller must not delete the pointer.
//  * openFile() returns nullptr on failure and otherwise marks the handle
//    open. Keep the pointer only until fileClose(), the next openFile() on the
//    same instance, or begin()/reboot() on that instance, whichever comes
//    first; after that the pointer may name a different file.
//  * Pass the same instance to openFile() that the pointer came from. A handle
//    used with a different instance reports 0 / false.
//  * A write returns the bytes accepted; a short count is a partial write, not
//    a complete one. fileRead() returns 0 at end of file.
//  * `mode` is the first character of "r", "w" or "a". Any other value
//    returns nullptr with lastError() = MICROSDEXP_INVALID.
//  * The handle is single-file by design: a second openFile() on the same
//    instance closes the first file implicitly at the module and rebinds the
//    one handle, so a pointer taken before that call now names the new file.
//    Treat such a pointer as invalid. A failed second open marks the handle
//    closed, and it then reports isOpen() == false.
extern "C" {
MicroSDExpFile *openFile(I2CmicroSD *b, const char *path, const char *mode);  // "r" | "w" | "a"
size_t fileWrite(MicroSDExpFile *f, const uint8_t *buf, size_t len);
size_t fileRead(MicroSDExpFile *f, uint8_t *buf, size_t len);
bool fileSync(MicroSDExpFile *f);
bool fileClose(MicroSDExpFile *f);
}

#endif  // I2C_MICROSD_EXPANSION_H


