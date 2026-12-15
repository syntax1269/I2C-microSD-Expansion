/* ============================================================================
   QuickStart — write a file to the card, then read it back
   ============================================================================

   WHAT YOU WILL LEARN
     * how to start the I2C bus and probe the module,
     * how to create a file, write bytes and close it safely,
     * how to open the same file for reading and get the bytes back.

   WHAT YOU NEED
     * an Arduino board with an I2C (Wire) bus,
     * the I2C microSD Expansion module with a formatted microSD card
       (FAT16, FAT32 or exFAT),
     * four wires: SDA, SCL, GND and power (3.3 V *or* 5 V - one only).

   WHAT YOU WILL SEE (115200 baud, Serial Monitor)
       module found
       wrote 33 bytes
       read back: Hello from I2C microSD Expansion!

   WHY THE MODULE DOES THE FILE WORK
     The module owns the card and the FAT16/FAT32/exFAT filesystem, so this sketch never
     includes an SD library and never talks SPI. It sends small I2C commands
     and the module does the rest - that is what keeps your sketch small and
     your pin count at two.

   BOARD NOTE
     On boards where Wire does not use the pins you wired, pass them
     explicitly: Wire.begin(SDA_PIN, SCL_PIN);  The library never reconfigures
     your pins, so this is the one place the bus is set up.
   ========================================================================= */

#include <Wire.h>
#include <I2C_microSD_Expansion.h>

// One object represents one module on the bus. A second module needs a
// second object (see examples/TwoInstances).
I2CmicroSD microSDexp;

// The text we will store. Keeping it in flash with F() on AVR boards saves
// precious SRAM; the cast to const uint8_t* is only because the file API
// works in bytes, not text.
static const char kMessage[] = "Hello from I2C microSD Expansion!";

void setup() {
  // Give yourself a serial console: every example reports what it did, and
  // that output is the fastest way to see whether the wiring is right.
  Serial.begin(115200);
  while (!Serial) {
    delay(10);  // USB-CDC boards (ESP32-S3, SAMD, RP2040) need a moment
  }

  // The sketch owns the bus, not the library. Default pins are fine on most
  // boards; use Wire.begin(sda, scl) if you wired a different pair.
  Wire.begin();

  // begin() probes the module and reads its status. 0x6E is the factory
  // address and 400 kHz a safe default for any board and cable length.
  if (!microSDexp.begin(0x6E, 400000)) {
    Serial.println(F("module not found - check wiring, power and address"));
    return;  // nothing else will work, so stop here instead of failing later
  }
  Serial.println(F("module found"));
}

void loop() {
  // setup() is the right place for a one-shot demo, but loop() keeps the
  // example restartable: comment out the two guards below to run it once.
  static bool done = false;
  if (done) {
    return;
  }
  done = true;

  // ---- 1. Write the file -------------------------------------------------
  // Open in "w" mode: create the file, or truncate it if it already exists.
  // openFile() returns a handle, or nullptr when the module rejects the path
  // (bad characters, missing directory) - always check it.
  MicroSDExpFile *file = openFile(&microSDexp, "HELLO.TXT", "w");
  if (!file) {
    Serial.print(F("could not open HELLO.TXT for writing, error "));
    Serial.println((int)microSDexp.lastError());
    return;
  }

  // Write exactly the bytes we mean: sizeof(kMessage) includes the trailing
  // NUL, so subtract it. fileWrite() flow-paces for you: if the module's
  // buffers fill it waits and retries instead of dropping bytes.
  size_t written = fileWrite(file, (const uint8_t *)kMessage, sizeof(kMessage) - 1);

  // close() returns only after the module reports the bytes written. That is
  // the committed-data point a clean restart sees, so never skip it - but it
  // is not a power-failure transaction guarantee for the card itself.
  if (!fileClose(file) || written != sizeof(kMessage) - 1) {
    Serial.println(F("write failed - is a card inserted?"));
    return;
  }
  Serial.print(F("wrote "));
  Serial.print((unsigned)written);
  Serial.println(F(" bytes"));

  // ---- 2. Read it back ---------------------------------------------------
  // "r" opens an existing file for reading. Reading is also flow-paced and
  // returns 0 at end of file.
  file = openFile(&microSDexp, "HELLO.TXT", "r");
  if (!file) {
    Serial.println(F("could not open HELLO.TXT for reading"));
    return;
  }

  // A buffer one byte larger than the largest read lets us NUL-terminate the
  // text before printing it. Never trust the file to be smaller than you
  // expect: ask for at most sizeof(buf) - 1 bytes.
  uint8_t buf[64];
  size_t got = fileRead(file, buf, sizeof(buf) - 1);
  buf[got] = 0;  // make it a C string so Serial can print it
  fileClose(file);

  Serial.print(F("read back: "));
  Serial.println((const char *)buf);

  // NEXT: examples/OneShotFiles shows the one-call helpers (writeText,
  // appendText), and examples/BasicReadWrite shows a large, verified transfer.
}
