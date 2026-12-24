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
#include "conformance_vectors.h"
#include "fake_module.h"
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

  // ESPHome's I2C bus buffer is 128 bytes per transaction. A write carries
  // command plus data and a read sends the command as the write prefix, so
  // both reject a transaction larger than the buffer.
  static constexpr size_t kI2cBufferBytes = 128;

  i2c::ErrorCode write(uint8_t address, const uint8_t *data, size_t len) override {
    if (!module_available || address < 0x6A || address > 0x6F) {
      return i2c::ERROR_TIMEOUT;
    }
    if (len > kI2cBufferBytes) {
      return i2c::ERROR_UNKNOWN;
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
    if (prefix_len + len > kI2cBufferBytes) {
      return i2c::ERROR_UNKNOWN;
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
        tx_avail = 0;
      } else {
        committed_result += uncommitted;
        uncommitted = 0;
        result = static_cast<uint32_t>(committed_result);
        complete_now();
        // Firmware refreshStatus lets leftover staged read bytes keep the
        // state at TX_READY after the close op advanced opDone.
        if (tx_avail > 0) {
          state = ST_TX_READY;
        }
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
    op_done++;
    error = ERR_NONE;
    if (remaining <= 0) {
      tx_avail = 0;
      state = ST_COMPLETE;
      return;
    }
    // The module reports the remaining bytes and caps one drain by the
    // capability block, not by the host bus buffer. OP_READ advances opDone
    // and publishes TX_READY.
    tx_avail = static_cast<uint16_t>(remaining);
    state = ST_TX_READY;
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
      put_le16(frame + 14, 260);
      put_le16(frame + 16, 256);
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
      if (tx_avail == 0 && read_pos >= file_len) {
        state = ST_COMPLETE;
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

void test_large_blocking_and_handle_reads() {
  g_ms = 1000;
  FakeBus bus;
  bus.file_len = 300;
  for (int i = 0; i < bus.file_len; i++) {
    bus.file_data[i] = static_cast<uint8_t>((i * 7 + 3) & 0xFF);
  }
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  uint8_t out[300] = {};
  size_t got = 0;
  assert(sd.read_file("BIG.BIN", out, sizeof(out), &got));
  assert(got == sizeof(out));
  assert(memcmp(out, bus.file_data, sizeof(out)) == 0);
  uint8_t part[100] = {};
  got = 0;
  assert(sd.read_file("BIG.BIN", part, sizeof(part), &got));
  assert(got == sizeof(part));
  assert(memcmp(part, bus.file_data, sizeof(part)) == 0);
  assert(sd.open_read("BIG.BIN"));
  uint8_t handle_out[300] = {};
  got = 0;
  assert(sd.read(handle_out, sizeof(handle_out), &got));
  assert(got == sizeof(handle_out));
  assert(memcmp(handle_out, bus.file_data, sizeof(handle_out)) == 0);
  assert(sd.close());
  assert(sd.open_read("BIG.BIN"));
  uint8_t handle_part[100] = {};
  got = 0;
  assert(sd.read(handle_part, sizeof(handle_part), &got));
  assert(got == sizeof(handle_part));
  assert(memcmp(handle_part, bus.file_data, sizeof(handle_part)) == 0);
  assert(sd.close());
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

void test_write_then_read_query_guard() {
  g_ms = 1000;
  FakeBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  uint8_t seed[16];
  memset(seed, 'S', sizeof(seed));
  assert(sd.write_file("RW.TXT", seed, sizeof(seed)));
  assert(sd.open_read_write("RW.TXT"));
  uint8_t payload[100];
  memset(payload, 'W', sizeof(payload));
  assert(sd.write(payload, sizeof(payload)));
  assert(sd.seek(0, SEEK_ORIGIN_START));
  uint8_t head[8] = {};
  size_t read_len = 0;
  assert(sd.read(head, sizeof(head), &read_len));
  assert(read_len == 8);
  int before = bus.call_count;
  bool exists = true;
  uint32_t size = 77;
  uint64_t size64 = 77;
  assert(!sd.file_exists("OTHER.BIN", &exists));
  assert(!exists);
  assert(sd.last_error() == ERR_INVALID);
  assert(!sd.file_size("OTHER.BIN", &size));
  assert(sd.last_error() == ERR_INVALID);
  assert(!sd.file_size64("OTHER.BIN", &size64));
  assert(sd.last_error() == ERR_INVALID);
  assert(bus.call_count == before);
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

bool finish_scripted_job(I2CMicroSDExpansion &sd, test::ScriptedBus &bus, int max_loops = 500) {
  for (int i = 0; i < max_loops; i++) {
    if (sd.operation_state() != OperationState::RUNNING &&
        sd.operation_state() != OperationState::CANCEL_PENDING) {
      return true;
    }
    int before = bus.call_count;
    sd.loop();
    if (bus.call_count - before > 1) {
      return false;
    }
  }
  return sd.operation_state() != OperationState::RUNNING &&
         sd.operation_state() != OperationState::CANCEL_PENDING;
}

void read_back(I2CMicroSDExpansion &sd, const char *path, const char *expected) {
  uint8_t buffer[64] = {};
  size_t got = 0;
  assert(sd.read_file(path, buffer, sizeof(buffer), &got));
  assert(got == strlen(expected));
  assert(memcmp(buffer, expected, got) == 0);
}

void test_scenario_status_failed_short() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  assert(sd.module_present());
  bus.active(0x6E).fail_status_reads = 1;
  bool exists = true;
  assert(!sd.file_exists("/x", &exists));
  assert(!exists);
  assert(sd.last_error() == ERR_INVALID);
  assert(sd.file_exists("/X.TXT", &exists));
  assert(!exists);
  assert(sd.last_error() == ERR_NONE);

  const uint8_t data[2] = {'A', 'B'};
  assert(sd.submit_write_file("/P.TXT", data, sizeof(data)));
  bus.active(0x6E).fail_status_reads = 1;
  sd.loop();
  assert(sd.operation_state() == OperationState::ERROR);
  assert(!sd.operation_busy());
  assert(sd.last_error() == ERR_CARD);
  assert(sd.submit_write_file("/P.TXT", data, sizeof(data)));
  assert(finish_scripted_job(sd, bus));
  assert(sd.operation_state() == OperationState::DONE);
}

void test_scenario_nack_during_write() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  bus.active(0x6E).nack_write_once = true;
  const uint8_t data[4] = {'A', 'B', 'C', 'D'};
  assert(sd.submit_write_file("/N.TXT", data, sizeof(data)));
  assert(finish_scripted_job(sd, bus));
  assert(sd.operation_state() == OperationState::DONE);
  assert(sd.last_operation().bytes == sizeof(data));
  read_back(sd, "/N.TXT", "ABCD");
}

void test_scenario_interrupted_append() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  bus.active(0x6E).append_fail_at_call = 2;
  assert(sd.append_file("/A.TXT", reinterpret_cast<const uint8_t *>("AAAA"), 4));
  assert(!sd.append_file("/A.TXT", reinterpret_cast<const uint8_t *>("BBBB"), 4));
  assert(sd.last_error() != ERR_NONE);
  read_back(sd, "/A.TXT", "AAAA");
  assert(sd.append_file("/A.TXT", reinterpret_cast<const uint8_t *>("CCCC"), 4));
  read_back(sd, "/A.TXT", "AAAACCCC");
}

void test_scenario_repeated_close_sync() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  assert(sd.open_write("/REP.TXT"));
  assert(sd.write(reinterpret_cast<const uint8_t *>("data"), 4));
  assert(sd.close());
  int before = bus.call_count;
  assert(sd.close());
  assert(bus.call_count == before);
  assert(sd.open_read("/REP.TXT"));
  uint8_t out[8] = {};
  size_t got = 0;
  assert(sd.read(out, 4, &got));
  assert(got == 4);
  assert(memcmp(out, "data", 4) == 0);
  assert(sd.close());
  before = bus.call_count;
  assert(sd.close());
  assert(bus.call_count == before);
}

void test_scenario_seek_eof_read() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  assert(sd.write_file("/EOF.TXT", reinterpret_cast<const uint8_t *>("ABCDEF"), 6));
  assert(sd.open_read("/EOF.TXT"));
  assert(sd.seek(100, SEEK_ORIGIN_START));
  uint8_t out[4] = {0xAA, 0xAA, 0xAA, 0xAA};
  size_t got = 99;
  assert(sd.read(out, sizeof(out), &got));
  assert(got == 0);
  assert(sd.last_error() == ERR_NONE);
  assert(sd.close());
}

void test_scenario_mixed_read_write() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  assert(sd.write_file("/MIX.TXT", reinterpret_cast<const uint8_t *>("0123456789"), 10));
  assert(sd.open_read_write("/MIX.TXT"));
  assert(sd.seek(4, SEEK_ORIGIN_START));
  assert(sd.write(reinterpret_cast<const uint8_t *>("XX"), 2));
  assert(sd.close());
  read_back(sd, "/MIX.TXT", "0123XX6789");
}

void test_scenario_capability_reserved() {
  g_ms = 1000;
  {
    test::ScriptedBus bus;
    bus.active(0x6E).caps_crc_bad = true;
    I2CMicroSDExpansion sd;
    sd.set_i2c_bus(&bus);
    text_sensor::TextSensor feature_sensor;
    sd.set_features_text_sensor(&feature_sensor);
    sd.setup();
    assert(sd.module_present());
    assert(!sd.capabilities().valid);
    assert(sd.capabilities().max_rx_block == 64);
    assert(feature_sensor.state == "unknown");
  }
  {
    test::ScriptedBus bus;
    bus.active(0x6E).features_a = 0x80000000UL;
    bus.active(0x6E).features_b = 0xFFFF0000UL;
    I2CMicroSDExpansion sd;
    sd.set_i2c_bus(&bus);
    text_sensor::TextSensor feature_sensor;
    sd.set_features_text_sensor(&feature_sensor);
    sd.setup();
    assert(sd.capabilities().valid);
    assert(feature_sensor.state == "baseline");
  }
  {
    test::ScriptedBus bus;
    bus.active(0x6E).caps_ready = false;
    I2CMicroSDExpansion sd;
    sd.set_i2c_bus(&bus);
    sd.setup();
    assert(sd.module_present());
    assert(!sd.capabilities().valid);
  }
}

void test_scenario_reboot_pending() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  binary_sensor::BinarySensor present;
  text_sensor::TextSensor firmware;
  sensor::Sensor capacity;
  present.state = true;
  firmware.state = "v1.0.0";
  capacity.state = 1234.0f;
  sd.set_card_present_binary_sensor(&present);
  sd.set_firmware_version_text_sensor(&firmware);
  sd.set_card_capacity_sensor(&capacity);
  sd.set_i2c_bus(&bus);
  sd.setup();
  assert(sd.capabilities().valid);
  uint8_t data[8] = {};
  assert(sd.submit_write_file("/R.TXT", data, sizeof(data)));
  assert(sd.operation_busy());
  sd.loop();
  assert(sd.operation_busy());
  assert(sd.reboot());
  assert(!sd.operation_busy());
  assert(sd.operation_state() == OperationState::IDLE);
  assert(!sd.capabilities().valid);
  assert(!sd.module_present());
  assert(!present.state);
  assert(firmware.state == "unknown");
  assert(std::isnan(capacity.state));
  sd.update();
  sd.loop();
  assert(sd.module_present());
  assert(sd.capabilities().valid);
}

void test_scenario_pending_query_refusal() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  const uint8_t data[4] = {1, 2, 3, 4};
  assert(sd.submit_write_file("/P.TXT", data, sizeof(data)));
  assert(sd.operation_busy());
  int before = bus.call_count;
  bool flag = true;
  uint32_t size = 1;
  uint64_t size64 = 1;
  uint64_t cursor = 1;
  uint8_t byte = 0;
  size_t got = 1;
  assert(!sd.file_exists("/x", &flag));
  assert(!flag);
  assert(sd.last_error() == ERR_INVALID);
  assert(!sd.file_size("/x", &size));
  assert(size == 0);
  assert(sd.last_error() == ERR_INVALID);
  assert(!sd.file_size64("/x", &size64));
  assert(size64 == 0);
  assert(sd.last_error() == ERR_INVALID);
  assert(!sd.open_read("/x"));
  assert(sd.last_error() == ERR_INVALID);
  assert(!sd.open_write("/x"));
  assert(sd.last_error() == ERR_INVALID);
  assert(!sd.open_read_write("/x"));
  assert(sd.last_error() == ERR_INVALID);
  assert(!sd.seek(0));
  assert(sd.last_error() == ERR_INVALID);
  assert(!sd.tell(&cursor));
  assert(sd.last_error() == ERR_INVALID);
  assert(!sd.format_card(0));
  assert(sd.last_error() == ERR_INVALID);
  assert(!sd.close());
  assert(sd.last_error() == ERR_INVALID);
  assert(!sd.make_dir("/DIR"));
  assert(sd.last_error() == ERR_INVALID);
  assert(!sd.remove_file("/x"));
  assert(sd.last_error() == ERR_INVALID);
  assert(!sd.remove_dir("/DIR"));
  assert(sd.last_error() == ERR_INVALID);
  assert(!sd.read(&byte, 1, &got));
  assert(got == 0);
  assert(sd.last_error() == ERR_INVALID);
  assert(!sd.write(&byte, 1));
  assert(sd.last_error() == ERR_INVALID);
  assert(!sd.write_file("/x", &byte, 1));
  assert(sd.last_error() == ERR_INVALID);
  assert(!sd.append_file("/x", &byte, 1));
  assert(sd.last_error() == ERR_INVALID);
  assert(!sd.read_file("/x", &byte, 1, &got));
  assert(got == 0);
  assert(sd.last_error() == ERR_INVALID);
  assert(!sd.submit_append_file("/x", &byte, 1));
  assert(sd.last_error() == ERR_INVALID);
  assert(!sd.submit_read_file("/x", 1));
  assert(sd.last_error() == ERR_INVALID);
  assert(!sd.submit_format_card(0));
  assert(sd.last_error() == ERR_INVALID);
  assert(bus.call_count == before);
  sd.cancel_operation();
  assert(sd.operation_state() == OperationState::CANCELLED);
  assert(!sd.operation_busy());
  assert(sd.open_write("/P.TXT"));
  assert(sd.close());
}

void test_scenario_mode_switch() {
  g_ms = 1000;
  test::ScriptedBus bus;
  bus.active(0x6E).storage_mode = 1;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  assert(sd.capabilities().valid);
  assert(sd.capabilities().storage_mode == 1);
  int before = bus.call_count;
  assert(!sd.open_write("/RAW.TXT"));
  assert(sd.last_error() == ERR_WRONG_MODE);
  assert(!sd.write_file("/RAW.TXT", reinterpret_cast<const uint8_t *>("x"), 1));
  assert(sd.last_error() == ERR_WRONG_MODE);
  assert(!sd.file_exists("/RAW.TXT", nullptr));
  assert(sd.last_error() == ERR_WRONG_MODE);
  bool exists = true;
  assert(!sd.file_exists("/RAW.TXT", &exists));
  assert(sd.last_error() == ERR_WRONG_MODE);
  assert(bus.call_count == before);
}

void test_scenario_multiple_addresses() {
  g_ms = 1000;
  test::ScriptedBus bus;
  bus.device(0x6F).present = true;
  I2CMicroSDExpansion a;
  I2CMicroSDExpansion b;
  a.set_i2c_bus(&bus);
  a.set_address(0x6E);
  b.set_i2c_bus(&bus);
  b.set_address(0x6F);
  a.setup();
  b.setup();
  assert(a.module_address() == 0x6E);
  assert(b.module_address() == 0x6F);
  assert(a.open_write("/A.TXT"));
  assert(b.open_write("/B.TXT"));
  assert(a.write(reinterpret_cast<const uint8_t *>("aa"), 2));
  assert(b.write(reinterpret_cast<const uint8_t *>("bbb"), 3));
  assert(a.close());
  assert(b.write(reinterpret_cast<const uint8_t *>("!"), 1));
  assert(b.close());
  read_back(a, "/A.TXT", "aa");
  read_back(b, "/B.TXT", "bbb!");
}

void test_scenario_timeout_retry() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  bus.active(0x6E).stall_status = true;
  const uint8_t data[2] = {'o', 'k'};
  assert(!sd.write_file("/T.TXT", data, sizeof(data)));
  assert(sd.last_error() == ERR_CARD);
  bus.active(0x6E).stall_status = false;
  assert(sd.write_file("/T.TXT", data, sizeof(data)));
  read_back(sd, "/T.TXT", "ok");
}

void test_scenario_malformed_stream() {
  g_ms = 1000;
  test::ScriptedBus bus;
  bus.active(0x6E).caps_crc_bad = true;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  assert(sd.module_present());
  assert(!sd.capabilities().valid);
  bus.active(0x6E).caps_crc_bad = false;
  bus.active(0x6E).caps_bad_rev = false;
  I2CMicroSDExpansion sd2;
  sd2.set_i2c_bus(&bus);
  sd2.setup();
  assert(sd2.capabilities().valid);
  bus.active(0x6E).fail_read_cmd = CMD_MODULE_CLOCK;
  uint32_t hz = 99;
  assert(!sd2.module_clock_hz(&hz));
  assert(hz == 0);
  assert(sd2.last_error() == ERR_INVALID);
  assert(sd2.module_clock_hz(&hz));
  assert(hz == 16000000);
  assert(sd2.last_error() == ERR_NONE);
}

void test_scenario_unexpected_bus_response() {
  g_ms = 1000;
  {
    test::ScriptedBus bus;
    bus.active(0x6E).wrong_rev = true;
    I2CMicroSDExpansion sd;
    sd.set_i2c_bus(&bus);
    sd.setup();
    assert(!sd.module_present());
    assert(sd.module_address() == 0);
    assert(!sd.capabilities().valid);
  }
  {
    test::ScriptedBus bus;
    bus.active(0x6E).bad_banner = true;
    I2CMicroSDExpansion sd;
    sd.set_i2c_bus(&bus);
    sd.setup();
    assert(!sd.module_present());
  }
  {
    test::ScriptedBus bus;
    bus.active(0x6E).wrong_rev = true;
    bus.device(0x6F).present = true;
    I2CMicroSDExpansion sd;
    sd.set_i2c_bus(&bus);
    sd.setup();
    assert(sd.module_present());
    assert(sd.module_address() == 0x6F);
  }
}

void test_scenario_metadata_query_guard() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  assert(sd.write_file("/M.TXT", reinterpret_cast<const uint8_t *>("01234567"), 8));
  assert(sd.open_read_write("/M.TXT"));
  int before = bus.call_count;
  bool exists = true;
  uint32_t size = 1;
  uint64_t size64 = 1;
  assert(!sd.file_exists("/M.TXT", &exists));
  assert(!exists);
  assert(sd.last_error() == ERR_INVALID);
  assert(!sd.file_size("/M.TXT", &size));
  assert(size == 0);
  assert(sd.last_error() == ERR_INVALID);
  assert(!sd.file_size64("/M.TXT", &size64));
  assert(size64 == 0);
  assert(sd.last_error() == ERR_INVALID);
  assert(bus.call_count == before);
  assert(sd.write(reinterpret_cast<const uint8_t *>("XX"), 2));
  assert(sd.close());
  assert(sd.open_read("/M.TXT"));
  uint8_t out[8] = {};
  size_t got = 0;
  assert(sd.read(out, 4, &got));
  assert(got == 4);
  assert(memcmp(out, "XX23", 4) == 0);
  before = bus.call_count;
  assert(sd.file_exists("/M.TXT", &exists));
  assert(exists);
  assert(bus.call_count > before);
  bus.active(0x6E).fail_status_reads = 1;
  exists = true;
  assert(!sd.file_exists("/M.TXT", &exists));
  assert(!exists);
  assert(sd.last_error() == ERR_INVALID);
  uint8_t rest[4] = {};
  assert(sd.read(rest, 4, &got));
  assert(got == 4);
  assert(memcmp(rest, "4567", 4) == 0);
  assert(sd.close());
}

void test_scenario_zero_write_sync() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  assert(sd.open_write("/Z.TXT"));
  assert(!sd.seek(0, 1));
  assert(sd.last_error() == ERR_INVALID);
  int before = bus.call_count;
  assert(sd.close());
  assert(bus.call_count > before);
  assert(bus.active(0x6E).files["/Z.TXT"].empty());
  before = bus.call_count;
  assert(sd.close());
  assert(bus.call_count == before);
}

void test_scenario_opdone_wrap() {
  g_ms = 1000;
  test::ScriptedBus bus;
  bus.active(0x6E).op_done = 255;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  const uint8_t data[2] = {'o', 'k'};
  assert(sd.write_file("/W.TXT", data, sizeof(data)));
  bus.active(0x6E).op_done = 0;
  bus.active(0x6E).idle_without_advance = true;
  assert(!sd.write_file("/IDLE.TXT", data, sizeof(data)));
  assert(sd.last_error() == ERR_CARD);
  assert(sd.write_file("/IDLE.TXT", data, sizeof(data)));
  read_back(sd, "/IDLE.TXT", "ok");
}

void test_scenario_queue_full_overflow() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  assert(sd.write_file("/Q.TXT", reinterpret_cast<const uint8_t *>("data"), 4));
  uint64_t size = 99;
  bus.active(0x6E).status_error_latch = ERR_QUEUE;
  assert(!sd.file_size64("/Q.TXT", &size));
  assert(size == 0);
  assert(sd.last_error() == ERR_QUEUE);
  bus.active(0x6E).status_error_latch = ERR_OVERFLOW;
  size = 99;
  assert(!sd.file_size64("/Q.TXT", &size));
  assert(size == 0);
  assert(sd.last_error() == ERR_OVERFLOW);
  assert(sd.file_size64("/Q.TXT", &size));
  assert(size == 4);
  read_back(sd, "/Q.TXT", "data");
}

void test_scenario_interrupted_streaming_write() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  assert(sd.open_write("/IS.TXT"));
  bus.active(0x6E).inject_error_after_stage = 6;
  assert(sd.write(reinterpret_cast<const uint8_t *>("FIRST-"), 6));
  assert(!sd.write(reinterpret_cast<const uint8_t *>("SECOND"), 6));
  assert(sd.last_error() == ERR_CARD);
  assert(sd.close());
  read_back(sd, "/IS.TXT", "FIRST-");
  assert(sd.write_file("/IS.TXT", reinterpret_cast<const uint8_t *>("retry"), 5));
  read_back(sd, "/IS.TXT", "retry");
}

void test_scenario_read_prefetch_seek() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  assert(sd.write_file("/PREF.TXT", reinterpret_cast<const uint8_t *>("0123456789ABCDEF"), 16));
  assert(sd.open_read("/PREF.TXT"));
  assert(sd.seek(4, SEEK_ORIGIN_START));
  uint64_t cursor = 0;
  assert(sd.tell(&cursor));
  assert(cursor == 4);
  uint8_t out[32] = {};
  size_t got = 0;
  assert(sd.read(out, 4, &got));
  assert(got == 4);
  assert(memcmp(out, "4567", 4) == 0);
  assert(sd.tell(&cursor));
  assert(cursor == 12);
  uint8_t rest[64] = {};
  assert(sd.read(rest, sizeof(rest), &got));
  assert(got == 8);
  assert(memcmp(rest, "89ABCDEF", 8) == 0);
  assert(sd.seek(2, SEEK_ORIGIN_START));
  assert(sd.tell(&cursor));
  assert(cursor == 2);
  assert(sd.read(out, 4, &got));
  assert(got == 4);
  assert(memcmp(out, "2345", 4) == 0);
  assert(sd.tell(&cursor));
  assert(cursor == 10);
  assert(sd.close());
}

void test_scenario_stale_capability_cache() {
  g_ms = 1000;
  test::ScriptedBus bus;
  bus.active(0x6E).features_a = 0;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  assert(sd.capabilities().valid);
  int before = bus.call_count;
  uint64_t size = 99;
  assert(!sd.file_size64("/S.TXT", &size));
  assert(size == 0);
  assert(sd.last_error() == ERR_UNSUPPORTED);
  assert(bus.call_count == before);
  assert(sd.reboot());
  assert(!sd.capabilities().valid);
  bus.active(0x6E).features_a = 0x09B0090CUL;
  bus.active(0x6E).caps_crc_bad = true;
  sd.setup();
  assert(!sd.capabilities().valid);
  assert(sd.reboot());
  bus.active(0x6E).caps_crc_bad = false;
  sd.setup();
  assert(sd.capabilities().valid);
  assert(sd.file_size64("/S.TXT", &size));
  assert(sd.open_write("/S.TXT"));
  assert(sd.seek(0, SEEK_ORIGIN_START));
  assert(sd.close());
}

void test_scenario_one_open_file() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  assert(sd.open_write("/ONE.TXT"));
  int before = bus.call_count;
  assert(!sd.make_dir("/DIR"));
  assert(sd.last_error() == ERR_INVALID);
  assert(bus.call_count == before);
  assert(sd.close());
  assert(sd.open_write("/ONE.TXT"));
  assert(sd.close());

  const uint8_t data[4] = {1, 2, 3, 4};
  assert(sd.submit_write_file("/P1.TXT", data, sizeof(data)));
  before = bus.call_count;
  assert(!sd.open_write("/P2.TXT"));
  assert(sd.last_error() == ERR_INVALID);
  assert(!sd.submit_write_file("/P2.TXT", data, sizeof(data)));
  assert(sd.last_error() == ERR_INVALID);
  assert(bus.call_count == before);
  assert(finish_scripted_job(sd, bus));
  assert(sd.operation_state() == OperationState::DONE);
  assert(sd.open_write("/P2.TXT"));
  assert(sd.close());
}

void test_scenario_write_then_read_guard() {
  test_write_then_read_query_guard();
}

void test_cancel_before_first_loop() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  const uint8_t data[4] = {'a', 'b', 'c', 'd'};
  assert(sd.submit_write_file("/X.BIN", data, sizeof(data)));
  int before = bus.call_count;
  sd.cancel_operation();
  assert(sd.operation_state() == OperationState::CANCELLED);
  assert(!sd.operation_busy());
  assert(bus.call_count == before);
  const OperationResult &res = sd.last_operation();
  assert(res.kind == OperationKind::WRITE_FILE);
  assert(res.state == OperationState::CANCELLED);
  assert(res.error == ERR_NONE);
  assert(res.bytes == 0);
  assert(!res.remote_started);
  assert(res.durability == OperationDurability::NOT_APPLICABLE);
  sd.cancel_operation();
  assert(sd.operation_state() == OperationState::CANCELLED);
  assert(bus.call_count == before);
  assert(sd.submit_write_file("/NEXT.BIN", data, sizeof(data)));
  assert(finish_scripted_job(sd, bus));
  assert(sd.operation_state() == OperationState::DONE);
  assert(bus.active(0x6E).files["/NEXT.BIN"].size() == sizeof(data));
}

void test_cancel_after_open_write_before_payload() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  const uint8_t data[8] = {1, 2, 3, 4, 5, 6, 7, 8};
  bus.active(0x6E).completion_delay_polls = 2;
  assert(sd.submit_write_file("/W.BIN", data, sizeof(data)));
  sd.loop();
  sd.loop();
  assert(bus.active(0x6E).pending_command == CMD_OPEN_WRITE);
  assert(bus.active(0x6E).file_open);
  sd.cancel_operation();
  assert(sd.operation_state() == OperationState::CANCEL_PENDING);
  assert(sd.operation_busy());
  int before = bus.call_count;
  assert(!sd.submit_write_file("/OTHER.BIN", data, sizeof(data)));
  assert(sd.last_error() == ERR_INVALID);
  assert(bus.call_count == before);
  sd.cancel_operation();
  assert(sd.operation_state() == OperationState::CANCEL_PENDING);
  assert(finish_scripted_job(sd, bus));
  assert(sd.operation_state() == OperationState::CANCELLED);
  assert(!sd.operation_busy());
  assert(bus.active(0x6E).pending_command == 0);
  assert(!bus.active(0x6E).file_open);
  assert(bus.active(0x6E).files["/W.BIN"].empty());
  const OperationResult &res = sd.last_operation();
  assert(res.kind == OperationKind::WRITE_FILE);
  assert(res.state == OperationState::CANCELLED);
  assert(res.bytes == 0);
  assert(res.durability == OperationDurability::KNOWN);
  assert(res.remote_started);
  assert(sd.submit_write_file("/NEXT.BIN", data, sizeof(data)));
  assert(finish_scripted_job(sd, bus));
  assert(sd.operation_state() == OperationState::DONE);
}

void test_cancel_during_write_after_chunk() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  uint8_t data[200];
  for (size_t i = 0; i < sizeof(data); ++i) {
    data[i] = static_cast<uint8_t>(i + 3);
  }
  assert(sd.submit_write_file("/W.BIN", data, sizeof(data)));
  for (int i = 0; i < 4; ++i) {
    sd.loop();
  }
  assert(bus.active(0x6E).stage.size() == 127);
  sd.cancel_operation();
  assert(sd.operation_state() == OperationState::CANCEL_PENDING);
  assert(finish_scripted_job(sd, bus));
  assert(sd.operation_state() == OperationState::CANCELLED);
  assert(!bus.active(0x6E).file_open);
  assert(bus.active(0x6E).files["/W.BIN"].size() == 127);
  assert(memcmp(bus.active(0x6E).files["/W.BIN"].data(), data, 127) == 0);
  const OperationResult &res = sd.last_operation();
  assert(res.kind == OperationKind::WRITE_FILE);
  assert(res.bytes == 127);
  assert(res.error == ERR_NONE);
  assert(res.durability == OperationDurability::KNOWN);
  assert(res.remote_started);
  assert(sd.submit_write_file("/NEXT.BIN", data, sizeof(data)));
  assert(finish_scripted_job(sd, bus));
  assert(sd.operation_state() == OperationState::DONE);
}

void test_cancel_append_between_chunks() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  uint8_t data[300];
  for (size_t i = 0; i < sizeof(data); ++i) {
    data[i] = static_cast<uint8_t>(i * 5 + 1);
  }
  assert(sd.submit_append_file("/A.BIN", data, sizeof(data)));
  for (int i = 0; i < 4; ++i) {
    sd.loop();
  }
  assert(bus.active(0x6E).files["/A.BIN"].size() == 127);
  assert(sd.last_operation().bytes == 127);
  int before = bus.call_count;
  sd.cancel_operation();
  assert(sd.operation_state() == OperationState::CANCELLED);
  assert(!sd.operation_busy());
  assert(bus.call_count == before);
  const OperationResult &res = sd.last_operation();
  assert(res.kind == OperationKind::APPEND_FILE);
  assert(res.bytes == 127);
  assert(res.error == ERR_NONE);
  assert(res.durability == OperationDurability::KNOWN);
  assert(res.remote_started);
  assert(bus.active(0x6E).files["/A.BIN"].size() == 127);
  assert(memcmp(bus.active(0x6E).files["/A.BIN"].data(), data, 127) == 0);
  assert(sd.submit_append_file("/A.BIN", data, 4));
  assert(finish_scripted_job(sd, bus));
  assert(sd.operation_state() == OperationState::DONE);
  assert(bus.active(0x6E).files["/A.BIN"].size() == 131);
}

void test_cancel_append_in_flight() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  uint8_t data[200];
  for (size_t i = 0; i < sizeof(data); ++i) {
    data[i] = static_cast<uint8_t>(i + 9);
  }
  bus.active(0x6E).completion_delay_polls = 2;
  assert(sd.submit_append_file("/A.BIN", data, sizeof(data)));
  sd.loop();
  sd.loop();
  sd.loop();
  assert(bus.active(0x6E).pending_command == CMD_APPEND_FILE);
  assert(bus.active(0x6E).files["/A.BIN"].size() == 127);
  sd.cancel_operation();
  assert(sd.operation_state() == OperationState::CANCEL_PENDING);
  assert(sd.operation_busy());
  assert(finish_scripted_job(sd, bus));
  assert(sd.operation_state() == OperationState::CANCELLED);
  assert(bus.active(0x6E).pending_command == 0);
  const OperationResult &res = sd.last_operation();
  assert(res.kind == OperationKind::APPEND_FILE);
  assert(res.bytes == 127);
  assert(res.error == ERR_NONE);
  assert(res.durability == OperationDurability::KNOWN);
  assert(res.remote_started);
  assert(bus.active(0x6E).files["/A.BIN"].size() == 127);
  assert(sd.submit_write_file("/NEXT.BIN", data, sizeof(data)));
  assert(finish_scripted_job(sd, bus));
  assert(sd.operation_state() == OperationState::DONE);
}

void test_cancel_read_after_open_and_after_data() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  std::vector<uint8_t> content = {'0', '1', '2', '3', '4', '5',
                                  '6', '7', '8', '9', 'A', 'B'};
  bus.active(0x6E).files["/R.BIN"] = content;

  assert(sd.submit_read_file("/R.BIN", 8));
  sd.loop();
  sd.loop();
  assert(bus.active(0x6E).file_open);
  sd.cancel_operation();
  assert(sd.operation_state() == OperationState::CANCEL_PENDING);
  assert(finish_scripted_job(sd, bus));
  assert(sd.operation_state() == OperationState::CANCELLED);
  assert(!bus.active(0x6E).file_open);
  OperationResult res = sd.last_operation();
  assert(res.kind == OperationKind::READ_FILE);
  assert(res.bytes == 0);
  assert(res.durability == OperationDurability::NOT_APPLICABLE);
  assert(res.remote_started);

  assert(sd.submit_read_file("/R.BIN", 8));
  for (int i = 0; i < 7; ++i) {
    sd.loop();
  }
  assert(sd.operation_state() == OperationState::RUNNING);
  assert(sd.last_operation().bytes == 4);
  sd.cancel_operation();
  assert(sd.operation_state() == OperationState::CANCEL_PENDING);
  assert(finish_scripted_job(sd, bus));
  assert(sd.operation_state() == OperationState::CANCELLED);
  assert(!bus.active(0x6E).file_open);
  res = sd.last_operation();
  assert(res.kind == OperationKind::READ_FILE);
  assert(res.bytes == 4);
  assert(res.durability == OperationDurability::NOT_APPLICABLE);
  assert(sd.submit_write_file("/NEXT.BIN", content.data(), content.size()));
  assert(finish_scripted_job(sd, bus));
  assert(sd.operation_state() == OperationState::DONE);
}

void test_cancel_after_format_started_is_rejected() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  bus.active(0x6E).completion_delay_polls = 2;
  assert(sd.submit_format_card(0));
  sd.loop();
  sd.loop();
  assert(bus.active(0x6E).pending_command == CMD_FORMAT);
  assert(bus.active(0x6E).format_in_progress);
  int before = bus.call_count;
  sd.cancel_operation();
  assert(sd.operation_state() == OperationState::RUNNING);
  assert(sd.operation_busy());
  assert(sd.last_operation().kind == OperationKind::FORMAT_CARD);
  assert(bus.call_count == before);
  assert(finish_scripted_job(sd, bus));
  assert(sd.operation_state() == OperationState::DONE);
  assert(!bus.active(0x6E).format_in_progress);
  assert(sd.last_operation().durability == OperationDurability::NOT_APPLICABLE);
  const uint8_t next[4] = {9, 8, 7, 6};
  assert(sd.submit_write_file("/NEXT.BIN", next, sizeof(next)));
  assert(finish_scripted_job(sd, bus));
  assert(sd.operation_state() == OperationState::DONE);
}

void test_cancel_append_in_flight_module_error() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  uint8_t data[200];
  for (size_t i = 0; i < sizeof(data); ++i) {
    data[i] = static_cast<uint8_t>(i + 11);
  }
  bus.active(0x6E).completion_delay_polls = 2;
  bus.active(0x6E).status_error_latch = ERR_CARD;
  assert(sd.submit_append_file("/A.BIN", data, sizeof(data)));
  sd.loop();
  sd.loop();
  sd.loop();
  assert(bus.active(0x6E).pending_command == CMD_APPEND_FILE);
  sd.cancel_operation();
  assert(sd.operation_state() == OperationState::CANCEL_PENDING);
  assert(finish_scripted_job(sd, bus));
  assert(sd.operation_state() == OperationState::CANCELLED);
  assert(!sd.operation_busy());
  const OperationResult &res = sd.last_operation();
  assert(res.kind == OperationKind::APPEND_FILE);
  assert(res.error == ERR_CARD);
  assert(res.bytes == 0);
  assert(res.durability == OperationDurability::UNKNOWN);
  assert(res.remote_started);
  assert(sd.last_error() == ERR_CARD);
  assert(sd.submit_write_file("/NEXT.BIN", data, sizeof(data)));
  assert(finish_scripted_job(sd, bus));
  assert(sd.operation_state() == OperationState::DONE);
}

void test_cancel_cleanup_status_failure_detaches() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  uint8_t data[200];
  for (size_t i = 0; i < sizeof(data); ++i) {
    data[i] = static_cast<uint8_t>(i + 21);
  }
  assert(sd.submit_write_file("/W.BIN", data, sizeof(data)));
  for (int i = 0; i < 4; ++i) {
    sd.loop();
  }
  sd.cancel_operation();
  assert(sd.operation_state() == OperationState::CANCEL_PENDING);
  sd.loop();
  sd.loop();
  sd.loop();
  assert(sd.operation_state() == OperationState::CANCEL_PENDING);
  bus.active(0x6E).fail_status_reads = 1;
  sd.loop();
  assert(sd.operation_state() == OperationState::DETACHED);
  assert(sd.operation_busy());
  const OperationResult &res = sd.last_operation();
  assert(res.kind == OperationKind::WRITE_FILE);
  assert(res.error == ERR_CARD);
  assert(res.bytes == 127);
  assert(res.durability == OperationDurability::UNKNOWN);
  assert(res.remote_started);
  assert(sd.last_error() == ERR_CARD);
  int before = bus.call_count;
  assert(!sd.submit_write_file("/NEXT.BIN", data, sizeof(data)));
  assert(sd.last_error() == ERR_INVALID);
  assert(!sd.open_write("/NEXT.BIN"));
  assert(sd.last_error() == ERR_INVALID);
  assert(bus.call_count == before);
}

void test_cancel_cleanup_timeout_detaches() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  const uint8_t data[4] = {'t', 'i', 'm', 'e'};
  assert(sd.submit_write_file("/T.BIN", data, sizeof(data)));
  sd.loop();
  sd.loop();
  sd.cancel_operation();
  assert(sd.operation_state() == OperationState::CANCEL_PENDING);
  g_ms += 40000;
  sd.loop();
  assert(sd.operation_state() == OperationState::DETACHED);
  assert(sd.operation_busy());
  const OperationResult &res = sd.last_operation();
  assert(res.kind == OperationKind::WRITE_FILE);
  assert(res.error == ERR_CARD);
  assert(res.bytes == 0);
  assert(res.durability == OperationDurability::UNKNOWN);
  assert(res.remote_started);
  assert(!sd.submit_write_file("/NEXT.BIN", data, sizeof(data)));
  assert(sd.last_error() == ERR_INVALID);
}

class RediscoveryProbe : public I2CMicroSDExpansion {
 public:
  bool rediscover() { return this->discover_(); }
};

void test_rediscovery_clears_detached_job() {
  g_ms = 1000;
  test::ScriptedBus bus;
  RediscoveryProbe sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  const uint8_t data[4] = {'x', 'y', 'z', 'w'};
  assert(sd.submit_write_file("/F.BIN", data, sizeof(data)));
  sd.loop();
  sd.loop();
  sd.cancel_operation();
  assert(sd.operation_state() == OperationState::CANCEL_PENDING);
  sd.loop();
  bus.active(0x6E).fail_write_code = static_cast<int>(i2c::ERROR_NACK);
  sd.loop();
  assert(sd.operation_state() == OperationState::DETACHED);
  assert(sd.operation_busy());
  assert(sd.last_error() == ERR_CARD);
  assert(sd.rediscover());
  assert(sd.module_present());
  assert(sd.operation_state() == OperationState::IDLE);
  assert(!sd.operation_busy());
  assert(sd.last_error() == ERR_NONE);
  assert(sd.submit_write_file("/NEXT.BIN", data, sizeof(data)));
  assert(finish_scripted_job(sd, bus));
  assert(sd.operation_state() == OperationState::DONE);
}

void test_detached_job_recovers_on_housekeeping() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  uint8_t data[200];
  for (size_t i = 0; i < sizeof(data); ++i) {
    data[i] = static_cast<uint8_t>(i + 31);
  }
  assert(sd.submit_write_file("/W.BIN", data, sizeof(data)));
  for (int i = 0; i < 4; ++i) {
    sd.loop();
  }
  sd.cancel_operation();
  assert(sd.operation_state() == OperationState::CANCEL_PENDING);
  for (int i = 0; i < 3; ++i) {
    sd.loop();
  }
  bus.active(0x6E).fail_status_reads = 1;
  sd.loop();
  assert(sd.operation_state() == OperationState::DETACHED);
  assert(sd.operation_busy());
  assert(sd.module_present());
  assert(sd.last_error() == ERR_CARD);
  int before = bus.call_count;
  sd.update();
  sd.loop();
  assert(bus.call_count - before == 1);
  assert(sd.operation_state() == OperationState::DETACHED);
  for (int i = 0; i < 4 && sd.operation_state() == OperationState::DETACHED; ++i) {
    before = bus.call_count;
    sd.loop();
    assert(bus.call_count - before <= 1);
  }
  assert(sd.operation_state() == OperationState::IDLE);
  assert(!sd.operation_busy());
  assert(sd.last_operation().state == OperationState::IDLE);
  assert(sd.last_error() == ERR_NONE);
  assert(!bus.active(0x6E).file_open);
  assert(sd.submit_write_file("/NEXT.BIN", data, 8));
  assert(finish_scripted_job(sd, bus));
  assert(sd.operation_state() == OperationState::DONE);
  assert(bus.active(0x6E).files["/NEXT.BIN"].size() == 8);
}

void test_detached_job_recovers_after_timeout_with_retry() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  const uint8_t data[4] = {'t', 'i', 'm', 'e'};
  assert(sd.submit_write_file("/T.BIN", data, sizeof(data)));
  sd.loop();
  sd.loop();
  sd.cancel_operation();
  g_ms += 40000;
  sd.loop();
  assert(sd.operation_state() == OperationState::DETACHED);
  assert(sd.operation_busy());
  OperationResult res = sd.last_operation();
  assert(res.kind == OperationKind::WRITE_FILE);
  assert(res.error == ERR_CARD);
  assert(res.bytes == 0);
  assert(res.durability == OperationDurability::UNKNOWN);
  assert(res.remote_started);
  assert(bus.active(0x6E).file_open);
  sd.update();
  sd.loop();
  assert(sd.operation_state() == OperationState::DETACHED);
  bus.active(0x6E).fail_write_code = static_cast<int>(i2c::ERROR_NACK);
  sd.loop();
  assert(sd.operation_state() == OperationState::DETACHED);
  assert(sd.operation_busy());
  res = sd.last_operation();
  assert(res.kind == OperationKind::WRITE_FILE);
  assert(res.error == ERR_CARD);
  assert(res.bytes == 0);
  assert(res.durability == OperationDurability::UNKNOWN);
  assert(res.remote_started);
  assert(sd.last_error() == ERR_CARD);
  assert(bus.active(0x6E).file_open);
  sd.update();
  sd.loop();
  for (int i = 0; i < 4 && sd.operation_state() == OperationState::DETACHED; ++i) {
    sd.loop();
  }
  assert(sd.operation_state() == OperationState::IDLE);
  assert(!sd.operation_busy());
  assert(!bus.active(0x6E).file_open);
  assert(sd.submit_write_file("/NEXT.BIN", data, sizeof(data)));
  assert(finish_scripted_job(sd, bus));
  assert(sd.operation_state() == OperationState::DONE);
  assert(bus.active(0x6E).files["/NEXT.BIN"].size() == sizeof(data));
}

void test_detached_recovery_waits_for_settled_status() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  const uint8_t data[4] = {'l', 'a', 't', 'e'};
  assert(sd.submit_write_file("/L.BIN", data, sizeof(data)));
  sd.loop();
  sd.loop();
  sd.cancel_operation();
  g_ms += 40000;
  sd.loop();
  assert(sd.operation_state() == OperationState::DETACHED);
  assert(bus.active(0x6E).file_open);
  bus.active(0x6E).stall_status = true;
  int before = bus.call_count;
  sd.update();
  sd.loop();
  assert(bus.call_count - before == 1);
  assert(sd.operation_state() == OperationState::DETACHED);
  assert(bus.active(0x6E).file_open);
  bus.active(0x6E).stall_status = false;
  sd.update();
  sd.loop();
  for (int i = 0; i < 4 && sd.operation_state() == OperationState::DETACHED; ++i) {
    before = bus.call_count;
    sd.loop();
    assert(bus.call_count - before <= 1);
  }
  assert(sd.operation_state() == OperationState::IDLE);
  assert(!sd.operation_busy());
  assert(!bus.active(0x6E).file_open);
  assert(sd.submit_write_file("/NEXT.BIN", data, sizeof(data)));
  assert(finish_scripted_job(sd, bus));
  assert(sd.operation_state() == OperationState::DONE);
}

void test_detached_recovery_waits_through_stale_error() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  const uint8_t data[4] = {'e', 'r', 'r', 'o'};
  assert(sd.submit_write_file("/E.BIN", data, sizeof(data)));
  sd.loop();
  sd.loop();
  sd.cancel_operation();
  g_ms += 40000;
  sd.loop();
  assert(sd.operation_state() == OperationState::DETACHED);
  assert(bus.active(0x6E).file_open);
  const int baseline = bus.active(0x6E).op_done;
  sd.update();
  sd.loop();
  assert(sd.operation_state() == OperationState::DETACHED);
  bus.active(0x6E).completion_delay_polls = 1;
  bus.active(0x6E).forced_status_state = ST_ERROR;
  bus.active(0x6E).forced_status_error = ERR_CARD;
  bus.active(0x6E).forced_status_done = baseline;
  sd.loop();
  assert(sd.operation_state() == OperationState::DETACHED);
  sd.loop();
  assert(sd.operation_state() == OperationState::DETACHED);
  assert(sd.operation_busy());
  bus.active(0x6E).forced_status_state = -1;
  bus.active(0x6E).forced_status_error = -1;
  bus.active(0x6E).forced_status_done = -1;
  sd.loop();
  assert(sd.operation_state() == OperationState::IDLE);
  assert(!sd.operation_busy());
  assert(!bus.active(0x6E).file_open);
  assert(sd.submit_write_file("/NEXT.BIN", data, sizeof(data)));
  assert(finish_scripted_job(sd, bus));
  assert(sd.operation_state() == OperationState::DONE);
}

void test_detached_recovery_deadline_retries() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  const uint8_t data[4] = {'d', 'e', 'a', 'd'};
  assert(sd.submit_write_file("/D.BIN", data, sizeof(data)));
  sd.loop();
  sd.loop();
  sd.cancel_operation();
  g_ms += 40000;
  sd.loop();
  assert(sd.operation_state() == OperationState::DETACHED);
  assert(bus.active(0x6E).file_open);
  sd.update();
  sd.loop();
  assert(sd.operation_state() == OperationState::DETACHED);
  g_ms += 31000;
  sd.loop();
  assert(sd.operation_state() == OperationState::DETACHED);
  assert(sd.operation_busy());
  const OperationResult &res = sd.last_operation();
  assert(res.kind == OperationKind::WRITE_FILE);
  assert(res.error == ERR_CARD);
  assert(res.bytes == 0);
  assert(res.durability == OperationDurability::UNKNOWN);
  assert(res.remote_started);
  assert(bus.active(0x6E).file_open);
  sd.update();
  sd.loop();
  for (int i = 0; i < 4 && sd.operation_state() == OperationState::DETACHED; ++i) {
    sd.loop();
  }
  assert(sd.operation_state() == OperationState::IDLE);
  assert(!sd.operation_busy());
  assert(!bus.active(0x6E).file_open);
  assert(sd.submit_write_file("/NEXT.BIN", data, sizeof(data)));
  assert(finish_scripted_job(sd, bus));
  assert(sd.operation_state() == OperationState::DONE);
}

void test_cancel_cleanup_failure_detaches_until_reboot() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  const uint8_t data[4] = {'x', 'y', 'z', 'w'};
  assert(sd.submit_write_file("/F.BIN", data, sizeof(data)));
  sd.loop();
  sd.loop();
  sd.cancel_operation();
  assert(sd.operation_state() == OperationState::CANCEL_PENDING);
  sd.loop();
  assert(sd.operation_state() == OperationState::CANCEL_PENDING);
  bus.active(0x6E).fail_write_code = static_cast<int>(i2c::ERROR_NACK);
  sd.loop();
  assert(sd.operation_state() == OperationState::DETACHED);
  assert(sd.operation_busy());
  OperationResult res = sd.last_operation();
  assert(res.kind == OperationKind::WRITE_FILE);
  assert(res.error == ERR_CARD);
  assert(res.bytes == 0);
  assert(res.durability == OperationDurability::UNKNOWN);
  assert(res.remote_started);
  assert(!sd.submit_write_file("/NEXT.BIN", data, sizeof(data)));
  assert(sd.last_error() == ERR_INVALID);
  int before = bus.call_count;
  assert(!sd.open_write("/NEXT.BIN"));
  assert(sd.last_error() == ERR_INVALID);
  assert(bus.call_count == before);
  sd.cancel_operation();
  assert(sd.operation_state() == OperationState::DETACHED);
  assert(sd.reboot());
  assert(sd.operation_state() == OperationState::IDLE);
  assert(!sd.operation_busy());
  assert(sd.last_error() == ERR_NONE);
  assert(!sd.module_present());
  sd.update();
  sd.loop();
  assert(sd.module_present());
  assert(sd.submit_write_file("/NEXT.BIN", data, sizeof(data)));
  assert(finish_scripted_job(sd, bus));
  assert(sd.operation_state() == OperationState::DONE);
  assert(bus.active(0x6E).files["/NEXT.BIN"].size() == sizeof(data));
}

void test_detached_append_job_recovers_without_session() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  const uint8_t data[4] = {'a', 'p', 'p', 'd'};
  bus.active(0x6E).completion_delay_polls = 2;
  assert(sd.submit_append_file("/A.BIN", data, sizeof(data)));
  for (int i = 0; i < 3; ++i) {
    sd.loop();
  }
  assert(sd.operation_state() == OperationState::RUNNING);
  assert(bus.active(0x6E).pending_command == CMD_APPEND_FILE);
  assert(!bus.active(0x6E).file_open);
  sd.cancel_operation();
  assert(sd.operation_state() == OperationState::CANCEL_PENDING);
  bus.active(0x6E).fail_status_reads = 1;
  sd.loop();
  assert(sd.operation_state() == OperationState::DETACHED);
  assert(sd.operation_busy());
  assert(sd.last_error() == ERR_CARD);
  assert(!bus.active(0x6E).file_open);
  sd.update();
  sd.loop();
  assert(sd.operation_state() == OperationState::DETACHED);
  assert(sd.operation_busy());
  assert(bus.active(0x6E).pending_command == CMD_APPEND_FILE);
  assert(bus.active(0x6E).pending_polls_left == 1);
  assert(!bus.active(0x6E).file_open);
  sd.update();
  sd.loop();
  assert(sd.operation_state() == OperationState::DETACHED);
  assert(bus.active(0x6E).pending_command == 0);
  sd.loop();
  sd.loop();
  assert(sd.operation_state() == OperationState::IDLE);
  assert(!sd.operation_busy());
  assert(sd.last_operation().state == OperationState::IDLE);
  assert(sd.last_error() == ERR_NONE);
  assert(!bus.active(0x6E).file_open);
  assert(bus.active(0x6E).files["/A.BIN"].size() == sizeof(data));
  assert(sd.submit_write_file("/NEXT.BIN", data, sizeof(data)));
  assert(finish_scripted_job(sd, bus));
  assert(sd.operation_state() == OperationState::DONE);
  assert(bus.active(0x6E).files["/NEXT.BIN"].size() == sizeof(data));
}

void test_physical_module_loss_publishes_unavailable() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sensor::Sensor free_space, capacity, used, temperature, module_clock, sck;
  binary_sensor::BinarySensor present;
  text_sensor::TextSensor firmware, card_type, volume, features;
  configure_entities(sd, &free_space, &capacity, &used, &temperature, &module_clock, &sck, &present,
                     &firmware, &card_type, &volume, &features);
  sd.setup();
  assert(sd.module_present());
  sd.update();
  for (int i = 0; i < 6; ++i) {
    sd.loop();
  }
  assert(present.state);
  assert(firmware.state == "v1.0.0 microSD Expansion");
  assert(!std::isnan(free_space.state));
  assert(!std::isnan(capacity.state));
  assert(!std::isnan(used.state));
  assert(!std::isnan(temperature.state));
  assert(!std::isnan(module_clock.state));
  assert(!std::isnan(sck.state));
  assert(card_type.state != "unknown");
  assert(features.state != "unknown");

  // One failed status poll stays available. A successful poll resets the
  // streak, so the next two failures still stay below the threshold.
  bus.active(0x6E).present = false;
  sd.update();
  sd.loop();
  assert(sd.module_present());
  assert(present.state);
  assert(!std::isnan(capacity.state));
  bus.active(0x6E).present = true;
  sd.update();
  for (int i = 0; i < 6; ++i) {
    sd.loop();
  }
  assert(sd.module_present());
  assert(present.state);
  assert(!std::isnan(capacity.state));

  // Cut module power: every I2C transaction times out.
  bus.active(0x6E).present = false;

  // Two failed status polls stay below the three-poll threshold and keep
  // the last published values.
  for (int i = 0; i < 2; ++i) {
    sd.update();
    sd.loop();
    assert(sd.module_present());
    assert(present.state);
    assert(firmware.state == "v1.0.0 microSD Expansion");
    assert(!std::isnan(capacity.state));
  }

  // The third consecutive failed poll publishes unavailable entities.
  sd.update();
  sd.loop();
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

  // While the module stays absent, later polls keep the unavailable state.
  sd.update();
  for (int i = 0; i < 8; ++i) {
    sd.loop();
  }
  assert(!sd.module_present());
  assert(std::isnan(capacity.state));
  assert(!present.state);
  assert(firmware.state == "unknown");

  // Power returns: discovery republishes the banner and features, and the
  // next housekeeping cycle restores the card values.
  bus.active(0x6E).present = true;
  sd.update();
  sd.loop();
  assert(sd.module_present());
  assert(firmware.state == "v1.0.0 microSD Expansion");
  assert(features.state != "unknown");
  sd.update();
  for (int i = 0; i < 6; ++i) {
    sd.loop();
  }
  assert(present.state);
  assert(!std::isnan(free_space.state));
  assert(!std::isnan(capacity.state));
  assert(!std::isnan(used.state));
  assert(!std::isnan(temperature.state));
  assert(!std::isnan(module_clock.state));
  assert(!std::isnan(sck.state));
  assert(card_type.state != "unknown");
  assert(volume.state != "unknown");
}

void test_absent_discovery_probes_one_candidate_per_loop() {
  g_ms = 1000;
  test::ScriptedBus bus;
  I2CMicroSDExpansion sd;
  sd.set_i2c_bus(&bus);
  sd.setup();
  assert(sd.module_present());

  // Lose the module and run the three failed polls that mark it unavailable.
  bus.active(0x6E).present = false;
  for (int i = 0; i < 3; ++i) {
    sd.update();
    sd.loop();
  }
  assert(!sd.module_present());

  // One update starts one scan. Each loop call probes one candidate address
  // and returns, so a missing module cannot block loop() for the whole scan.
  sd.update();
  for (int i = 0; i < 6; ++i) {
    int before = bus.attempt_count;
    sd.loop();
    assert(bus.attempt_count - before == 1);
    assert(!sd.module_present());
  }
  // The scan is complete; later loop calls without a new update stay idle.
  int before = bus.attempt_count;
  sd.loop();
  assert(bus.attempt_count == before);

  // A module at another address is found across loop calls, one probe each.
  bus.active(0x6F).present = true;
  sd.update();
  for (int i = 0; i < 5; ++i) {
    before = bus.attempt_count;
    sd.loop();
    assert(bus.attempt_count - before == 1);
    assert(!sd.module_present());
  }
  sd.loop();
  assert(sd.module_present());
  assert(sd.module_address() == 0x6F);
}

struct ScriptedScenarioCase {
  const char *id;
  void (*fn)();
};

const ScriptedScenarioCase kScriptedScenarios[] = {
    {"status-failed-short", test_scenario_status_failed_short},
    {"nack-during-write", test_scenario_nack_during_write},
    {"interrupted-append", test_scenario_interrupted_append},
    {"repeated-close-sync", test_scenario_repeated_close_sync},
    {"seek-eof-read", test_scenario_seek_eof_read},
    {"mixed-read-write", test_scenario_mixed_read_write},
    {"capability-reserved", test_scenario_capability_reserved},
    {"reboot-pending", test_scenario_reboot_pending},
    {"pending-query-refusal", test_scenario_pending_query_refusal},
    {"mode-switch", test_scenario_mode_switch},
    {"multiple-addresses", test_scenario_multiple_addresses},
    {"timeout-retry", test_scenario_timeout_retry},
    {"malformed-stream", test_scenario_malformed_stream},
    {"unexpected-bus-response", test_scenario_unexpected_bus_response},
    {"metadata-query-guard", test_scenario_metadata_query_guard},
    {"zero-write-sync", test_scenario_zero_write_sync},
    {"opdone-wrap", test_scenario_opdone_wrap},
    {"queue-full-overflow", test_scenario_queue_full_overflow},
    {"interrupted-streaming-write", test_scenario_interrupted_streaming_write},
    {"read-prefetch-seek", test_scenario_read_prefetch_seek},
    {"stale-capability-cache", test_scenario_stale_capability_cache},
    {"one-open-file", test_scenario_one_open_file},
    {"write-then-read-guard", test_scenario_write_then_read_guard},
};

void run_scripted_scenarios() {
  const size_t count = sizeof(kScriptedScenarios) / sizeof(kScriptedScenarios[0]);
  assert(static_cast<int>(count) == CONFORMANCE_SCENARIO_COUNT);
  for (int j = 0; j < CONFORMANCE_SCENARIO_COUNT; j++) {
    bool found = false;
    for (size_t i = 0; i < count; i++) {
      if (strcmp(CONFORMANCE_SCENARIO_IDS[j], kScriptedScenarios[i].id) == 0) {
        found = true;
        break;
      }
    }
    if (!found) {
      fprintf(stderr, "missing conformance scenario: %s\n", CONFORMANCE_SCENARIO_IDS[j]);
      abort();
    }
  }
  for (size_t i = 0; i < count; i++) {
    bool listed = false;
    for (int j = 0; j < CONFORMANCE_SCENARIO_COUNT; j++) {
      if (strcmp(kScriptedScenarios[i].id, CONFORMANCE_SCENARIO_IDS[j]) == 0) {
        listed = true;
        break;
      }
    }
    if (!listed) {
      fprintf(stderr, "unknown conformance scenario: %s\n", kScriptedScenarios[i].id);
      abort();
    }
    kScriptedScenarios[i].fn();
  }
}

}  // namespace

void test_two_modules_shared_bus() {
  g_ms = 1000;
  test::ScriptedBus bus;
  bus.device(0x6F).present = true;
  I2CMicroSDExpansion a;
  I2CMicroSDExpansion b;
  a.set_i2c_bus(&bus);
  a.set_address(0x6E);
  b.set_i2c_bus(&bus);
  b.set_address(0x6F);
  a.setup();
  b.setup();
  assert(a.module_address() == 0x6E);
  assert(b.module_address() == 0x6F);
  const uint8_t first[] = {'a', 'a'};
  const uint8_t second[] = {'b', 'b', 'b'};
  assert(a.write_file("/A.TXT", first, sizeof(first)));
  assert(b.write_file("/B.TXT", second, sizeof(second)));
  read_back(a, "/A.TXT", "aa");
  read_back(b, "/B.TXT", "bbb");
}

int main() {
  test_two_modules_shared_bus();
  test_missing_module_publishes_unknown();
  test_loop_step_budget_slow_card_write();
  test_large_blocking_and_handle_reads();
  test_nack_and_timeout_clear_busy();
  test_busy_rejects_second_submit();
  test_format_timeout_budget();
  test_metadata_queries_refused_during_write_session();
  test_write_then_read_query_guard();
  test_operation_read_data_is_bounded();
  test_cancel_before_first_loop();
  test_cancel_after_open_write_before_payload();
  test_cancel_during_write_after_chunk();
  test_cancel_append_between_chunks();
  test_cancel_append_in_flight();
  test_cancel_append_in_flight_module_error();
  test_cancel_read_after_open_and_after_data();
  test_cancel_after_format_started_is_rejected();
  test_cancel_cleanup_status_failure_detaches();
  test_cancel_cleanup_timeout_detaches();
  test_rediscovery_clears_detached_job();
  test_cancel_cleanup_failure_detaches_until_reboot();
  test_detached_job_recovers_on_housekeeping();
  test_detached_job_recovers_after_timeout_with_retry();
  test_detached_recovery_waits_for_settled_status();
  test_detached_recovery_waits_through_stale_error();
  test_detached_recovery_deadline_retries();
  test_detached_append_job_recovers_without_session();
  test_physical_module_loss_publishes_unavailable();
  test_absent_discovery_probes_one_candidate_per_loop();
  run_scripted_scenarios();
  std::puts("ESPHome host tests: 53 passed");
  return 0;
}
