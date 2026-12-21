// Host-side sync/query tests for the Arduino Tiny file-core build (no hardware).
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#include "Arduino.h"
#include "Wire.h"
#include "I2C_microSD_Expansion.h"

static unsigned long g_ms = 1000;

unsigned long millis() { return g_ms; }
void delay(unsigned long ms) { g_ms += ms; }

int main() {
  Wire = TwoWire();
  g_ms = 1000;
  I2CmicroSD sd;
  assert(sd.begin(0x6E, 400000));
  assert(sd.openWrite("ZS.TXT"));
  int before = Wire.transmit_count;
  bool found = true;
  assert(!sd.exists("ZS.TXT", &found));
  assert(!found);
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(Wire.transmit_count == before);
  before = Wire.transmit_count;
  assert(sd.sync());
  assert(sd.lastError() == MICROSDEXP_INVALID);
  assert(Wire.transmit_count == before);

  const uint8_t data[2] = {'A', 'B'};
  assert(sd.write(data, sizeof(data)) == sizeof(data));
  assert(sd.sync());
  assert(Wire.status_result == 2);
  assert(sd.lastError() == MICROSDEXP_OK);
  assert(sd.close());

  puts("Arduino Tiny host tests: 1 passed");
  return 0;
}
