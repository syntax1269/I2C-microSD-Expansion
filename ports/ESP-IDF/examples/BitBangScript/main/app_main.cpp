// =============================================================================
// BitBangScript — timed pin edges without host timers
// =============================================================================
// A "script" is a short program the module runs on its own: set a pin, wait,
// set it again, loop. Because the module executes it, the pattern is immune to
// Wi-Fi latency, task scheduling and SD-card stalls on the host.
//
// Tokens are variable length: the opcode byte alone for a pin edge, one byte
// of milliseconds for a delay, and two bytes for the loop.
//
//   SET_HIGH  0x01                    1 byte
//   SET_LOW   0x02                    1 byte
//   DELAY_MS  0x04 <ms>               2 bytes
//   LOOP_GOTO 0x05 <offset> <passes>  3 bytes
//
// The pin itself is chosen by bitbangSetMode() before the script runs, which is
// why SET_HIGH needs no pin argument.
//
// The module's workspace is 256 bytes, so keep scripts small. A script that
// never ends keeps running until another command touches the pin, which is
// fine for an indicator but a bad idea for anything safety-related.
//
// Hardware: LED + resistor from PA5 to GND (or a scope/logic analyser on PA5);
// SDA -> GPIO21, SCL -> GPIO22, GND, 3.3 V.
// =============================================================================

#include <stdio.h>
#include <string.h>

#include "I2C_microSD_Expansion.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "bitbangscript";

static constexpr int kPinSda = 21;
static constexpr int kPinScl = 22;
static constexpr uint8_t kSignalPin = MICROSDEXP_PIN_PA5;
// Optional: ask the module to report whether the pattern is still running.
static constexpr uint32_t kObserveMs = 100;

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

  // 200 ms high, 200 ms low, repeated 5 times (about 2 s in total).
  // static const: the array lives in flash, not on the stack, and cannot be
  // modified by accident.
  static const uint8_t kBlink[] = {
      0x01, 0x04, 200,   // SET_HIGH, DELAY_MS 200
      0x02, 0x04, 200,   // SET_LOW,  DELAY_MS 200
      0x05, 0x00, 5,     // LOOP_GOTO offset 0, 5 passes
  };

  // Pin first, engine second. Both must succeed before a script is meaningful.
  if (!microSDexp.setPinMode(kSignalPin, MICROSDEXP_PIN_MODE_DIGITAL_OUTPUT)) {
    ESP_LOGE(TAG, "setPinMode failed (%d)", (int)microSDexp.lastError());
    return;
  }
  if (!microSDexp.bitbangSetMode(kSignalPin)) {
    ESP_LOGE(TAG, "bitbangSetMode failed (%d)", (int)microSDexp.lastError());
    return;
  }

  // Clear leftover bytes, load at offset 0, then execute. Check each step: a
  // rejected buffer write would otherwise make the module run a stale script.
  microSDexp.bitbangClear();
  if (!microSDexp.bitbangBuffer(0, kBlink, sizeof(kBlink))) {
    ESP_LOGE(TAG, "bitbangBuffer failed (%d)", (int)microSDexp.lastError());
    return;
  }
  if (!microSDexp.bitbangExecute(MICROSDEXP_BITBANG_PROFILE_SCRIPT)) {
    ESP_LOGE(TAG, "bitbangExecute failed (%d)", (int)microSDexp.lastError());
    return;
  }
  ESP_LOGI(TAG, "blink script running on the module (~2 s)");

  // The module is playing the script now. A host-side delay keeps the example
  // simple; a real application would go and do useful work instead, and simply
  // avoid touching this pin until the pattern has finished.
  vTaskDelay(pdMS_TO_TICKS(2100));
  ESP_LOGI(TAG, "script finished");
}
