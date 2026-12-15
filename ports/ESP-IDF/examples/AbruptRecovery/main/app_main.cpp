// =============================================================================
// AbruptRecovery — what happens when a write is cut off mid-stream
// =============================================================================
// Real devices lose power, reset, or have their bus pulled away in the middle
// of a write. This example reproduces that on purpose and shows the recovery
// sequence that always works:
//
//   1. start a write and do NOT close it
//   2. reboot the module (the same state a power blip leaves behind)
//   3. tear down the host-side bus handle, then begin() again
//   4. write the file again and verify the committed result
//
// Step 3 matters. reboot() resets the module, not the host: the ESP-IDF device
// handle and the component-owned bus are still there. begin() refuses to run
// on an instance that still owns a bus (it returns false instead of quietly
// leaking one), so call end() first - that is the correct "recover from a
// module reset" sequence for both bus-ownership modes.
//
// Hardware: module + FAT16/FAT32/exFAT card; SDA -> GPIO21, SCL -> GPIO22, GND, 3.3 V.
// Expected output: an "interrupted" note, the recovery sequence, and the final
// verified size of the rewritten file.
// =============================================================================

#include <stdio.h>
#include <string.h>

#include "I2C_microSD_Expansion.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "abruptrecovery";

static constexpr int kPinSda = 21;
static constexpr int kPinScl = 22;
static constexpr const char *kPath = "ABRUPT.TXT";
// The module needs time to reboot and re-mount the card before it answers I²C
// again. Two seconds is comfortable for a FAT32 card.
static constexpr uint32_t kRebootSettleMs = 2000;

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

// Read the file back and report its contents, so "recovered" means "the data
// is readable", not merely "openRead() returned true".
static void report_file(const char *path) {
  if (!microSDexp.openRead(path)) {
    ESP_LOGE(TAG, "openRead %s failed (%d)", path, (int)microSDexp.lastError());
    return;
  }
  char buffer[64] = {0};
  size_t got = microSDexp.read((uint8_t *)buffer, sizeof(buffer) - 1);
  microSDexp.close();
  ESP_LOGI(TAG, "%s contains %u bytes: %s", path, (unsigned)got, buffer);
}

extern "C" void app_main(void) {
  if (!open_module()) {
    return;
  }

  // ---- 1. Start a write and abandon it ------------------------------------
  if (!microSDexp.openWrite(kPath)) {
    ESP_LOGE(TAG, "openWrite failed (%d)", (int)microSDexp.lastError());
    return;
  }
  // Deliberately no close(): the module still has an open handle and its own
  // idea of how many bytes were committed. That is the state we want to
  // recover from.
  microSDexp.write((const uint8_t *)"partial data", 12);
  ESP_LOGW(TAG, "simulating an interruption mid-write (no close)");

  // ---- 2. Reset the module ------------------------------------------------
  microSDexp.reboot();
  vTaskDelay(pdMS_TO_TICKS(kRebootSettleMs));

  // ---- 3. Re-bind the host side -------------------------------------------
  // end() drops the device handle and deletes the bus only if this instance
  // created it. Without it, begin() below would refuse to run.
  microSDexp.end();
  if (!open_module()) {
    ESP_LOGE(TAG, "module did not come back after the reboot");
    return;
  }

  // ---- 4. Rewrite and verify ----------------------------------------------
  // The old partial file may or may not exist; writeText() truncates, so the
  // recovery is deterministic either way.
  if (!microSDexp.writeText(kPath, "final committed data\n")) {
    ESP_LOGE(TAG, "recovery write failed (%d)", (int)microSDexp.lastError());
    return;
  }

  uint32_t size = 0;
  if (microSDexp.fileSize(kPath, &size)) {
    ESP_LOGI(TAG, "recovered: %s is %u bytes", kPath, (unsigned)size);
    report_file(kPath);
  } else {
    ESP_LOGE(TAG, "recovery check failed (%d)", (int)microSDexp.lastError());
  }

  microSDexp.end();
}
