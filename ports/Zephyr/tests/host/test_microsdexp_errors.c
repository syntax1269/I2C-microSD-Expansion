/* Host-side transport and state tests for the Zephyr C driver.
 * Compile as C11 standard with the stub include directory first.
 */
#include <assert.h>
#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "I2C_microSD_Expansion.h"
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
  b->ops++;
  if (b->fail_write > 0) {
    b->fail_write--;
    return b->write_err;
  }
  const uint8_t *p = (const uint8_t *)buf;
  if (p[0] != CMD_FILENAME && p[0] != CMD_CARD_PRESENT) {
    b->op_done++;
  }
  return 0;
}

int i2c_burst_write_dt(const struct i2c_dt_spec *spec, uint8_t cmd,
                       const void *buf, uint32_t len)
{
  (void)cmd;
  (void)buf;
  (void)len;
  if (spec == NULL || spec->bus == NULL) {
    return -EINVAL;
  }
  struct device *b = (struct device *)spec->bus;
  b->ops++;
  if (b->fail_write > 0) {
    b->fail_write--;
    return b->write_err;
  }
  b->op_done++;
  return 0;
}

static void fill_status(struct device *b, uint8_t *out, size_t len)
{
  uint8_t s[12] = {0};
  s[0] = 2;
  s[1] = (uint8_t)(b->status_state >= 0 ? b->status_state
                                        : MICROSDEXP_ST_COMPLETE);
  s[2] = (uint8_t)(b->status_done >= 0 ? b->status_done : b->op_done);
  s[3] = (uint8_t)(b->status_error >= 0 ? b->status_error : 0);
  s[4] = 128;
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
  assert(!microsdexp_close(&dev));
  assert(microsdexp_last_error(&dev) == MICROSDEXP_INVALID);
  assert(bus.ops == before);
  assert(dev.async_pending);
  dev.async_pending = false;
  assert(microsdexp_open_write(&dev, "/OK.TXT"));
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
  test_wait_op_ignores_reboot();
  puts("Zephyr host tests: 12 passed");
  return 0;
}
