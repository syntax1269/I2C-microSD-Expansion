#ifndef I2C_MICROSD_EXPANSION_CONFIG_H
#define I2C_MICROSD_EXPANSION_CONFIG_H
// I2C_microSD_Expansion_Config.h — build knobs for the native ESP-IDF
// component. Timeout scaling: base x 100000/sclHz.

#include <stdint.h>

// ---- Non-blocking API gate ------------------------------------------------
// The submit/poll API (beginOpenWrite/pollOp/writeNow/...) is included by
// default. Set -DI2CMICROSD_NO_ASYNC=1 to compile it out and save flash.
#ifndef I2CMICROSD_NO_ASYNC
#define I2CMICROSD_NO_ASYNC 0
#endif

// ---- Instance state layout ------------------------------------------------
// 0 (default): each I2CmicroSD owns its active-file handle and I/O buffer,
//   so several instances (one per module on the bus) stay independent.
// 1: legacy single shared handle + I/O buffer (smallest RAM); only safe
//   for a single I2CmicroSD instance.
#ifndef I2CMICROSD_GLOBAL_STATE
#define I2CMICROSD_GLOBAL_STATE 0
#endif
// Transient frame buffer size (fixed, no heap). 128 B matches the module's RX
// block; the IDF master driver can transmit more in one transaction.
#define I2CMICROSD_SCRATCH_BYTES 128
// Transaction staging: CMD byte + longest payload (259 B path + NUL).
#define I2CMICROSD_WIRE_TX_BYTES 320

#define I2CMICROSD_DEFAULT_ADDRESS 0x6E
#define I2CMICROSD_CHUNK_BYTES 64        // master push size, normal build (module blocks are 128 B)
// Default bytes requested per READ drain (the module stages up to 256).
// The IDF master driver has no fixed receive-buffer limit; 128 is the
// module's staging block and 256 is the hard cap.
#define I2CMICROSD_READ_CHUNK_BYTES 128
#define I2CMICROSD_READ_CHUNK_MAX 256    // hard per-core cap (overridden below)
#define I2CMICROSD_POLL_MS 10            // STATUS poll pause
#define I2CMICROSD_FLOW_POLL_MS 2        // rxFree re-check while write-blocked
#define I2CMICROSD_OP_TIMEOUT_MS 15000   // x (100000/sclHz) at low clocks; >=2x below 50 kHz
#define I2CMICROSD_COMMIT_TIMEOUT_MS 30000
// A full FAT rebuild takes tens of seconds on a large card (a 7.4 GB card
// measures ~52 s). format() waits on this unscaled budget instead of
// I2CMICROSD_OP_TIMEOUT_MS; it bypasses the 120 s cap in scaleTimeout().
#define I2CMICROSD_FORMAT_TIMEOUT_MS 300000
// CMD_VERSION answers with a fixed 112 B banner buffer.
#define I2CMICROSD_VERSION_BANNER_BYTES 112
#define I2CMICROSD_PATH_MAX 260          // normal (LFN) path limit

// Module-side bit-bang workspace size in bytes. The frame is clocked out from
// this buffer, so a frame is at most 255 bytes (85 GRB pixels).
#define I2CMICROSD_BITBANG_WORKSPACE 256

// Bit-bang frame payload per workspace write. One transaction carries the
// command byte + 3 header bytes + payload; the IDF master driver handles it.
#define I2CMICROSD_BITBANG_MAX 120

#endif  // I2C_MICROSD_EXPANSION_CONFIG_H



