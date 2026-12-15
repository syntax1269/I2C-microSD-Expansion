/* ============================================================================
   Tiny85_16B — the smallest host: an ATtiny85 with 512 bytes of SRAM
   ============================================================================

   WHAT YOU WILL LEARN
     * build the library for a USI-only host (TinyWireM instead of Wire),
     * work with 8.3 names and 16-byte blocks,
     * report success or failure on a board that has no serial port to spare.

   WHAT YOU NEED
     * an ATtiny85 (8 KB flash, 512 B SRAM) running at 8 MHz or faster,
     * the TinyWireM library (Library Manager: "TinyWireM"),
     * the module and a FAT16/FAT32/exFAT card, 2-wire I2C wiring,
     * PB0 = SDA, PB2 = SCL, plus GND and power to the module,
     * build flag -DTinyi2cStorage for the whole build. The #define below only
       keeps this file in agreement; it does not reach the library's own
       sources, so a build without the flag links the Wire implementation.

   HOW IT REPORTS
     There is no serial console on this board (PB2 is the clock line), so the
     sketch uses a single LED on PB1:
       * off                 = started, module found,
       * solid on            = a failure (the sketch stops where it happened),
       * three short blinks  = every check passed.

   BUILD SWITCHES
     The flavor itself needs -DTinyi2cStorage for the whole build. Two switches
     change what it compiles: -DI2CMICROSD_TINY_APPEND=0 drops openAppend() and
     the append helpers (this sketch uses neither: 4588 bytes of flash and 123
     bytes of SRAM instead of 4818 / 148), and -DI2CMICROSD_TINY_PINS=1 adds
     expansion-pin control. See the README's "Tiny build switches".

   WHY 16-BYTE CHUNKS
     The Tiny build moves 16 bytes per write and uses 8.3 names ("T.BIN"),
     because TinyWireM's buffer is 32 bytes and the USI has no byte-count
     hardware. That is the price of a 512-byte SRAM budget; the API is the
     same, so the same sketch logic works when you move up to a larger board.
   ========================================================================= */

#if !defined(Tinyi2cStorage)
#define Tinyi2cStorage
#endif

#include <I2C_microSD_Expansion.h>

static I2CmicroSD microSDexp;

// Two 16-byte staging buffers: one for the write, one for the read-back. No
// heap, no String, no snprintf - the Tiny build has no room for any of them.
static uint8_t txBuf[16];
static uint8_t rxBuf[16];

#define STATUS_LED 1  // PB1

// A single place to report failure: solid LED and stop. On a board with no
// console this is the whole diagnostic channel.
static void fail() {
  digitalWrite(STATUS_LED, HIGH);
  while (true) {
    // stay here: a reset or power cycle restarts the demo
  }
}

void setup() {
  pinMode(STATUS_LED, OUTPUT);
  digitalWrite(STATUS_LED, LOW);

  // 100 kHz is the safe ceiling for the USI on this part. The library scales
  // its timeouts for a slow bus, so no extra tuning is needed here.
  if (!microSDexp.begin(0x6E, 100000)) {
    fail();
  }

  // ---- 1. Create a file and write 64 bytes in four 16-byte rounds --------
  // The 8.3 name has no directory component, which the Tiny build requires.
  MicroSDExpFile *w = openFile(&microSDexp, "T.BIN", "w");
  if (!w) {
    fail();
  }

  bool ok = true;
  for (uint8_t round = 0; round < 4; round++) {
    for (uint8_t i = 0; i < 16; i++) {
      // A position-dependent pattern: round 0 is 0x00..0x0F, round 1 is
      // 0x10..0x1F, and so on, so a misplaced block is obvious.
      txBuf[i] = (uint8_t)((round << 4) | i);
    }
    if (fileWrite(w, txBuf, sizeof(txBuf)) != sizeof(txBuf)) {
      ok = false;
    }
  }
  if (!fileClose(w) || !ok) {
    fail();
  }

  // ---- 2. The size must be exactly 64 ------------------------------------
  const uint32_t size = microSDexp.fileSize("T.BIN");
  if (size != 64) {
    fail();
  }

  // ---- 3. Read back and compare byte for byte ----------------------------
  MicroSDExpFile *r = openFile(&microSDexp, "T.BIN", "r");
  if (!r) {
    fail();
  }
  ok = true;
  for (uint8_t round = 0; round < 4; round++) {
    if (fileRead(r, rxBuf, sizeof(rxBuf)) != sizeof(rxBuf)) {
      ok = false;
    }
    for (uint8_t i = 0; i < 16; i++) {
      if (rxBuf[i] != (uint8_t)((round << 4) | i)) {
        ok = false;
      }
    }
  }
  if (!fileClose(r) || !ok) {
    fail();
  }

  // ---- 4. Clean up after ourselves --------------------------------------
  if (!microSDexp.remove("T.BIN")) {
    fail();
  }

  // ---- 5. Success: three short blinks ------------------------------------
  for (uint8_t b = 0; b < 3; b++) {
    digitalWrite(STATUS_LED, HIGH);
    delay(200);
    digitalWrite(STATUS_LED, LOW);
    delay(200);
  }
}

void loop() {}

/* NEXT
     * examples/NanoMinimal - the same minimal API on a board with a console,
     * examples/QuickStart - the full build, where every call is available.
*/
