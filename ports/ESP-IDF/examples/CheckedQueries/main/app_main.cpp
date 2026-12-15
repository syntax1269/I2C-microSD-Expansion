// =============================================================================
// CheckedQueries — "missing" and "unreachable" are different answers
// =============================================================================
// Every query family has two forms:
//
//   exists(path)                -> false when missing AND when the bus failed
//   exists(path, bool *out)     -> true only if the module answered
//   fileSize(path)              -> 0 when missing AND when the bus failed
//   fileSize(path, uint32_t*)   -> true only if the module answered
//   isDirectory(path)           -> false when missing / not a dir / bus error
//   isDirectory(path, bool*)    -> true only if the module answered
//
// The sentinel forms are convenient in UI code ("just show what you find").
// The checked forms are what control logic should use: a failed query must not
// be mistaken for "file absent", or a transient bus problem can look like
// "nothing to do" and quietly skip a backup.
//
// Hardware: module + FAT16/FAT32/exFAT card; SDA -> GPIO21, SCL -> GPIO22, GND, 3.3 V.
// Expected output: exists/size/dir results for a file and a directory this
// example creates, then the state of the sticky error slot.
// =============================================================================

#include <stdio.h>
#include <string.h>

#include "I2C_microSD_Expansion.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "checkedqueries";

static constexpr int kPinSda = 21;
static constexpr int kPinScl = 22;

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

extern "C" void app_main(void) {
  if (!open_module()) {
    return;
  }

  // Stage one file and one directory so the queries have something to find.
  // Failures here are reported but do not abort: a missing staging write is
  // exactly the kind of thing the checked queries are about to reveal.
  if (!microSDexp.writeText("HELLO.TXT", "hello\n")) {
    ESP_LOGW(TAG, "stage write failed (%d)", (int)microSDexp.lastError());
  }
  if (!microSDexp.mkdir("logs") && microSDexp.lastError() != MICROSDEXP_CARD_ERR) {
    // A directory that already exists is not an error worth stopping for.
    ESP_LOGW(TAG, "mkdir logs: %d", (int)microSDexp.lastError());
  }

  // Checked exists(): `ok` is about the command, `present` is the answer.
  bool present = false;
  bool ok = microSDexp.exists("HELLO.TXT", &present);
  if (ok) {
    ESP_LOGI(TAG, "HELLO.TXT exists: %s", present ? "yes" : "no");
  } else {
    ESP_LOGE(TAG, "exists query failed (%d)", (int)microSDexp.lastError());
  }

  // Checked fileSize(): only meaningful when it returns true.
  uint32_t size = 0;
  if (microSDexp.fileSize("HELLO.TXT", &size)) {
    ESP_LOGI(TAG, "HELLO.TXT size: %u", (unsigned)size);
  } else {
    ESP_LOGE(TAG, "fileSize query failed (%d)", (int)microSDexp.lastError());
  }

  // Same shape for directories.
  bool is_dir = false;
  if (microSDexp.isDirectory("logs", &is_dir)) {
    ESP_LOGI(TAG, "logs is a directory: %s", is_dir ? "yes" : "no");
  }

  // A query for something that is not there exercises the interesting case:
  // the command succeeded, and the answer is "no".
  bool missing = true;
  if (microSDexp.exists("DOES-NOT-EXIST.TXT", &missing)) {
    ESP_LOGI(TAG, "missing file reports present=%s",
             missing ? "yes (unexpected)" : "no (expected)");
  }

  // lastCallOk() is shorthand for lastError() == MICROSDEXP_OK. stickyError()
  // is the first failure since clearError(), so background traffic cannot hide
  // a fault that happened earlier in the run.
  ESP_LOGI(TAG, "last call ok: %s", microSDexp.lastCallOk() ? "yes" : "no");
  if (microSDexp.stickyError() != MICROSDEXP_OK) {
    ESP_LOGW(TAG, "first error since clearError(): %d",
             (int)microSDexp.stickyError());
  }
  microSDexp.clearError();
}
