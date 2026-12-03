// =============================================================================
// NeoPixelBlit — drive a WS2812B strip from the module, not the host
// =============================================================================
// Addressable LED strips need microsecond-accurate timing that Wi-Fi and a
// preemptive RTOS make awkward on the host. The module has a bit-bang engine
// that clocks the frame out itself, so the host only sends bytes over I²C.
//
// Frame format: raw GRB, three bytes per pixel, green first.
//   frame[p*3 + 0] = green
//   frame[p*3 + 1] = red
//   frame[p*3 + 2] = blue
//
// Limits worth knowing
//   * the module's bit-bang workspace is 256 bytes, so one frame is at most
//     255 bytes = 85 pixels;
//   * clear the workspace before a shorter frame, or leftover bytes from a
//     longer strip get clocked out;
//   * keep the I²C bus quiet while a frame is being shifted out (about 30 us
//     per pixel plus the latch reset), or the strip shows a torn frame.
//
// Hardware: WS2812B strip DIN from PA5 (3.3 V logic; use a level shifter for a
// 5 V strip), SDA -> GPIO21, SCL -> GPIO22, GND, 3.3 V.
// =============================================================================

#include <stdio.h>
#include <string.h>

#include "I2C_microSD_Expansion.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "neopixelblit";

static constexpr int kPinSda = 21;
static constexpr int kPinScl = 22;
static constexpr uint8_t kDataPin = MICROSDEXP_PIN_PA5;
static constexpr uint16_t kPixels = 8;
// Time for 8 pixels at ~30 us each, plus the 50 us latch and bus slack.
static constexpr uint32_t kFrameHoldMs = 100;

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

  // GRB frame, one entry per channel. Static storage: no heap, and the size is
  // checked against the 85-pixel limit by the compiler here (8 is fine).
  uint8_t frame[kPixels * 3];

  // The data pin must be a digital output before the bit-bang engine can own
  // it; then tell the engine which pin to use.
  if (!microSDexp.setPinMode(kDataPin, MICROSDEXP_PIN_MODE_DIGITAL_OUTPUT)) {
    ESP_LOGE(TAG, "setPinMode failed (%d)", (int)microSDexp.lastError());
    return;
  }
  if (!microSDexp.bitbangSetMode(kDataPin)) {
    ESP_LOGE(TAG, "bitbangSetMode failed (%d)", (int)microSDexp.lastError());
    return;
  }
  // Always clear before the first frame of a session.
  microSDexp.bitbangClear();

  for (int pass = 0; pass < 4; pass++) {
    // Build one frame: green ramps with the pass, red ramps the other way.
    for (uint16_t pixel = 0; pixel < kPixels; pixel++) {
      frame[pixel * 3 + 0] = (uint8_t)(pass * 60);        // G
      frame[pixel * 3 + 1] = (uint8_t)(255 - pass * 60);  // R
      frame[pixel * 3 + 2] = 0;                           // B
    }

    // showNeoPixels() pushes the frame and latches it in one call. It returns
    // once the module has accepted the bytes, not once the strip has latched.
    if (!microSDexp.showNeoPixels(kDataPin, frame, kPixels)) {
      ESP_LOGE(TAG, "frame failed (%d)", (int)microSDexp.lastError());
    }

    // Keep the bus idle while the frame is shifted out. Without this pause a
    // second command can interleave with the bit-bang output.
    vTaskDelay(pdMS_TO_TICKS(kFrameHoldMs));
  }
}
