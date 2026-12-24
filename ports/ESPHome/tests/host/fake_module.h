#pragma once
#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "esphome/components/i2c/i2c_bus.h"
#include "i2c_microsd_expansion.h"

namespace esphome::i2c_microsd_expansion::test {

inline uint16_t crc16_ccitt(const uint8_t *data, size_t len) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < len; i++) {
    crc ^= static_cast<uint16_t>(data[i]) << 8;
    for (uint8_t bit = 0; bit < 8; bit++) {
      crc = (crc & 0x8000) ? static_cast<uint16_t>((crc << 1) ^ 0x1021)
                           : static_cast<uint16_t>(crc << 1);
    }
  }
  return crc;
}

inline void put_le16(uint8_t *p, uint16_t v) {
  p[0] = static_cast<uint8_t>(v & 0xFF);
  p[1] = static_cast<uint8_t>(v >> 8);
}

inline void put_le32(uint8_t *p, uint32_t v) {
  for (int i = 0; i < 4; i++) {
    p[i] = static_cast<uint8_t>((v >> (8 * i)) & 0xFF);
  }
}

inline void put_le64(uint8_t *p, uint64_t v) {
  for (int i = 0; i < 8; i++) {
    p[i] = static_cast<uint8_t>((v >> (8 * i)) & 0xFF);
  }
}

struct ScriptedDevice {
  bool present = true;
  bool wrong_rev = false;
  bool bad_banner = false;
  bool nack_all = false;
  bool caps_ready = true;
  bool caps_crc_bad = false;
  bool caps_bad_rev = false;
  uint8_t storage_mode = 0;
  uint32_t features_a = 0x09B0090CUL;
  uint32_t features_b = 0x00000590UL;
  uint16_t max_rx_block = 128;
  uint16_t max_path = 259;
  uint8_t error_latch = ERR_NONE;

  std::map<std::string, std::vector<uint8_t>> files;
  std::set<std::string> dirs;

  bool file_open = false;
  std::string open_path;
  uint8_t handle_mode = 0;
  size_t cursor = 0;
  size_t rdwr_written = 0;
  std::vector<uint8_t> stage;
  std::vector<uint8_t> staged;
  size_t staged_offset = 0;
  std::string filename;

  uint8_t op_done = 0;
  uint8_t state = ST_IDLE;
  uint8_t error = ERR_NONE;
  uint32_t result = 0;
  uint32_t committed_total = 0;

  int fail_status_reads = 0;
  int fail_read_cmd = -1;
  int fail_write_code = -1;
  bool nack_write_once = false;
  bool stall_status = false;
  bool format_never_complete = false;
  int status_error_latch = -1;
  int forced_status_state = -1;
  int forced_status_error = -1;
  int forced_status_done = -1;
  int forced_status_result = -1;
  bool idle_without_advance = false;
  int append_fail_at_call = -1;
  int append_calls = 0;
  int inject_error_after_stage = -1;
  uint8_t pending_command{0};
  int pending_polls_left{0};
  int completion_delay_polls{0};
  bool format_in_progress{false};

  void reset_handle() {
    file_open = false;
    open_path.clear();
    handle_mode = 0;
    cursor = 0;
    rdwr_written = 0;
    stage.clear();
    staged.clear();
    staged_offset = 0;
    pending_command = 0;
    pending_polls_left = 0;
    format_in_progress = false;
  }

  uint16_t tx_available() const {
    if (staged_offset >= staged.size()) {
      return 0;
    }
    return static_cast<uint16_t>(staged.size() - staged_offset);
  }

  void complete_op(uint8_t command = 0) {
    if (completion_delay_polls > 0) {
      pending_command = command;
      pending_polls_left = completion_delay_polls;
      completion_delay_polls = 0;
      state = ST_BUSY_SD;
      error = ERR_NONE;
      return;
    }
    if (idle_without_advance) {
      idle_without_advance = false;
      state = ST_IDLE;
      error = ERR_NONE;
      result = 0;
      return;
    }
    pending_command = 0;
    if (command == CMD_FORMAT) {
      format_in_progress = false;
    }
    op_done = static_cast<uint8_t>(op_done + 1);
    state = ST_COMPLETE;
    error = ERR_NONE;
    if (status_error_latch >= 0) {
      error = static_cast<uint8_t>(status_error_latch);
      state = ST_ERROR;
      result = 0;
      status_error_latch = -1;
    }
  }

  void prefetch_next() {
    staged.clear();
    staged_offset = 0;
    if (open_path.empty() || (handle_mode != 2 && handle_mode != 3)) {
      state = ST_COMPLETE;
      return;
    }
    auto it = files.find(open_path);
    if (it == files.end() || cursor >= it->second.size()) {
      state = ST_COMPLETE;
      return;
    }
    size_t block = it->second.size() - cursor;
    if (block > 4) {
      block = 4;
    }
    staged.assign(it->second.begin() + static_cast<std::ptrdiff_t>(cursor),
                  it->second.begin() + static_cast<std::ptrdiff_t>(cursor + block));
    cursor += block;
    state = ST_TX_READY;
  }

  uint8_t build_caps(uint8_t *frame) const {
    memset(frame, 0, 32);
    frame[0] = caps_bad_rev ? 3 : 2;
    frame[1] = 1;
    frame[2] = 0;
    frame[3] = 0;
    put_le32(frame + 4, features_a);
    put_le32(frame + 8, features_b);
    put_le16(frame + 12, max_path);
    put_le16(frame + 14, max_rx_block);
    put_le16(frame + 16, 128);
    frame[18] = 6;
    frame[19] = 1;
    frame[20] = 1;
    frame[21] = storage_mode;
    frame[22] = 11;
    frame[23] = 1;
    frame[24] = 0x1F;
    frame[25] = 0x1D;
    frame[26] = 0x1D;
    frame[27] = 0x0D;
    frame[28] = 0x0F;
    frame[29] = 0x1F;
    uint16_t crc = crc16_ccitt(frame, 30);
    if (caps_crc_bad) {
      crc ^= 0xFFFF;
    }
    put_le16(frame + 30, crc);
    return frame[0];
  }

  static std::string command_path(const uint8_t *data, size_t len) {
    size_t n = len > 1 ? len - 1 : 0;
    if (n > 0 && data[1 + n - 1] == 0) {
      n--;
    }
    return std::string(reinterpret_cast<const char *>(data + 1), n);
  }

  i2c::ErrorCode process_write(const uint8_t *data, size_t len) {
    const uint8_t cmd = data[0];
    if (cmd == CMD_FILENAME) {
      size_t n = len > 1 ? len - 1 : 0;
      if (n > 0 && data[1 + n - 1] == 0) {
        n--;
      }
      filename.assign(reinterpret_cast<const char *>(data + 1), n);
      return i2c::ERROR_OK;
    }
    if (cmd == CMD_WRITE) {
      if (!file_open || handle_mode == 2) {
        return i2c::ERROR_NACK;
      }
      if (state == ST_ERROR && error != ERR_NONE) {
        return i2c::ERROR_NACK;
      }
      if (nack_write_once) {
        nack_write_once = false;
        return i2c::ERROR_NACK;
      }
      size_t n = len > 1 ? len - 1 : 0;
      if (handle_mode == 1) {
        for (size_t i = 0; i < n; i++) {
          stage.push_back(data[1 + i]);
        }
        if (inject_error_after_stage >= 0 &&
            stage.size() >= static_cast<size_t>(inject_error_after_stage)) {
          inject_error_after_stage = -1;
          state = ST_ERROR;
          error = ERR_CARD;
        }
      } else {
        auto &file = files[open_path];
        if (cursor + n > file.size()) {
          file.resize(cursor + n, 0);
        }
        for (size_t i = 0; i < n; i++) {
          file[cursor + i] = data[1 + i];
        }
        cursor += n;
        rdwr_written += n;
      }
      return i2c::ERROR_OK;
    }
    if (cmd == CMD_READ) {
      if (!file_open) {
        return i2c::ERROR_NACK;
      }
      if (state == ST_ERROR && error != ERR_NONE) {
        return i2c::ERROR_OK;
      }
      if (staged_offset >= staged.size()) {
        prefetch_next();
      }
      op_done = static_cast<uint8_t>(op_done + 1);
      return i2c::ERROR_OK;
    }
    if (cmd == CMD_REBOOT) {
      reset_handle();
      op_done = 0;
      state = ST_IDLE;
      error = ERR_NONE;
      result = 0;
      committed_total = 0;
      completion_delay_polls = 0;
      return i2c::ERROR_OK;
    }
    if (cmd == CMD_APPEND_FILE) {
      append_calls++;
      if (append_fail_at_call >= 0 && append_calls == append_fail_at_call) {
        return i2c::ERROR_NACK;
      }
      size_t n = len > 1 ? len - 1 : 0;
      auto &file = files[filename];
      for (size_t i = 0; i < n; i++) {
        file.push_back(data[1 + i]);
      }
      committed_total += static_cast<uint32_t>(n);
      result = committed_total;
      complete_op(CMD_APPEND_FILE);
      return i2c::ERROR_OK;
    }
    if (cmd == CMD_OPEN_WRITE || cmd == CMD_OPEN_READ || cmd == CMD_OPEN_RDWR) {
      reset_handle();
      const std::string path = command_path(data, len);
      if (path.empty()) {
        state = ST_ERROR;
        error = ERR_OPEN;
        op_done = static_cast<uint8_t>(op_done + 1);
        return i2c::ERROR_OK;
      }
      if (cmd == CMD_OPEN_READ && files.find(path) == files.end()) {
        state = ST_ERROR;
        error = ERR_NO_FILE;
        op_done = static_cast<uint8_t>(op_done + 1);
        return i2c::ERROR_OK;
      }
      if (cmd == CMD_OPEN_RDWR && files.find(path) == files.end()) {
        files[path] = {};
      }
      file_open = true;
      open_path = path;
      handle_mode = (cmd == CMD_OPEN_WRITE) ? 1 : (cmd == CMD_OPEN_READ) ? 2 : 3;
      cursor = 0;
      rdwr_written = 0;
      state = ST_IDLE;
      error = ERR_NONE;
      complete_op(cmd);
      return i2c::ERROR_OK;
    }
    if (cmd == CMD_CLOSE_FLUSH) {
      state = ST_IDLE;
      error = ERR_NONE;
      if (file_open) {
        if (handle_mode == 1) {
          files[open_path] = stage;
          committed_total += static_cast<uint32_t>(stage.size());
          result = committed_total;
        } else if (handle_mode == 3) {
          committed_total += static_cast<uint32_t>(rdwr_written);
          result = committed_total;
        }
      }
      reset_handle();
      complete_op(CMD_CLOSE_FLUSH);
      return i2c::ERROR_OK;
    }
    if (cmd == CMD_SEEK) {
      if (!file_open || len < 10) {
        return i2c::ERROR_NACK;
      }
      uint64_t off = 0;
      for (int i = 0; i < 8; i++) {
        off |= static_cast<uint64_t>(data[1 + i]) << (8 * i);
      }
      staged.clear();
      staged_offset = 0;
      cursor = static_cast<size_t>(off);
      complete_op();
      return i2c::ERROR_OK;
    }
    if (cmd == CMD_FILE_EXISTS) {
      complete_op();
      result = files.find(filename) != files.end() ? 1 : 0;
      if (state == ST_ERROR) {
        result = 0;
      }
      return i2c::ERROR_OK;
    }
    if (cmd == CMD_FILE_SIZE || cmd == CMD_FILE_SIZE64) {
      if (cmd == CMD_FILE_SIZE64) {
        filename = command_path(data, len);
      }
      complete_op();
      auto it = files.find(filename);
      result = it != files.end() ? static_cast<uint32_t>(it->second.size()) : 0;
      if (state == ST_ERROR) {
        result = 0;
      }
      return i2c::ERROR_OK;
    }
    if (cmd == CMD_REMOVE_FILE) {
      files.erase(filename);
      complete_op();
      return i2c::ERROR_OK;
    }
    if (cmd == CMD_MAKE_DIR) {
      dirs.insert(filename);
      complete_op();
      return i2c::ERROR_OK;
    }
    if (cmd == CMD_REMOVE_DIR) {
      dirs.erase(filename);
      complete_op();
      return i2c::ERROR_OK;
    }
    if (cmd == CMD_FORMAT) {
      format_in_progress = true;
      if (format_never_complete) {
        state = ST_BUSY_SD;
        error = ERR_NONE;
        return i2c::ERROR_OK;
      }
      files.clear();
      dirs.clear();
      result = 0;
      complete_op(CMD_FORMAT);
      return i2c::ERROR_OK;
    }
    if (cmd == CMD_TELL) {
      return i2c::ERROR_NACK;
    }
    complete_op();
    return i2c::ERROR_OK;
  }

  void serve_read(uint8_t cmd, uint8_t *data, size_t len) {
    memset(data, 0, len);
    if (cmd == CMD_STATUS) {
      if (pending_command != 0) {
        if (pending_polls_left > 0) {
          pending_polls_left--;
        }
        if (pending_polls_left <= 0) {
          uint8_t command = pending_command;
          pending_command = 0;
          if (command == CMD_FORMAT) {
            format_in_progress = false;
          }
          op_done = static_cast<uint8_t>(op_done + 1);
          state = ST_COMPLETE;
          error = ERR_NONE;
          if (status_error_latch >= 0) {
            error = static_cast<uint8_t>(status_error_latch);
            state = ST_ERROR;
            result = 0;
            status_error_latch = -1;
          }
        }
      }
      uint8_t frame[12] = {};
      frame[0] = wrong_rev ? 1 : 2;
      frame[1] = static_cast<uint8_t>(forced_status_state >= 0 ? forced_status_state
                               : stall_status ? static_cast<int>(ST_BUSY_SD) : static_cast<int>(state));
      frame[2] = static_cast<uint8_t>(forced_status_done >= 0 ? forced_status_done : op_done);
      frame[3] = static_cast<uint8_t>(forced_status_error >= 0 ? forced_status_error : error);
      put_le16(frame + 4, 128);
      put_le16(frame + 6, tx_available());
      uint32_t res = forced_status_result >= 0 ? static_cast<uint32_t>(forced_status_result) : result;
      put_le32(frame + 8, res);
      size_t n = len < sizeof(frame) ? len : sizeof(frame);
      memcpy(data, frame, n);
    } else if (cmd == CMD_VERSION) {
      const char *banner = bad_banner ? "not a storage module" : "v1.0.0 microSD Expansion";
      size_t n = strlen(banner);
      if (n > len) {
        n = len;
      }
      memcpy(data, banner, n);
    } else if (cmd == CMD_CAPABILITIES) {
      uint8_t frame[32];
      build_caps(frame);
      size_t n = len < sizeof(frame) ? len : sizeof(frame);
      memcpy(data, frame, n);
    } else if (cmd == CMD_FILE_SIZE64) {
      auto it = files.find(filename);
      uint64_t v = it != files.end() ? static_cast<uint64_t>(it->second.size()) : 0;
      size_t n = len < 8 ? len : 8;
      put_le64(data, v);
      if (n < 8) {
        memset(data + n, 0, len - n);
      }
    } else if (cmd == CMD_READ) {
      size_t n = staged.size() - staged_offset;
      if (n > len) {
        n = len;
      }
      if (n > 0) {
        memcpy(data, staged.data() + staged_offset, n);
        staged_offset += n;
      }
      if (staged_offset >= staged.size()) {
        staged.clear();
        staged_offset = 0;
        prefetch_next();
      }
    } else if (cmd == CMD_TELL) {
      uint64_t v = static_cast<uint64_t>(cursor);
      size_t n = len < 8 ? len : 8;
      put_le64(data, v);
      if (n < 8) {
        memset(data + n, 0, len - n);
      }
    } else if (cmd == CMD_MODULE_CLOCK) {
      put_le32(data, 16000000);
    } else if (cmd == CMD_TEMP_READ) {
      put_le16(data, 300);
    } else if (cmd == CMD_CARD_PRESENT) {
      data[0] = 1;
    } else if (cmd == CMD_CARD_INFO) {
      uint8_t info[24] = {};
      info[0] = 1;
      info[1] = 32;
      info[2] = 1;
      put_le32(info + 4, 1000);
      put_le32(info + 8, 400);
      put_le32(info + 16, 500);
      put_le32(info + 20, 20000000);
      size_t n = len < sizeof(info) ? len : sizeof(info);
      memcpy(data, info, n);
    }
  }
};

struct ScriptedBus : i2c::I2CBus {
  ScriptedDevice devices[6];
  int call_count = 0;
  int attempt_count = 0;

  ScriptedBus() {
    for (auto &d : devices) {
      d.present = false;
    }
    devices[0x6E - 0x6A].present = true;
  }

  ScriptedDevice &device(uint8_t address) {
    if (address < 0x6A || address > 0x6F) {
      return devices[0];
    }
    return devices[address - 0x6A];
  }

  ScriptedDevice &active(uint8_t address) { return device(address); }

  i2c::ErrorCode write(uint8_t address, const uint8_t *data, size_t len) override {
    attempt_count++;
    if (!active(address).present) {
      return i2c::ERROR_TIMEOUT;
    }
    call_count++;
    ScriptedDevice &d = active(address);
    if (d.nack_all) {
      return i2c::ERROR_TIMEOUT;
    }
    if (d.fail_write_code >= 0) {
      int code = d.fail_write_code;
      d.fail_write_code = -1;
      return static_cast<i2c::ErrorCode>(code);
    }
    if (len == 0) {
      return i2c::ERROR_UNKNOWN;
    }
    return d.process_write(data, len);
  }

  i2c::ErrorCode write_readv(uint8_t address, const uint8_t *prefix, size_t prefix_len,
                             uint8_t *data, size_t len) override {
    attempt_count++;
    if (!active(address).present) {
      return i2c::ERROR_TIMEOUT;
    }
    call_count++;
    ScriptedDevice &d = active(address);
    if (d.nack_all || prefix_len == 0) {
      return i2c::ERROR_TIMEOUT;
    }
    const uint8_t cmd = prefix[0];
    if (cmd == CMD_STATUS && d.fail_status_reads > 0) {
      d.fail_status_reads--;
      return i2c::ERROR_TIMEOUT;
    }
    if (d.fail_read_cmd >= 0 && (d.fail_read_cmd == -2 || d.fail_read_cmd == cmd)) {
      d.fail_read_cmd = -1;
      return i2c::ERROR_TIMEOUT;
    }
    if (cmd == CMD_CAPABILITIES && !d.caps_ready) {
      return i2c::ERROR_NACK;
    }
    d.serve_read(cmd, data, len);
    return i2c::ERROR_OK;
  }
};

}  // namespace esphome::i2c_microsd_expansion::test
