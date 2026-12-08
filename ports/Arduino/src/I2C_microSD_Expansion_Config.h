#ifndef I2C_MICROSD_EXPANSION_CONFIG_H
#define I2C_MICROSD_EXPANSION_CONFIG_H
// I2C_microSD_Expansion_Config.h — sketch knobs only. No board-specific macros.
// Timeout scaling: timeoutScaled = base x 100000/busHz, >=2x below 50 kHz Sm.
// busHz is the shared controller clock set by configureBus()/begin(addr, hz).
//   Bus-busy recovery is opt-in via recoverBus(); per-core Wire error table
//   also lands here / in protocol.h.

#include <stdint.h>

// ---- Non-blocking API gate ------------------------------------------------
// The submit/poll API (beginOpenWrite/pollOp/writeNow/...) is included by
// default on full builds and excluded by default in I2CSDMODULE_MINIMAL to save
// flash. Override explicitly with -DI2CMICROSD_NO_ASYNC=0 or =1. The
// Tinyi2cStorage flavor has no non-blocking calls and ignores this setting.
#ifndef I2CMICROSD_NO_ASYNC
#  if defined(I2CSDMODULE_MINIMAL) || defined(Tinyi2cStorage)
#    define I2CMICROSD_NO_ASYNC 1
#  else
#    define I2CMICROSD_NO_ASYNC 0
#  endif
#endif

// ---- Instance state layout ------------------------------------------------
// 0 (default): each I2CmicroSD owns its active-file handle and I/O buffer,
//   so several instances (one per module on the bus) stay independent.
// 1: legacy single shared handle + I/O buffer (smallest RAM). Only safe
//   for a single I2CmicroSD instance; kept for memory-tight AVR builds.
#ifndef I2CMICROSD_GLOBAL_STATE
#define I2CMICROSD_GLOBAL_STATE 0
#endif
// Transient frame buffer size. 32 B fits the AVR Wire slot; 128 B matches the
// larger host buffers on ESP/RP2040/SAMD. The Tiny build only ever stages a
// 12-byte STATUS frame (capability discovery is not part of that flavor), so
// 16 B covers it with room for one 16-byte chunk.
#if defined(Tinyi2cStorage)
#define I2CMICROSD_SCRATCH_BYTES 16
#elif defined(__AVR__)
#define I2CMICROSD_SCRATCH_BYTES 32
#else
#define I2CMICROSD_SCRATCH_BYTES 128
#endif

#define I2CMICROSD_DEFAULT_ADDRESS 0x6E
#define I2CMICROSD_CHUNK_BYTES 64        // master push size, normal build (module blocks are 128 B)
// Default bytes requested per READ drain (the module stages up to 256).
// 128 keeps every host's default Wire receive buffer safe; call
// setReadChunkBytes(256) after Wire.setBufferSize(256) to use the full 256.
#define I2CMICROSD_READ_CHUNK_BYTES 128
#define I2CMICROSD_READ_CHUNK_MAX 256    // hard per-core cap (overridden below)
#define I2CMICROSD_POLL_MS 10            // STATUS poll pause
#define I2CMICROSD_FLOW_POLL_MS 2        // rxFree re-check while write-blocked
#define I2CMICROSD_OP_TIMEOUT_MS 15000   // x (100000/busHz) at low clocks; >=2x below 50 kHz
#define I2CMICROSD_COMMIT_TIMEOUT_MS 30000
// A full FAT rebuild takes tens of seconds on a large card (a 7.4 GB card
// measures ~52 s). format() waits on this unscaled budget instead of
// I2CMICROSD_OP_TIMEOUT_MS; it bypasses the 120 s cap in scaleTimeout().
#define I2CMICROSD_FORMAT_TIMEOUT_MS 300000
// CMD_VERSION answers with a fixed 112 B banner buffer.
#define I2CMICROSD_VERSION_BANNER_BYTES 112
#define I2CMICROSD_PATH_MAX 260          // normal (LFN) — Tinyi2cStorage overrides below

// Tinyi2cStorage (bare-bones tiny build).
// I2C_microSD_Expansion_Tiny.cpp implements this flavor: file core only
// (begin, open/write/read/append, close, exists/fileSize/remove), 8.3 names,
// 16-byte chunks, and fixed poll budgets instead of millis()-scaled timeouts.
// The transport is TinyWireM on the USI parts, or Wire with
// I2CMICROSD_TINY_TRANSPORT_WIRE=1; the limits below stay the same either way.
#ifdef Tinyi2cStorage
#undef I2CMICROSD_CHUNK_BYTES
#define I2CMICROSD_CHUNK_BYTES 16        // USI tiny: 16-B chunks (<<4 indexing, no div)
#undef I2CMICROSD_READ_CHUNK_BYTES
#define I2CMICROSD_READ_CHUNK_BYTES 16   // USI buffer-safe, one drain per request
#undef I2CMICROSD_READ_CHUNK_MAX
#define I2CMICROSD_READ_CHUNK_MAX 16
#undef I2CMICROSD_PATH_MAX
#define I2CMICROSD_PATH_MAX 25           // 8.3, split name rules, path <=24 incl. NUL=25
#define I2CMICROSD_POLLS_BEFORE_CLOSE 0  // culled diagnostics
// Wait budgets in STATUS polls, not milliseconds. The USI runs at one fixed
// clock (TinyWireM has no setClock), and a STATUS round trip costs about
// 1.4 ms at 100 kHz: 12000 polls is ~17 s for an operation, 24000 is ~34 s
// for the commit wait. Neither can overflow a uint16_t.
#define I2CMICROSD_TINY_OP_POLLS     12000u
#define I2CMICROSD_TINY_COMMIT_POLLS 24000u
#define I2CMICROSD_TINY_FLOW_POLLS   400u   // rxFree re-check while write-blocked
#endif

// ---- Tinyi2cStorage switches ----------------------------------------------
// The tiny build is assembled per sketch. Two switches measurably change its
// size, so they are the only feature switches kept: everything else in this
// flavor is present, and the linker already drops what a sketch never calls.
// A third setting picks the transport, for boards that have no USI.
//
//   -DI2CMICROSD_TINY_APPEND=0   drop openAppend(), appendFile()/appendText()
//                                and the 25-byte saved append path
//   -DI2CMICROSD_TINY_PINS=1     add setPinMode()/writePin()/pwmWrite()/
//                                savePINMode() on the module's spare pins
//   -DI2CMICROSD_TINY_TRANSPORT_WIRE=1  drive the same core through Wire
//                                instead of TinyWireM (Nano/Uno, ESP8266,
//                                ESP32, anything without a USI)
//
// Outside the tiny flavor none of them applies: a value passed on the command
// line is ignored, so nothing about a full or minimal build changes.
//
// A logger that appends one reading and drives an LED on an expansion pin is
// the worked example: -DI2CMICROSD_TINY_PINS=1 (append stays on).
#ifdef Tinyi2cStorage
#  ifndef I2CMICROSD_TINY_APPEND
#    define I2CMICROSD_TINY_APPEND 1
#  endif
#  ifndef I2CMICROSD_TINY_PINS
#    define I2CMICROSD_TINY_PINS 0
#  endif
#  ifndef I2CMICROSD_TINY_TRANSPORT_WIRE
#    define I2CMICROSD_TINY_TRANSPORT_WIRE 0
#  endif
#else
#  undef I2CMICROSD_TINY_APPEND
#  undef I2CMICROSD_TINY_PINS
#  undef I2CMICROSD_TINY_TRANSPORT_WIRE
#  define I2CMICROSD_TINY_APPEND 1
#  define I2CMICROSD_TINY_PINS 1
#  define I2CMICROSD_TINY_TRANSPORT_WIRE 0
#endif

// I2CSDMODULE_MINIMAL — sketch-compiled memory-optimized build for 328p (Nano/Uno).
// Keeps only: begin, open("r"/"w"/"a"), fileRead/fileWrite/fileClose/fileSync,
// fileSize/exists/isDirectory, lastError/fileOpen. Culls mkdir/rmdir/remove/
// listDir/version/temperatureK/adcPA5/cardInfo/setClockTime/reboot/format
// and buffers the write/read paths at 16/32 B for the AVR 32-B Wire slots.
// Enable with -DI2CSDMODULE_MINIMAL (or #define before #include). Tinyi2cStorage
// remains the separate USI tiny variant.
#ifdef I2CSDMODULE_MINIMAL
#undef I2CMICROSD_CHUNK_BYTES
#define I2CMICROSD_CHUNK_BYTES 16
#undef I2CMICROSD_READ_CHUNK_BYTES
#define I2CMICROSD_READ_CHUNK_BYTES 32   // AVR Wire receive buffer is 32 B
#undef I2CMICROSD_READ_CHUNK_MAX
#define I2CMICROSD_READ_CHUNK_MAX 32
#undef I2CMICROSD_PATH_MAX
#define I2CMICROSD_PATH_MAX 31
#endif

// Module-side bit-bang workspace size in bytes. The frame is clocked out from
// this buffer, so a frame is at most 255 bytes (85 GRB pixels).
#define I2CMICROSD_BITBANG_WORKSPACE 256

// Bit-bang (WS2812B) frame payload per workspace write, in bytes. One write
// is 1 command byte + 3 header bytes (offset LSB, offset MSB, length) +
// payload, and the module reads the header and the payload as one command:
// they must travel in the same bus transaction, and that transaction must fit
// the host's I2C transmit buffer. Capped per core with a small margin:
// TinyWireM 17 data bytes, AVR Wire 32 B, ESP/ESP8266 Wire 128 B.
#if defined(Tinyi2cStorage)
#undef I2CMICROSD_BITBANG_MAX
#define I2CMICROSD_BITBANG_MAX 12
#elif defined(__AVR__)
#undef I2CMICROSD_BITBANG_MAX
#define I2CMICROSD_BITBANG_MAX 26
#else
#undef I2CMICROSD_BITBANG_MAX
#define I2CMICROSD_BITBANG_MAX 120
#endif

// AVR 328p families (Nano/Uno, 2 KB SRAM): Arduino Wire hard-codes a 32-byte
// TX/RX buffer that cannot grow at runtime. Every transaction is 1 cmd byte
// + payload, so payload per transaction must be <= 31 bytes to stay inside
// the buffer. Use 16-B chunks (1+16=17 < 32, like Tiny) and cap paths to
// 30 chars (30+2=32). Anything larger is silently dropped by Wire.
#if defined(__AVR__) && !defined(Tinyi2cStorage)
#undef I2CMICROSD_CHUNK_BYTES
#define I2CMICROSD_CHUNK_BYTES 16
#undef I2CMICROSD_READ_CHUNK_BYTES
#define I2CMICROSD_READ_CHUNK_BYTES 32   // one CMD_READ drains one 32-B Wire slot
#undef I2CMICROSD_READ_CHUNK_MAX
#define I2CMICROSD_READ_CHUNK_MAX 32
#undef I2CMICROSD_PATH_MAX
#define I2CMICROSD_PATH_MAX 31
#endif

#endif  // I2C_MICROSD_EXPANSION_CONFIG_H



