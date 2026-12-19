// =============================================================================
// PwmFade — breathing LED on a module expansion pin
// =============================================================================
// The module's spare pins can be digital outputs, inputs (with or without
// pull-up), analog inputs, or PWM outputs. This example puts PA5 into PWM mode
// and sweeps the duty cycle so the LED fades up and down.
//
// Two-step pin control, on purpose:
//   1. setPinMode(pin, MODE_PWM_OUTPUT)  selects the pin's function
//   2. pwmWrite(pin, duty)               sends the 0..255 level
//
// Modes take effect in module RAM immediately and are NOT written to EEPROM on
// every change (that would wear the cell out). Call savePINMode() once when the
// final configuration is settled, for example at the end of a setup routine.
//
// Pin notes
//   * Six-pin layout: PA5, PA1 and PA4 produce PWM; PA6 and PA7 do not.
//   * PA0 is digital-only.
//   * The library checks the capability frame and rejects a pin without PWM
//     before sending a command.
//
// Hardware: LED + resistor from PA5 to GND; SDA -> GPIO21, SCL -> GPIO22, GND,
// VIN -> 3.3 V (or 5 V, one supply only). Expansion pins are direct 3.3 V MCU
// pins, not 5 V tolerant (absolute maximum VDD + 0.3 V = 3.6 V at 3.3 V) - do
// not drive a 5 V load directly.
// =============================================================================

#include <stdio.h>
#include <string.h>

#include "I2C_microSD_Expansion.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "pwmfade";

static constexpr int kPinSda = 21;
static constexpr int kPinScl = 22;
static constexpr uint8_t kLedPin = MICROSDEXP_PIN_PA5;
static constexpr uint32_t kStepDelayMs = 20;   // ~5 s for a full up/down sweep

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

  // Select PWM before sending a duty value; a control write to a pin that is
  // still a digital output is refused by the module.
  if (!microSDexp.setPinMode(kLedPin, MICROSDEXP_PIN_MODE_PWM_OUTPUT)) {
    ESP_LOGE(TAG, "setPinMode failed (%d)", (int)microSDexp.lastError());
    return;
  }

  // Ramp with an int and convert at the call. Doing the arithmetic in uint8_t
  // is the classic fade bug: 0 - 1 wraps to 255 and the LED jumps instead of
  // dimming.
  int duty = 0;
  int step = 1;
  while (true) {
    if (!microSDexp.pwmWrite(kLedPin, (uint8_t)duty)) {
      // A single failed write is not fatal; the next tick retries. Log it so a
      // persistent fault is visible instead of producing a dark LED.
      ESP_LOGE(TAG, "pwmWrite failed (%d)", (int)microSDexp.lastError());
    }
    vTaskDelay(pdMS_TO_TICKS(kStepDelayMs));

    duty += step;
    if (duty >= 255) {
      duty = 255;
      step = -1;
    } else if (duty <= 0) {
      duty = 0;
      step = 1;
    }
  }
}
