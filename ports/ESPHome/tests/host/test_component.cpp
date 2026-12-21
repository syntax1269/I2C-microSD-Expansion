// Host tests for the ESPHome component with a scripted I2C module fake.
#include <assert.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/button/button.h"
#include "esphome/components/i2c/i2c_bus.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/core/component.h"
#include "esphome/core/hal.h"
#include "i2c_microsd_expansion.h"

namespace esphome {
static uint32_t g_ms = 1000;
uint32_t millis() { return g_ms; }
void delay(uint32_t ms) { g_ms += ms; }
}  // namespace esphome

using namespace esphome;
using namespace esphome::i2c_microsd_expansion;

namespace {

uint16_t crc16_ccitt(const uint8_t *data, size_t len) {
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

void put_le16(uint8_t *p, uint16_t v) {
  p[0] = static_cast<uint8_t>(v & 0xFF);
  p[1] = static_cast<uint8_t>(v >> 8);
}

void put_le32(uint8_t *p, uint32_t v) {
  for (int i = 0; i < 4; i++) {
    p[i] = static_cast<uint8_t>((v >> (8 * i)) & 0xFF);
  }
}

class FakeBus : public i2c::I2CBus {
 public:
  bool module_available = true;
  int call_count = 0;
  bool fail_next_write = false;
  bool stall_status = false;
  bool format_never_complete = false;
  int busy_polls_after_close = 0;
  int pending_polls = 0;
  uint32_t pending_final_result = 0;
  uint8_t op_done = 0;
  uint8_t state = ST_COMPLETE;
  uint8_t error = ERR_NONE;
  uint32_t result = 0;
  uint16_t tx_avail = 0;
  uint8_t file_data[2048] = {};
  int file_len = 0;
  int committed_result = 0;
  int uncommitted = 0;
  int read_pos = 0;
  char filename[64] = {};

  i2c::ErrorCode write(uint8_t address, const uint8_t *data, size_t len) override {
    if (!module_available || address < 0x6A || address > 0x6F) {
      return i2c::ERROR_TIMEOUT;
    }
    call_count++;
    if (fail_next_write) {
      fail_next_write = false;
      return i2c::ERROR_TIMEOUT;
    }
    process_command(data, len);
    return i2c::ERROR_OK;
  }

  i2c::ErrorCode write_readv(uint8_t address, const uint8_t *prefix, size_t prefix_len,
                             uint8_t *data, size_t len) override {
    if (!module_available || address < 0x6A || address > 0x6F) {
      return i2c::ERROR_TIMEOUT;
    }
    call_count++;
    if (prefix_len == 0) {
      return i2c::ERROR_TIMEOUT;
    }
    serve_read(prefix[0], data, len);
    return i2c::ERROR_OK;
  }

  void complete_now(uint8_t new_state = ST_COMPLETE) {
    op_done++;
    state = new_state;
    error = ERR_NONE;
  }

 private:
  void process_command(const uint8_t *data, size_t len) {
    const uint8_t cmd = data[0];
    if (cmd == CMD_FILENAME) {
      size_t n = len > 1 ? len - 1 : 0;
      if (n > 0 && data[1 + n - 1] == 0) {
        n--;
      }
      if (n >= sizeof(filename)) {
        n = sizeof(filename) - 1;
      }
      if (n > 0) {
        memcpy(filename, data + 1, n);
      }
      filename[n] = '\0';
      return;
    }
    if (cmd == CMD_OPEN_WRITE) {
      file_len = 0;
      uncommitted = 0;
      read_pos = 0;
      tx_avail = 0;
      complete_now();
    } else if (cmd == CMD_OPEN_READ || cmd == CMD_OPEN_RDWR) {
      read_pos = 0;
      tx_avail = 0;
      complete_now();
    } else if (cmd == CMD_WRITE) {
      size_t n = len > 1 ? len - 1 : 0;
      for (size_t i = 0; i < n && file_len < static_cast<int>(sizeof(file_data)); i++) {
        file_data[file_len++] = data[1 + i];
      }
      uncommitted += static_cast<int>(n);
    } else if (cmd == CMD_APPEND_FILE) {
      size_t n = len > 1 ? len - 1 : 0;
      for (size_t i = 0; i < n && file_len < static_cast<int>(sizeof(file_data)); i++) {
        file_data[file_len++] = data[1 + i];
      }
      committed_result += static_cast<int>(n);
      result = static_cast<uint32_t>(committed_result);
      complete_now();
    } else if (cmd == CMD_CLOSE_FLUSH) {
      pending_final_result = static_cast<uint32_t>(committed_result + uncommitted);
      if (busy_polls_after_close > 0) {
        pending_polls = busy_polls_after_close;
        state = ST_BUSY_SD;
        error = ERR_NONE;
      } else {
        committed_result += uncommitted;
        uncommitted = 0;
        result = static_cast<uint32_t>(committed_result);
        complete_now();
      }
    } else if (cmd == CMD_FILE_EXISTS) {
      complete_now();
      result = 1;
    } else if (cmd == CMD_FILE_SIZE || cmd == CMD_FILE_SIZE64) {
      complete_now();
      result = static_cast<uint32_t>(file_len);
    } else if (cmd == CMD_FORMAT) {
      if (format_never_complete) {
        state = ST_BUSY_SD;
        error = ERR_NONE;
      } else {
        complete_now();
      }
    } else if (cmd == CMD_READ) {
      prime_read();
    } else if (cmd == CMD_TELL) {
      complete_now();
    } else if (cmd == CMD_SEEK) {
      read_pos = 0;
      complete_now();
    } else {
      complete_now();
    }
  }

  void prime_read() {
    int remaining = file_len - read_pos;
    if (remaining <= 0) {
      tx_avail = 0;
      state = ST_COMPLETE;
      return;
    }
    int block = remaining > 127 ? 127 : remaining;
    tx_avail = static_cast<uint16_t>(block);
  }

  void serve_read(uint8_t cmd, uint8_t *data, size_t len) {
    memset(data, 0, len);
    if (cmd == CMD_STATUS) {
      if (pending_polls > 0) {
        pending_polls--;
        if (pending_polls > 0) {
          state = ST_BUSY_SD;
          error = ERR_NONE;
        } else {
          committed_result = static_cast<int>(pending_final_result);
          uncommitted = 0;
          result = pending_final_result;
          complete_now();
        }
      } else if (stall_status) {
        state = ST_BUSY_SD;
        error = ERR_NONE;
      }
      uint8_t frame[12] = {};
      frame[0] = 2;
      frame[1] = state;
      frame[2] = op_done;
      frame[3] = error;
      put_le16(frame + 4, 128);
      put_le16(frame + 6, tx_avail);
      put_le32(frame + 8, result);
      size_t n = len < sizeof(frame) ? len : sizeof(frame);
      memcpy(data, frame, n);
    } else if (cmd == CMD_VERSION) {
      const char *banner = "v1.0.0 microSD Expansion";
      size_t n = strlen(banner);
      if (n > len) {
        n = len;
      }
      memcpy(data, banner, n);
    } else if (cmd == CMD_CAPABILITIES) {
      uint8_t frame[32] = {};
      frame[0] = 2;
      frame[1] = 1;
      frame[2] = 0;
      frame[3] = 0;
      put_le32(frame + 4, 0x09B0090C);
      put_le32(frame + 8, 0x00000590);
      put_le16(frame + 12, 259);
      put_le16(frame + 14, 128);
      put_le16(frame + 16, 128);
      frame[18] = 6;
      frame[19] = 1;
      frame[20] = 1;
      frame[21] = 0;
      frame[22] = 11;
      frame[23] = 1;
      frame[24] = 0x1F;
      frame[25] = 0x1D;
      frame[26] = 0x1D;
      frame[27] = 0x0D;
      frame[28] = 0x0F;
      frame[29] = 0x1F;
      put_le16(frame + 30, crc16_ccitt(frame, 30));
      size_t n = len < sizeof(frame) ? len : sizeof(frame);
      memcpy(data, frame, n);
    } else if (cmd == CMD_FILE_SIZE64) {
      uint64_t v = pending_polls > 0 ? pending_final_result : static_cast<uint64_t>(result);
      size_t n = len < 8 ? len : 8;
      for (size_t i = 0; i < n; i++) {
        data[i] = static_cast<uint8_t>((v >> (8 * i)) & 0xFF);
      }
    } else if (cmd == CMD_READ) {
      int avail = file_len - read_pos;
      if (avail < 0) {
        avail = 0;
      }
      if (tx_avail > 0 && avail > tx_avail) {
        avail = tx_avail;
      }
      size_t n = len < static_cast<size_t>(avail) ? len : static_cast<size_t>(avail);
      if (n > 0) {
        memcpy(data, file_data + read_pos, n);
      }
      read_pos += static_cast<int>(n);
      if (tx_avail >= n) {
        tx_avail = static_cast<uint16_t>(tx_avail - n);
      }
      if (tx_avail == 0) {
        if (read_pos >= file_len) {
          state = ST_COMPLETE;
        } else {
          int remaining = file_len - read_pos;
          tx_avail = static_cast<uint16_t>(remaining > 127 ? 127 : remaining);
        }
      }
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
    } else if (cmd == CMD_TEMP_READ) {
      put_le16(data, 300);
    } else if (cmd == CMD_MODULE_CLOCK) {
      put_le32(data, 16000000);
    }
  }
};

void configure_entities(I2CMicroSDExpansion &sd, sensor::Sensor *card_free, sensor::Sensor *card_capacity,
                        sensor::Sensor *card_used, sensor::Sensor *temperature, sensor::Sensor *module_clock,
                        sensor::Sensor *card_sck, binary_sensor::BinarySensor *present,
                        text_sensor::TextSensor *firmware, text_sensor::TextSensor *card_type,
                        text_sensor::TextSensor *volume, text_sensor::TextSensor *features) {
  sd.set_card_free_space_sensor(card_free);
  sd.set_card_capacity_sensor(card_capacity);
  sd.set_card_used_sensor(card_used);
  sd.set_temperature_sensor(temperature);
  sd.set_module_clock_sensor(module_clock);
  sd.set_card_sck_sensor(card_sck);
  sd.set_card_present_binary_sensor(present);
  sd.set_firmware_version_text_sensor(firmware);
  sd.set_card_type_text_sensor(card_type);
  sd.set_volume_name_text_sensor(volume);
  sd.set_features_text_sensor(features);
}

bool run_until_done(I2CMicroSDExpansion &sd, FakeBus &bus, int max_loops, bool check_budget) {
  for (int i = 0; i < max_loops; i++) {
    if (sd.operation_state() != OperationState::RUNNING) {
      return true;
    }
    int before = bus.call_count;
    sd.loop();
    if (check_budget && bus.call_count - before > 1) {
      return false;
    }
  }
  return sd.operation_state() != OperationState::RUNNING;
}

void test_missing_module_publishes_unknown() {
  g_ms = 1000;
  FakeBus bus;
  bus.module_available = false;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sensor::Sensor free_space, capacity, used, temperature, module_clock, sck;
  binary_sensor::BinarySensor present;
  present.state = true;
  text_sensor::TextSensor firmware, card_type, volume, features;
  firmware.state = "stale";
  features.state = "stale";
  configure_entities(sd, &free_space, &capacity, &used, &temperature, &module_clock, &sck, &present, &firmware,
                     &card_type, &volume, &features);
  sd.setup();
  assert(!sd.module_present());
  assert(std::isnan(free_space.state));
  assert(std::isnan(capacity.state));
  assert(std::isnan(used.state));
  assert(std::isnan(temperature.state));
  assert(std::isnan(module_clock.state));
  assert(std::isnan(sck.state));
  assert(!present.state);
  assert(firmware.state == "unknown");
  assert(card_type.state == "unknown");
  assert(volume.state == "unknown");
  assert(features.state == "unknown");
  int before = bus.call_count;
  sd.update();
  assert(bus.call_count == before);
}

void test_loop_step_budget_slow_card_write() {
  g_ms = 1000;
  FakeBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  assert(sd.module_present());
  int before = bus.call_count;
  sd.update();
  assert(bus.call_count == before);

  uint8_t data[600];
  for (size_t i = 0; i < sizeof(data); i++) {
    data[i] = static_cast<uint8_t>(i * 7 + 3);
  }
  bus.busy_polls_after_close = 40;
  assert(sd.submit_write_file("BIG.BIN", data, sizeof(data)));
  assert(sd.operation_busy());
  assert(sd.operation_state() == OperationState::RUNNING);
  before = bus.call_count;
  sd.update();
  assert(bus.call_count == before);
  assert(run_until_done(sd, bus, 500, true));
  assert(sd.operation_state() == OperationState::DONE);
  assert(!sd.operation_busy());
  const OperationResult &res = sd.last_operation();
  assert(res.kind == OperationKind::WRITE_FILE);
  assert(res.state == OperationState::DONE);
  assert(res.error == ERR_NONE);
  assert(res.bytes == sizeof(data));
  assert(bus.file_len == static_cast<int>(sizeof(data)));
  assert(memcmp(bus.file_data, data, sizeof(data)) == 0);
}

void test_nack_and_timeout_clear_busy() {
  g_ms = 1000;
  FakeBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  const uint8_t data[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
  bus.fail_next_write = true;
  assert(sd.submit_write_file("NACK.BIN", data, sizeof(data)));
  assert(run_until_done(sd, bus, 20, true));
  assert(sd.operation_state() == OperationState::ERROR);
  assert(sd.last_operation().error == ERR_CARD);
  assert(sd.last_error() == ERR_CARD);
  assert(!sd.operation_busy());

  bus.stall_status = true;
  assert(sd.submit_write_file("SLOW.BIN", data, sizeof(data)));
  for (int i = 0; i < 5; i++) {
    int calls = bus.call_count;
    sd.loop();
    assert(bus.call_count - calls <= 1);
  }
  assert(sd.operation_busy());
  g_ms += 31000;
  int calls = bus.call_count;
  sd.loop();
  assert(bus.call_count - calls <= 1);
  assert(sd.operation_state() == OperationState::ERROR);
  assert(sd.last_operation().error == ERR_CARD);
  assert(sd.last_error() == ERR_CARD);
  assert(!sd.operation_busy());

  bus.stall_status = false;
  assert(sd.submit_write_file("OK.BIN", data, 4));
  assert(run_until_done(sd, bus, 100, true));
  assert(sd.operation_state() == OperationState::DONE);
  assert(sd.last_operation().bytes == 4);
}

void test_busy_rejects_second_submit() {
  g_ms = 1000;
  FakeBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  const uint8_t first[8] = {9, 8, 7, 6, 5, 4, 3, 2};
  const uint8_t second[4] = {1, 1, 1, 1};
  bus.busy_polls_after_close = 100;
  assert(sd.submit_write_file("FIRST.BIN", first, sizeof(first)));
  for (int i = 0; i < 4; i++) {
    sd.loop();
  }
  assert(sd.operation_busy());
  assert(sd.operation_state() == OperationState::RUNNING);
  assert(!sd.submit_write_file("SECOND.BIN", second, sizeof(second)));
  assert(sd.last_error() == ERR_INVALID);
  assert(sd.last_operation().kind == OperationKind::WRITE_FILE);
  assert(sd.operation_state() == OperationState::RUNNING);
  assert(run_until_done(sd, bus, 300, true));
  assert(sd.operation_state() == OperationState::DONE);
  assert(sd.last_operation().bytes == sizeof(first));
  assert(bus.file_len == static_cast<int>(sizeof(first)));
  assert(memcmp(bus.file_data, first, sizeof(first)) == 0);
}

void test_format_timeout_budget() {
  g_ms = 1000;
  FakeBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  bus.format_never_complete = true;
  assert(sd.submit_format_card(0));
  for (int i = 0; i < 3; i++) {
    int before = bus.call_count;
    sd.loop();
    assert(bus.call_count - before <= 1);
  }
  assert(sd.operation_busy());
  g_ms += 300001;
  int before = bus.call_count;
  sd.loop();
  assert(bus.call_count - before <= 1);
  assert(sd.operation_state() == OperationState::ERROR);
  assert(sd.last_operation().kind == OperationKind::FORMAT_CARD);
  assert(sd.last_operation().error == ERR_CARD);
  assert(!sd.operation_busy());
}

void test_metadata_queries_refused_during_write_session() {
  g_ms = 1000;
  FakeBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  assert(sd.open_write("W.BIN"));
  const uint8_t data[4] = {'a', 'b', 'c', 'd'};
  assert(sd.write(data, sizeof(data)));
  int before = bus.call_count;
  bool exists = true;
  uint32_t size = 77;
  uint64_t size64 = 77;
  assert(!sd.file_exists("W.BIN", &exists));
  assert(sd.last_error() == ERR_INVALID);
  assert(!sd.file_size("W.BIN", &size));
  assert(sd.last_error() == ERR_INVALID);
  assert(!sd.file_size64("W.BIN", &size64));
  assert(sd.last_error() == ERR_INVALID);
  assert(bus.call_count == before);
  assert(sd.close());
  assert(sd.open_read("W.BIN"));
  before = bus.call_count;
  assert(sd.file_exists("W.BIN", &exists));
  assert(exists);
  assert(bus.call_count > before);
  assert(sd.close());
}

void test_operation_read_data_is_bounded() {
  g_ms = 1000;
  FakeBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  uint8_t oversize[kQueuedPayloadBytes + 1] = {};
  assert(!sd.submit_write_file("OVER.BIN", oversize, sizeof(oversize)));
  assert(sd.last_error() == ERR_OVERFLOW);
  assert(!sd.submit_read_file("OVER.BIN", kQueuedPayloadBytes + 1));
  assert(sd.last_error() == ERR_OVERFLOW);
  assert(sd.operation_state() == OperationState::IDLE);

  bus.file_len = 1500;
  for (int i = 0; i < bus.file_len; i++) {
    bus.file_data[i] = static_cast<uint8_t>((i * 13) & 0xFF);
  }
  assert(sd.submit_read_file("READ.BIN", kQueuedPayloadBytes));
  assert(sd.operation_busy());
  assert(run_until_done(sd, bus, 2000, true));
  assert(sd.operation_state() == OperationState::DONE);
  const OperationResult &res = sd.last_operation();
  assert(res.kind == OperationKind::READ_FILE);
  assert(res.bytes == kQueuedPayloadBytes);
  assert(sd.operation_data_size() == kQueuedPayloadBytes);
  assert(memcmp(sd.operation_data(), bus.file_data, kQueuedPayloadBytes) == 0);
  assert(!sd.operation_busy());
}

}  // namespace

int main() {
  test_missing_module_publishes_unknown();
  test_loop_step_budget_slow_card_write();
  test_nack_and_timeout_clear_busy();
  test_busy_rejects_second_submit();
  test_format_timeout_budget();
  test_metadata_queries_refused_during_write_session();
  test_operation_read_data_is_bounded();
  std::puts("ESPHome host tests: 7 passed");
  return 0;
}
