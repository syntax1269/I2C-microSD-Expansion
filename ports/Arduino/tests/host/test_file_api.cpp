// Host-side file API tests for the Arduino full build (no hardware).
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "Arduino.h"
#include "Wire.h"
#include "I2C_microSD_Expansion.h"

static unsigned long g_ms = 1000;

unsigned long millis() { return g_ms; }
void delay(unsigned long ms) { g_ms += ms; }

static void reset_wire() {
  Wire = TwoWire();
  g_ms = 1000;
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

int main() {
  test_metadata_queries_refused_during_write_session();
  test_metadata_query_failure_leaves_read_cursor();
  test_sync_waits_for_delayed_commit();
  test_zero_write_sync_preserves_failed_seek_error();
  test_sync_refuses_while_async_pending();
  puts("Arduino host tests: 5 passed");
  return 0;
}
