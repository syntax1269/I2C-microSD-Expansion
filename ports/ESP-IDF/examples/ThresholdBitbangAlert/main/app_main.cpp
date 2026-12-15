// =============================================================================
// ThresholdBitbangAlert — log a row, blink an LED, no host babysitting
// =============================================================================
// The module's bit-bang engine can play a timed pin script by itself. That is
// ideal for an alert indicator: the host writes one command and the module
// produces the blink pattern while the host goes back to its work.
//
// This example logs a CSV row once a second and asks the module to strobe a
// pin on every tenth row. Compare it with a host-driven blink loop: there, a
// slow card write would visibly stutter the LED, because the same CPU is doing
// both jobs.
//
// Script tokens are variable length, and the pin is chosen once by
// bitbangSetMode():
//   0x01 SET_HIGH (1 byte)        0x02 SET_LOW (1 byte)
//   0x04 <ms> DELAY_MS (2 bytes)  0x05 <offset> <passes> LOOP_GOTO (3 bytes)
//
// Hardware: module + FAT16/FAT32/exFAT card; an LED (with its resistor) from PA5 to GND for
// the visual check. SDA -> GPIO21, SCL -> GPIO22, GND, 3.3 V.
// Expected output: one appended row per second and a strobe every 10 rows.
// =============================================================================

#include <stdio.h>
#include <string.h>

#include "I2C_microSD_Expansion.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "thresholdbitbangalert";

static constexpr int kPinSda = 21;
static constexpr int kPinScl = 22;
static constexpr uint8_t kAlertPin = MICROSDEXP_PIN_PA5;
static constexpr const char *kPath = "alert.csv";
static constexpr uint32_t kRowIntervalMs = 1000;
static constexpr uint32_t kStrobeEveryRows = 10;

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

// A three-blink strobe: high 10 ms, low 10 ms, repeated three times.
// The trailing LOOP_GOTO jumps back to offset 0 and repeats the whole script.
static const uint8_t kStrobeScript[] = {
    0x01, 0x02, 20,   // SET_HIGH, DELAY_MS 20
    0x02, 0x02, 20,   // SET_LOW,  DELAY_MS 20
    0x05, 0x00, 3,    // LOOP_GOTO offset 0, 3 passes
};

// Configure the pin and load the script once. Loading it again is cheap, but
// doing it at startup keeps the alert path down to a single command.
static bool prepare_alert() {
  if (!microSDexp.setPinMode(kAlertPin, MICROSDEXP_PIN_MODE_DIGITAL_OUTPUT)) {
    ESP_LOGE(TAG, "setPinMode failed (%d)", (int)microSDexp.lastError());
    return false;
  }
  if (!microSDexp.bitbangSetMode(kAlertPin)) {
    ESP_LOGE(TAG, "bitbangSetMode failed (%d)", (int)microSDexp.lastError());
    return false;
  }
  // Clear first: the workspace keeps whatever a previous frame left in it.
  microSDexp.bitbangClear();
  if (!microSDexp.bitbangBuffer(0, kStrobeScript, sizeof(kStrobeScript))) {
    ESP_LOGE(TAG, "bitbangBuffer failed (%d)", (int)microSDexp.lastError());
    return false;
  }
  return true;
}

// Start the script. This returns as soon as the module accepts it; the module
// plays it in the background, so do not send unrelated commands to that pin
// until the pattern has finished.
static void trigger_alert() {
  if (!microSDexp.bitbangExecute(MICROSDEXP_BITBANG_PROFILE_SCRIPT)) {
    ESP_LOGW(TAG, "bitbangExecute failed (%d)", (int)microSDexp.lastError());
  }
}

extern "C" void app_main(void) {
  if (!open_module() || !prepare_alert()) {
    return;
  }

  // One immediate strobe proves the indicator works before the loop starts.
  trigger_alert();

  uint32_t row = 0;
  while (true) {
    // Each row fits one 64 B chunk, so appendText() commits it whole: a reset
    // can lose this row, but never a row already written. A larger buffer is
    // not all-or-nothing.
    if (!microSDexp.appendText(kPath, "threshold crossed\n")) {
      ESP_LOGE(TAG, "append failed (%d)", (int)microSDexp.lastError());
    }

    if ((++row % kStrobeEveryRows) == 0) {
      trigger_alert();
    }
    vTaskDelay(pdMS_TO_TICKS(kRowIntervalMs));
  }
}
