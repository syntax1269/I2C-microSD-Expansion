/* ============================================================================
   FileSizeCheck — ask how big a file is, then read exactly that much
   ============================================================================

   WHAT YOU WILL LEARN
     * how to create a file and append to it,
     * how to query the size the module reports for it,
     * how to size a read from that number instead of guessing.

   WHAT YOU NEED
     * the module, a FAT16/FAT32/exFAT card and 2-wire I2C wiring,
     * a serial console at 115200 baud.

   WHAT YOU WILL SEE
       file size: 17 bytes (expected 17)
       read back: HELLO-1234+APPEND
       OK - size and contents match

   WHY NOT JUST READ A FIXED BUFFER?
     A read stops at end of file, so a blind read of 1024 bytes is harmless
     but wasteful, and a buffer smaller than the file silently truncates your
     data. Querying the size first lets you allocate the right buffer (or
     stream in chunks, as BasicReadWrite does) and lets you detect a file
     that is not the size you expect - the usual sign of an interrupted write.
   ========================================================================= */

#include <Wire.h>
#include <I2C_microSD_Expansion.h>

I2CmicroSD microSDexp;

// The two pieces we will write, then read back as one file.
static const uint8_t kPart1[] = {'H', 'E', 'L', 'L', 'O', '-', '1', '2', '3', '4'};
static const uint8_t kPart2[] = {'+', 'A', 'P', 'P', 'E', 'N', 'D'};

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

  const char *path = "SIZECHK.BIN";

  // ---- 1. Create the file with the first part -----------------------------
  MicroSDExpFile *w = openFile(&microSDexp, path, "w");
  if (!w) {
    Serial.println(F("could not create SIZECHK.BIN"));
    return;
  }
  fileWrite(w, kPart1, sizeof(kPart1));
  // close() commits the bytes, so the size query below sees all of part 1.
  if (!fileClose(w)) {
    Serial.println(F("close after part 1 failed"));
    return;
  }

  // ---- 2. Append the second part -----------------------------------------
  // "a" opens for append: the existing bytes stay, new bytes go after them.
  MicroSDExpFile *a = openFile(&microSDexp, path, "a");
  if (!a) {
    Serial.println(F("could not open SIZECHK.BIN for append"));
    return;
  }
  fileWrite(a, kPart2, sizeof(kPart2));
  fileClose(a);  // append commits each chunk; close is still good hygiene

  // ---- 3. Ask the module for the size ------------------------------------
  // The checked form tells "size is 0" apart from "the query failed".
  uint32_t size = 0;
  if (!microSDexp.fileSize(path, &size)) {
    Serial.print(F("size query failed, error "));
    Serial.println((int)microSDexp.lastError());
    return;
  }
  const uint32_t expected = sizeof(kPart1) + sizeof(kPart2);
  Serial.print(F("file size: "));
  Serial.print((unsigned long)size);
  Serial.print(F(" bytes (expected "));
  Serial.print((unsigned long)expected);
  Serial.println(F(")"));

  if (size != expected) {
    Serial.println(F("size is not what we wrote - was the write interrupted?"));
    return;
  }

  // ---- 4. Read exactly that many bytes -----------------------------------
  MicroSDExpFile *r = openFile(&microSDexp, path, "r");
  if (!r) {
    Serial.println(F("could not reopen SIZECHK.BIN for reading"));
    return;
  }

  // The buffer is sized for this demo. In a real sketch either cap it and
  // stream (see BasicReadWrite), or allocate from the reported size when the
  // file is known to be small.
  uint8_t buf[64];
  const size_t want = size < sizeof(buf) ? (size_t)size : sizeof(buf);
  const size_t got = fileRead(r, buf, want);
  fileClose(r);

  // ---- 5. Compare against what we wrote ----------------------------------
  bool ok = (got == expected);
  for (size_t i = 0; ok && i < sizeof(kPart1); i++) {
    if (buf[i] != kPart1[i]) {
      ok = false;
    }
  }
  for (size_t i = 0; ok && i < sizeof(kPart2); i++) {
    if (buf[sizeof(kPart1) + i] != kPart2[i]) {
      ok = false;
    }
  }

  // Print the text form only when the bytes really are printable text.
  buf[got] = 0;
  Serial.print(F("read back: "));
  Serial.println((const char *)buf);
  Serial.println(ok ? F("OK - size and contents match")
                    : F("MISMATCH - the file does not match what was written"));
}

void loop() {}

/* NEXT
     * examples/BasicReadWrite - read a file too large for RAM, in chunks,
                                with a checksum that proves every byte,
     * examples/CheckedQueries - more on checked versus plain queries.
*/
