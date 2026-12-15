/* ============================================================================
   LongFileName — long names, nested folders, and a directory listing
   ============================================================================

   WHAT YOU WILL LEARN
     * create three levels of folders with long (VFAT) names,
     * store several files in the deepest folder and read them back,
     * list a directory and understand the truncation rule.

   WHAT YOU NEED
     * the module, a FAT16/FAT32/exFAT card and 2-wire I2C wiring,
     * a serial console at 115200 baud.

   WHAT YOU WILL SEE
       mkdir level 1/2/3: yes yes yes
       file 1 (500 bytes): OK
       ...
       listing: 5 entries
       OK - long paths and nested folders work

   WHY LONG NAMES MATTER
     FAT's native names are 8.3 ("DATA001.BIN"). Long names are stored beside
     them and cost extra directory work, so a driver can easily get them wrong.
     The module handles it, and this sketch proves it end to end: three nested
     long directories, five files with long names, byte-verified contents, and
     a listing that returns exactly the five entries.

   PATH LENGTH
     The full path may be up to 259 characters. Each component is limited by
     the card's FAT variant; keep names well under 255 characters and this
     works on every card.
   ========================================================================= */

#include <Wire.h>
#include <I2C_microSD_Expansion.h>

I2CmicroSD microSDexp;

// A tiny deterministic generator (linear congruential) so the file contents
// can be reproduced byte for byte on the read-back without storing them.
// A library rand() would be different on every core; this is not.
static uint8_t lcgByte(uint32_t &seed) {
  seed = seed * 1664525UL + 1013904223UL;
  return (uint8_t)((seed >> 8) & 0xFF);
}

// Write `len` pseudo-random bytes to `path`, close, reopen and verify them.
static bool roundTripOne(const char *path, uint32_t len, uint32_t seed) {
  MicroSDExpFile *w = openFile(&microSDexp, path, "w");
  if (!w) {
    Serial.print(F("  could not create "));
    Serial.print(path);
    Serial.print(F(", error "));
    Serial.println((int)microSDexp.lastError());
    return false;
  }

  uint32_t s = seed;
  uint8_t chunk[64];
  uint32_t sent = 0;
  bool ok = true;
  while (sent < len) {
    const size_t n = (len - sent) > sizeof(chunk) ? sizeof(chunk) : (len - sent);
    for (size_t i = 0; i < n; i++) {
      chunk[i] = lcgByte(s);
    }
    if (fileWrite(w, chunk, n) != n) {
      ok = false;  // stop writing, but still close so the card is consistent
      break;
    }
    sent += (uint32_t)n;
  }
  if (!fileClose(w)) {
    ok = false;
  }
  if (!ok) {
    return false;
  }

  MicroSDExpFile *r = openFile(&microSDexp, path, "r");
  if (!r) {
    return false;
  }
  uint32_t s2 = seed;
  uint8_t buf[128];
  uint32_t got = 0;
  while (got < len) {
    const size_t want = (len - got) > sizeof(buf) ? sizeof(buf) : (len - got);
    const size_t n = fileRead(r, buf, want);
    if (n == 0) {
      ok = false;
      break;
    }
    for (size_t i = 0; i < n; i++) {
      if (buf[i] != lcgByte(s2)) {
        ok = false;
      }
    }
    got += (uint32_t)n;
  }
  fileClose(r);
  return ok;
}

void setup() {
  Serial.begin(115200);
  while (!Serial) {
    delay(10);
  }
  Wire.begin();

  // A modest bus speed keeps long-path traffic reliable on breadboards. Raise
  // to 400000 once your wiring is short and stable.
  if (!microSDexp.begin(0x6E, 100000)) {
    Serial.println(F("module not found - check wiring, power and address"));
    return;
  }

  // ---- 1. Create three nested folders, one level at a time ---------------
  // mkdir() needs the parent to exist, so build the path progressively. The
  // short settle delay between calls keeps the module's small command queue
  // from filling during a burst of directory work.
  const char *d1 = "LongDirectoryName_LevelOne_0123456789";
  const char *d2 = "LongDirectoryName_LevelOne_0123456789/LongDirectoryName_LevelTwo_0123456789";
  const char *d3 =
      "LongDirectoryName_LevelOne_0123456789/LongDirectoryName_LevelTwo_0123456789/"
      "LongDirectoryName_LevelThree_0123456789";

  const bool m1 = microSDexp.mkdir(d1);
  delay(200);
  const bool m2 = microSDexp.mkdir(d2);
  delay(200);
  const bool m3 = microSDexp.mkdir(d3);

  Serial.print(F("mkdir level 1/2/3: "));
  Serial.print(m1 ? F("yes") : F("no"));
  Serial.print(' ');
  Serial.print(m2 ? F("yes") : F("no"));
  Serial.print(' ');
  Serial.println(m3 ? F("yes") : F("no"));

  // mkdir() reports false for a folder that already exists, which is normal
  // on a second run; isDirectory() tells you what the tree really looks like.
  Serial.print(F("is a directory: "));
  Serial.print(microSDexp.isDirectory(d1) ? F("yes") : F("no"));
  Serial.print(' ');
  Serial.print(microSDexp.isDirectory(d2) ? F("yes") : F("no"));
  Serial.print(' ');
  Serial.println(microSDexp.isDirectory(d3) ? F("yes") : F("no"));

  // ---- 2. Five files of different sizes in the deepest folder ------------
  const uint32_t sizes[5] = {500, 1100, 800, 2000, 640};
  int failures = 0;
  for (int k = 0; k < 5; k++) {
    char path[192];
    snprintf(path, sizeof(path), "%s/LongFileName_TestData_%d_%lu.BIN", d3, k + 1,
             (unsigned long)sizes[k]);
    const bool ok = roundTripOne(path, sizes[k], 0x12345678UL + (uint32_t)k * 2654435761UL);
    Serial.print(F("  file "));
    Serial.print(k + 1);
    Serial.print(F(" ("));
    Serial.print((unsigned long)sizes[k]);
    Serial.print(F(" bytes): "));
    Serial.println(ok ? F("OK") : F("FAILED"));
    if (!ok) {
      failures++;
    }
  }

  // ---- 3. List the deepest folder ---------------------------------------
  // listDir() fills at most outCap entries and returns how many it wrote. A
  // return equal to outCap means "possibly truncated": the folder may hold
  // more. Here we expect exactly five, with room for eight, so the count is
  // exact.
  DirEntry entries[8];
  const uint8_t n = microSDexp.listDir(d3, entries, 8);
  Serial.print(F("listing: "));
  Serial.print((unsigned)n);
  Serial.println(F(" entries"));
  for (uint8_t i = 0; i < n; i++) {
    Serial.print(F("  "));
    Serial.print(entries[i].isDir ? F("DIR  ") : F("FILE "));
    Serial.print(entries[i].name);
    Serial.print(F("  "));
    Serial.print((unsigned long)entries[i].size);
    Serial.println(F(" bytes"));
  }
  if (n != 5) {
    failures++;
  }

  Serial.println(failures == 0 ? F("OK - long paths and nested folders work")
                               : F("FAILED - see the lines above"));
}

void loop() {}

/* NEXT
     * examples/FileSizeCheck - size a file before reading it,
     * examples/ConfigSaveLoad - a real config file in a namespaced folder.
*/
