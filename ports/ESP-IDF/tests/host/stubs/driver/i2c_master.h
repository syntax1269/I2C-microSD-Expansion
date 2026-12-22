#ifndef DRIVER_I2C_MASTER_H_STUB
#define DRIVER_I2C_MASTER_H_STUB

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

typedef int i2c_port_t;
typedef int gpio_num_t;

#define I2C_NUM_0 0
#define I2C_CLK_SRC_DEFAULT 0

typedef struct i2c_master_bus_impl *i2c_master_bus_handle_t;
typedef struct i2c_master_dev_impl *i2c_master_dev_handle_t;

typedef struct {
  i2c_port_t i2c_port;
  gpio_num_t sda_io_num;
  gpio_num_t scl_io_num;
  int clk_source;
  int glitch_ignore_cnt;
  struct {
    uint32_t enable_internal_pullup : 1;
  } flags;
} i2c_master_bus_config_t;

typedef struct {
  uint16_t device_address;
  uint32_t scl_speed_hz;
} i2c_device_config_t;

struct i2c_master_bus_impl {
  uint16_t address;
  uint32_t scl_hz;
  int op_done;
  int transmit_count;
  int fail_transmit;
  esp_err_t transmit_error;
  int fail_read;
  esp_err_t read_error;
  int caps_ready;
  uint8_t caps[32];
  int status_state;
  int status_error;
  int status_done;
  int status_result;
  // Scripted virtual file for host tests.
  int file_len;
  uint8_t file_data[64];
  int read_pos;
  int status_tx_avail;
  int commit_delay_polls;
  int commit_final_result;
  int commit_poll_count;
  // Additional scripting for conformance scenarios.
  int status_rev;
  int reject_address;
  int rw_mode;
  int write_committed;
};

struct i2c_master_dev_impl {
  struct i2c_master_bus_impl *bus;
  uint16_t address;
  uint32_t scl_hz;
};

esp_err_t i2c_new_master_bus(const i2c_master_bus_config_t *config,
                             i2c_master_bus_handle_t *handle);
esp_err_t i2c_del_master_bus(i2c_master_bus_handle_t bus);
esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t bus,
                                    const i2c_device_config_t *config,
                                    i2c_master_dev_handle_t *handle);
esp_err_t i2c_master_bus_rm_device(i2c_master_dev_handle_t handle);
esp_err_t i2c_master_transmit(i2c_master_dev_handle_t handle,
                              const uint8_t *write_buffer, size_t write_size,
                              int timeout_ms);
esp_err_t i2c_master_receive(i2c_master_dev_handle_t handle,
                             uint8_t *read_buffer, size_t read_size,
                             int timeout_ms);
esp_err_t i2c_master_transmit_receive(i2c_master_dev_handle_t handle,
                                      const uint8_t *write_buffer,
                                      size_t write_size, uint8_t *read_buffer,
                                      size_t read_size, int timeout_ms);

#endif
