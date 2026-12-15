// =============================================================================
// LongFileName — long names and nested directories
// =============================================================================
// The module supports FAT long file names: paths up to 259 characters, mixed
// case, and more than one directory level. This example builds a real tree
// under a dated folder, writes a long-named CSV file and lists the result.
//
// The one rule that trips people up: mkdir() creates ONE directory level.
// "a/b/c" does not work unless "a" and "a/b" already exist, so the example
// walks the path and creates each level in turn.
//
// Hardware: module + FAT16/FAT32/exFAT card; SDA -> GPIO21, SCL -> GPIO22, GND, 3.3 V.
// Expected output: the created path, the file's size, and the directory
// listing (a "possibly truncated" note if the array fills up).
// =============================================================================

#include <stdio.h>
#include <string.h>

#include "I2C_microSD_Expansion.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "longfilename";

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

// Create "a", then "a/b", then "a/b/c". Re-running the example must not fail,
// so an existing directory is treated as success: the question is "does this
// directory exist afterwards?", not "did mkdir() change anything?".
static bool ensure_tree(const char *path) {
  char partial[260];
  size_t used = 0;
  partial[0] = '\0';

  for (const char *p = path; *p != '\0'; ++p) {
    // Copy one character at a time, creating a directory at each separator.
    if (used + 1 >= sizeof(partial)) {
      return false;  // path longer than the module's 259-character limit
    }
    partial[used++] = *p;
    partial[used] = '\0';
    if (*p != '/') {
      continue;
    }

    // Drop the trailing slash for the mkdir() call: "logs/" becomes "logs".
    partial[used - 1] = '\0';
    bool exists = false;
    if (microSDexp.exists(partial, &exists) && !exists) {
      if (!microSDexp.mkdir(partial)) {
        ESP_LOGE(TAG, "mkdir %s failed (%d)", partial,
                 (int)microSDexp.lastError());
        return false;
      }
    }
    partial[used - 1] = '/';  // restore the separator and continue
  }

  // Finally create the leaf directory (no trailing slash in the input).
  bool exists = false;
  if (microSDexp.exists(partial, &exists) && !exists) {
    if (!microSDexp.mkdir(partial)) {
      ESP_LOGE(TAG, "mkdir %s failed (%d)", partial,
               (int)microSDexp.lastError());
      return false;
    }
  }
  return true;
}

extern "C" void app_main(void) {
  if (!open_module()) {
    return;
  }

  static const char *kDir = "logs/2026/November/session-001";
  static const char *kFile = "logs/2026/November/session-001/long-sensor-log-file.csv";

  if (!ensure_tree(kDir)) {
    ESP_LOGE(TAG, "could not create %s", kDir);
    return;
  }
  ESP_LOGI(TAG, "directory ready: %s", kDir);

  if (!microSDexp.writeText(kFile, "timestamp,value\n")) {
    ESP_LOGE(TAG, "write failed (%d)", (int)microSDexp.lastError());
    return;
  }

  // Confirm the long name really round-trips: query the size through the same
  // path the write used.
  uint32_t size = 0;
  if (microSDexp.fileSize(kFile, &size)) {
    ESP_LOGI(TAG, "wrote %s (%u bytes)", kFile, (unsigned)size);
  }

  // List the parent directory. A return value equal to the array capacity
  // means "possibly truncated", not "exactly that many entries": raise the cap
  // or page through the directory when the difference matters.
  DirEntry entries[16];
  uint8_t count = microSDexp.listDir("logs/2026/November", entries, 16);
  ESP_LOGI(TAG, "listed %u entries%s", (unsigned)count,
           count == 16 ? " (possibly truncated)" : "");
  for (uint8_t i = 0; i < count; i++) {
    ESP_LOGI(TAG, "  %c %s (%u bytes)", entries[i].isDir ? 'D' : 'F',
             entries[i].name, (unsigned)entries[i].size);
  }
}
