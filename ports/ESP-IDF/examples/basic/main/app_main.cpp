// =============================================================================
// basic — the guided tour: identity, capabilities, files, diagnostics
// =============================================================================
// Start here if you want one file that shows the shape of the whole API:
//   * component-owned bus (the common case)
//   * capability discovery, so your firmware can adapt to the module
//   * one-shot write/append helpers and a streaming read
//   * the one-page diagnostics report, in both output forms
//
// Hardware
//   * I²C microSD Expansion module + FAT16/FAT32/exFAT-formatted microSD card
//   * SDA -> GPIO21, SCL -> GPIO22 (see the override below), GND, 3.3 V or 5 V
//
// Build and run
//   idf.py set-target esp32 && idf.py build flash monitor
//
// The last block of this file shows option B: adding the module to an I²C bus
// your own application already owns, so other devices can share it.
// =============================================================================

#include <stdio.h>
#include <string.h>

#include "I2C_microSD_Expansion.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "microsd_example";

// Wiring constants: give them names once instead of scattering pin numbers.
//
// The default is the classic ESP32 devkit pair (SDA 21 / SCL 22). Boards wired
// differently override it at build time, which is the case for every board that
// does not break those pins out — an ESP32-S3 Super Mini among them, where
// Wire.begin() itself fails on 21/22 before any I²C traffic happens:
//
//   idf.py -DMICROSDEXAMPLE_SDA=2 -DMICROSDEXAMPLE_SCL=1 build flash monitor
#ifndef MICROSDEXAMPLE_SDA
#define MICROSDEXAMPLE_SDA 21
#endif
#ifndef MICROSDEXAMPLE_SCL
#define MICROSDEXAMPLE_SCL 22
#endif
static constexpr int kPinSda = MICROSDEXAMPLE_SDA;
static constexpr int kPinScl = MICROSDEXAMPLE_SCL;

// One instance per module. It owns the bus it creates and frees it in end().
static I2CmicroSD microSDexp;

extern "C" void app_main(void) {
  // State the pins that were compiled in: a capture then proves whether the
  // wiring override took effect, instead of the wiring being an assumption.
  ESP_LOGI(TAG, "pins: SDA=%d SCL=%d", kPinSda, kPinScl);

  // Option A: the component creates and owns the I²C bus on these pins.
  // begin() probes STATUS and transparently falls back to 0x6A..0x6F if the
  // module was re-addressed at some point.
  if (!microSDexp.begin(kPinSda, kPinScl, 0x6E, 400000)) {
    ESP_LOGE(TAG, "module not found (error %d)", (int)microSDexp.lastError());
    return;
  }

  // The banner is the simplest "are you there, and what are you?" check.
  char banner[96];
  if (microSDexp.version(banner, sizeof(banner)) != 0) {
    ESP_LOGI(TAG, "module:\n%s", banner);
  }

  // Capability discovery lets one firmware support several module revisions:
  // check a feature bit before using an optional command instead of guessing
  // from a version string. A module that predates capability discovery simply
  // reports MICROSDEXP_UNSUPPORTED here, which is not fatal.
  Capabilities caps;
  if (microSDexp.capabilities(&caps)) {
    ESP_LOGI(TAG, "caps: rev=%d fw=%d.%d.%d rx=%d tx=%d files=%d",
             caps.rev, caps.fwMajor, caps.fwMinor, caps.fwPatch,
             caps.rxBlockBytes, caps.txBlockBytes, caps.maxOpenFiles);
    // supports() takes the same bit constants and is safe to call on old
    // modules (it answers false rather than failing the call).
    // Print the raw bitmaps as well: a formatted list can hide a mismatch
    // between the frame and the firmware it claims to be.
    ESP_LOGI(TAG, "bitmaps: A=0x%08X B=0x%08X",
             (unsigned)caps.featuresA, (unsigned)caps.featuresB);
    ESP_LOGI(TAG, "pin layout: count=%u scheme=%u masks=%02X %02X %02X %02X %02X %02X",
             (unsigned)caps.expansionPinCount, (unsigned)caps.pinNameScheme,
             (unsigned)caps.pinValidModes[0], (unsigned)caps.pinValidModes[1],
             (unsigned)caps.pinValidModes[2], (unsigned)caps.pinValidModes[3],
             (unsigned)caps.pinValidModes[4], (unsigned)caps.pinValidModes[5]);
    ESP_LOGI(TAG, "exFAT support: %s",
             microSDexp.supports(MICROSDEXP_CAPB_EXFAT) ? "yes" : "no");
    ESP_LOGI(TAG, "UTF-8 names: %s (reserved, clear on every firmware to date)",
             microSDexp.supports(MICROSDEXP_CAPB_UTF8_NAMES) ? "yes" : "no");
  } else if (microSDexp.lastError() == MICROSDEXP_UNSUPPORTED) {
    ESP_LOGW(TAG, "module has no capability frame; core file API still works");
  }

  // One-shot helpers: open -> write -> commit -> close in a single call.
  // Use them for log lines, config files and anything that fits in RAM.
  if (!microSDexp.writeText("HELLO.TXT", "hello from ESP-IDF\n")) {
    ESP_LOGE(TAG, "writeText failed (error %d)", (int)microSDexp.lastError());
  }
  // appendText() commits each 64 B chunk as it goes, so an interrupted append
  // cannot corrupt the lines already written. A call larger than one chunk is
  // not all-or-nothing.
  if (!microSDexp.appendText("HELLO.TXT", "second line\n")) {
    ESP_LOGE(TAG, "appendText failed (error %d)", (int)microSDexp.lastError());
  }

  // Streaming read: open once, drain in fixed-size blocks, close.
  // read() returns 0 at end of file (and on error; check lastError() if the
  // difference matters to your application).
  if (microSDexp.openRead("HELLO.TXT")) {
    uint8_t buf[64];
    size_t n;
    while ((n = microSDexp.read(buf, sizeof(buf))) > 0) {
      // %.*s prints exactly n bytes: the buffer is raw bytes, not a C string.
      ESP_LOGI(TAG, "read %u bytes: %.*s", (unsigned)n, (int)n, (const char *)buf);
    }
    microSDexp.close();
  }

  // One-page health report. logDiagnostics() sends it through ESP_LOGI;
  // diagnostics() writes the same text into a caller-owned buffer (768 bytes is
  // comfortable) and returns the number of characters written, or 0 if the
  // buffer was too small. Neither form allocates.
  microSDexp.logDiagnostics();
  char report[768];
  if (microSDexp.diagnostics(report, sizeof(report)) != 0) {
    printf("%s\n", report);
  }

  // Option B (not used above): add the module to a bus your application
  // created, so other I²C devices can share it. The component does not delete
  // a bus it did not create.
  //
  //   i2c_master_bus_handle_t shared_bus = /* your i2c_new_master_bus() */;
  //   I2CmicroSD other;
  //   other.begin(shared_bus, 0x6C, 1000000);
  //   ...
  //   other.end();                 // removes only the device
  //   i2c_del_master_bus(shared_bus);  // yours to delete

  // Release the component-owned bus. Also called by the destructor.
  microSDexp.end();
}
