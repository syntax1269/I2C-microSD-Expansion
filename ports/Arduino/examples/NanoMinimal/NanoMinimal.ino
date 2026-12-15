/* ============================================================================
   NanoMinimal — the small-footprint build on a classic 2 KB-RAM board
   ============================================================================

   WHAT YOU WILL LEARN
     * build the library in its minimal flavor to fit an Uno/Nano,
     * which calls remain available and which are compiled out,
     * keep a transfer honest on a board with very little RAM.

   WHAT YOU NEED
     * an Arduino Uno or Nano (ATmega328P), the module, a FAT16/FAT32/exFAT card,
     * 2-wire I2C wiring: A4 = SDA, A5 = SCL on these boards,
     * the build flag below.

   HOW TO BUILD IT
     Arduino IDE: put  #define I2CSDMODULE_MINIMAL  at the very top of this
     sketch, before the library include (or add -DI2CSDMODULE_MINIMAL to your
     build flags in PlatformIO).

   WHAT YOU WILL SEE (115200 baud)
       === minimal build on an Uno/Nano ===
       wrote 65536 bytes in 3200 ms
       read 65536 bytes, mismatches 0, crc32 D660AF09
       OK - the minimal build round-trips 64 KB

   WHAT THE MINIMAL BUILD KEEPS
     begin, the file core (open/read/write/sync/close, one-shot helpers),
     exists, fileSize and isDirectory - plus the expansion-pin API. It drops
     mkdir/rmdir/remove, listDir, version, cardInfo, diagnostics and the
     date/time calls, uses 31-character paths instead of 259, and moves 16
     bytes per write block instead of 64. Paths longer than 31 characters, or
     a write larger than one block, are reported as errors rather than being
     silently truncated.
   ========================================================================= */

// This sketch is written for the minimal flavor. It still builds without the
// flag (every call below exists in both flavors), but on an Uno/Nano only the
// minimal build leaves comfortable flash and SRAM headroom.

#include <Wire.h>
#include <I2C_microSD_Expansion.h>

I2CmicroSD microSDexp;

// Fixed buffers: on a 2 KB-RAM board every byte of stack and heap counts, so
// nothing here allocates and nothing here is larger than it must be.
static uint8_t chunk[64];
static uint8_t buf[128];

// The same CRC-32 used by the other examples, so the number is comparable.
static uint32_t crcUpd(uint32_t c, const uint8_t *d, size_t n) {
  for (size_t i = 0; i < n; i++) {
    c ^= d[i];
    for (int k = 0; k < 8; k++) {
      c = (c & 1) ? (0xEDB88320UL ^ (c >> 1)) : (c >> 1);
    }
  }
  return c;
}

static inline uint8_t patternByte(uint32_t index) {
  return (uint8_t)((index * 7 + 3) & 0xFF);
}

void setup() {
  Serial.begin(115200);
  delay(300);  // the Uno/Nano serial port is ready almost immediately
  Wire.begin();  // A4/A5 on these boards

  Serial.println(F("=== minimal build on an Uno/Nano ==="));
  if (!microSDexp.begin(0x6E, 400000)) {
    Serial.println(F("module not found - check wiring, power and address"));
    return;
  }

  // Give the module time to finish mounting the card after power-up. The
  // first write of a fresh boot otherwise races card initialisation.
  delay(8000);

  // ---- 1. Write 64 KB in 64-byte blocks ----------------------------------
  // The minimal flavor moves 16 bytes per I2C write internally, but the
  // sketch can still hand it 64 bytes at a time: fileWrite() loops for you.
  MicroSDExpFile *w = openFile(&microSDexp, "MINI64.BIN", "w");
  if (!w) {
    Serial.println(F("could not create MINI64.BIN"));
    return;
  }
  const uint32_t t0 = millis();
  for (uint32_t off = 0; off < 65536; off += sizeof(chunk)) {
    for (size_t i = 0; i < sizeof(chunk); i++) {
      chunk[i] = patternByte(off + i);
    }
    if (fileWrite(w, chunk, sizeof(chunk)) != sizeof(chunk)) {
      Serial.println(F("write failed - check the card"));
      fileClose(w);
      return;
    }
  }
  const uint32_t writeMs = millis() - t0;
  if (!fileClose(w)) {
    Serial.println(F("close failed - data may not be committed"));
    return;
  }
  Serial.print(F("wrote 65536 bytes in "));
  Serial.print((unsigned long)writeMs);
  Serial.println(F(" ms"));

  // ---- 2. Read it back and verify ---------------------------------------
  MicroSDExpFile *r = openFile(&microSDexp, "MINI64.BIN", "r");
  if (!r) {
    Serial.println(F("could not reopen MINI64.BIN"));
    return;
  }
  uint32_t crc = 0xFFFFFFFFUL;
  uint32_t got = 0;
  uint32_t mism = 0;
  while (got < 65536) {
    const size_t want = (65536 - got) > sizeof(buf) ? sizeof(buf) : (65536 - got);
    const size_t n = fileRead(r, buf, want);
    if (n == 0) {
      break;
    }
    for (size_t i = 0; i < n; i++) {
      if (buf[i] != patternByte(got + i)) {
        mism++;
      }
    }
    crc = crcUpd(crc, buf, n);
    got += (uint32_t)n;
  }
  fileClose(r);

  const uint32_t hash = crc ^ 0xFFFFFFFFUL;
  Serial.print(F("read "));
  Serial.print((unsigned long)got);
  Serial.print(F(" bytes, mismatches "));
  Serial.print((unsigned long)mism);
  Serial.print(F(", crc32 "));
  Serial.println((unsigned long)hash, HEX);
  Serial.println((got == 65536 && mism == 0 && hash == 0xD660AF09UL)
                     ? F("OK - the minimal build round-trips 64 KB")
                     : F("FAILED - the file does not match"));

  // ---- 3. The calls the minimal build keeps -------------------------------
  // Append a byte to a text file, then query it. remove/mkdir/listDir are not
  // in this flavor, so this is the full query surface you get.
  MicroSDExpFile *a = openFile(&microSDexp, "NANO.TXT", "a");
  if (a) {
    const uint8_t bang = '!';
    fileWrite(a, &bang, 1);
    fileClose(a);
    Serial.println(F("append: OK"));
  }
  uint32_t size = 0;
  if (microSDexp.fileSize("NANO.TXT", &size)) {
    Serial.print(F("size of NANO.TXT: "));
    Serial.println((unsigned long)size);
  }
  Serial.println(microSDexp.exists("NANO.TXT") ? F("exists: yes") : F("exists: no"));
  Serial.println(microSDexp.isDirectory("/") ? F("root is a directory: yes")
                                             : F("root is a directory: no"));
  Serial.println(F("=== done ==="));
}

void loop() {
  // A slow heartbeat shows the sketch is alive without flooding the console.
  static uint32_t last = 0;
  if (millis() - last > 5000) {
    last = millis();
    Serial.println(F("heartbeat"));
  }
  delay(100);
}

/* NEXT
     * examples/Tiny85_16B - an even smaller host, with USI instead of Wire,
     * examples/Diagnostics (full build) - when you move up to a board with
                                          enough flash for the full API.
*/
