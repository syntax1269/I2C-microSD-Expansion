/* Host-side transport and state tests for the Zephyr C driver.
 * Compile as C11 standard with the stub include directory first.
 */
#include <assert.h>
#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "I2C_microSD_Expansion.h"
#include "conformance_vectors.h"
#include "microsdexp_internal.h"
#include "zephyr/drivers/i2c.h"

static uint32_t g_ms = 1000;

uint32_t k_uptime_get_32(void) { return g_ms; }
void k_msleep(int32_t ms)
{
  if (ms > 0) {
    g_ms += (uint32_t)ms;
  }
}

int vsnprintk(char *buf, size_t size, const char *fmt, va_list ap)
{
  return vsnprintf(buf, size, fmt, ap);
}

void printk(const char *fmt, ...)
{
  va_list ap;
  va_start(ap, fmt);
  (void)vsnprintf((char *)0, 0, fmt, ap);
  va_end(ap);
}

static uint16_t crc16(const uint8_t *p, size_t len)
{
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

static void put_u32(uint8_t *p, uint32_t v)
{
  p[0] = (uint8_t)v;
  p[1] = (uint8_t)(v >> 8);
  p[2] = (uint8_t)(v >> 16);
  p[3] = (uint8_t)(v >> 24);
}

static void init_bus(struct device *b)
{
  memset(b, 0, sizeof(*b));
  b->ready = true;
  b->status_state = -1;
  b->status_error = -1;
  b->status_done = -1;
  b->status_result = -1;
  b->reject_address = -1;
  b->rw_mode = 0;
  b->write_committed = 0;
}

static void make_caps(struct device *b, uint32_t features_a,
                      uint32_t features_b, uint8_t storage_mode)
{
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

static void set_caps_pin_layout(struct device *b, uint8_t count,
                                uint8_t scheme, const uint8_t masks[6])
{
  uint8_t *s = b->caps;
  s[18] = count;
  s[23] = scheme;
  memcpy(s + 24, masks, 6);
  uint16_t c = crc16(s, 30);
  s[30] = (uint8_t)c;
  s[31] = (uint8_t)(c >> 8);
}

int i2c_write(const struct device *dev, const uint8_t *buf,
              uint32_t num_bytes, uint16_t addr)
{
  (void)buf;
  (void)num_bytes;
  (void)addr;
  if (dev != NULL) {
    ((struct device *)dev)->ops++;
  }
  return 0;
}

int i2c_write_dt(const struct i2c_dt_spec *spec, const void *buf, size_t len)
{
  if (spec == NULL || spec->bus == NULL || buf == NULL || len == 0) {
    return -EINVAL;
  }
  struct device *b = (struct device *)spec->bus;
  if (b->reject_address >= 0 && spec->addr == b->reject_address) {
    return -ENXIO;
  }
  b->ops++;
  if (b->fail_write > 0) {
    b->fail_write--;
    return b->write_err;
  }
  const uint8_t *p = (const uint8_t *)buf;
  if (p[0] != CMD_FILENAME && p[0] != CMD_CARD_PRESENT) {
    b->op_done++;
  }
  if (p[0] == CMD_OPEN_WRITE) {
    b->file_len = 0;
    b->read_pos = 0;
    b->status_tx_avail = 0;
    b->status_result = 0;
    b->rw_mode = 0;
    b->write_committed = 0;
  } else if (p[0] == CMD_OPEN_RDWR) {
    b->read_pos = 0;
    b->status_tx_avail = b->file_len;
    b->status_result = 0;
    b->rw_mode = 1;
    b->write_committed = 0;
  } else if (p[0] == CMD_OPEN_READ) {
    b->read_pos = 0;
    b->status_tx_avail = b->file_len;
    b->rw_mode = 0;
    b->write_committed = 0;
  } else if (p[0] == CMD_CLOSE_FLUSH) {
    b->rw_mode = 0;
    b->write_committed = 0;
    b->read_pos = 0;
    b->status_tx_avail = 0;
  }
  return 0;
}

int i2c_burst_write_dt(const struct i2c_dt_spec *spec, uint8_t cmd,
                       const void *buf, uint32_t len)
{
  if (spec == NULL || spec->bus == NULL) {
    return -EINVAL;
  }
  struct device *b = (struct device *)spec->bus;
  if (b->reject_address >= 0 && spec->addr == b->reject_address) {
    return -ENXIO;
  }
  b->ops++;
  if (b->fail_write > 0) {
    b->fail_write--;
    return b->write_err;
  }
  b->op_done++;
  if (cmd == CMD_WRITE && buf != NULL) {
    const uint8_t *p = (const uint8_t *)buf;
    if (b->rw_mode) {
      int pos = b->read_pos;
      for (uint32_t i = 0; i < len; i++) {
        if (pos >= 0 && pos < (int)sizeof(b->file_data)) {
          b->file_data[pos] = p[i];
        }
        pos++;
      }
      if (pos > b->file_len) {
        b->file_len = pos;
      }
      b->read_pos = pos;
      b->status_tx_avail = b->file_len > b->read_pos
                               ? b->file_len - b->read_pos : 0;
    } else {
      for (uint32_t i = 0; i < len && b->file_len < (int)sizeof(b->file_data); i++) {
        b->file_data[b->file_len++] = p[i];
      }
    }
    b->write_committed += (int)len;
    b->status_result = b->write_committed;
  } else if (cmd == CMD_APPEND_FILE && buf != NULL) {
    const uint8_t *p = (const uint8_t *)buf;
    for (uint32_t i = 0; i < len && b->file_len < (int)sizeof(b->file_data); i++) {
      b->file_data[b->file_len++] = p[i];
    }
    b->status_result = b->file_len;
  } else if (cmd == CMD_SEEK && buf != NULL && len >= 8) {
    const uint8_t *p = (const uint8_t *)buf;
    uint64_t off = 0;
    for (int i = 0; i < 8; i++) {
      off |= ((uint64_t)p[i] << (8 * i));
    }
    if (off > (uint64_t)b->file_len) {
      off = (uint64_t)b->file_len;
    }
    b->read_pos = (int)off;
    b->status_tx_avail = b->file_len - b->read_pos;
  }
  return 0;
}

static void fill_status(struct device *b, uint8_t *out, size_t len)
{
  if (b->commit_delay_polls > 0) {
    b->commit_poll_count++;
    if (b->commit_poll_count >= b->commit_delay_polls) {
      b->status_result = b->commit_final_result;
      b->commit_delay_polls = 0;
    }
  }
  uint8_t s[12] = {0};
  s[0] = 2;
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

int i2c_write_read_dt(const struct i2c_dt_spec *spec, const void *write_buf,
                      size_t write_len, void *read_buf, size_t read_len)
{
  if (spec == NULL || spec->bus == NULL || write_buf == NULL ||
      write_len == 0 || read_buf == NULL) {
    return -EINVAL;
  }
  struct device *b = (struct device *)spec->bus;
  if (b->reject_address >= 0 && spec->addr == b->reject_address) {
    return -ENXIO;
  }
  b->ops++;
  if (b->fail_read > 0) {
    b->fail_read--;
    return b->read_err;
  }
  const uint8_t *w = (const uint8_t *)write_buf;
  uint8_t *r = (uint8_t *)read_buf;
  memset(r, 0, read_len);
  if (w[0] == CMD_STATUS) {
    fill_status(b, r, read_len);
  } else if (w[0] == CMD_CAPABILITIES) {
    if (b->caps_ready) {
      size_t n = read_len < 32 ? read_len : 32;
      memcpy(r, b->caps, n);
    }
  } else if (w[0] == CMD_CARD_PRESENT) {
    if (read_len > 0) {
      r[0] = 1;
    }
  } else if (w[0] == CMD_FILE_SIZE64) {
    uint64_t v = (uint64_t)(b->status_result >= 0 ? b->status_result : 0);
    for (int i = 0; i < 8 && (size_t)i < read_len; i++) {
      r[i] = (uint8_t)(v >> (8 * i));
    }
  } else if (w[0] == CMD_TELL) {
    uint64_t v = (uint64_t)(b->read_pos < 0 ? 0 : b->read_pos);
    for (int i = 0; i < 8 && (size_t)i < read_len; i++) {
      r[i] = (uint8_t)(v >> (8 * i));
    }
  } else if (w[0] == CMD_READ) {
    int avail = b->file_len - b->read_pos;
    if (avail < 0) {
      avail = 0;
    }
    size_t n = (size_t)avail < read_len ? (size_t)avail : read_len;
    if (n > 0) {
      memcpy(r, b->file_data + b->read_pos, n);
    }
    b->read_pos += (int)n;
    b->status_tx_avail = b->file_len - b->read_pos;
  }
  return 0;
}

static void test_init_fails_without_module(void)
{
  struct device bus;
  init_bus(&bus);
  bus.fail_read = 100;
  bus.read_err = -ETIMEDOUT;
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == -ENODEV);
  assert(microsdexp_last_error(&dev) == MICROSDEXP_NO_MODULE);
}

static void test_write_errors_map(void)
{
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  bool out = true;
  bus.fail_write = 1;
  bus.write_err = -EIO;
  assert(!microsdexp_exists(&dev, "/x", &out));
  assert(!out);
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);

  microsdexp_clear_error(&dev);
  bus.fail_write = 1;
  bus.write_err = -EBUSY;
  assert(!microsdexp_exists(&dev, "/x", &out));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_QUEUE_FULL);
}

static void test_read_timeout_maps(void)
{
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  bus.fail_read = 1;
  bus.read_err = -ETIMEDOUT;
  struct microsdexp_status st;
  assert(!microsdexp_status(&dev, &st));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_TIMEOUT);
}

static void test_malformed_frames_fail(void)
{
  struct device bus;
  init_bus(&bus);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  struct microsdexp_caps caps;
  assert(!microsdexp_capabilities(&dev, &caps));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);

  struct device bus2;
  init_bus(&bus2);
  make_caps(&bus2, 0x09B0090CUL, 0x00000590UL, 0);
  struct microsdexp_dev dev2;
  assert(microsdexp_init_bus(&dev2, &bus2, 0x6E, 400000) == 0);
  bool out = true;
  bus2.fail_read = 4;
  bus2.read_err = -EIO;
  assert(!microsdexp_exists(&dev2, "/x", &out));
  assert(!out);
  assert(microsdexp_last_error(&dev2) == MICROSDEXP_NO_MODULE);
}

static void test_status_poll_timeout_exhaustion(void)
{
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  uint8_t done_before = (uint8_t)bus.op_done;
  assert(microsdexp_wait_for_op(&dev, done_before, 5, false) == -1);
  assert(microsdexp_last_error(&dev) == MICROSDEXP_TIMEOUT);
  bus.op_done++;
  assert(microsdexp_wait_for_op(&dev, done_before, 50, false) == 0);
  assert(microsdexp_last_error(&dev) == MICROSDEXP_OK);
  uint32_t target = (uint32_t)bus.op_done + 1U;
  assert(!microsdexp_wait_for_committed(&dev, target, 5));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_TIMEOUT);
  bus.op_done++;
  assert(microsdexp_wait_for_committed(&dev, target, 50));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_OK);
}

static void test_recovery_after_transient_error(void)
{
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  struct microsdexp_status st;
  bus.fail_read = 1;
  bus.read_err = -EAGAIN;
  assert(!microsdexp_status(&dev, &st));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_TIMEOUT);
  assert(microsdexp_status(&dev, &st));
  assert(st.rev == 2);
  assert(microsdexp_last_error(&dev) == MICROSDEXP_OK);

  bool out = false;
  bus.fail_write = 1;
  bus.write_err = -EIO;
  assert(!microsdexp_exists(&dev, "/x", &out));
  assert(microsdexp_exists(&dev, "/x", &out));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_OK);
}

static void test_two_instances_independent_handles(void)
{
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  struct microsdexp_dev a;
  struct microsdexp_dev b;
  assert(microsdexp_init_bus(&a, &bus, 0x6E, 400000) == 0);
  assert(microsdexp_init_bus(&b, &bus, 0x6F, 400000) == 0);
  assert(microsdexp_address(&a) == 0x6E);
  assert(microsdexp_address(&b) == 0x6F);
  assert(microsdexp_open_write(&a, "/A.TXT"));
  assert(microsdexp_file_open(&a));
  assert(!microsdexp_file_open(&b));
  assert(microsdexp_open_write(&b, "/B.TXT"));
  assert(microsdexp_file_open(&b));
  assert(microsdexp_close(&a));
  assert(!microsdexp_file_open(&a));
  assert(microsdexp_file_open(&b));
  assert(microsdexp_close(&b));
  assert(!microsdexp_file_open(&b));
}

static void test_capability_gate_blocks_locally(void)
{
  struct device raw_bus;
  init_bus(&raw_bus);
  make_caps(&raw_bus, 0x09B0090CUL, 0x00000590UL, 1);
  struct microsdexp_dev raw;
  assert(microsdexp_init_bus(&raw, &raw_bus, 0x6E, 400000) == 0);
  struct microsdexp_caps caps;
  assert(microsdexp_capabilities(&raw, &caps));
  assert(caps.current_storage_mode == 1);
  assert(caps.pin_name_scheme == 1);
  assert(caps.expansion_pin_count == 6);
  assert(caps.pin_valid_modes[0] == 0x1F);
  assert(caps.pin_valid_modes[3] == 0x0D);
  int before = raw_bus.ops;
  assert(!microsdexp_open_write(&raw, "/x"));
  assert(microsdexp_last_error(&raw) == MICROSDEXP_WRONG_MODE);
  assert(raw_bus.ops == before);

  struct device no_seek_bus;
  init_bus(&no_seek_bus);
  make_caps(&no_seek_bus, 0x80000001UL, 0x00000590UL, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &no_seek_bus, 0x6E, 400000) == 0);
  assert(microsdexp_open_write(&dev, "/x"));
  before = no_seek_bus.ops;
  assert(!microsdexp_seek(&dev, 5, 0));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_UNSUPPORTED);
  assert(no_seek_bus.ops == before);
  uint64_t cursor = 1;
  assert(!microsdexp_tell(&dev, &cursor));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_UNSUPPORTED);
  assert(no_seek_bus.ops == before);
  assert(microsdexp_close(&dev));
}

static void test_sync_calls_refuse_while_async_pending(void)
{
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  dev.async_pending = true;
  int before = bus.ops;
  assert(!microsdexp_open_write(&dev, "/W.TXT"));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(!microsdexp_open_read(&dev, "/R.TXT"));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(!microsdexp_open_append(&dev, "/A.TXT"));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(!microsdexp_open_read_write(&dev, "/RW.TXT"));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(!microsdexp_seek(&dev, 0, 0));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(!microsdexp_format(&dev, 0));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(!microsdexp_sync(&dev));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(!microsdexp_close(&dev));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(bus.ops == before);
  assert(dev.async_pending);
  dev.async_pending = false;
  assert(microsdexp_open_write(&dev, "/OK.TXT"));
}

static void test_metadata_queries_refused_during_write_session(void)
{
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  assert(microsdexp_open_write(&dev, "/X.TXT"));
  const uint8_t part1[4] = {'A', 'B', 'C', 'D'};
  assert(microsdexp_write(&dev, part1, sizeof(part1)) == sizeof(part1));
  int before = bus.ops;
  bool found = true;
  assert(!microsdexp_exists(&dev, "/X.TXT", &found));
  assert(!found);
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  bool isdir = true;
  assert(!microsdexp_is_directory(&dev, "/X.TXT", &isdir));
  assert(!isdir);
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  uint32_t size = 7;
  assert(!microsdexp_file_size(&dev, "/X.TXT", &size));
  assert(size == 0);
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  uint64_t size64 = 7;
  assert(!microsdexp_file_size64(&dev, "/X.TXT", &size64));
  assert(size64 == 0);
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(bus.ops == before);
  assert(microsdexp_sync(&dev));
  const uint8_t part2[2] = {'E', 'F'};
  assert(microsdexp_write(&dev, part2, sizeof(part2)) == sizeof(part2));
  assert(microsdexp_close(&dev));

  assert(microsdexp_open_read(&dev, "/X.TXT"));
  bus.status_result = 1;
  assert(microsdexp_exists(&dev, "/X.TXT", &found));
  assert(found);
  bus.status_result = 0;
  assert(microsdexp_is_directory(&dev, "/X.TXT", &isdir));
  assert(!isdir);
  bus.status_result = 6;
  assert(microsdexp_file_size(&dev, "/X.TXT", &size));
  assert(size == 6);
  bus.status_result = 6;
  assert(microsdexp_file_size64(&dev, "/X.TXT", &size64));
  assert(size64 == 6);
  uint8_t out[8] = {0};
  assert(microsdexp_read(&dev, out, 6) == 6);
  assert(memcmp(out, "ABCDEF", 6) == 0);
  assert(microsdexp_close(&dev));
}

static void test_write_then_read_query_and_sync_guards(void)
{
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  uint8_t seed[16];
  memset(seed, 'S', sizeof(seed));
  assert(microsdexp_write_file(&dev, "/RW.TXT", seed, sizeof(seed)));
  assert(microsdexp_open_read_write(&dev, "/RW.TXT"));
  uint8_t payload[100];
  memset(payload, 'W', sizeof(payload));
  assert(microsdexp_write(&dev, payload, sizeof(payload)) == sizeof(payload));
  assert(microsdexp_seek(&dev, 0, 0));
  uint8_t head[8] = {0};
  assert(microsdexp_read(&dev, head, sizeof(head)) == sizeof(head));
  int before = bus.ops;
  bool found = true;
  assert(!microsdexp_exists(&dev, "/OTHER.BIN", &found));
  assert(!found);
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  bool isdir = true;
  assert(!microsdexp_is_directory(&dev, "/OTHER.BIN", &isdir));
  assert(!isdir);
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  uint32_t size = 7;
  assert(!microsdexp_file_size(&dev, "/OTHER.BIN", &size));
  assert(size == 0);
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  uint64_t size64 = 7;
  assert(!microsdexp_file_size64(&dev, "/OTHER.BIN", &size64));
  assert(size64 == 0);
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(bus.ops == before);
  bus.status_result = 0;
  bus.commit_delay_polls = 2;
  bus.commit_final_result = 100;
  bus.commit_poll_count = 0;
  assert(microsdexp_sync(&dev));
  assert(bus.commit_poll_count == 2);
  assert(microsdexp_close(&dev));
}

static void test_metadata_query_failure_leaves_read_cursor(void)
{
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  assert(microsdexp_write_file(&dev, "/R.TXT", (const uint8_t *)"READ", 4));
  assert(microsdexp_open_read(&dev, "/R.TXT"));
  uint8_t out[4] = {0};
  assert(microsdexp_read(&dev, out, 2) == 2);
  assert(memcmp(out, "RE", 2) == 0);
  uint32_t size = 99;
  bus.fail_write = 1;
  bus.write_err = -EIO;
  assert(!microsdexp_file_size(&dev, "/R.TXT", &size));
  assert(microsdexp_last_error(&dev) != MICROSDEXP_OK);
  assert(microsdexp_read(&dev, out + 2, 2) == 2);
  assert(memcmp(out + 2, "AD", 2) == 0);
  assert(microsdexp_close(&dev));
}

static void test_sync_waits_for_delayed_commit(void)
{
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  assert(microsdexp_open_write(&dev, "/D.TXT"));
  const uint8_t data[4] = {1, 2, 3, 4};
  assert(microsdexp_write(&dev, data, sizeof(data)) == sizeof(data));
  bus.status_result = 0;
  bus.commit_delay_polls = 2;
  bus.commit_final_result = 4;
  bus.commit_poll_count = 0;
  assert(microsdexp_sync(&dev));
  assert(bus.commit_poll_count == 2);
  assert(microsdexp_last_error(&dev) == MICROSDEXP_OK);
  assert(microsdexp_close(&dev));
}

static void test_zero_write_sync_preserves_failed_seek_error(void)
{
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  assert(microsdexp_open_write(&dev, "/ZS.TXT"));
  bus.status_state = MICROSDEXP_ST_ERROR;
  bus.status_error = MICROSDEXP_ERR_INVALID;
  assert(!microsdexp_seek(&dev, 2, 0));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  int before = bus.ops;
  assert(microsdexp_sync(&dev));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(bus.ops == before);
  bus.status_state = -1;
  bus.status_error = -1;
  assert(microsdexp_close(&dev));
}

static void test_advertised_pin_masks_ignore_count_and_scheme_normalizes(void)
{
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  static const uint8_t masks[6] = {0x1F, 0x1D, 0x0F, 0x07, 0x03, 0x01};
  set_caps_pin_layout(&bus, 2, 7, masks);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  struct microsdexp_caps caps;
  assert(microsdexp_capabilities(&dev, &caps));
  assert(caps.pin_name_scheme == 1);
  assert(caps.expansion_pin_count == 2);
  assert(microsdexp_pin_valid_modes(&dev, MICROSDEXP_PIN_PA0) == 0x07);
  assert(microsdexp_pin_valid_modes(&dev, MICROSDEXP_PIN_PA4) == 0x01);
}

static void test_sync_preserves_card_error(void)
{
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  assert(microsdexp_open_write(&dev, "/W.TXT"));
  const uint8_t data[4] = {1, 2, 3, 4};
  assert(microsdexp_write(&dev, data, sizeof(data)) == sizeof(data));
  bus.status_state = MICROSDEXP_ST_ERROR;
  bus.status_error = MICROSDEXP_ERR_CARD;
  bus.status_result = 100;
  assert(!microsdexp_sync(&dev));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_CARD_ERR);
}

static void test_wait_op_ignores_reboot(void)
{
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  bus.status_done = 0;
  bus.status_state = MICROSDEXP_ST_IDLE;
  bus.status_error = 0;
  assert(microsdexp_wait_for_op(&dev, 41, 5, false) == -1);
  assert(microsdexp_last_error(&dev) == MICROSDEXP_TIMEOUT);
  bus.status_done = 42;
  bus.status_state = MICROSDEXP_ST_COMPLETE;
  assert(microsdexp_wait_for_op(&dev, 41, 50, false) == 0);
  bus.status_done = 43;
  bus.status_state = MICROSDEXP_ST_TX_READY;
  assert(microsdexp_wait_for_op(&dev, 42, 50, false) == 0);
  bus.status_done = 44;
  bus.status_state = MICROSDEXP_ST_ERROR;
  bus.status_error = MICROSDEXP_ERR_CARD;
  assert(microsdexp_wait_for_op(&dev, 43, 50, false) == MICROSDEXP_ERR_CARD);
}

// ---- Shared conformance scenarios ----------------------------------------

static void test_scenario_status_failed_short(void)
{
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  struct microsdexp_status st;
  bus.fail_read = 1;
  bus.read_err = -EIO;
  assert(!microsdexp_status(&dev, &st));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(microsdexp_status(&dev, &st));
#if defined(CONFIG_MICROSDEXP_ASYNC) && CONFIG_MICROSDEXP_ASYNC
  struct microsdexp_op op;
  assert(microsdexp_begin_open_write(&dev, "/P.TXT", &op));
  bus.fail_read = 1;
  bus.read_err = -EIO;
  assert(microsdexp_poll_op(&dev, &op) == MICROSDEXP_ASYNC_IOERR);
  assert(dev.async_pending);
  bus.fail_read = 0;
  assert(microsdexp_poll_op(&dev, &op) == MICROSDEXP_ASYNC_OK);
  assert(microsdexp_close(&dev));
#endif
}

static void test_scenario_nack_during_write(void)
{
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  assert(microsdexp_open_write(&dev, "/N.TXT"));
  const uint8_t data[4] = {'A', 'B', 'C', 'D'};
  bus.fail_write = 1;
  bus.write_err = -EIO;
  assert(microsdexp_write(&dev, data, sizeof(data)) == sizeof(data));
  assert(microsdexp_close(&dev));
  assert(microsdexp_open_read(&dev, "/N.TXT"));
  uint8_t out[8] = {0};
  assert(microsdexp_read(&dev, out, 4) == 4);
  assert(memcmp(out, "ABCD", 4) == 0);
  assert(microsdexp_close(&dev));
}

static void test_scenario_interrupted_append(void)
{
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  assert(microsdexp_open_append(&dev, "/A.TXT"));
  assert(microsdexp_write(&dev, (const uint8_t *)"AAAA", 4) == 4);
  bus.fail_write = 1;
  bus.write_err = -EIO;
  assert(microsdexp_write(&dev, (const uint8_t *)"BBBB", 4) == 0);
  assert(microsdexp_close(&dev));
  assert(microsdexp_open_read(&dev, "/A.TXT"));
  uint8_t out[8] = {0};
  assert(microsdexp_read(&dev, out, 4) == 4);
  assert(memcmp(out, "AAAA", 4) == 0);
  assert(microsdexp_close(&dev));
  assert(microsdexp_open_append(&dev, "/A.TXT"));
  assert(microsdexp_write(&dev, (const uint8_t *)"CCCC", 4) == 4);
  assert(microsdexp_close(&dev));
  assert(microsdexp_open_read(&dev, "/A.TXT"));
  memset(out, 0, sizeof(out));
  assert(microsdexp_read(&dev, out, 8) == 8);
  assert(memcmp(out, "AAAACCCC", 8) == 0);
  assert(microsdexp_close(&dev));
}

static void test_scenario_repeated_close_sync(void)
{
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  assert(microsdexp_open_write(&dev, "/REP.TXT"));
  assert(microsdexp_write(&dev, (const uint8_t *)"data", 4) == 4);
  assert(microsdexp_sync(&dev));
  assert(microsdexp_sync(&dev));
  assert(microsdexp_close(&dev));
  assert(microsdexp_close(&dev));
  assert(microsdexp_open_read(&dev, "/REP.TXT"));
  uint8_t out[8] = {0};
  assert(microsdexp_read(&dev, out, 4) == 4);
  assert(memcmp(out, "data", 4) == 0);
  assert(microsdexp_close(&dev));
}

static void test_scenario_seek_eof_read(void)
{
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  assert(microsdexp_write_file(&dev, "/EOF.TXT",
                               (const uint8_t *)"ABCDEF", 6));
  assert(microsdexp_open_read(&dev, "/EOF.TXT"));
  assert(microsdexp_seek(&dev, 100, 0));
  uint8_t out[4] = {0xAA, 0xAA, 0xAA, 0xAA};
  assert(microsdexp_read(&dev, out, 4) == 0);
  assert(microsdexp_last_error(&dev) == MICROSDEXP_OK);
  assert(microsdexp_close(&dev));
}

static void test_scenario_mixed_read_write(void)
{
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  assert(microsdexp_write_file(&dev, "/MIX.TXT",
                               (const uint8_t *)"0123456789", 10));
  assert(microsdexp_open_read_write(&dev, "/MIX.TXT"));
  assert(microsdexp_seek(&dev, 4, 0));
  assert(microsdexp_write(&dev, (const uint8_t *)"XX", 2) == 2);
  assert(microsdexp_close(&dev));
  assert(microsdexp_open_read(&dev, "/MIX.TXT"));
  uint8_t out[16] = {0};
  assert(microsdexp_read(&dev, out, 10) == 10);
  assert(memcmp(out, "0123XX6789", 10) == 0);
  assert(microsdexp_close(&dev));
}

static void test_scenario_capability_reserved(void)
{
  test_malformed_frames_fail();
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x80000000UL, 0xFFFF0000UL, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  struct microsdexp_caps caps;
  assert(microsdexp_capabilities(&dev, &caps));
  assert(!microsdexp_supports_a(&dev, 1UL << 24));
  assert(!microsdexp_supports_a(&dev, 1UL << 25));
  assert(!microsdexp_supports_b(&dev, 1UL << 8));
  assert(!microsdexp_supports_b(&dev, 1UL << 10));
  assert(!microsdexp_supports(&dev, MICROSDEXP_CAP_SEEK));
}

static void test_scenario_reboot_pending(void)
{
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
#if defined(CONFIG_MICROSDEXP_ASYNC) && CONFIG_MICROSDEXP_ASYNC
  struct microsdexp_op op;
  assert(microsdexp_begin_open_write(&dev, "/R.TXT", &op));
  assert(microsdexp_file_open(&dev));
  microsdexp_reboot(&dev);
  assert(!microsdexp_file_open(&dev));
  bus.caps_ready = 0;
  struct microsdexp_caps caps;
  assert(!microsdexp_capabilities(&dev, &caps));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  assert(microsdexp_capabilities(&dev, &caps));
  assert(microsdexp_supports(&dev, MICROSDEXP_CAP_SEEK));
  assert(microsdexp_poll_op(&dev, &op) == MICROSDEXP_ASYNC_OK);
  assert(!microsdexp_file_open(&dev));
#endif
}

static void test_scenario_pending_query_refusal(void)
{
#if defined(CONFIG_MICROSDEXP_ASYNC) && CONFIG_MICROSDEXP_ASYNC
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  struct microsdexp_op op;
  assert(microsdexp_begin_open_write(&dev, "/P.TXT", &op));
  int before = bus.ops;
  bool flag = false;
  uint32_t size = 1;
  uint64_t size64 = 1;
  uint8_t byte = 0;
  assert(!microsdexp_exists(&dev, "/x", &flag));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(!microsdexp_is_directory(&dev, "/x", &flag));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(!microsdexp_file_size(&dev, "/x", &size));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(!microsdexp_file_size64(&dev, "/x", &size64));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(!microsdexp_sync(&dev));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(!microsdexp_open_read(&dev, "/x"));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(!microsdexp_open_write(&dev, "/x"));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(!microsdexp_open_append(&dev, "/x"));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(!microsdexp_open_read_write(&dev, "/x"));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(!microsdexp_seek(&dev, 0, 0));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(!microsdexp_format(&dev, 0));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(!microsdexp_close(&dev));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(!microsdexp_mkdir(&dev, "/DIR"));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(microsdexp_read(&dev, &byte, 1) == 0);
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(microsdexp_write(&dev, &byte, 1) == 0);
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  struct microsdexp_op op2;
  assert(!microsdexp_begin_open_write(&dev, "/x", &op2));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(bus.ops == before);
  assert(microsdexp_poll_op(&dev, &op) == MICROSDEXP_ASYNC_OK);
  assert(microsdexp_close(&dev));
#endif
}

static void test_scenario_mode_switch(void)
{
  test_capability_gate_blocks_locally();
}

static void test_scenario_multiple_addresses(void)
{
  test_two_instances_independent_handles();
}

static void test_scenario_timeout_retry(void)
{
  test_wait_op_ignores_reboot();
}

static void test_scenario_malformed_stream(void)
{
  test_malformed_frames_fail();
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  bus.fail_read = 1;
  bus.read_err = -EIO;
  assert(microsdexp_module_clock_hz(&dev) == 0);
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
}

static void test_scenario_unexpected_bus_response(void)
{
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  bus.reject_address = 0x6E;
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == -ENODEV);
  assert(microsdexp_last_error(&dev) == MICROSDEXP_NO_MODULE);
}

static void test_scenario_metadata_query_guard(void)
{
  test_metadata_queries_refused_during_write_session();
  test_metadata_query_failure_leaves_read_cursor();
}

static void test_scenario_zero_write_sync(void)
{
  test_zero_write_sync_preserves_failed_seek_error();
}

static void test_scenario_opdone_wrap(void)
{
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  bus.status_done = 0;
  bus.status_state = MICROSDEXP_ST_COMPLETE;
  bus.status_error = 0;
  assert(microsdexp_wait_for_op(&dev, 255, 50, false) == 0);
  assert(microsdexp_last_error(&dev) == MICROSDEXP_OK);
  bus.status_done = 0;
  bus.status_state = MICROSDEXP_ST_IDLE;
  bus.status_error = 0;
  assert(microsdexp_wait_for_op(&dev, 0, 5, false) == -1);
  assert(microsdexp_last_error(&dev) == MICROSDEXP_TIMEOUT);
}

static void test_scenario_queue_full_overflow(void)
{
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  assert(microsdexp_write_file(&dev, "/Q.TXT",
                               (const uint8_t *)"data", 4));
  uint64_t size = 0;
  bus.status_error = MICROSDEXP_ERR_QUEUE;
  assert(!microsdexp_file_size64(&dev, "/Q.TXT", &size));
  assert(size == 0);
  assert(microsdexp_last_error(&dev) == MICROSDEXP_QUEUE_FULL);
  bus.status_error = MICROSDEXP_ERR_OVERFLOW;
  assert(!microsdexp_file_size64(&dev, "/Q.TXT", &size));
  assert(size == 0);
  assert(microsdexp_last_error(&dev) == MICROSDEXP_OVERFLOW);
  bus.status_error = -1;
  assert(microsdexp_file_size64(&dev, "/Q.TXT", &size));
  assert(size == 4);
  assert(microsdexp_open_read(&dev, "/Q.TXT"));
  uint8_t out[8] = {0};
  assert(microsdexp_read(&dev, out, 4) == 4);
  assert(memcmp(out, "data", 4) == 0);
  assert(microsdexp_close(&dev));
}

static void test_scenario_interrupted_streaming_write(void)
{
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  assert(microsdexp_open_write(&dev, "/IS.TXT"));
  assert(microsdexp_write(&dev, (const uint8_t *)"FIRST-", 6) == 6);
  bus.status_state = MICROSDEXP_ST_ERROR;
  bus.status_error = MICROSDEXP_ERR_CARD;
  assert(microsdexp_write(&dev, (const uint8_t *)"SECOND", 6) == 0);
  assert(microsdexp_last_error(&dev) == MICROSDEXP_CARD_ERR);
  assert(microsdexp_file_open(&dev));
  bus.status_state = -1;
  bus.status_error = -1;
  assert(microsdexp_close(&dev));
  assert(microsdexp_open_read(&dev, "/IS.TXT"));
  uint8_t out[16] = {0};
  assert(microsdexp_read(&dev, out, 16) == 6);
  assert(memcmp(out, "FIRST-", 6) == 0);
  assert(microsdexp_close(&dev));
  assert(microsdexp_write_file(&dev, "/IS.TXT",
                               (const uint8_t *)"retry", 5));
  assert(microsdexp_open_read(&dev, "/IS.TXT"));
  memset(out, 0, sizeof(out));
  assert(microsdexp_read(&dev, out, 16) == 5);
  assert(memcmp(out, "retry", 5) == 0);
  assert(microsdexp_close(&dev));
}

static void test_scenario_read_prefetch_seek(void)
{
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  assert(microsdexp_write_file(&dev, "/PREF.TXT",
                               (const uint8_t *)"0123456789ABCDEF", 16));
  assert(microsdexp_open_read(&dev, "/PREF.TXT"));
  assert(microsdexp_seek(&dev, 4, 0));
  uint64_t cursor = 0;
  assert(microsdexp_tell(&dev, &cursor));
  assert(cursor == 4);
  uint8_t out[32] = {0};
  assert(microsdexp_read(&dev, out, 4) == 4);
  assert(memcmp(out, "4567", 4) == 0);
  assert(microsdexp_tell(&dev, &cursor));
  assert(cursor == 8);
  assert(microsdexp_read(&dev, out, 64) == 8);
  assert(memcmp(out, "89ABCDEF", 8) == 0);
  assert(microsdexp_seek(&dev, 2, 0));
  assert(microsdexp_tell(&dev, &cursor));
  assert(cursor == 2);
  assert(microsdexp_read(&dev, out, 4) == 4);
  assert(memcmp(out, "2345", 4) == 0);
  assert(microsdexp_tell(&dev, &cursor));
  assert(cursor == 6);
  assert(microsdexp_close(&dev));
}

static void test_scenario_stale_capability_cache(void)
{
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0, 0, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  struct microsdexp_caps caps;
  assert(microsdexp_capabilities(&dev, &caps));
  int before = bus.ops;
  uint64_t size = 1;
  assert(!microsdexp_file_size64(&dev, "/S.TXT", &size));
  assert(size == 0);
  assert(microsdexp_last_error(&dev) == MICROSDEXP_UNSUPPORTED);
  assert(bus.ops == before);
  microsdexp_reboot(&dev);
  bus.caps_ready = 0;
  assert(!microsdexp_capabilities(&dev, &caps));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  assert(microsdexp_capabilities(&dev, &caps));
  assert(microsdexp_supports(&dev, MICROSDEXP_CAP_SEEK));
  assert(microsdexp_open_write(&dev, "/S.TXT"));
  assert(microsdexp_seek(&dev, 0, 0));
  assert(microsdexp_close(&dev));
}

static void test_scenario_one_open_file(void)
{
  struct device bus;
  init_bus(&bus);
  make_caps(&bus, 0x09B0090CUL, 0x00000590UL, 0);
  struct microsdexp_dev dev;
  assert(microsdexp_init_bus(&dev, &bus, 0x6E, 400000) == 0);
  assert(microsdexp_open_write(&dev, "/ONE.TXT"));
  int before = bus.ops;
  assert(!microsdexp_mkdir(&dev, "/DIR"));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(bus.ops == before);
  assert(microsdexp_close(&dev));
#if defined(CONFIG_MICROSDEXP_ASYNC) && CONFIG_MICROSDEXP_ASYNC
  struct microsdexp_op op;
  assert(microsdexp_begin_open_write(&dev, "/P1.TXT", &op));
  before = bus.ops;
  assert(!microsdexp_open_write(&dev, "/P2.TXT"));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(bus.ops == before);
  struct microsdexp_op op2;
  microsdexp_clear_error(&dev);
  assert(!microsdexp_begin_open_write(&dev, "/P2.TXT", &op2));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(bus.ops == before);
  assert(microsdexp_poll_op(&dev, &op) == MICROSDEXP_ASYNC_OK);
  assert(microsdexp_close(&dev));
  assert(microsdexp_open_write(&dev, "/P2.TXT"));
  assert(microsdexp_close(&dev));
#endif
}

static void test_scenario_write_then_read_guard(void)
{
  test_write_then_read_query_and_sync_guards();
}

struct ScenarioCase {
  const char *id;
  void (*fn)(void);
};

static const struct ScenarioCase kScenarios[] = {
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

static void run_conformance_scenarios(void)
{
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

int main(void)
{
  test_init_fails_without_module();
  test_write_errors_map();
  test_read_timeout_maps();
  test_malformed_frames_fail();
  test_status_poll_timeout_exhaustion();
  test_recovery_after_transient_error();
  test_two_instances_independent_handles();
  test_capability_gate_blocks_locally();
  test_sync_calls_refuse_while_async_pending();
  test_advertised_pin_masks_ignore_count_and_scheme_normalizes();
  test_sync_preserves_card_error();
  test_metadata_queries_refused_during_write_session();
  test_write_then_read_query_and_sync_guards();
  test_metadata_query_failure_leaves_read_cursor();
  test_sync_waits_for_delayed_commit();
  test_zero_write_sync_preserves_failed_seek_error();
  test_wait_op_ignores_reboot();
  run_conformance_scenarios();
  puts("Zephyr host tests: 40 passed");
  return 0;
}
