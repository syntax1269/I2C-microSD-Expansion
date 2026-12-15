// =============================================================================
// OneShotFiles — the helper calls that do the open/close dance for you
// =============================================================================
// What it shows: writeText(), appendText() and appendFile() in one place.
//
//   writeText(path, text)        create/truncate, write, commit, close
//   appendText(path, text)       append a NUL-terminated string
//   appendFile(path, data, len)  append a binary buffer
//
// Every call commits and closes before returning, so there is no handle to
// leak and nothing to remember at shutdown. Each 64 B chunk is committed
// independently, so an interrupted append cannot corrupt earlier lines. A
// buffer larger than one chunk is not a transaction: it can leave a prefix.
//
// Rule of thumb
//   * one string or one small buffer          -> a one-shot helper
//   * many writes to the same file            -> openWrite()/write()/close()
//   * writes that must not block your loop    -> the submit/poll API
//
// Hardware: module + FAT16/FAT32/exFAT card; SDA -> GPIO21, SCL -> GPIO22, GND, 3.3 V.
// Expected output: one appended CSV row per second, forever.
// =============================================================================

#include <stdio.h>
#include <string.h>

#include "I2C_microSD_Expansion.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "oneshotfiles";

static constexpr int kPinSda = 21;
static constexpr int kPinScl = 22;
static constexpr uint32_t kRowIntervalMs = 1000;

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

// Build one CSV row. snprintf() bounds the output, so a future format change
// cannot overflow the buffer - the classic bug in hand-rolled logging code.
static void make_row(char *out, size_t cap, uint32_t index) {
  unsigned long millis = (unsigned long)(esp_timer_get_time() / 1000);
  snprintf(out, cap, "%lu,%lu\n", (unsigned long)index, millis);
}

extern "C" void app_main(void) {
  if (!open_module()) {
    return;
  }

  // Start from a known state. writeText() truncates, so re-running the example
  // does not append to the previous run's file.
  if (!microSDexp.writeText("ONESHOT.TXT", "header\n")) {
    ESP_LOGE(TAG, "writeText failed (%d)", (int)microSDexp.lastError());
    return;
  }

  // A binary payload appended to the same file: length-driven, not
  // NUL-terminated, so 0x00 bytes are preserved.
  static const uint8_t raw[] = {0x01, 0x02, 0x03};
  if (!microSDexp.appendFile("ONESHOT.TXT", raw, sizeof(raw))) {
    ESP_LOGE(TAG, "appendFile failed (%d)", (int)microSDexp.lastError());
  }

  // Log one row per second. Each row fits one 64 B chunk, so appendText()
  // commits it whole; a reset between calls loses at most the row in flight.
  uint32_t row = 0;
  while (true) {
    char line[24];
    make_row(line, sizeof(line), row++);
    if (!microSDexp.appendText("ONESHOT.TXT", line)) {
      // Do not stop logging on one failure: report it and retry next second.
      ESP_LOGE(TAG, "appendText failed (%d)", (int)microSDexp.lastError());
    }
    vTaskDelay(pdMS_TO_TICKS(kRowIntervalMs));
  }
}
