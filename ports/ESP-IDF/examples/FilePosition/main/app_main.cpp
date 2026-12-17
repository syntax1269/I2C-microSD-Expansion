// =============================================================================
// FilePosition — seek, tell, resume-open and 64-bit size on one file
// =============================================================================
// What you will learn
//   * openReadWrite() opens an existing file without truncating it and resumes
//     the module's preserved cursor for the same path;
//   * seek(offset) moves the cursor to an absolute byte offset (origin 0 =
//     start) and tell(&cursor) asks the module where the cursor really is;
//   * overwriting four bytes in the middle keeps the file's length;
//   * fileSize64() reports the size as a 64-bit number;
//   * capability byte 21 (currentStorageMode) reports the storage mode:
//     0 = file mode, 1 = raw block mode. In raw mode every file call fails
//     with MICROSDEXP_WRONG_MODE (11) before any bus traffic. This port has no
//     raw-sector calls, so put the module back in file mode from a
//     raw-capable host (BLOCK_MODE 0) first.
//
// Hardware
//   * I²C microSD Expansion module with a FAT16/FAT32/exFAT-formatted card
//   * SDA -> GPIO21, SCL -> GPIO22, GND -> GND, 3.3 V (or 5 V, never both)
//
// What it prints
//     storage mode: 0 (0=file, 1=raw)
//     size: 16 bytes
//     resumed cursor at: 16
//     seek(8) -> tell: 8
//     cursor after close: 12
//     read at 8: LATE
//     read at 12: CDEF
//     size after in-place write: 16 bytes
//     whole file: 01234567LATECDEF
//     OK - SEEK/TELL/OPEN_RDWR/FILE_SIZE64 work
//
// Build and run
//   idf.py set-target esp32          # or esp32s3 / esp32c3
//   idf.py build flash monitor
//
// Why it matters
//   Sequential writes only append or replace a whole file. A settings block,
//   a log header or a fixed-size record in the middle needs a cursor you can
//   move without rewriting the rest. OPEN_RDWR does not truncate, SEEK moves
//   to a byte offset, TELL proves where the module ended up, and FILE_SIZE64
//   keeps the size correct past 4 GiB. Only origin 0 (start) is defined.
// =============================================================================

#include <stdio.h>
#include <string.h>

#include "I2C_microSD_Expansion.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "fileposition";

static I2CmicroSD microSDexp;
static constexpr int kPinSda = 21;
static constexpr int kPinScl = 22;

static const char kPath[] = "POSDEMO.TXT";
static const char kInitial[] = "0123456789ABCDEF";
static const char kPatch[] = "LATE";
static const char kExpected[] = "01234567LATECDEF";
static constexpr size_t kSize = 16;

extern "C" void app_main(void) {
  if (!microSDexp.begin(kPinSda, kPinScl, 0x6E, 400000)) {
    ESP_LOGE(TAG, "module not found (error %d) - check wiring, power and address",
             (int)microSDexp.lastError());
    return;
  }

  // ---- 1. Check the storage mode before touching a file --------------------
  // CAPABILITIES byte 21 is the authoritative mode. When it is not 0 this
  // library refuses file calls locally with MICROSDEXP_WRONG_MODE (11); no
  // command reaches the module. There is no mode-switch call in this port.
  Capabilities caps;
  if (!microSDexp.capabilities(&caps)) {
    ESP_LOGE(TAG, "capabilities failed (error %d)", (int)microSDexp.lastError());
    return;
  }
  ESP_LOGI(TAG, "storage mode: %u (0=file, 1=raw)", (unsigned)caps.currentStorageMode);
  if (caps.currentStorageMode != 0) {
    ESP_LOGE(TAG, "module is in raw mode: use BLOCK_MODE 0 from a raw-capable host first");
    return;
  }

  // ---- 2. Create a 16-byte file --------------------------------------------
  if (!microSDexp.writeText(kPath, kInitial)) {
    ESP_LOGE(TAG, "writeText failed (error %d)", (int)microSDexp.lastError());
    return;
  }

  uint64_t size = 0;
  if (!microSDexp.fileSize64(kPath, &size)) {
    ESP_LOGE(TAG, "fileSize64 failed (error %d)", (int)microSDexp.lastError());
    return;
  }
  ESP_LOGI(TAG, "size: %llu bytes", (unsigned long long)size);
  if (size != kSize) {
    ESP_LOGE(TAG, "unexpected size after create");
    return;
  }

  // ---- 3. Reopen without truncating and read the resumed cursor ------------
  // OPEN_RDWR (0x3E) keeps the bytes and resumes the module's preserved
  // cursor for the same path (clamped to the file size). TELL asks the module
  // for the real number instead of assuming it.
  if (!microSDexp.openReadWrite(kPath)) {
    ESP_LOGE(TAG, "openReadWrite failed (error %d)", (int)microSDexp.lastError());
    return;
  }
  uint64_t cursor = 0;
  if (!microSDexp.tell(&cursor)) {
    ESP_LOGE(TAG, "tell failed (error %d)", (int)microSDexp.lastError());
    return;
  }
  ESP_LOGI(TAG, "resumed cursor at: %llu", (unsigned long long)cursor);

  // ---- 4. Seek to offset 8 and overwrite four bytes ------------------------
  if (!microSDexp.seek(8)) {
    ESP_LOGE(TAG, "seek failed (error %d)", (int)microSDexp.lastError());
    return;
  }
  if (!microSDexp.tell(&cursor)) {
    ESP_LOGE(TAG, "tell after seek failed (error %d)", (int)microSDexp.lastError());
    return;
  }
  ESP_LOGI(TAG, "seek(8) -> tell: %llu", (unsigned long long)cursor);

  const size_t wrote = microSDexp.write((const uint8_t *)kPatch, 4);
  if (wrote != 4) {
    ESP_LOGE(TAG, "write at offset failed after %u bytes (error %d)",
             (unsigned)wrote, (int)microSDexp.lastError());
    return;
  }
  // TELL reads the worker's published cursor snapshot; it moves when the
  // write is committed, so close() first and then ask.
  if (!microSDexp.close()) {
    ESP_LOGE(TAG, "close failed (error %d)", (int)microSDexp.lastError());
    return;
  }
  if (!microSDexp.tell(&cursor)) {
    ESP_LOGE(TAG, "tell after close failed (error %d)", (int)microSDexp.lastError());
    return;
  }
  ESP_LOGI(TAG, "cursor after close: %llu", (unsigned long long)cursor);

  // ---- 5. Read the patched bytes at offsets 8 and 12 -----------------------
  // A read handle primes its stream on the first read(), so seek() works
  // between openRead() and read(). Close after each short read.
  uint8_t buf[32];
  if (!microSDexp.openRead(kPath) || !microSDexp.seek(8)) {
    ESP_LOGE(TAG, "openRead/seek 8 failed (error %d)", (int)microSDexp.lastError());
    return;
  }
  size_t got = microSDexp.read(buf, 4);
  buf[got] = 0;
  microSDexp.close();
  ESP_LOGI(TAG, "read at 8: %s", (const char *)buf);

  if (!microSDexp.openRead(kPath) || !microSDexp.seek(12)) {
    ESP_LOGE(TAG, "openRead/seek 12 failed (error %d)", (int)microSDexp.lastError());
    return;
  }
  got = microSDexp.read(buf, 4);
  buf[got] = 0;
  microSDexp.close();
  ESP_LOGI(TAG, "read at 12: %s", (const char *)buf);

  // ---- 6. The in-place write did not change the file length ---------------
  if (!microSDexp.fileSize64(kPath, &size)) {
    ESP_LOGE(TAG, "fileSize64 failed (error %d)", (int)microSDexp.lastError());
    return;
  }
  ESP_LOGI(TAG, "size after in-place write: %llu bytes", (unsigned long long)size);

  // ---- 7. Read the whole file back and compare ----------------------------
  if (!microSDexp.openRead(kPath)) {
    ESP_LOGE(TAG, "openRead failed (error %d)", (int)microSDexp.lastError());
    return;
  }
  got = microSDexp.read(buf, sizeof(buf) - 1);
  microSDexp.close();
  buf[got] = 0;
  ESP_LOGI(TAG, "whole file: %s", (const char *)buf);

  bool ok = (size == kSize) && (got == kSize);
  for (size_t i = 0; ok && i < kSize; i++) {
    if (buf[i] != (uint8_t)kExpected[i]) {
      ok = false;
    }
  }
  if (ok) {
    ESP_LOGI(TAG, "OK - SEEK/TELL/OPEN_RDWR/FILE_SIZE64 work");
  } else {
    ESP_LOGE(TAG, "MISMATCH - the file does not match what was written");
  }
}
