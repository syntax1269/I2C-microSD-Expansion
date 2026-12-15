// =============================================================================
// QuickStart — write a file, then read it back
// =============================================================================
// What you get: turn two I²C wires into a real FAT16/FAT32/exFAT filesystem. The module owns
// the SD card and the filesystem; this firmware only sends commands.
//
// Hardware
//   * I²C microSD Expansion module with a FAT16/FAT32/exFAT-formatted microSD card inserted
//   * SDA -> GPIO21, SCL -> GPIO22, GND -> GND, 3.3 V (or 5 V, never both)
//   * 3.3 kΩ pull-ups are already fitted on the module
//
// What it prints
//   The module's three-line identification banner, then:
//     I (...) quickstart: read 11: HELLO-WORLD
//
// Build and run
//   idf.py set-target esp32          # or esp32s3 / esp32c3
//   idf.py build flash monitor
//
// This file is deliberately small: probe the module, write, read, close.
// Every call that can fail is checked, because a storage driver that ignores
// return values turns a wiring problem into silent data loss.
// =============================================================================

#include <stdio.h>
#include <string.h>

#include "I2C_microSD_Expansion.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// ESP_LOGx prefixes every line with this tag, so one monitor window can show
// several modules or subsystems without confusion.
static const char *TAG = "quickstart";

// One I²CmicroSD object per module on the bus. This one owns the bus it creates
// in begin(); the destructor (or end()) releases it again.
static I2CmicroSD microSDexp;

// Board wiring. Change these two numbers if your board uses other pins; the
// library never reconfigures pins behind your back.
static constexpr int kPinSda = 21;
static constexpr int kPinScl = 22;

// Probe the module once and explain the failure in terms a user can act on.
// Returning a bool keeps app_main readable: every example starts the same way.
// Probe the module once and report a failure in terms the user can act on.
// begin() creates the bus, adds the device and falls back to 0x6A..0x6F for
// a module that was re-addressed earlier; lastError() says which step failed.
static bool open_module() {
  // begin() creates the I²C master bus, adds the module as a device, and probes
  // STATUS at 0x6E. It also tries 0x6A..0x6F in case the module was re-addressed
  // earlier, so a working module is found even if its address was changed.
  if (!microSDexp.begin(kPinSda, kPinScl, 0x6E, 400000)) {
    // lastError() is the normalized reason: NO_MODULE for a wiring/address
    // problem, TIMEOUT for a stuck bus, and so on.
    ESP_LOGE(TAG, "module not found (error %d) - check SDA/SCL/GND and power",
             (int)microSDexp.lastError());
    return false;
  }
  return true;
}

extern "C" void app_main(void) {
  if (!open_module()) {
    return;  // nothing else is possible without a module
  }

  // The identification banner is three NUL-terminated lines and needs a
  // 96-byte buffer. A zero return means the read failed or the buffer was too
  // small; the library never returns a truncated banner through version().
  char banner[96];
  if (microSDexp.version(banner, sizeof(banner)) != 0) {
    ESP_LOGI(TAG, "module:\n%s", banner);
  }

  // writeText() is the "one-shot" helper: open (create/truncate), write, wait
  // until the module reports the bytes committed, close. No manual bookkeeping.
  // That is the committed-data point a clean restart sees; it is not a promise
  // that a cut during card-internal flash work or a metadata update is safe.
  if (!microSDexp.writeText("HELLO.TXT", "HELLO-WORLD")) {
    ESP_LOGE(TAG, "write failed (%d)", (int)microSDexp.lastError());
    return;
  }

  // Reading is a stream: open once, then call read() until it returns 0.
  // One file can be open at a time, so close() before opening anything else.
  if (microSDexp.openRead("HELLO.TXT")) {
    // Leave the last byte for the NUL terminator: read() moves raw bytes and
    // does not terminate the buffer for you.
    uint8_t buf[32] = {0};
    size_t n = microSDexp.read(buf, sizeof(buf) - 1);
    ESP_LOGI(TAG, "read %u: %s", (unsigned)n, (const char *)buf);
    microSDexp.close();
  } else {
    ESP_LOGE(TAG, "openRead failed (%d)", (int)microSDexp.lastError());
  }

  // Release the bus explicitly. The destructor does this too, but calling
  // end() makes the ownership obvious and is required before a re-begin().
  microSDexp.end();
}
