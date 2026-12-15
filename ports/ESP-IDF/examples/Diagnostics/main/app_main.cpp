// =============================================================================
// Diagnostics — the one-page health report
// =============================================================================
// When a customer says "it doesn't work", the fastest way to find out why is a
// report that answers every basic question in one place: is the module
// present, is a card inserted, what filesystem is on it, how much space is
// left, how are the expansion pins configured, and is the link healthy.
//
// diagnostics() produces exactly that, with two output paths:
//
//   logDiagnostics()            -> ESP_LOGI, tag "i2c_microsd"
//   diagnostics(buf, buflen)    -> caller-owned buffer, returns chars written
//
// Neither allocates and neither depends on a particular console. The buffer
// form is what you want for a web page, a config export or a support bundle.
// A 768-byte buffer is comfortable; the call returns 0 if it is too small
// rather than truncating mid-line.
//
// Safe to call before a successful begin(): unreadable fields print "n/a", so
// the report itself becomes the diagnosis.
//
// Hardware: module + FAT16/FAT32/exFAT card; SDA -> GPIO21, SCL -> GPIO22, GND, 3.3 V.
// =============================================================================

#include <stdio.h>
#include <string.h>

#include "I2C_microSD_Expansion.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "diagnostics";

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
    // Still worth printing: the report shows which fields could not be read,
    // which is often enough to spot a wiring mistake.
    char report[768];
    if (microSDexp.diagnostics(report, sizeof(report)) != 0) {
      printf("--- diagnostics (module not started) ---\n%s\n", report);
    }
    return;
  }

  // Console form: one ESP_LOGI call, prefixed with the library's own tag.
  microSDexp.logDiagnostics();

  // Buffer form: caller owns the memory, the return value is the byte count.
  // This is the version to hand to an HTTP handler or write to a log file.
  char report[768];
  size_t written = microSDexp.diagnostics(report, sizeof(report));
  if (written != 0) {
    printf("--- diagnostics (%u bytes) ---\n%s\n", (unsigned)written, report);
  } else {
    ESP_LOGE(TAG, "diagnostics buffer too small");
  }
}
