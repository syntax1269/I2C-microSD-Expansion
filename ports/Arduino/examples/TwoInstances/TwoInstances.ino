/* ============================================================================
   TwoInstances — two modules on one bus, completely independent
   ============================================================================

   WHAT YOU WILL LEARN
     * one I2CmicroSD object per module,
     * each object owns its own file handle, so both can have a file open,
     * one bus clock for both modules,
     * how to give the second module its own address.

   WHAT YOU NEED
     * two I2C microSD Expansion modules on the same SDA/SCL/GND rails,
     * both powered from 3.3 V or 5 V (one rail, never both),
     * the second module re-addressed - see the note below.

   SETTING THE SECOND ADDRESS
     Every module ships at 0x6E, so two modules cannot both answer. Change
     one to another address (0x6C here) with the module's address command
     and savePINMode() before you wire it in, or run this sketch with one
     module first and confirm the first address is right.
     The sketch prints which addresses answered and continues with whatever
     it found, so a single-module setup still runs.

   WHAT YOU WILL SEE (with two modules)
       module A at 0x6E: yes
       module B at 0x6C: yes
       handles are independent: yes
       A.TXT: wrote and verified 9 bytes
       B.TXT: wrote and verified 9 bytes

   WHY THIS MATTERS
     A shared handle is the classic bug when a driver keeps state in a global.
     Here each instance owns its handle and its I/O buffer, so interleaving
     two modules cannot cross the streams. Define I2CMICROSD_GLOBAL_STATE=1
     only if you deliberately want the old single-handle, smallest-RAM mode
     - and then use exactly one instance.
   ========================================================================= */

#include <string.h>

#include <Wire.h>
#include <I2C_microSD_Expansion.h>

// Two objects, two modules. Keeping them as globals is fine: each one holds
// its own fixed buffers, and no heap is used anywhere.
I2CmicroSD moduleA;
I2CmicroSD moduleB;

// Write a short text file on one module and read it back. Returns true only
// when every step succeeded, so the caller can report a real verdict.
static bool roundTrip(I2CmicroSD &dev, const char *path, const char *text) {
  MicroSDExpFile *f = openFile(&dev, path, "w");
  if (!f) {
    return false;
  }
  const size_t len = strlen(text);
  const bool wrote = fileWrite(f, (const uint8_t *)text, len) == len;
  const bool closed = fileClose(f);
  if (!wrote || !closed) {
    return false;
  }

  uint8_t buf[32];
  f = openFile(&dev, path, "r");
  if (!f) {
    return false;
  }
  const size_t got = fileRead(f, buf, sizeof(buf) - 1);
  buf[got] = 0;
  fileClose(f);
  return got == len && strcmp((const char *)buf, text) == 0;
}

void setup() {
  Serial.begin(115200);
  while (!Serial) {
    delay(10);
  }
  Wire.begin();

  // The I2C clock belongs to the controller, not to a module: setting it on
  // one instance changes the timing for every device on the bus. Configure it
  // once, then begin() each module without a clock argument.
  I2CmicroSD::configureBus(400000);

  // Probe both addresses. begin() returns false for an address that does not
  // answer, which is why the second module must be re-addressed first.
  const bool a = moduleA.begin(0x6E);
  const bool b = moduleB.begin(0x6C);
  Serial.print(F("module A at 0x6E: "));
  Serial.println(a ? F("yes") : F("no"));
  Serial.print(F("module B at 0x6C: "));
  Serial.println(b ? F("yes") : F("no"));

  // address() reports what begin() actually bound, including any fallback.
  // Comparing the handles proves the library kept the state per instance.
  Serial.print(F("handles are independent: "));
  Serial.println(moduleA.activeFile() == moduleB.activeFile() ? F("no") : F("yes"));

  // Only talk to a module that answered: a write to a missing address would
  // just time out and make the output confusing.
  if (a && roundTrip(moduleA, "A.TXT", "module A\n")) {
    Serial.println(F("A.TXT: wrote and verified 9 bytes"));
  } else if (a) {
    Serial.println(F("A.TXT: round trip failed"));
  }

  if (b && roundTrip(moduleB, "B.TXT", "module B\n")) {
    Serial.println(F("B.TXT: wrote and verified 9 bytes"));
  } else if (b) {
    Serial.println(F("B.TXT: round trip failed - is this module re-addressed?"));
  }
}

void loop() {}

/* NEXT
     * examples/DualModuleMirror - use two modules as a mirrored pair with
                                   stickyError() failover,
     * examples/Diagnostics      - print one health report per module.
*/
