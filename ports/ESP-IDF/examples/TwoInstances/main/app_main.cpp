// =============================================================================
// TwoInstances — two modules, one bus, independent file handles
// =============================================================================
// A single ESP32 can supervise more than one module: give each a different I²C
// address (0x6A..0x6F, changed on the module and persisted with savePINMode()),
// then create one I2CmicroSD per address.
//
// This example uses the caller-owned-bus overload:
//
//   begin(i2c_master_bus_handle_t bus, address, clock)
//
// The application creates the bus, so it decides the pins and owns the
// teardown. The component adds a device to that bus and removes only its own
// device in end() - it never deletes a bus it did not create.
//
// Why per-instance state matters: each I2CmicroSD owns its active-file handle
// and its I/O buffer. That is what lets module A be mid-write while module B
// is reading. Define I2CMICROSD_GLOBAL_STATE=1 only for a single-instance build
// that is short on RAM; it shares one handle and one buffer.
//
// Hardware: two modules on the same SDA/SCL lines, addressed differently.
// SDA -> GPIO21, SCL -> GPIO22, GND, 3.3 V. Set kSecondaryAddress to whatever
// the second module actually answers on.
// =============================================================================

#include <stdio.h>
#include <string.h>

#include "I2C_microSD_Expansion.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "twoinstances";

static constexpr int kPinSda = 21;
static constexpr int kPinScl = 22;
static constexpr uint8_t kPrimaryAddress = 0x6E;    // factory default
static constexpr uint8_t kSecondaryAddress = 0x6C;  // second module, re-addressed
static constexpr uint32_t kBusHz = 400000;

// Two instances, each with its own handle and buffer.
static I2CmicroSD primary;
static I2CmicroSD secondary;

// Create the bus once. 400 kHz is the safe default; drop to 100 kHz for long
// or messy wiring.
static i2c_master_bus_handle_t make_bus() {
  i2c_master_bus_config_t config = {};
  config.i2c_port = I2C_NUM_0;
  config.sda_io_num = (gpio_num_t)kPinSda;
  config.scl_io_num = (gpio_num_t)kPinScl;
  config.clk_source = I2C_CLK_SRC_DEFAULT;
  config.glitch_ignore_cnt = 7;
  config.flags.enable_internal_pullup = 1;  // the module also has pull-ups

  i2c_master_bus_handle_t bus = nullptr;
  if (i2c_new_master_bus(&config, &bus) != ESP_OK) {
    ESP_LOGE(TAG, "could not create the I²C bus");
    return nullptr;
  }
  return bus;
}

extern "C" void app_main(void) {
  i2c_master_bus_handle_t bus = make_bus();
  if (bus == nullptr) {
    return;
  }

  // Both begin() calls add a device to the same bus. A missing second module
  // is a normal outcome (address not changed yet), not a fatal error.
  bool have_primary = primary.begin(bus, kPrimaryAddress, kBusHz);
  bool have_secondary = secondary.begin(bus, kSecondaryAddress, kBusHz);
  ESP_LOGI(TAG, "module at 0x%02X: %s, at 0x%02X: %s", kPrimaryAddress,
           have_primary ? "yes" : "no", kSecondaryAddress,
           have_secondary ? "yes" : "no");

  if (have_primary && have_secondary) {
    // The handles are distinct objects, so each module keeps its own state.
    ESP_LOGI(TAG, "independent handles: %s",
             primary.activeFile() != secondary.activeFile() ? "PASS" : "FAIL");

    // Interleaved traffic: a write on one module does not disturb the other.
    bool ok_a = primary.writeText("MODULE-A.TXT", "written to module A\n");
    bool ok_b = secondary.writeText("MODULE-B.TXT", "written to module B\n");
    ESP_LOGI(TAG, "interleaved writes: %s",
             (ok_a && ok_b) ? "PASS" : "FAIL");
  }

  // Remove each device, then delete the bus the application created.
  primary.end();
  secondary.end();
  i2c_del_master_bus(bus);
}
