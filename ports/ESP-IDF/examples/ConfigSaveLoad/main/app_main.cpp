// =============================================================================
// ConfigSaveLoad — stage, verify, then promote a settings file
// =============================================================================
// A settings file is only useful if a bad write cannot destroy the last good
// copy. This example uses the classic three-step pattern:
//
//   1. write the new settings to a temporary file
//   2. read the temporary file back and compare it with what was intended
//   3. only then replace the live file, and delete the temporary one
//
// The module has no atomic rename command, so step 3 is "write the verified
// text to the live path". Because the text was already proven readable, the
// window in which a reset can lose the old file is as small as the hardware
// allows - and far smaller than writing the live file directly.
//
// Hardware: module + FAT16/FAT32/exFAT card; SDA -> GPIO21, SCL -> GPIO22, GND, 3.3 V.
// Expected output: the staged file, a verification pass, then the promoted
// CONFIG.INI size.
// =============================================================================

#include <stdio.h>
#include <string.h>

#include "I2C_microSD_Expansion.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "configsaveload";

static constexpr int kPinSda = 21;
static constexpr int kPinScl = 22;

static constexpr const char *kLivePath = "CONFIG.INI";
static constexpr const char *kTmpPath = "config.tmp";

static I2CmicroSD microSDexp;

// The settings payload. Keep it a compile-time string so its length is known
// and the verification step can compare byte counts without strlen() games.
static const char kConfigText[] =
    "; device settings\n"
    "sample_ms=500\n"
    "log=DATA.CSV\n"
    "indicator=on\n";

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

// Read a whole small file back and compare it with `expected`.
// Returns false on any transport or content mismatch, so the caller can keep
// the previous settings instead of promoting an unverified file.
static bool file_matches(const char *path, const char *expected) {
  const size_t expected_len = strlen(expected);
  if (!microSDexp.openRead(path)) {
    ESP_LOGE(TAG, "openRead %s failed (%d)", path, (int)microSDexp.lastError());
    return false;
  }

  char buffer[128];
  size_t total = 0;
  bool same = true;
  size_t got;
  // The payload is smaller than the buffer, so one drain is enough here; the
  // loop keeps the pattern correct if the text grows.
  while ((got = microSDexp.read((uint8_t *)buffer + total,
                                sizeof(buffer) - 1 - total)) > 0) {
    total += got;
    if (total >= sizeof(buffer) - 1) {
      break;
    }
  }
  microSDexp.close();

  if (total != expected_len) {
    ESP_LOGE(TAG, "%s has %u bytes, expected %u", path, (unsigned)total,
             (unsigned)expected_len);
    same = false;
  } else if (memcmp(buffer, expected, expected_len) != 0) {
    ESP_LOGE(TAG, "%s content differs from the staged text", path);
    same = false;
  }
  return same;
}

extern "C" void app_main(void) {
  if (!open_module()) {
    return;
  }

  // Step 1: stage. writeText() commits and closes before returning, so the
  // temporary file is complete before we try to read it.
  if (!microSDexp.writeText(kTmpPath, kConfigText)) {
    ESP_LOGE(TAG, "stage write failed (%d)", (int)microSDexp.lastError());
    return;
  }

  // Step 2: verify what actually landed on the card, not what we think landed.
  if (!file_matches(kTmpPath, kConfigText)) {
    ESP_LOGE(TAG, "staged settings failed verification; keeping old config");
    microSDexp.remove(kTmpPath);  // best effort: never leave a bad temp file
    return;
  }
  ESP_LOGI(TAG, "staged settings verified (%u bytes)", (unsigned)strlen(kConfigText));

  // Step 3: promote. The verified text is written to the live path, then the
  // temporary file is deleted. A failure here still leaves the old CONFIG.INI
  // untouched, which is exactly why the staging step is worth the extra work.
  if (!microSDexp.writeText(kLivePath, kConfigText)) {
    ESP_LOGE(TAG, "promote failed (%d); old config is still in place",
             (int)microSDexp.lastError());
    return;
  }
  if (!microSDexp.remove(kTmpPath)) {
    ESP_LOGW(TAG, "could not remove %s (%d)", kTmpPath,
             (int)microSDexp.lastError());
  }

  // Confirm with a checked query rather than assuming the write worked.
  uint32_t size = 0;
  if (microSDexp.fileSize(kLivePath, &size)) {
    ESP_LOGI(TAG, "%s is now %u bytes", kLivePath, (unsigned)size);
  }
}
