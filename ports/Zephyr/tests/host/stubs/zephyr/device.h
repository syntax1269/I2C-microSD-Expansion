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
  int status_state;
  int status_error;
  int status_done;
  int status_result;
  int file_len;
  uint8_t file_data[64];
  int read_pos;
  int status_tx_avail;
  int commit_delay_polls;
  int commit_final_result;
  int commit_poll_count;
  int reject_address;
  int rw_mode;
  int write_committed;
};

static inline bool device_is_ready(const struct device *dev)
{
  return dev != (const struct device *)0 && dev->ready;
}

#endif
