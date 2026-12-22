// Host-side transport and state tests for the ESP-IDF C++ driver.
// Compile with -DI2CSD_HOST_TEST and the stub include directory first.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "I2C_microSD_Expansion.h"
#include "conformance_vectors.h"
#include "driver/i2c_master.h"
#include "esp_err.h"
#include "esp_timer.h"
#include "freertos/task.h"

static unsigned long long g_time_us = 1000ULL * 1000ULL;
static struct i2c_master_dev_impl g_dev_pool[512];
static int g_dev_used = 0;

int64_t esp_timer_get_time(void) { return (int64_t)g_time_us; }
void esp_rom_delay_us(uint32_t us) { g_time_us += (unsigned long long)us; }
int xTaskGetSchedulerState(void) { return taskSCHEDULER_RUNNING; }
void vTaskDelay(TickType_t ticks) {
  g_time_us += (unsigned long long)ticks * 1000ULL;
}

static uint16_t crc16(const uint8_t *p, size_t len) {
  uint16_t crc = 0xFFFF;
  while (len--) {
    crc ^= (uint16_t)(*p++) << 8;
    for (int bit = 0; bit < 8; bit++) {
      crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021)
                           : (uint16_t)(crc << 1);
    }
  }
  return crc;
}

static void put_u32(uint8_t *p, uint32_t v) {
  p[0] = (uint8_t)v;
  p[1] = (uint8_t)(v >> 8);
  p[2] = (uint8_t)(v >> 16);
  p[3] = (uint8_t)(v >> 24);
}

static void init_bus(struct i2c_master_bus_impl *b) {
  memset(b, 0, sizeof(*b));
  b->address = 0x6E;
  b->scl_hz = 400000;
  b->status_state = -1;
  b->status_error = -1;
  b->status_done = -1;
  b->status_result = -1;
  b->status_rev = -1;
  b->reject_address = -1;
  b->rw_mode = 0;
  b->write_committed = 0;
}

static void make_caps(struct i2c_master_bus_impl *b, uint32_t features_a,
                      uint32_t features_b, uint8_t storage_mode) {
  uint8_t *s = b->caps;
  memset(s, 0, 32);
  s[0] = 2;
  s[1] = 1;
  s[2] = 2;
  s[3] = 3;
  put_u32(s + 4, features_a);
  put_u32(s + 8, features_b);
  s[12] = 4;
  s[13] = 1;
  s[14] = 128;
  s[16] = 128;
  s[18] = 6;
  s[19] = 1;
  s[20] = 2;
  s[21] = storage_mode;
  s[22] = 63;
  s[23] = 1;
  static const uint8_t masks[6] = {0x1F, 0x1D, 0x1D, 0x0D, 0x0F, 0x1F};
  memcpy(s + 24, masks, 6);
  uint16_t c = crc16(s, 30);
  s[30] = (uint8_t)c;
  s[31] = (uint8_t)(c >> 8);
  b->caps_ready = 1;
}

esp_err_t i2c_new_master_bus(const i2c_master_bus_config_t *, i2c_master_bus_handle_t *) {
  return ESP_ERR_INVALID_STATE;
}
esp_err_t i2c_del_master_bus(i2c_master_bus_handle_t) { return ESP_OK; }

esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t bus,
                                    const i2c_device_config_t *config,
                                    i2c_master_dev_handle_t *handle) {
  if (!bus || !config || !handle || g_dev_used >= 512)
    return ESP_ERR_INVALID_ARG;
  struct i2c_master_dev_impl *d = &g_dev_pool[g_dev_used++];
  d->bus = bus;
  d->address = config->device_address;
  d->scl_hz = config->scl_speed_hz;
  *handle = d;
  return ESP_OK;
}

esp_err_t i2c_master_bus_rm_device(i2c_master_dev_handle_t) { return ESP_OK; }

esp_err_t i2c_master_transmit(i2c_master_dev_handle_t handle,
                              const uint8_t *write_buffer, size_t write_size,
                              int) {
  if (!handle || !write_buffer || write_size == 0) return ESP_ERR_INVALID_ARG;
  struct i2c_master_bus_impl *b = handle->bus;
  b->transmit_count++;
  if (b->reject_address >= 0 &&
      handle->address == (uint16_t)b->reject_address) {
    return ESP_ERR_TIMEOUT;
  }
  if (b->fail_transmit > 0) {
    b->fail_transmit--;
    return b->transmit_error;
  }
  uint8_t cmd = write_buffer[0];
  if (cmd != MICROSDEXP_CMD_FILENAME) {
    b->op_done++;
  }
  if (cmd == MICROSDEXP_CMD_OPEN_WRITE) {
    b->file_len = 0;
    b->read_pos = 0;
    b->status_tx_avail = 0;
    b->status_result = 0;
    b->rw_mode = 0;
    b->write_committed = 0;
  } else if (cmd == MICROSDEXP_CMD_OPEN_RDWR) {
    b->read_pos = 0;
    b->status_tx_avail = b->file_len;
    b->rw_mode = 1;
    b->write_committed = 0;
    b->status_result = 0;
  } else if (cmd == MICROSDEXP_CMD_WRITE) {
    size_t n = write_size - 1;
    if (b->rw_mode) {
      int pos = b->read_pos;
      for (size_t i = 0; i < n; i++) {
        if (pos >= 0 && pos < (int)sizeof(b->file_data)) {
          b->file_data[pos] = write_buffer[1 + i];
        }
        pos++;
      }
      if (pos > b->file_len) b->file_len = pos;
      b->read_pos = pos;
      b->status_tx_avail = b->file_len > b->read_pos
                               ? b->file_len - b->read_pos : 0;
    } else {
      for (size_t i = 0; i < n && b->file_len < (int)sizeof(b->file_data);
           i++) {
        b->file_data[b->file_len++] = write_buffer[1 + i];
      }
    }
    b->write_committed += (int)n;
    b->status_result = b->write_committed;
  } else if (cmd == MICROSDEXP_CMD_APPEND_FILE) {
    size_t n = write_size - 1;
    for (size_t i = 0; i < n && b->file_len < (int)sizeof(b->file_data);
         i++) {
      b->file_data[b->file_len++] = write_buffer[1 + i];
    }
    b->status_result = b->file_len;
  } else if (cmd == MICROSDEXP_CMD_OPEN_READ) {
    b->read_pos = 0;
    b->status_tx_avail = b->file_len;
    b->rw_mode = 0;
  } else if (cmd == MICROSDEXP_CMD_SEEK) {
    uint64_t off = 0;
    for (int i = 0; i < 8 && (size_t)(1 + i) < write_size; i++) {
      off |= ((uint64_t)write_buffer[1 + i] << (8 * i));
    }
    if (off > (uint64_t)b->file_len) off = (uint64_t)b->file_len;
    b->read_pos = (int)off;
    b->status_tx_avail = b->file_len - b->read_pos;
  }
  return ESP_OK;
}

static void fill_status(struct i2c_master_bus_impl *b, uint8_t *out, size_t len) {
  if (b->commit_delay_polls > 0) {
    b->commit_poll_count++;
    if (b->commit_poll_count >= b->commit_delay_polls) {
      b->status_result = b->commit_final_result;
      b->commit_delay_polls = 0;
    }
  }
  uint8_t s[12] = {};
  s[0] = (uint8_t)(b->status_rev >= 0 ? b->status_rev : 2);
  s[1] = (uint8_t)(b->status_state >= 0 ? b->status_state
                                        : MICROSDEXP_ST_COMPLETE);
  s[2] = (uint8_t)(b->status_done >= 0 ? b->status_done : b->op_done);
  s[3] = (uint8_t)(b->status_error >= 0 ? b->status_error : 0);
  s[4] = 128;
  s[6] = (uint8_t)(b->status_tx_avail & 0xFF);
  s[7] = (uint8_t)((b->status_tx_avail >> 8) & 0xFF);
  uint32_t r = (uint32_t)(b->status_result >= 0 ? b->status_result
                                                : b->op_done);
  s[8] = (uint8_t)r;
  s[9] = (uint8_t)(r >> 8);
  s[10] = (uint8_t)(r >> 16);
  s[11] = (uint8_t)(r >> 24);
  size_t n = len < sizeof(s) ? len : sizeof(s);
  memcpy(out, s, n);
}

static void fill_read(struct i2c_master_bus_impl *b, uint8_t cmd,
                      uint8_t *out, size_t len) {
  memset(out, 0, len);
  if (cmd == MICROSDEXP_CMD_STATUS) {
    fill_status(b, out, len);
  } else if (cmd == MICROSDEXP_CMD_CAPABILITIES) {
    if (b->caps_ready) {
      size_t n = len < 32 ? len : 32;
      memcpy(out, b->caps, n);
    }
  } else if (cmd == MICROSDEXP_CMD_CARD_PRESENT) {
    if (len > 0) out[0] = 1;
  } else if (cmd == MICROSDEXP_CMD_FILE_SIZE64) {
    uint64_t v = (uint64_t)(b->status_result >= 0 ? b->status_result : 0);
    for (int i = 0; i < 8 && (size_t)i < len; i++) {
      out[i] = (uint8_t)(v >> (8 * i));
    }
  } else if (cmd == MICROSDEXP_CMD_TELL) {
    uint64_t v = (uint64_t)(b->read_pos < 0 ? 0 : b->read_pos);
    for (int i = 0; i < 8 && (size_t)i < len; i++) {
      out[i] = (uint8_t)(v >> (8 * i));
    }
  } else if (cmd == MICROSDEXP_CMD_READ) {
    int avail = b->file_len - b->read_pos;
    if (avail < 0) avail = 0;
    size_t n = (size_t)avail < len ? (size_t)avail : len;
    if (n > 0) memcpy(out, b->file_data + b->read_pos, n);
    b->read_pos += (int)n;
    b->status_tx_avail = b->file_len - b->read_pos;
  }
}

esp_err_t i2c_master_receive(i2c_master_dev_handle_t handle,
                             uint8_t *read_buffer, size_t read_size, int) {
  if (!handle || !read_buffer || read_size == 0) return ESP_ERR_INVALID_ARG;
  struct i2c_master_bus_impl *b = handle->bus;
  if (b->fail_read > 0) {
    b->fail_read--;
    return b->read_error;
  }
  memset(read_buffer, 0, read_size);
  return ESP_OK;
}

esp_err_t i2c_master_transmit_receive(i2c_master_dev_handle_t handle,
                                      const uint8_t *write_buffer,
                                      size_t write_size, uint8_t *read_buffer,
                                      size_t read_size, int) {
  if (!handle || !write_buffer || write_size == 0 || !read_buffer) {
    return ESP_ERR_INVALID_ARG;
  }
  struct i2c_master_bus_impl *b = handle->bus;
  if (b->reject_address >= 0 &&
      handle->address == (uint16_t)b->reject_address) {
    return ESP_ERR_TIMEOUT;
  }
  if (b->fail_read > 0) {
    b->fail_read--;
    return b->read_error;
  }
  fill_read(b, write_buffer[0], read_buffer, read_size);
  return ESP_OK;
}

static void test_begin_fails_without_module(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  bus.fail_read = 100;
  bus.read_error = ESP_ERR_TIMEOUT;
  I2CmicroSD sd;
  assert(!sd.begin(&bus, 0x6E, 400000));
  assert(sd.lastError() == MICROSDEXP_NO_MODULE);
}

static void test_transmit_errors_map_and_fail(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  I2CmicroSD sd;
  assert(sd.begin(&bus, 0x6E, 400000));
  bool found = true;
  bus.fail_transmit = 1;
  bus.transmit_error = ESP_FAIL;
  assert(!sd.exists("/x", &found));
  assert(!found);
  assert(sd.lastError() == MICROSDEXP_INVALID);

  sd.clearError();
  bus.fail_transmit = 1;
  bus.transmit_error = ESP_ERR_INVALID_STATE;
  assert(!sd.exists("/x", &found));
  assert(sd.lastError() == MICROSDEXP_CARD_ERR);
}

static void test_receive_timeout_maps_to_timeout(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  I2CmicroSD sd;
  assert(sd.begin(&bus, 0x6E, 400000));
  bus.fail_read = 1;
  bus.read_error = ESP_ERR_TIMEOUT;
  StatusFrame st;
  assert(!sd.readStatus(st));
  assert(sd.lastError() == MICROSDEXP_TIMEOUT);
}

static void test_failed_status_does_not_succeed(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  I2CmicroSD sd;
  assert(sd.begin(&bus, 0x6E, 400000));
  bool found = true;
  bus.fail_read = 4;
  bus.read_error = ESP_ERR_INVALID_STATE;
  assert(!sd.exists("/x", &found));
  assert(!found);
  assert(sd.lastError() == MICROSDEXP_NO_MODULE);
}

static void test_recovery_after_transient_error(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  I2CmicroSD sd;
  assert(sd.begin(&bus, 0x6E, 400000));
  StatusFrame st;
  bus.fail_read = 1;
  bus.read_error = ESP_ERR_TIMEOUT;
  assert(!sd.readStatus(st));
  assert(sd.lastError() == MICROSDEXP_TIMEOUT);
  assert(sd.readStatus(st));
  assert(st.rev == 2);
  assert(sd.lastError() == MICROSDEXP_OK);

  bool found = false;
  bus.fail_transmit = 1;
  bus.transmit_error = ESP_FAIL;
  assert(!sd.exists("/x", &found));
  assert(sd.exists("/x", &found));
  assert(sd.lastError() == MICROSDEXP_OK);
}

static void test_two_instances_independent_handles(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  I2CmicroSD a;
  I2CmicroSD b;
  assert(a.begin(&bus, 0x6E, 400000));
  assert(b.begin(&bus, 0x6F, 400000));
  assert(a.address() == 0x6E);
  assert(b.address() == 0x6F);
  assert(a.openWrite("/A.TXT"));
  assert(a.fileOpen());
  assert(!b.fileOpen());
  assert(b.openWrite("/B.TXT"));
  assert(b.fileOpen());
  assert(a.close());
  assert(!a.fileOpen());
  assert(b.fileOpen());
  assert(b.close());
  assert(!b.fileOpen());
}

static void test_malformed_caps_fail_cleanly(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  I2CmicroSD sd;
  assert(sd.begin(&bus, 0x6E, 400000));
  Capabilities caps;
  assert(!sd.capabilities(&caps));
  assert(sd.lastError() == MICROSDEXP_INVALID);
}

static void test_capability_gate_blocks_locally(void) {
  struct i2c_master_bus_impl raw_bus;
  init_bus(&raw_bus);
  make_caps(&raw_bus, 0x09B0090CUL, 0x00000590UL, 1);
  I2CmicroSD raw;
  assert(raw.begin(&raw_bus, 0x6E, 400000));
  Capabilities caps;
  assert(raw.capabilities(&caps));
  assert(caps.currentStorageMode == 1);
  int before = raw_bus.transmit_count;
  assert(!raw.openWrite("/x"));
  assert(raw.lastError() == MICROSDEXP_WRONG_MODE);
  assert(raw_bus.transmit_count == before);

  struct i2c_master_bus_impl no_seek_bus;
  init_bus(&no_seek_bus);
  make_caps(&no_seek_bus, 0x80000001UL, 0x00000590UL, 0);
  I2CmicroSD sd;
  assert(sd.begin(&no_seek_bus, 0x6E, 400000));
  assert(sd.openWrite("/x"));
  before = no_seek_bus.transmit_count;
  assert(!sd.seek(5, 0));
  assert(sd.lastError() == MICROSDEXP_UNSUPPORTED);
  assert(no_seek_bus.transmit_count == before);
  uint64_t cursor = 1;
  assert(!sd.tell(&cursor));
  assert(sd.lastError() == MICROSDEXP_UNSUPPORTED);
  assert(no_seek_bus.transmit_count == before);
  assert(sd.close());
}

static void test_sync_preserves_card_error(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  I2CmicroSD sd;
  assert(sd.begin(&bus, 0x6E, 400000));
  assert(sd.openWrite("/W.TXT"));
  const uint8_t data[4] = {1, 2, 3, 4};
  assert(sd.write(data, sizeof(data)) == sizeof(data));
  bus.status_state = MICROSDEXP_ST_ERROR;
  bus.status_error = MICROSDEXP_ERR_CARD;
  bus.status_result = 100;
  assert(!sd.sync());
  assert(sd.lastError() == MICROSDEXP_CARD_ERR);
}

static void test_metadata_queries_refused_during_write_session(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  I2CmicroSD sd;
  assert(sd.begin(&bus, 0x6E, 400000));
  assert(sd.openWrite("/X.TXT"));
  const uint8_t part1[4] = {'A', 'B', 'C', 'D'};
  assert(sd.write(part1, sizeof(part1)) == sizeof(part1));
  int before = bus.transmit_count;
  bool found = true;
  assert(!sd.exists("/X.TXT", &found));
  assert(!found);
  assert(sd.lastError() == MICROSDEXP_INVALID);
  bool isdir = true;
  assert(!sd.isDirectory("/X.TXT", &isdir));
  assert(!isdir);
  assert(sd.lastError() == MICROSDEXP_INVALID);
  uint32_t size = 7;
  assert(!sd.fileSize("/X.TXT", &size));
  assert(size == 0);
  assert(sd.lastError() == MICROSDEXP_INVALID);
  uint64_t size64 = 7;
  assert(!sd.fileSize64("/X.TXT", &size64));
  assert(size64 == 0);
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(bus.transmit_count == before);
  assert(sd.sync());
  const uint8_t part2[2] = {'E', 'F'};
  assert(sd.write(part2, sizeof(part2)) == sizeof(part2));
  assert(sd.close());

  // Read-only handle: queries are allowed and leave the read stream intact.
  assert(sd.openRead("/X.TXT"));
  bus.status_result = 1;
  assert(sd.exists("/X.TXT", &found));
  assert(found);
  bus.status_result = 0;
  assert(sd.isDirectory("/X.TXT", &isdir));
  assert(!isdir);
  bus.status_result = 6;
  assert(sd.fileSize("/X.TXT", &size));
  assert(size == 6);
  bus.status_result = 6;
  assert(sd.fileSize64("/X.TXT", &size64));
  assert(size64 == 6);
  uint8_t out[8] = {};
  assert(sd.read(out, 6) == 6);
  assert(memcmp(out, "ABCDEF", 6) == 0);
  assert(sd.close());
}

static void test_write_then_read_query_and_sync_guards(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  I2CmicroSD sd;
  assert(sd.begin(&bus, 0x6E, 400000));
  uint8_t seed[16];
  memset(seed, 'S', sizeof(seed));
  assert(sd.writeFile("/RW.TXT", seed, sizeof(seed)));
  assert(sd.openReadWrite("/RW.TXT"));
  uint8_t payload[100];
  memset(payload, 'W', sizeof(payload));
  assert(sd.write(payload, sizeof(payload)) == sizeof(payload));
  assert(sd.seek(0, 0));
  uint8_t head[8] = {};
  assert(sd.read(head, sizeof(head)) == sizeof(head));
  int before = bus.transmit_count;
  bool found = true;
  assert(!sd.exists("/OTHER.BIN", &found));
  assert(!found);
  assert(sd.lastError() == MICROSDEXP_INVALID);
  bool isdir = true;
  assert(!sd.isDirectory("/OTHER.BIN", &isdir));
  assert(!isdir);
  assert(sd.lastError() == MICROSDEXP_INVALID);
  uint32_t size = 7;
  assert(!sd.fileSize("/OTHER.BIN", &size));
  assert(size == 0);
  assert(sd.lastError() == MICROSDEXP_INVALID);
  uint64_t size64 = 7;
  assert(!sd.fileSize64("/OTHER.BIN", &size64));
  assert(size64 == 0);
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(bus.transmit_count == before);
  bus.status_result = 0;
  bus.commit_delay_polls = 2;
  bus.commit_final_result = 100;
  bus.commit_poll_count = 0;
  assert(sd.sync());
  assert(bus.commit_poll_count == 2);
  assert(sd.close());
}

static void test_metadata_query_failure_leaves_read_cursor(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  I2CmicroSD sd;
  assert(sd.begin(&bus, 0x6E, 400000));
  assert(sd.writeFile("/R.TXT", (const uint8_t *)"READ", 4));
  assert(sd.openRead("/R.TXT"));
  uint8_t out[4] = {};
  assert(sd.read(out, 2) == 2);
  assert(memcmp(out, "RE", 2) == 0);
  uint32_t size = 99;
  bus.fail_transmit = 1;
  bus.transmit_error = ESP_FAIL;
  assert(!sd.fileSize("/R.TXT", &size));
  assert(sd.lastError() != MICROSDEXP_OK);
  assert(sd.read(out + 2, 2) == 2);
  assert(memcmp(out + 2, "AD", 2) == 0);
  assert(sd.close());
}

static void test_sync_waits_for_delayed_commit(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  I2CmicroSD sd;
  assert(sd.begin(&bus, 0x6E, 400000));
  assert(sd.openWrite("/D.TXT"));
  const uint8_t data[4] = {1, 2, 3, 4};
  assert(sd.write(data, sizeof(data)) == sizeof(data));
  bus.status_result = 0;
  bus.commit_delay_polls = 2;
  bus.commit_final_result = 4;
  bus.commit_poll_count = 0;
  assert(sd.sync());
  assert(bus.commit_poll_count == 2);
  assert(sd.lastError() == MICROSDEXP_OK);
  assert(sd.close());
}

static void test_zero_write_sync_preserves_failed_seek_error(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  I2CmicroSD sd;
  assert(sd.begin(&bus, 0x6E, 400000));
  assert(sd.openWrite("/ZS.TXT"));
  bus.status_state = MICROSDEXP_ST_ERROR;
  bus.status_error = MICROSDEXP_ERR_INVALID;
  assert(!sd.seek(2, 0));
  assert(sd.lastError() == MICROSDEXP_INVALID);
  int before = bus.transmit_count;
  assert(sd.sync());
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(bus.transmit_count == before);
  bus.status_state = -1;
  bus.status_error = -1;
  assert(sd.close());
}

static void test_sync_refuses_while_async_pending(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  I2CmicroSD sd;
  assert(sd.begin(&bus, 0x6E, 400000));
  MicroSDExpOp op;
  assert(sd.beginOpenWrite("/P.TXT", op));
  bus.status_done = op.doneBefore;
  int before = bus.transmit_count;
  assert(!sd.sync());
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(bus.transmit_count == before);
  bus.status_done = -1;
  assert(sd.pollOp(op) == MICROSDEXP_ASYNC_OK);
  assert(sd.fileOpen());
  assert(sd.close());
}

static void test_wait_op_ignores_reboot(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  I2CmicroSD sd;
  assert(sd.begin(&bus, 0x6E, 400000));
  bus.status_done = 0;
  bus.status_state = MICROSDEXP_ST_IDLE;
  bus.status_error = 0;
  assert(sd.waitForOpComplete(41, 5, false) == -1);
  assert(sd.lastError() == MICROSDEXP_TIMEOUT);
  bus.status_done = 42;
  bus.status_state = MICROSDEXP_ST_COMPLETE;
  assert(sd.waitForOpComplete(41, 50, false) == 0);
  bus.status_done = 43;
  bus.status_state = MICROSDEXP_ST_TX_READY;
  assert(sd.waitForOpComplete(42, 50, false) == 0);
  bus.status_done = 44;
  bus.status_state = MICROSDEXP_ST_ERROR;
  bus.status_error = MICROSDEXP_ERR_CARD;
  assert(sd.waitForOpComplete(43, 50, false) == MICROSDEXP_ERR_CARD);
}

// ---- Shared conformance scenarios ----------------------------------------

static void test_scenario_status_failed_short(void) {
  test_failed_status_does_not_succeed();
}

static void test_scenario_nack_during_write(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  I2CmicroSD sd;
  assert(sd.begin(&bus, 0x6E, 400000));
  assert(sd.openWrite("/N.TXT"));
  const uint8_t data[4] = {'A', 'B', 'C', 'D'};
  bus.fail_transmit = 1;
  bus.transmit_error = ESP_FAIL;
  assert(sd.write(data, sizeof(data)) == sizeof(data));
  assert(sd.close());
  assert(sd.openRead("/N.TXT"));
  uint8_t out[8] = {};
  assert(sd.read(out, 4) == 4);
  assert(memcmp(out, "ABCD", 4) == 0);
  assert(sd.close());
}

static void test_scenario_interrupted_append(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  I2CmicroSD sd;
  assert(sd.begin(&bus, 0x6E, 400000));
  assert(sd.openAppend("/A.TXT"));
  assert(sd.write((const uint8_t *)"AAAA", 4) == 4);
  bus.fail_transmit = 1;
  bus.transmit_error = ESP_FAIL;
  assert(sd.write((const uint8_t *)"BBBB", 4) == 0);
  assert(sd.close());
  assert(sd.openRead("/A.TXT"));
  uint8_t out[8] = {};
  assert(sd.read(out, 4) == 4);
  assert(memcmp(out, "AAAA", 4) == 0);
  assert(sd.close());
  assert(sd.openAppend("/A.TXT"));
  assert(sd.write((const uint8_t *)"CCCC", 4) == 4);
  assert(sd.close());
  assert(sd.openRead("/A.TXT"));
  memset(out, 0, sizeof(out));
  assert(sd.read(out, 8) == 8);
  assert(memcmp(out, "AAAACCCC", 8) == 0);
  assert(sd.close());
}

static void test_scenario_repeated_close_sync(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  I2CmicroSD sd;
  assert(sd.begin(&bus, 0x6E, 400000));
  assert(sd.openWrite("/REP.TXT"));
  assert(sd.write((const uint8_t *)"data", 4) == 4);
  assert(sd.sync());
  assert(sd.sync());
  assert(sd.close());
  assert(sd.close());
  assert(sd.openRead("/REP.TXT"));
  uint8_t out[8] = {};
  assert(sd.read(out, 4) == 4);
  assert(memcmp(out, "data", 4) == 0);
  assert(sd.close());
}

static void test_scenario_seek_eof_read(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  I2CmicroSD sd;
  assert(sd.begin(&bus, 0x6E, 400000));
  assert(sd.writeFile("/EOF.TXT", (const uint8_t *)"ABCDEF", 6));
  assert(sd.openRead("/EOF.TXT"));
  assert(sd.seek(100, 0));
  uint8_t out[4] = {0xAA, 0xAA, 0xAA, 0xAA};
  assert(sd.read(out, 4) == 0);
  assert(sd.lastError() == MICROSDEXP_OK);
  assert(sd.close());
}

static void test_scenario_mixed_read_write(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  I2CmicroSD sd;
  assert(sd.begin(&bus, 0x6E, 400000));
  assert(sd.writeFile("/MIX.TXT", (const uint8_t *)"0123456789", 10));
  assert(sd.openReadWrite("/MIX.TXT"));
  assert(sd.seek(4, 0));
  assert(sd.write((const uint8_t *)"XX", 2) == 2);
  assert(sd.close());
  assert(sd.openRead("/MIX.TXT"));
  uint8_t out[16] = {};
  assert(sd.read(out, 10) == 10);
  assert(memcmp(out, "0123XX6789", 10) == 0);
  assert(sd.close());
}

static void test_scenario_capability_reserved(void) {
  test_malformed_caps_fail_cleanly();
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0x80000000UL, 0xFFFF0000UL, 0);
  I2CmicroSD sd;
  assert(sd.begin(&bus, 0x6E, 400000));
  Capabilities caps;
  assert(sd.capabilities(&caps));
  assert(!sd.supportsA(CapABit::CARD_PRESENT));
  assert(!sd.supportsA(CapABit::FILE_CRC32_BEGIN));
  assert(!sd.supportsB(CapBBit::EXFAT));
  assert(!sd.supportsB(CapBBit::NEO_LOOP));
  assert(!sd.supports(MICROSDEXP_CAP_SEEK));
}

static void test_scenario_reboot_pending(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  I2CmicroSD sd;
  assert(sd.begin(&bus, 0x6E, 400000));
  MicroSDExpOp op;
  assert(sd.beginOpenWrite("/R.TXT", op));
  assert(sd.fileOpen());
  sd.reboot();
  assert(!sd.fileOpen());
  bus.caps_ready = 0;
  Capabilities caps;
  assert(!sd.capabilities(&caps));
  assert(sd.lastError() == MICROSDEXP_INVALID);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  assert(sd.capabilities(&caps));
  assert(sd.supports(MICROSDEXP_CAP_SEEK));
  assert(sd.pollOp(op) == MICROSDEXP_ASYNC_OK);
  assert(!sd.fileOpen());
}

static void test_scenario_pending_query_refusal(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  I2CmicroSD sd;
  assert(sd.begin(&bus, 0x6E, 400000));
  MicroSDExpOp op;
  assert(sd.beginOpenWrite("/P.TXT", op));
  bus.status_done = op.doneBefore;
  int before = bus.transmit_count;
  bool flag = false;
  uint32_t size = 1;
  uint64_t size64 = 1;
  uint8_t byte = 0;
  assert(!sd.exists("/x", &flag));
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(!sd.isDirectory("/x", &flag));
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(!sd.fileSize("/x", &size));
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(!sd.fileSize64("/x", &size64));
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(!sd.sync());
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(!sd.openRead("/x"));
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(!sd.openWrite("/x"));
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(!sd.seek(0, 0));
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(!sd.format(0));
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(!sd.close());
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(!sd.mkdir("/DIR"));
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(sd.read(&byte, 1) == 0);
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(sd.write(&byte, 1) == 0);
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(bus.transmit_count == before);
  bus.status_done = -1;
  assert(sd.pollOp(op) == MICROSDEXP_ASYNC_OK);
  assert(sd.close());
}

static void test_scenario_mode_switch(void) {
  test_capability_gate_blocks_locally();
}

static void test_scenario_multiple_addresses(void) {
  test_two_instances_independent_handles();
}

static void test_scenario_timeout_retry(void) {
  test_wait_op_ignores_reboot();
}

static void test_scenario_malformed_stream(void) {
  test_malformed_caps_fail_cleanly();
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  I2CmicroSD sd;
  assert(sd.begin(&bus, 0x6E, 400000));
  bus.fail_read = 1;
  bus.read_error = ESP_FAIL;
  assert(sd.moduleClockHz() == 0);
  assert(sd.lastError() == MICROSDEXP_INVALID);
}

static void test_scenario_unexpected_bus_response(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  bus.status_rev = 1;
  bus.reject_address = 0x6E;
  I2CmicroSD sd;
  assert(!sd.begin(&bus, 0x6E, 400000));
  assert(sd.lastError() == MICROSDEXP_NO_MODULE);
}

static void test_scenario_metadata_query_guard(void) {
  test_metadata_queries_refused_during_write_session();
  test_metadata_query_failure_leaves_read_cursor();
}

static void test_scenario_zero_write_sync(void) {
  test_zero_write_sync_preserves_failed_seek_error();
}

static void test_scenario_opdone_wrap(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  I2CmicroSD sd;
  assert(sd.begin(&bus, 0x6E, 400000));
  bus.status_done = 0;
  bus.status_state = MICROSDEXP_ST_COMPLETE;
  bus.status_error = 0;
  assert(sd.waitForOpComplete(255, 50, false) == 0);
  assert(sd.lastError() == MICROSDEXP_OK);
  bus.status_done = 0;
  bus.status_state = MICROSDEXP_ST_IDLE;
  bus.status_error = 0;
  assert(sd.waitForOpComplete(0, 5, false) == -1);
  assert(sd.lastError() == MICROSDEXP_TIMEOUT);
}

static void test_scenario_queue_full_overflow(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  I2CmicroSD sd;
  assert(sd.begin(&bus, 0x6E, 400000));
  assert(sd.writeFile("/Q.TXT", (const uint8_t *)"data", 4));
  uint64_t size = 0;
  bus.status_error = MICROSDEXP_ERR_QUEUE;
  assert(!sd.fileSize64("/Q.TXT", &size));
  assert(size == 0);
  assert(sd.lastError() == MICROSDEXP_QUEUE_FULL);
  bus.status_error = MICROSDEXP_ERR_OVERFLOW;
  assert(!sd.fileSize64("/Q.TXT", &size));
  assert(size == 0);
  assert(sd.lastError() == MICROSDEXP_OVERFLOW);
  bus.status_error = -1;
  assert(sd.fileSize64("/Q.TXT", &size));
  assert(size == 4);
  assert(sd.openRead("/Q.TXT"));
  uint8_t out[8] = {};
  assert(sd.read(out, 4) == 4);
  assert(memcmp(out, "data", 4) == 0);
  assert(sd.close());
}

static void test_scenario_interrupted_streaming_write(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  I2CmicroSD sd;
  assert(sd.begin(&bus, 0x6E, 400000));
  assert(sd.openWrite("/IS.TXT"));
  assert(sd.write((const uint8_t *)"FIRST-", 6) == 6);
  bus.status_state = MICROSDEXP_ST_ERROR;
  bus.status_error = MICROSDEXP_ERR_CARD;
  assert(sd.write((const uint8_t *)"SECOND", 6) == 0);
  assert(sd.lastError() == MICROSDEXP_CARD_ERR);
  assert(sd.fileOpen());
  bus.status_state = -1;
  bus.status_error = -1;
  assert(sd.close());
  assert(sd.openRead("/IS.TXT"));
  uint8_t out[16] = {};
  assert(sd.read(out, 16) == 6);
  assert(memcmp(out, "FIRST-", 6) == 0);
  assert(sd.close());
  assert(sd.writeFile("/IS.TXT", (const uint8_t *)"retry", 5));
  assert(sd.openRead("/IS.TXT"));
  memset(out, 0, sizeof(out));
  assert(sd.read(out, 16) == 5);
  assert(memcmp(out, "retry", 5) == 0);
  assert(sd.close());
}

static void test_scenario_read_prefetch_seek(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  I2CmicroSD sd;
  assert(sd.begin(&bus, 0x6E, 400000));
  assert(sd.writeFile("/PREF.TXT",
                       (const uint8_t *)"0123456789ABCDEF", 16));
  assert(sd.openRead("/PREF.TXT"));
  assert(sd.seek(4, 0));
  uint64_t cursor = 0;
  assert(sd.tell(&cursor));
  assert(cursor == 4);
  uint8_t out[32] = {};
  assert(sd.read(out, 4) == 4);
  assert(memcmp(out, "4567", 4) == 0);
  assert(sd.tell(&cursor));
  assert(cursor == 8);
  assert(sd.read(out, 64) == 8);
  assert(memcmp(out, "89ABCDEF", 8) == 0);
  assert(sd.seek(2, 0));
  assert(sd.tell(&cursor));
  assert(cursor == 2);
  assert(sd.read(out, 4) == 4);
  assert(memcmp(out, "2345", 4) == 0);
  assert(sd.tell(&cursor));
  assert(cursor == 6);
  assert(sd.close());
}

static void test_scenario_stale_capability_cache(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0, 0, 0);
  I2CmicroSD sd;
  assert(sd.begin(&bus, 0x6E, 400000));
  Capabilities caps;
  assert(sd.capabilities(&caps));
  int before = bus.transmit_count;
  uint64_t size = 1;
  assert(!sd.fileSize64("/S.TXT", &size));
  assert(size == 0);
  assert(sd.lastError() == MICROSDEXP_UNSUPPORTED);
  assert(bus.transmit_count == before);
  sd.reboot();
  bus.caps_ready = 0;
  assert(!sd.capabilities(&caps));
  assert(sd.lastError() == MICROSDEXP_INVALID);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  assert(sd.capabilities(&caps));
  assert(sd.supports(MICROSDEXP_CAP_SEEK));
  assert(sd.openWrite("/S.TXT"));
  assert(sd.seek(0, 0));
  assert(sd.close());
}

static void test_scenario_one_open_file(void) {
  struct i2c_master_bus_impl bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  I2CmicroSD sd;
  assert(sd.begin(&bus, 0x6E, 400000));
  assert(sd.openWrite("/ONE.TXT"));
  int before = bus.transmit_count;
  assert(!sd.mkdir("/DIR"));
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(bus.transmit_count == before);
  assert(sd.close());

  MicroSDExpOp op;
  assert(sd.beginOpenWrite("/P1.TXT", op));
  bus.status_done = op.doneBefore;
  before = bus.transmit_count;
  assert(!sd.openWrite("/P2.TXT"));
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(bus.transmit_count == before);
  MicroSDExpOp op2;
  sd.clearError();
  assert(!sd.beginOpenWrite("/P2.TXT", op2));
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(bus.transmit_count == before);
  bus.status_done = -1;
  assert(sd.pollOp(op) == MICROSDEXP_ASYNC_OK);
  assert(sd.close());
  assert(sd.openWrite("/P2.TXT"));
  assert(sd.close());
}

static void test_scenario_write_then_read_guard(void) {
  test_write_then_read_query_and_sync_guards();
}

struct ScenarioCase {
  const char *id;
  void (*fn)(void);
};

static const ScenarioCase kScenarios[] = {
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

static void run_conformance_scenarios(void) {
  const size_t count = sizeof(kScenarios) / sizeof(kScenarios[0]);
  assert((int)count == CONFORMANCE_SCENARIO_COUNT);
  for (int j = 0; j < CONFORMANCE_SCENARIO_COUNT; j++) {
    bool found = false;
    for (size_t i = 0; i < count; i++) {
      if (strcmp(CONFORMANCE_SCENARIO_IDS[j], kScenarios[i].id) == 0) {
        found = true;
        break;
      }
    }
    if (!found) {
      fprintf(stderr, "missing conformance scenario: %s\n",
              CONFORMANCE_SCENARIO_IDS[j]);
      abort();
    }
  }
  for (size_t i = 0; i < count; i++) {
    bool listed = false;
    for (int j = 0; j < CONFORMANCE_SCENARIO_COUNT; j++) {
      if (strcmp(kScenarios[i].id, CONFORMANCE_SCENARIO_IDS[j]) == 0) {
        listed = true;
        break;
      }
    }
    if (!listed) {
      fprintf(stderr, "unknown conformance scenario: %s\n", kScenarios[i].id);
      abort();
    }
    kScenarios[i].fn();
  }
}

int main(void) {
  test_begin_fails_without_module();
  test_transmit_errors_map_and_fail();
  test_receive_timeout_maps_to_timeout();
  test_failed_status_does_not_succeed();
  test_recovery_after_transient_error();
  test_two_instances_independent_handles();
  test_malformed_caps_fail_cleanly();
  test_capability_gate_blocks_locally();
  test_sync_preserves_card_error();
  test_metadata_queries_refused_during_write_session();
  test_write_then_read_query_and_sync_guards();
  test_metadata_query_failure_leaves_read_cursor();
  test_sync_waits_for_delayed_commit();
  test_zero_write_sync_preserves_failed_seek_error();
  test_sync_refuses_while_async_pending();
  test_wait_op_ignores_reboot();
  run_conformance_scenarios();
  puts("ESP-IDF host tests: 39 passed");
  return 0;
}
