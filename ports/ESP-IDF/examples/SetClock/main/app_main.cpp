// =============================================================================
// SetClock — give new files a real timestamp
// =============================================================================
// The module keeps a small software clock that it uses for FAT file
// timestamps. It is not a battery-backed RTC: it starts at a default date on
// every boot and then advances on its own, so set it once at startup from
// whatever time source your product has (SNTP, a host RTC, a phone app, or a
// compile-time constant for a demo).
//
// The command carries six bytes: year-2000, month, day, hour, minute, second.
// Years outside 2000..2255 are rejected with MICROSDEXP_INVALID instead of
// being clamped, because a silently wrong timestamp is worse than a visible
// error.
//
// Hardware: module + FAT16/FAT32/exFAT card; SDA -> GPIO21, SCL -> GPIO22, GND, 3.3 V.
// Expected output: the timestamp read back from the module.
// =============================================================================

#include <stdio.h>
#include <string.h>

#include "I2C_microSD_Expansion.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "setclock";

static constexpr int kPinSda = 21;
static constexpr int kPinScl = 22;

// Demo timestamp. Replace these six numbers with values from your real time
// source; hard-coding a date is only acceptable in an example.
static constexpr uint16_t kYear = 2026;
static constexpr uint8_t kMonth = 11;
static constexpr uint8_t kDay = 30;
static constexpr uint8_t kHour = 9;
static constexpr uint8_t kMinute = 30;
static constexpr uint8_t kSecond = 0;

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

  // Validate locally as well as remotely: catching a bad month before the bus
  // transaction keeps the error handling close to the caller.
  if (!microSDexp.setClock(kYear, kMonth, kDay, kHour, kMinute, kSecond)) {
    ESP_LOGE(TAG, "setClock rejected (%d)", (int)microSDexp.lastError());
    return;
  }

  // Read the clock back. Every pointer is optional, so an application that
  // only cares about the date can pass nullptr for the time fields.
  uint16_t year = 0;
  uint8_t month = 0, day = 0, hour = 0, minute = 0, second = 0;
  if (microSDexp.readClock(&year, &month, &day, &hour, &minute, &second)) {
    ESP_LOGI(TAG, "module clock %04u-%02u-%02u %02u:%02u:%02u", year, month,
             day, hour, minute, second);
  } else {
    ESP_LOGE(TAG, "readClock failed (%d)", (int)microSDexp.lastError());
  }

  // Files created after this point carry the new timestamp. Existing files
  // keep theirs, so set the clock before the first write of a session.
  ESP_LOGI(TAG, "timestamps for new files are now correct");
}
