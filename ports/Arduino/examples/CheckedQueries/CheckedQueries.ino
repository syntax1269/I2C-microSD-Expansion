/* ============================================================================
   CheckedQueries — tell "no" apart from "could not ask"
   ============================================================================

   WHAT YOU WILL LEARN
     * exists(), fileSize() and isDirectory() have two forms,
     * the plain form is convenient but folds a bus error into "no",
     * the checked form returns success separately from the answer.

   WHAT YOU NEED
     * the module, a FAT16/FAT32/exFAT card and 2-wire I2C wiring,
     * one file created by an earlier example (or by your own sketch).

   WHAT YOU WILL SEE
       exists(HELLO.TXT): yes
       size(HELLO.TXT):   31
       isDirectory(DIR):  no

   THE PROBLEM THIS SOLVES
     A query answers over the same bus that can fail. If the wire is loose,
     the module is rebooting, or the card was pulled, the plain call returns
     false / 0 - exactly what it returns for a file that simply is not there.
     For a log file, "not there" may be fine; for a critical config file you
     want to know the difference before you recreate it.
   ========================================================================= */

#include <Wire.h>
#include <I2C_microSD_Expansion.h>

I2CmicroSD microSDexp;

// A small helper so the sketch prints one consistent line per query.
// It takes the label as a plain string because the F() macro has a different
// type on some cores; the labels are short enough that flash placement is
// not worth the portability risk here.
static void report(const char *what, bool ok, bool value) {
  Serial.print(what);
  if (!ok) {
    Serial.println(F("query failed (bus or card error)"));
    return;
  }
  Serial.println(value ? F("yes") : F("no"));
}

void setup() {
  Serial.begin(115200);
  while (!Serial) {
    delay(10);
  }
  Wire.begin();

  if (!microSDexp.begin(0x6E, 400000)) {
    Serial.println(F("module not found - check wiring, power and address"));
    return;
  }

  // ---- Plain form: convenient, but a failed query looks like "no" --------
  // Use this when a negative answer means "do the simple thing anyway".
  bool present = microSDexp.exists("HELLO.TXT");
  Serial.print(F("exists(HELLO.TXT): "));
  Serial.println(present ? F("yes") : F("no"));

  // ---- Checked form: the bool return is "did the command work?" ----------
  // The answer arrives through the pointer, so an I2C failure cannot be
  // mistaken for "the file is missing".
  bool answered = false;
  if (microSDexp.exists("HELLO.TXT", &answered)) {
    report("exists(HELLO.TXT): ", true, answered);
  } else {
    report("exists(HELLO.TXT): ", false, false);
  }

  // fileSize() has the same pair. The checked form gives you a size you can
  // trust enough to use for a sized read (see examples/FileSizeCheck).
  uint32_t size = 0;
  if (microSDexp.fileSize("HELLO.TXT", &size)) {
    Serial.print(F("size(HELLO.TXT):   "));
    Serial.println((unsigned long)size);
  } else {
    Serial.print(F("size(HELLO.TXT):   failed, error "));
    Serial.println((int)microSDexp.lastError());
  }

  // isDirectory() is the third checked overload.
  bool isDir = false;
  if (microSDexp.isDirectory("DIR", &isDir)) {
    report("isDirectory(DIR):  ", true, isDir);
  } else {
    report("isDirectory(DIR):  ", false, false);
  }

  // lastCallOk() is a readable shorthand for lastError() == MICROSDEXP_OK
  // when you only need "did the last call succeed?".
  if (!microSDexp.lastCallOk()) {
    Serial.print(F("last call error code: "));
    Serial.println((int)microSDexp.lastError());
  }
}

void loop() {}

/* NEXT
     * examples/FileSizeCheck  - use a checked size to read exactly that many
                                 bytes instead of guessing a buffer size,
     * examples/Diagnostics    - one-page health report for support.
*/
