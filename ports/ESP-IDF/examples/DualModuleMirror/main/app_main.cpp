// =============================================================================
// DualModuleMirror — keep working when one module stops answering
// =============================================================================
// Two modules on one bus give a cheap form of redundancy: the same record is
// written to the module that is currently healthy. This example shows the
// decision logic, not a full replication protocol:
//
//   * begin() each module once at startup;
//   * choose an active module (primary, else secondary);
//   * write the record; on failure, clear the error window, switch modules and
//     write once more;
//   * report which module is serving and what the sticky error was.
//
// stickyError() is the important call here. lastError() only reflects the most
// recent call, so internal traffic can overwrite it; stickyError() keeps the
// first failure since clearError() and is therefore safe to check after a
// sequence of operations.
//
// Hardware: two modules on the same SDA/SCL lines at different addresses.
// SDA -> GPIO21, SCL -> GPIO22, GND, 3.3 V.
// =============================================================================

#include <stdio.h>
#include <string.h>

#include "I2C_microSD_Expansion.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "dualmodulemirror";

static constexpr int kPinSda = 21;
static constexpr int kPinScl = 22;
static constexpr uint8_t kPrimaryAddress = 0x6E;
static constexpr uint8_t kSecondaryAddress = 0x6C;
static constexpr uint32_t kBusHz = 400000;
static constexpr const char *kRecordPath = "MIRROR.TXT";

static I2CmicroSD primary;
static I2CmicroSD secondary;

// Create the bus once; both instances share it. 400 kHz is the safe default,
// 100 kHz is the choice for long or untidy wiring.
static i2c_master_bus_handle_t make_bus() {
  i2c_master_bus_config_t config = {};
  config.i2c_port = I2C_NUM_0;
  config.sda_io_num = (gpio_num_t)kPinSda;
  config.scl_io_num = (gpio_num_t)kPinScl;
  config.clk_source = I2C_CLK_SRC_DEFAULT;
  config.glitch_ignore_cnt = 7;
  config.flags.enable_internal_pullup = 1;

  i2c_master_bus_handle_t bus = nullptr;
  if (i2c_new_master_bus(&config, &bus) != ESP_OK) {
    ESP_LOGE(TAG, "could not create the I²C bus");
    return nullptr;
  }
  return bus;
}

// Write the record to `module`. A fresh error window makes the follow-up
// stickyError() check describe this write only.
static bool write_record(I2CmicroSD *module, const char *text) {
  module->clearError();
  if (module->writeText(kRecordPath, text)) {
    return true;
  }
  ESP_LOGW(TAG, "write on 0x%02X failed (%d)", module->address(),
           (int)module->lastError());
  return false;
}

extern "C" void app_main(void) {
  i2c_master_bus_handle_t bus = make_bus();
  if (bus == nullptr) {
    return;
  }

  const bool have_primary = primary.begin(bus, kPrimaryAddress, kBusHz);
  const bool have_secondary = secondary.begin(bus, kSecondaryAddress, kBusHz);
  if (!have_primary && !have_secondary) {
    ESP_LOGE(TAG, "no module answered on 0x%02X or 0x%02X", kPrimaryAddress,
             kSecondaryAddress);
    i2c_del_master_bus(bus);
    return;
  }

  // Prefer the primary; fall back to the secondary if it is the only one.
  I2CmicroSD *active = have_primary ? &primary : &secondary;
  bool ok = write_record(active, "record written by the active module\n");

  // Failover: one retry on the other module. Two failures in a row is a real
  // problem (card, wiring or power), so report it instead of looping forever.
  if (!ok && have_primary && have_secondary) {
    ESP_LOGW(TAG, "failing over to 0x%02X", kSecondaryAddress);
    active = &secondary;
    ok = write_record(active, "record written after failover\n");
  }

  ESP_LOGI(TAG, "active module 0x%02X, write %s, sticky error %d",
           active->address(), ok ? "OK" : "FAILED",
           (int)active->stickyError());

  // Tear down devices first, then the application-owned bus.
  primary.end();
  secondary.end();
  i2c_del_master_bus(bus);
}
