// Host-side file API tests for the Arduino full build (no hardware).
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Arduino.h"
#include "Wire.h"
#include "I2C_microSD_Expansion.h"
#include "conformance_vectors.h"

static unsigned long g_ms = 1000;

unsigned long millis() { return g_ms; }
void delay(unsigned long ms) { g_ms += ms; }

static void reset_wire() {
  Wire = TwoWire();
  g_ms = 1000;
}

static uint16_t caps_crc16(const uint8_t *p, size_t len) {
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

static void make_caps(uint32_t features_a = 0x09B0090CUL,
                      uint32_t features_b = 0x00000590UL,
                      uint8_t storage_mode = 0) {
  uint8_t *s = Wire.caps;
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
  uint16_t c = caps_crc16(s, 30);
  s[30] = (uint8_t)c;
  s[31] = (uint8_t)(c >> 8);
  Wire.caps_ready = 1;
}

static void test_metadata_queries_refused_during_write_session() {
  reset_wire();
  I2CmicroSD sd;
  assert(sd.begin(0x6E, 400000));
  assert(sd.openWrite("/X.TXT"));
  const uint8_t part1[4] = {'A', 'B', 'C', 'D'};
  assert(sd.write(part1, sizeof(part1)) == sizeof(part1));
  int before = Wire.transmit_count;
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
  assert(Wire.transmit_count == before);
  assert(sd.sync());
  const uint8_t part2[2] = {'E', 'F'};
  assert(sd.write(part2, sizeof(part2)) == sizeof(part2));
  assert(sd.close());

  assert(sd.openRead("/X.TXT"));
  Wire.status_result = 1;
  assert(sd.exists("/X.TXT", &found));
  assert(found);
  Wire.status_result = 0;
  assert(sd.isDirectory("/X.TXT", &isdir));
  assert(!isdir);
  Wire.status_result = 6;
  assert(sd.fileSize("/X.TXT", &size));
  assert(size == 6);
  Wire.status_result = 6;
  assert(sd.fileSize64("/X.TXT", &size64));
  assert(size64 == 6);
  uint8_t out[8] = {};
  assert(sd.read(out, 6) == 6);
  assert(memcmp(out, "ABCDEF", 6) == 0);
  assert(sd.close());
}

static void test_write_then_read_query_and_sync_guards() {
  reset_wire();
  I2CmicroSD sd;
  assert(sd.begin(0x6E, 400000));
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
  int before = Wire.transmit_count;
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
  assert(Wire.transmit_count == before);
  Wire.status_result = 0;
  Wire.commit_delay_polls = 2;
  Wire.commit_final_result = 100;
  Wire.commit_poll_count = 0;
  assert(sd.sync());
  assert(Wire.commit_poll_count == 2);
  assert(sd.close());
}

static void test_metadata_query_failure_leaves_read_cursor() {
  reset_wire();
  I2CmicroSD sd;
  assert(sd.begin(0x6E, 400000));
  assert(sd.writeFile("/R.TXT", (const uint8_t *)"READ", 4));
  assert(sd.openRead("/R.TXT"));
  uint8_t out[4] = {};
  assert(sd.read(out, 2) == 2);
  assert(memcmp(out, "RE", 2) == 0);
  uint32_t size = 99;
  Wire.fail_next_transmit = 1;
  Wire.fail_error = 4;
  assert(!sd.fileSize("/R.TXT", &size));
  assert(sd.lastError() != MICROSDEXP_OK);
  assert(sd.read(out + 2, 2) == 2);
  assert(memcmp(out + 2, "AD", 2) == 0);
  assert(sd.close());
}

static void test_sync_waits_for_delayed_commit() {
  reset_wire();
  I2CmicroSD sd;
  assert(sd.begin(0x6E, 400000));
  assert(sd.openWrite("/D.TXT"));
  const uint8_t data[4] = {1, 2, 3, 4};
  assert(sd.write(data, sizeof(data)) == sizeof(data));
  Wire.status_result = 0;
  Wire.commit_delay_polls = 2;
  Wire.commit_final_result = 4;
  Wire.commit_poll_count = 0;
  assert(sd.sync());
  assert(Wire.commit_poll_count == 2);
  assert(sd.lastError() == MICROSDEXP_OK);
  assert(sd.close());
}

static void test_zero_write_sync_preserves_failed_seek_error() {
  reset_wire();
  I2CmicroSD sd;
  assert(sd.begin(0x6E, 400000));
  assert(sd.openWrite("/ZS.TXT"));
  Wire.status_state = MICROSDEXP_ST_ERROR;
  Wire.status_error = MICROSDEXP_ERR_INVALID;
  assert(!sd.seek(2, 0));
  assert(sd.lastError() == MICROSDEXP_INVALID);
  int before = Wire.transmit_count;
  assert(sd.sync());
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(Wire.transmit_count == before);
  Wire.status_state = -1;
  Wire.status_error = -1;
  assert(sd.close());
}

static void test_sync_refuses_while_async_pending() {
  reset_wire();
  I2CmicroSD sd;
  assert(sd.begin(0x6E, 400000));
  Wire.status_done = 5;
  MicroSDExpOp op;
  assert(sd.beginOpenWrite("/P.TXT", op));
  int before = Wire.transmit_count;
  assert(!sd.sync());
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(Wire.transmit_count == before);
  Wire.status_done = 6;
  assert(sd.pollOp(op) == MicroSDExpOpStatus::Ok);
  assert(sd.fileOpen());
  Wire.status_done = -1;
  assert(sd.close());
}

// ---- Shared conformance scenarios ----------------------------------------

static void test_scenario_status_failed_short() {
  reset_wire();
  I2CmicroSD sd;
  assert(sd.begin(0x6E, 400000));
  bool found = true;
  Wire.fail_next_read = 4;
  assert(!sd.exists("/x", &found));
  assert(!found);
  assert(sd.lastError() == MICROSDEXP_NO_MODULE);
  found = false;
  assert(sd.exists("/X.TXT", &found));
  assert(sd.lastError() == MICROSDEXP_OK);

  MicroSDExpOp op;
  assert(sd.beginOpenWrite("/P.TXT", op));
  Wire.fail_next_read = 1;
  assert(sd.pollOp(op) == MicroSDExpOpStatus::IoError);
  assert(!sd.sync());
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(sd.pollOp(op) == MicroSDExpOpStatus::Ok);
  assert(sd.close());
}

static void test_scenario_nack_during_write() {
  reset_wire();
  I2CmicroSD sd;
  assert(sd.begin(0x6E, 400000));
  assert(sd.openWrite("/N.TXT"));
  const uint8_t data[4] = {'A', 'B', 'C', 'D'};
  Wire.fail_next_transmit = 1;
  Wire.fail_error = 4;
  assert(sd.write(data, sizeof(data)) == sizeof(data));
  assert(sd.close());
  assert(sd.openRead("/N.TXT"));
  uint8_t out[8] = {};
  assert(sd.read(out, 4) == 4);
  assert(memcmp(out, "ABCD", 4) == 0);
  assert(sd.close());
}

static void test_scenario_interrupted_append() {
  reset_wire();
  I2CmicroSD sd;
  assert(sd.begin(0x6E, 400000));
  assert(sd.openAppend("/A.TXT"));
  assert(sd.write((const uint8_t *)"AAAA", 4) == 4);
  Wire.fail_next_transmit = 1;
  Wire.fail_error = 4;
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

static void test_scenario_repeated_close_sync() {
  reset_wire();
  I2CmicroSD sd;
  assert(sd.begin(0x6E, 400000));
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

static void test_scenario_seek_eof_read() {
  reset_wire();
  make_caps();
  I2CmicroSD sd;
  assert(sd.begin(0x6E, 400000));
  assert(sd.writeFile("/EOF.TXT", (const uint8_t *)"ABCDEF", 6));
  assert(sd.openRead("/EOF.TXT"));
  assert(sd.seek(100, 0));
  uint8_t out[4] = {0xAA, 0xAA, 0xAA, 0xAA};
  assert(sd.read(out, 4) == 0);
  assert(sd.lastError() == MICROSDEXP_OK);
  assert(sd.close());
}

static void test_scenario_mixed_read_write() {
  reset_wire();
  make_caps();
  I2CmicroSD sd;
  assert(sd.begin(0x6E, 400000));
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

static void test_scenario_capability_reserved() {
  reset_wire();
  I2CmicroSD sd;
  assert(sd.begin(0x6E, 400000));
  Capabilities caps;
  assert(!sd.capabilities(&caps));
  assert(sd.lastError() == MICROSDEXP_INVALID);

  reset_wire();
  make_caps(0x80000000UL, 0xFFFF0000UL, 0);
  I2CmicroSD sd2;
  assert(sd2.begin(0x6E, 400000));
  assert(sd2.capabilities(&caps));
  assert(!sd2.supportsA(CapABit::CARD_PRESENT));
  assert(!sd2.supportsA(CapABit::FILE_CRC32_BEGIN));
  assert(!sd2.supportsB(CapBBit::EXFAT));
  assert(!sd2.supportsB(CapBBit::NEO_LOOP));
  assert(!sd2.supports(MICROSDEXP_CAP_SEEK));
}

static void test_scenario_reboot_pending() {
  reset_wire();
  make_caps();
  I2CmicroSD sd;
  assert(sd.begin(0x6E, 400000));
  MicroSDExpOp op;
  assert(sd.beginOpenWrite("/R.TXT", op));
  assert(sd.fileOpen());
  sd.reboot();
  assert(!sd.fileOpen());
  Wire.caps_ready = 0;
  Capabilities caps;
  assert(!sd.capabilities(&caps));
  assert(sd.lastError() == MICROSDEXP_INVALID);
  make_caps();
  assert(sd.capabilities(&caps));
  assert(sd.supports(MICROSDEXP_CAP_SEEK));
  assert(sd.pollOp(op) == MicroSDExpOpStatus::Ok);
  assert(!sd.fileOpen());
}

static void test_scenario_pending_query_refusal() {
  reset_wire();
  make_caps();
  I2CmicroSD sd;
  assert(sd.begin(0x6E, 400000));
  MicroSDExpOp op;
  assert(sd.beginOpenWrite("/P.TXT", op));
  int before = Wire.transmit_count;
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
  assert(!sd.openAppend("/x"));
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(!sd.openReadWrite("/x"));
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
  MicroSDExpOp op2;
  assert(!sd.beginOpenWrite("/x", op2));
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(!sd.beginClose(op2));
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(!sd.beginQuery(MICROSDEXP_CMD_FILE_EXISTS, "/x", op2));
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(Wire.transmit_count == before);
  assert(sd.pollOp(op) == MicroSDExpOpStatus::Ok);
  assert(sd.close());
}

static void test_scenario_mode_switch() {
  reset_wire();
  make_caps(0x09B0090CUL, 0x00000590UL, 1);
  I2CmicroSD sd;
  assert(sd.begin(0x6E, 400000));
  int before = Wire.transmit_count;
  assert(!sd.openWrite("/RAW.TXT"));
  assert(sd.lastError() == MICROSDEXP_WRONG_MODE);
  assert(Wire.transmit_count == before);
}

static void test_scenario_multiple_addresses() {
  reset_wire();
  I2CmicroSD a;
  I2CmicroSD b;
  assert(a.begin(0x6E, 400000));
  assert(b.begin(0x6F, 400000));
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

static void test_scenario_timeout_retry() {
  reset_wire();
  I2CmicroSD sd;
  assert(sd.begin(0x6E, 400000));
  Wire.status_done = 0;
  assert(sd.waitForOpComplete(0, 5, false) == -1);
  assert(sd.lastError() == MICROSDEXP_TIMEOUT);
  Wire.status_done = 1;
  assert(sd.waitForOpComplete(0, 50, false) == 0);
  assert(sd.lastError() == MICROSDEXP_OK);
}

static void test_scenario_malformed_stream() {
  reset_wire();
  I2CmicroSD sd;
  assert(sd.begin(0x6E, 400000));
  Capabilities caps;
  assert(!sd.capabilities(&caps));
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(sd.moduleClockHz() == 0);
  assert(sd.lastError() == MICROSDEXP_INVALID);
}

static void test_scenario_unexpected_bus_response() {
  reset_wire();
  make_caps();
  Wire.status_rev = 1;
  I2CmicroSD sd;
  assert(!sd.begin(0x6E, 400000));
  assert(sd.lastError() == MICROSDEXP_NO_MODULE);
}

static void test_scenario_metadata_query_guard() {
  test_metadata_queries_refused_during_write_session();
  test_metadata_query_failure_leaves_read_cursor();
}

static void test_scenario_zero_write_sync() {
  test_zero_write_sync_preserves_failed_seek_error();
}

static void test_scenario_opdone_wrap() {
  reset_wire();
  I2CmicroSD sd;
  assert(sd.begin(0x6E, 400000));
  Wire.status_done = 0;
  Wire.status_state = MICROSDEXP_ST_COMPLETE;
  Wire.status_error = 0;
  assert(sd.waitForOpComplete(255, 50, false) == 0);
  assert(sd.lastError() == MICROSDEXP_OK);
  Wire.status_done = 0;
  Wire.status_state = MICROSDEXP_ST_IDLE;
  Wire.status_error = 0;
  assert(sd.waitForOpComplete(0, 5, false) == -1);
  assert(sd.lastError() == MICROSDEXP_TIMEOUT);
}

static void test_scenario_queue_full_overflow() {
  reset_wire();
  make_caps();
  I2CmicroSD sd;
  assert(sd.begin(0x6E, 400000));
  assert(sd.writeFile("/Q.TXT", (const uint8_t *)"data", 4));
  uint64_t size = 0;
  Wire.status_error = MICROSDEXP_ERR_QUEUE;
  assert(!sd.fileSize64("/Q.TXT", &size));
  assert(size == 0);
  assert(sd.lastError() == MICROSDEXP_QUEUE_FULL);
  Wire.status_error = MICROSDEXP_ERR_OVERFLOW;
  assert(!sd.fileSize64("/Q.TXT", &size));
  assert(size == 0);
  assert(sd.lastError() == MICROSDEXP_OVERFLOW);
  Wire.status_error = -1;
  assert(sd.fileSize64("/Q.TXT", &size));
  assert(size == 4);
  assert(sd.openRead("/Q.TXT"));
  uint8_t out[8] = {};
  assert(sd.read(out, 4) == 4);
  assert(memcmp(out, "data", 4) == 0);
  assert(sd.close());
}

static void test_scenario_interrupted_streaming_write() {
  reset_wire();
  make_caps();
  I2CmicroSD sd;
  assert(sd.begin(0x6E, 400000));
  assert(sd.openWrite("/IS.TXT"));
  assert(sd.write((const uint8_t *)"FIRST-", 6) == 6);
  Wire.status_state = MICROSDEXP_ST_ERROR;
  Wire.status_error = MICROSDEXP_ERR_CARD;
  assert(sd.write((const uint8_t *)"SECOND", 6) == 0);
  assert(sd.lastError() == MICROSDEXP_CARD_ERR);
  assert(sd.fileOpen());
  Wire.status_state = -1;
  Wire.status_error = -1;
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

static void test_scenario_read_prefetch_seek() {
  reset_wire();
  make_caps();
  I2CmicroSD sd;
  assert(sd.begin(0x6E, 400000));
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

static void test_scenario_stale_capability_cache() {
  reset_wire();
  make_caps(0, 0, 0);
  I2CmicroSD sd;
  assert(sd.begin(0x6E, 400000));
  Capabilities caps;
  assert(sd.capabilities(&caps));
  int before = Wire.transmit_count;
  uint64_t size = 1;
  assert(!sd.fileSize64("/S.TXT", &size));
  assert(size == 0);
  assert(sd.lastError() == MICROSDEXP_UNSUPPORTED);
  assert(Wire.transmit_count == before);
  sd.reboot();
  Wire.caps_ready = 0;
  assert(!sd.capabilities(&caps));
  assert(sd.lastError() == MICROSDEXP_INVALID);
  make_caps();
  assert(sd.capabilities(&caps));
  assert(sd.supports(MICROSDEXP_CAP_SEEK));
  assert(sd.openWrite("/S.TXT"));
  assert(sd.seek(0, 0));
  assert(sd.close());
}

static void test_scenario_one_open_file() {
  reset_wire();
  make_caps();
  I2CmicroSD sd;
  assert(sd.begin(0x6E, 400000));
  assert(sd.openWrite("/ONE.TXT"));
  int before = Wire.transmit_count;
  assert(!sd.mkdir("/DIR"));
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(Wire.transmit_count == before);
  assert(sd.close());

  MicroSDExpOp op;
  assert(sd.beginOpenWrite("/P1.TXT", op));
  before = Wire.transmit_count;
  assert(!sd.openWrite("/P2.TXT"));
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(Wire.transmit_count == before);
  MicroSDExpOp op2;
  sd.clearError();
  assert(!sd.beginOpenWrite("/P2.TXT", op2));
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(Wire.transmit_count == before);
  assert(sd.pollOp(op) == MicroSDExpOpStatus::Ok);
  assert(sd.close());
  assert(sd.openWrite("/P2.TXT"));
  assert(sd.close());
}

static void test_scenario_write_then_read_guard() {
  test_write_then_read_query_and_sync_guards();
}

struct ScenarioCase {
  const char *id;
  void (*fn)();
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

static void run_conformance_scenarios() {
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

static void test_two_modules_shared_bus() {
  reset_wire();
  I2CmicroSD a;
  I2CmicroSD b;
  assert(a.begin(0x6E, 400000));
  assert(b.begin(0x6F, 400000));
  assert(a.openWrite("/A.TXT"));
  assert(!b.fileOpen());
  assert(b.openWrite("/B.TXT"));
  assert(b.fileOpen());
  assert(a.close());
  assert(!a.fileOpen());
  assert(b.fileOpen());
  assert(b.close());
  assert(!b.fileOpen());
}

int main() {
  test_two_modules_shared_bus();
  test_metadata_queries_refused_during_write_session();
  test_write_then_read_query_and_sync_guards();
  test_metadata_query_failure_leaves_read_cursor();
  test_sync_waits_for_delayed_commit();
  test_zero_write_sync_preserves_failed_seek_error();
  test_sync_refuses_while_async_pending();
  run_conformance_scenarios();
  puts("Arduino host tests: 30 passed");
  return 0;
}
