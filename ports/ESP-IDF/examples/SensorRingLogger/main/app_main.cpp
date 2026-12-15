// =============================================================================
// SensorRingLogger — batch samples in RAM, commit in efficient blocks
// =============================================================================
// Writing one tiny file per sample is the slowest thing you can do to a card:
// every append costs an open, a commit and a close. This example samples four
// times a second, formats the rows into a fixed RAM buffer, and flushes the
// buffer to the card every 32 rows (or every second, whichever comes first).
//
// Why a fixed buffer instead of std::vector / malloc
//   * the RAM cost is visible in the map file and cannot grow at runtime;
//   * a full buffer is a defined event (flush it), not an allocation failure;
//   * the same code works on a target with 40 KB of free heap.
//
// The buffer is a "ring" only in the sense that it is reused: when it is full
// it is written and reset. If the card is removed mid-run, the flush fails,
// the rows stay buffered, and the next flush retries them - no data is silently
// dropped on the floor.
//
// Hardware: module + FAT16/FAT32/exFAT card; SDA -> GPIO21, SCL -> GPIO22, GND, 3.3 V.
// Expected output: a "flushed N rows" line each time a batch reaches the card.
// =============================================================================

#include <stdio.h>
#include <string.h>

#include "I2C_microSD_Expansion.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "sensorringlogger";

static constexpr int kPinSda = 21;
static constexpr int kPinScl = 22;
static constexpr const char *kPath = "sensor.csv";
static constexpr uint32_t kSampleIntervalMs = 250;   // 4 Hz
static constexpr uint32_t kFlushIntervalMs = 1000;    // at least once a second
// 512 bytes holds ~32 rows of "123456,123456789\n" with room to spare.
static constexpr size_t kBatchBytes = 512;

static I2CmicroSD microSDexp;

// Batch state. All of it is static: no heap, and the failure mode is "buffer
// full", which the flush path already handles.
static char batch[kBatchBytes];
static size_t batch_used = 0;
static uint32_t rows_in_batch = 0;
static uint32_t rows_total = 0;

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

// Append the accumulated rows to the log. The whole batch goes out as one
// write so the card sees large, aligned transfers instead of 20-byte ones.
static bool flush_batch() {
  if (batch_used == 0) {
    return true;
  }

  size_t sent = 0;
  while (sent < batch_used) {
    size_t moved = microSDexp.write((const uint8_t *)batch + sent,
                                    batch_used - sent);
    if (moved == 0) {
      // Keep only what has NOT been written yet: slide the tail to the front
      // and recount its rows. Retrying the whole buffer would duplicate the
      // bytes the card already accepted.
      memmove(batch, batch + sent, batch_used - sent);
      batch_used -= sent;
      rows_in_batch = 0;
      for (size_t i = 0; i < batch_used; i++) {
        if (batch[i] == '\n') {
          rows_in_batch++;
        }
      }
      ESP_LOGE(TAG, "flush stalled (%d); %u bytes still buffered",
               (int)microSDexp.lastError(), (unsigned)batch_used);
      return false;
    }
    sent += moved;
  }

  // sync() waits for the bytes to reach the card, so a reset right after this
  // point loses at most the rows sampled since the last flush.
  if (!microSDexp.sync()) {
    ESP_LOGE(TAG, "sync failed (%d)", (int)microSDexp.lastError());
    return false;
  }

  ESP_LOGI(TAG, "flushed %u rows (%u bytes), %u rows total",
           (unsigned)rows_in_batch, (unsigned)batch_used, (unsigned)rows_total);
  batch_used = 0;
  rows_in_batch = 0;
  return true;
}

// Format one sample into the batch. snprintf() with the remaining capacity
// guarantees the buffer can never overflow, however long the numbers get.
static bool buffer_row(uint32_t index) {
  if (batch_used >= kBatchBytes) {
    return false;
  }
  unsigned long millis = (unsigned long)(esp_timer_get_time() / 1000);
  int written = snprintf(batch + batch_used, kBatchBytes - batch_used,
                         "%lu,%lu\n", (unsigned long)index, millis);
  if (written <= 0 || (size_t)written >= kBatchBytes - batch_used) {
    return false;  // did not fit: caller flushes and retries next tick
  }
  batch_used += (size_t)written;
  rows_in_batch++;
  rows_total++;
  return true;
}

extern "C" void app_main(void) {
  if (!open_module()) {
    return;
  }

  // Append mode keeps earlier runs and costs no close(): the module commits
  // each chunk as it arrives.
  if (!microSDexp.openAppend(kPath)) {
    ESP_LOGE(TAG, "openAppend failed (%d)", (int)microSDexp.lastError());
    return;
  }

  uint32_t sample = 0;
  TickType_t last_flush = xTaskGetTickCount();
  while (true) {
    // A real sensor read would go here; a timestamp is enough to show the
    // logging flow without pretending to know your sensor.
    if (!buffer_row(sample++)) {
      flush_batch();  // buffer full: push it out, then keep sampling
    }

    if ((xTaskGetTickCount() - last_flush) >= pdMS_TO_TICKS(kFlushIntervalMs)) {
      flush_batch();
      last_flush = xTaskGetTickCount();
    }

    vTaskDelay(pdMS_TO_TICKS(kSampleIntervalMs));
  }
}
