// =============================================================================
// AsyncWrite — submit, poll, and never block the loop
// =============================================================================
// The blocking file API is easy to read but it waits inside write()/close().
// For a control loop, a sensor task or anything with a deadline, the submit/
// poll API lets you keep running while the module works:
//
//   beginOpenWrite(path, op)   submit one command, return immediately
//   pollOp(op)                 STATUS read while busy; latched once complete
//   writeNow(buf, len)         move only what fits right now (0 = try later)
//   committedBytes()           how many bytes are really on the card
//   beginClose(op) / pollOp    flush and close
//
// Only ONE async operation may be pending at a time. That is a deliberate
// simplification: it removes the queue-management bugs that make asynchronous
// storage code hard to review.
//
// The two rules that matter
//   * pollOp() returning BUSY is normal - sleep, then poll again.
//   * writeNow() returning 0 is normal too - it means "buffers full", not
//     "failed". Treating 0 as an error is the most common async bug.
//
// Hardware: module + FAT16/FAT32/exFAT card; SDA -> GPIO21, SCL -> GPIO22, GND, 3.3 V.
// Expected output: submit/poll progress, then the committed byte count.
// =============================================================================

#include <stdio.h>
#include <string.h>

#include "I2C_microSD_Expansion.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "asyncwrite";

static constexpr int kPinSda = 21;
static constexpr int kPinScl = 22;
// Upper bound for any single wait. A real application should pick a number
// from its own deadline, not from a copied constant.
static constexpr uint32_t kOpTimeoutMs = 15000;
static constexpr const char *kPath = "ASYNC.TXT";

static I2CmicroSD microSDexp;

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

// Wait for one submitted operation to finish.
// Returns MICROSDEXP_ASYNC_OK, or the negative/module error code. A timeout is
// reported separately so the caller can tell "slow card" from "bus failure".
static int wait_op(MicroSDExpOp &op, const char *what) {
  const TickType_t start = xTaskGetTickCount();
  while (true) {
    int result = microSDexp.pollOp(op);  // one STATUS read while busy
    if (result != MICROSDEXP_ASYNC_BUSY) {
      if (result != MICROSDEXP_ASYNC_OK) {
        ESP_LOGE(TAG, "%s failed (%d)", what, result);
      }
      return result;
    }
    if ((xTaskGetTickCount() - start) > pdMS_TO_TICKS(kOpTimeoutMs)) {
      ESP_LOGE(TAG, "%s timed out after %u ms", what, (unsigned)kOpTimeoutMs);
      return MICROSDEXP_TIMEOUT;
    }
    // Yielding here is the whole point: other tasks keep running while the
    // module writes to the card.
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

extern "C" void app_main(void) {
  if (!open_module()) {
    return;
  }

  // ---- Submit the open ----------------------------------------------------
  MicroSDExpOp op;
  if (!microSDexp.beginOpenWrite(kPath, op)) {
    ESP_LOGE(TAG, "submit failed (%d)", (int)microSDexp.lastError());
    return;
  }
  if (wait_op(op, "open") != MICROSDEXP_ASYNC_OK) {
    return;
  }

  // ---- Push the payload ---------------------------------------------------
  // writeNow() moves what the module can accept right now. Loop until every
  // byte is accepted, yielding instead of spinning; a 0 return just means the
  // module's buffers are still full.
  static const uint8_t kPayload[] = "non-blocking data\n";
  const size_t total = sizeof(kPayload) - 1;
  size_t sent = 0;
  const TickType_t push_start = xTaskGetTickCount();
  while (sent < total) {
    size_t moved = microSDexp.writeNow(kPayload + sent, total - sent);
    if (moved == 0) {
      if ((xTaskGetTickCount() - push_start) > pdMS_TO_TICKS(kOpTimeoutMs)) {
        ESP_LOGE(TAG, "write stalled with %u bytes left",
                 (unsigned)(total - sent));
        return;
      }
      vTaskDelay(pdMS_TO_TICKS(2));  // let the module drain its buffers
      continue;
    }
    sent += moved;
  }
  ESP_LOGI(TAG, "pushed %u of %u bytes", (unsigned)sent, (unsigned)total);

  // ---- Wait for the commit, then close ------------------------------------
  // An accepted byte is in module RAM; committedBytes() is what is actually on
  // the card. Wait for the counter before closing so the example also works on
  // a card that is slow to program. The wait is bounded: a module that stops
  // answering must not hang the application.
  const TickType_t commit_start = xTaskGetTickCount();
  while (microSDexp.committedBytes() < total) {
    if ((xTaskGetTickCount() - commit_start) > pdMS_TO_TICKS(kOpTimeoutMs)) {
      ESP_LOGE(TAG, "commit timed out with %u of %u bytes durable",
               (unsigned)microSDexp.committedBytes(), (unsigned)total);
      return;
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  ESP_LOGI(TAG, "committed %u bytes", (unsigned)microSDexp.committedBytes());

  if (!microSDexp.beginClose(op)) {
    ESP_LOGE(TAG, "close submit failed (%d)", (int)microSDexp.lastError());
    return;
  }
  if (wait_op(op, "close") != MICROSDEXP_ASYNC_OK) {
    return;
  }
  ESP_LOGI(TAG, "async write complete: %s", kPath);
  microSDexp.end();
}
