#ifndef ZEPHYR_DEVICE_H_STUB
#define ZEPHYR_DEVICE_H_STUB

#include <stdbool.h>
#include <stdint.h>

struct device {
  bool ready;
  int ops;
  int op_done;
  int fail_write;
  int write_err;
  int fail_read;
  int read_err;
  int caps_ready;
  uint8_t caps[32];
};

static inline bool device_is_ready(const struct device *dev)
{
  return dev != (const struct device *)0 && dev->ready;
}

#endif
