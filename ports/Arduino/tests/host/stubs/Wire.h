// Scripted TwoWire host fake for the Arduino host tests.
#ifndef WIRE_H_HOST_STUB
#define WIRE_H_HOST_STUB

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "protocol.h"

class TwoWire {
 public:
  int transmit_count = 0;
  int op_done = 0;
  int status_state = -1;
  int status_error = -1;
  int status_done = -1;
  int status_result = -1;
  int file_len = 0;
  uint8_t file_data[64] = {};
  int read_pos = 0;
  int status_tx_avail = 0;
  int commit_delay_polls = 0;
  int commit_final_result = 0;
  int commit_poll_count = 0;
  int fail_next_transmit = 0;
  uint8_t fail_error = 4;
  int last_cmd = 0;
  int last_filename_len = 0;
  char last_filename[64] = {};

  void begin() {}
  void setClock(uint32_t) {}

  void beginTransmission(uint8_t address) {
    (void)address;
    tx_len_ = 0;
  }

  size_t write(uint8_t value) {
    if (tx_len_ < sizeof(tx_buf_)) {
      tx_buf_[tx_len_++] = value;
    }
    return 1;
  }

  uint8_t endTransmission(bool stop = true) {
    if (!stop) {
      pending_len_ = tx_len_;
      if (tx_len_ > 0) {
        memcpy(pending_tx_, tx_buf_, tx_len_);
      }
      return 0;
    }
    transmit_count++;
    if (fail_next_transmit > 0) {
      fail_next_transmit--;
      return fail_error;
    }
    if (tx_len_ == 0) {
      return 0;
    }
    process_stop_(tx_buf_, tx_len_);
    return 0;
  }

  int requestFrom(int address, int len) {
    (void)address;
    rx_pos_ = 0;
    rx_len_ = 0;
    if (len <= 0 || len > (int)sizeof(rx_buf_)) {
      return 0;
    }
    uint8_t cmd = 0;
    bool have_cmd = false;
    if (pending_len_ > 0) {
      cmd = pending_tx_[0];
      pending_len_ = 0;
      have_cmd = true;
    } else if (tx_len_ > 0) {
      cmd = tx_buf_[0];
      have_cmd = true;
    }
    if (!have_cmd) {
      return 0;
    }
    serve_read_(cmd, len);
    return rx_len_;
  }

  int available() const {
    return rx_len_ - rx_pos_;
  }

  int read() {
    if (rx_pos_ < rx_len_) {
      return rx_buf_[rx_pos_++];
    }
    return -1;
  }

 private:
  uint8_t tx_buf_[300] = {};
  size_t tx_len_ = 0;
  uint8_t pending_tx_[300] = {};
  size_t pending_len_ = 0;
  uint8_t rx_buf_[128] = {};
  int rx_len_ = 0;
  int rx_pos_ = 0;

  void process_stop_(const uint8_t *buf, size_t len) {
    uint8_t cmd = buf[0];
    last_cmd = cmd;
    if (cmd == MICROSDEXP_CMD_FILENAME) {
      size_t n = len > 1 ? len - 1 : 0;
      if (n > 0 && buf[1 + n - 1] == 0) {
        n--;
      }
      last_filename_len = (int)n;
      if (n >= sizeof(last_filename)) {
        n = sizeof(last_filename) - 1;
      }
      if (n > 0) {
        memcpy(last_filename, buf + 1, n);
      }
      last_filename[n] = '\0';
      return;
    }
    op_done++;
    if (cmd == MICROSDEXP_CMD_OPEN_WRITE) {
      file_len = 0;
      read_pos = 0;
      status_tx_avail = 0;
      status_result = 0;
    } else if (cmd == MICROSDEXP_CMD_WRITE) {
      size_t n = len > 1 ? len - 1 : 0;
      for (size_t i = 0; i < n && file_len < (int)sizeof(file_data); i++) {
        file_data[file_len++] = buf[1 + i];
      }
      status_result = file_len;
    } else if (cmd == MICROSDEXP_CMD_OPEN_READ ||
               cmd == MICROSDEXP_CMD_OPEN_RDWR) {
      read_pos = 0;
      status_tx_avail = file_len;
    }
  }

  void serve_read_(uint8_t cmd, int len) {
    memset(rx_buf_, 0, sizeof(rx_buf_));
    if (cmd == MICROSDEXP_CMD_STATUS) {
      if (commit_delay_polls > 0) {
        commit_poll_count++;
        if (commit_poll_count >= commit_delay_polls) {
          status_result = commit_final_result;
          commit_delay_polls = 0;
        }
      }
      rx_buf_[0] = 2;
      rx_buf_[1] = (uint8_t)(status_state >= 0 ? status_state
                                               : MICROSDEXP_ST_COMPLETE);
      rx_buf_[2] = (uint8_t)(status_done >= 0 ? status_done : op_done);
      rx_buf_[3] = (uint8_t)(status_error >= 0 ? status_error : 0);
      rx_buf_[4] = 128;
      rx_buf_[5] = 0;
      rx_buf_[6] = (uint8_t)(status_tx_avail & 0xFF);
      rx_buf_[7] = (uint8_t)((status_tx_avail >> 8) & 0xFF);
      uint32_t r = (uint32_t)(status_result >= 0 ? status_result : op_done);
      rx_buf_[8] = (uint8_t)r;
      rx_buf_[9] = (uint8_t)(r >> 8);
      rx_buf_[10] = (uint8_t)(r >> 16);
      rx_buf_[11] = (uint8_t)(r >> 24);
      rx_len_ = len < 12 ? len : 12;
    } else if (cmd == MICROSDEXP_CMD_CARD_PRESENT) {
      rx_buf_[0] = 1;
      rx_len_ = 1;
    } else if (cmd == MICROSDEXP_CMD_FILE_SIZE64) {
      uint64_t v = (uint64_t)(status_result >= 0 ? status_result : 0);
      int n = len < 8 ? len : 8;
      for (int i = 0; i < n; i++) {
        rx_buf_[i] = (uint8_t)(v >> (8 * i));
      }
      rx_len_ = n;
    } else if (cmd == MICROSDEXP_CMD_READ) {
      int avail = file_len - read_pos;
      if (avail < 0) {
        avail = 0;
      }
      int n = len < avail ? len : avail;
      if (n > 0) {
        memcpy(rx_buf_, file_data + read_pos, (size_t)n);
      }
      read_pos += n;
      status_tx_avail = file_len - read_pos;
      rx_len_ = n;
    }
  }
};

inline TwoWire Wire;

#endif
