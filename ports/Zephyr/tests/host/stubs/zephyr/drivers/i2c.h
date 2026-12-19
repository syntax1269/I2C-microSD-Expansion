#ifndef ZEPHYR_DRIVERS_I2C_H_STUB
#define ZEPHYR_DRIVERS_I2C_H_STUB

#include <stddef.h>
#include <stdint.h>

#include <zephyr/device.h>

struct i2c_dt_spec {
  const struct device *bus;
  uint16_t addr;
};

int i2c_write(const struct device *dev, const uint8_t *buf,
              uint32_t num_bytes, uint16_t addr);
int i2c_write_dt(const struct i2c_dt_spec *spec, const void *buf, size_t len);
int i2c_write_read_dt(const struct i2c_dt_spec *spec, const void *write_buf,
                      size_t write_len, void *read_buf, size_t read_len);
int i2c_burst_write_dt(const struct i2c_dt_spec *spec, uint8_t cmd,
                       const void *buf, uint32_t len);

#endif
