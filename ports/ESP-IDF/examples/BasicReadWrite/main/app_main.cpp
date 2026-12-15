// =============================================================================
// BasicReadWrite — a verified 64 KB round trip
// =============================================================================
// What it shows: write a known pattern to the card, read it back, and prove
// the data survived byte for byte. This is the example to run after wiring a
// new board: it exercises the whole write -> commit -> open -> read path.
//
// Why it is written this way
//   * Fixed 128-byte chunks and two static buffers: no heap, no `new`, and the
//     RAM cost is known at compile time. Large buffers are tempting but fail
//     on small targets and hide the flow of a streaming driver.
//   * The CRC is computed incrementally on both passes, so the example never
//     needs the whole 64 KB in RAM.
//   * Every step is checked. A short write is reported as a failure instead of
//     silently producing a corrupt file.
//
// Hardware: I²C microSD Expansion module + FAT16/FAT32/exFAT card; SDA -> GPIO21,
// SCL -> GPIO22, GND, and 3.3 V (or 5 V, never both).
//
// Expected output: "round trip PASS ..." followed by the matching CRC values.
// =============================================================================

#include <stdio.h>
#include <string.h>

#include "I2C_microSD_Expansion.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "basicreadwrite";

static constexpr int kPinSda = 21;
static constexpr int kPinScl = 22;

// 64 KiB is large enough to cross many card blocks and small enough to finish
// in a few seconds at the default 400 kHz bus clock.
static constexpr size_t kTotalBytes = 65536;
// One chunk per WRITE command; 128 bytes matches the module's staging block.
static constexpr size_t kChunkBytes = 128;

static I2CmicroSD microSDexp;

// Two static buffers instead of heap allocations: predictable RAM, and a
// compile-time error rather than a runtime crash when a target is too small.
static uint8_t tx_chunk[kChunkBytes];
static uint8_t rx_chunk[kChunkBytes];

// Probe the module once and report a failure in terms the user can act on.
// begin() creates the bus, adds the device and falls back to 0x6A..0x6F for
// a module that was re-addressed earlier; lastError() says which step failed.
static bool open_module() {
  if (!microSDexp.begin(kPinSda, kPinScl, 0x6E, 400000)) {
    ESP_LOGE(TAG, "module not found (error %d)", (int)microSDexp.lastError());
    return false;
  }
  return true;
}

// CRC-32 (the familiar Ethernet polynomial) computed incrementally.
// Passing the running value in and returning the new one lets the caller feed
// the data one chunk at a time, which is exactly how the card streams it.
static uint32_t crc32_update(uint32_t crc, const uint8_t *data, size_t len) {
  for (size_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; bit++) {
      crc = (crc & 1U) ? (0xEDB88320UL ^ (crc >> 1)) : (crc >> 1);
    }
  }
  return crc;
}

// Deterministic test pattern. A pattern that repeats every 256 bytes (like a
// counter) can hide an off-by-one block offset, so mix the index in.
static uint8_t pattern_byte(size_t index) {
  return (uint8_t)((index * 7U + 3U) ^ (index >> 8));
}

extern "C" void app_main(void) {
  if (!open_module()) {
    return;
  }

  // ---- Write pass ---------------------------------------------------------
  if (!microSDexp.openWrite("BASIC.BIN")) {  // create or truncate
    ESP_LOGE(TAG, "openWrite failed (%d)", (int)microSDexp.lastError());
    return;
  }

  uint32_t write_crc = 0xFFFFFFFFUL;
  size_t written = 0;
  bool write_ok = true;
  while (written < kTotalBytes) {
    size_t chunk = kTotalBytes - written;
    if (chunk > kChunkBytes) {
      chunk = kChunkBytes;
    }
    for (size_t i = 0; i < chunk; i++) {
      tx_chunk[i] = pattern_byte(written + i);
    }
    write_crc = crc32_update(write_crc, tx_chunk, chunk);

    // write() flow-paces: it waits while the module's buffers are full instead
    // of dropping bytes. A short return still means the transfer stopped, so
    // treat anything other than the full chunk as an error.
    size_t sent = microSDexp.write(tx_chunk, chunk);
    if (sent != chunk) {
      ESP_LOGE(TAG, "short write at %u: %u of %u (%d)", (unsigned)written,
               (unsigned)sent, (unsigned)chunk, (int)microSDexp.lastError());
      write_ok = false;
      break;
    }
    written += sent;
  }

  // close() flushes and waits for the module's committed count; it is what
  // makes the data committed. Skipping it (or a reset before it) can leave the
  // file unclosed, so the return value matters even at the end of a pass. It is
  // not a card-level power-failure guarantee.
  if (!microSDexp.close()) {
    ESP_LOGE(TAG, "close failed (%d)", (int)microSDexp.lastError());
    write_ok = false;
  }
  write_crc ^= 0xFFFFFFFFUL;

  // ---- Read-back pass -----------------------------------------------------
  size_t read_back = 0;
  bool match = true;
  uint32_t read_crc = 0xFFFFFFFFUL;

  if (write_ok && microSDexp.openRead("BASIC.BIN")) {
    while (read_back < kTotalBytes) {
      size_t want = kTotalBytes - read_back;
      if (want > kChunkBytes) {
        want = kChunkBytes;
      }
      size_t got = microSDexp.read(rx_chunk, want);
      if (got == 0) {
        break;  // end of file (or a bus error: lastError() says which)
      }
      read_crc = crc32_update(read_crc, rx_chunk, got);

      // Compare against the same pattern without keeping the file in RAM.
      for (size_t i = 0; i < got; i++) {
        if (rx_chunk[i] != pattern_byte(read_back + i)) {
          match = false;
          break;
        }
      }
      read_back += got;
      if (!match) {
        break;
      }
    }
    microSDexp.close();
  } else if (write_ok) {
    ESP_LOGE(TAG, "openRead failed (%d)", (int)microSDexp.lastError());
  }
  read_crc ^= 0xFFFFFFFFUL;

  // ---- Verdict ------------------------------------------------------------
  bool pass = write_ok && match && read_back == kTotalBytes &&
              read_crc == write_crc;
  ESP_LOGI(TAG, "round trip %s (wrote %u, read %u of %u, crc %08lX/%08lX)",
           pass ? "PASS" : "FAIL", (unsigned)written, (unsigned)read_back,
           (unsigned)kTotalBytes, (unsigned long)read_crc,
           (unsigned long)write_crc);
}
