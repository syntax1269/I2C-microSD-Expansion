/* ============================================================================
   BasicReadWrite — stream 64 KB to the card and prove every byte came back
   ============================================================================

   WHAT YOU WILL LEARN
     * stream a file that is far larger than the host's RAM,
     * let the library handle flow control for you,
     * verify a whole transfer with a running checksum (CRC-32),
     * why a read buffer can be larger than the module's own buffers.

   WHAT YOU NEED
     * the module, a FAT16/FAT32/exFAT card with at least 64 KB free, 2-wire I2C wiring,
     * a serial console at 115200 baud.

   WHAT YOU WILL SEE
       wrote 65536 bytes in 1450 ms
       read 65536 bytes, mismatches 0, crc32 D660AF09
       OK - 64 KB written and verified

   THE PATTERN
     Write in 64-byte blocks (the module's natural write block), close to
     commit, then read the file back in larger chunks and compare each byte
     against the same formula that generated it. The CRC-32 at the end is a
     single number that covers the whole file: if it matches, every byte
     arrived intact.

   WHY 64-BIT? IT IS NOT.
     The generator is two multiplications and a mask, so it costs nothing and
     produces a non-repeating pattern that catches offset and byte-order bugs
     that a constant fill would hide. The same formula - and therefore the
     same CRC - is used by every port of this library, which makes the number
     a portable sanity check.
   ========================================================================= */

#include <Wire.h>
#include <I2C_microSD_Expansion.h>

I2CmicroSD microSDexp;

// ---- CRC-32 (IEEE 802.3) ---------------------------------------------------
// A running checksum: start, fold in each byte, finish. Kept here rather than
// in a library because it is four lines of teaching value and avoids a
// dependency for one example.
static uint32_t crc32_begin() {
  return 0xFFFFFFFFUL;
}

static uint32_t crc32_update(uint32_t crc, const uint8_t *data, size_t len) {
  for (size_t i = 0; i < len; i++) {
    crc ^= (uint32_t)data[i];
    for (int k = 0; k < 8; k++) {
      crc = (crc & 1) ? (0xEDB88320UL ^ (crc >> 1)) : (crc >> 1);
    }
  }
  return crc;
}

static uint32_t crc32_end(uint32_t crc) {
  return crc ^ 0xFFFFFFFFUL;
}

// The data pattern: b[i] = (i * 7 + 3) & 0xFF. Position-dependent, cheap, and
// identical on every host and port.
static inline uint8_t patternByte(uint32_t index) {
  return (uint8_t)((index * 7 + 3) & 0xFF);
}

void setup() {
  Serial.begin(115200);
  while (!Serial) {
    delay(10);
  }

#if defined(ARDUINO_ARCH_ESP32)
  // ESP32's Wire clamps requestFrom() to its receive buffer. The module can
  // stage 256 bytes across two buffers, so grow the host buffer before the
  // bus starts if you want to drain both in one go.
  Wire.setBufferSize(256);
#endif
  Wire.begin();  // custom boards: Wire.begin(sda, scl)

  if (!microSDexp.begin(0x6E, 400000)) {
    Serial.println(F("module not found - check wiring, power and address"));
    return;
  }

#if I2CMICROSD_READ_CHUNK_MAX > 128
  // Ask for 256 bytes per READ drain now that the host buffer allows it.
  // The default 128 is safe on every board; 256 halves the STATUS polling.
  microSDexp.setReadChunkBytes(256);
#endif

  const uint32_t kBytes = 65536;
  const char *path = "EXAMPLE64.BIN";

  // ---- 1. Write the file -------------------------------------------------
  MicroSDExpFile *w = openFile(&microSDexp, path, "w");
  if (!w) {
    Serial.println(F("could not create EXAMPLE64.BIN - is the card present?"));
    return;
  }

  const uint32_t t0 = millis();
  uint8_t chunk[64];  // one module write block
  for (uint32_t off = 0; off < kBytes; off += sizeof(chunk)) {
    // The last block may be shorter; never send more than the chunk holds.
    const size_t n = (kBytes - off) > sizeof(chunk) ? sizeof(chunk) : (kBytes - off);
    for (size_t i = 0; i < n; i++) {
      chunk[i] = patternByte(off + i);
    }
    // fileWrite() is flow-paced: it waits while the module's buffers are full,
    // so a short return here really is an error, not back-pressure.
    if (fileWrite(w, chunk, n) != n) {
      Serial.println(F("write failed part way - check the card"));
      fileClose(w);
      return;
    }
  }
  // close() waits for the bytes to be committed. Skipping it can lose the
  // tail of the file, so treat a failed close as a failed write.
  if (!fileClose(w)) {
    Serial.println(F("close failed - data may not be committed"));
    return;
  }
  Serial.print(F("wrote "));
  Serial.print((unsigned long)kBytes);
  Serial.print(F(" bytes in "));
  Serial.print((unsigned long)(millis() - t0));
  Serial.println(F(" ms"));

  // ---- 2. Read it back and verify ---------------------------------------
  MicroSDExpFile *r = openFile(&microSDexp, path, "r");
  if (!r) {
    Serial.println(F("could not reopen EXAMPLE64.BIN for reading"));
    return;
  }

  uint32_t crc = crc32_begin();
  uint32_t got = 0;       // bytes read
  uint32_t mism = 0;      // bytes that did not match the pattern
  uint8_t buf[256];       // larger than the module's buffers is fine: read()
                          // returns at most one module chunk per call
  while (got < kBytes) {
    const size_t want = (kBytes - got) > sizeof(buf) ? sizeof(buf) : (kBytes - got);
    const size_t n = fileRead(r, buf, want);
    if (n == 0) {
      break;  // end of file (or a read error - the size check below catches it)
    }
    for (size_t i = 0; i < n; i++) {
      if (buf[i] != patternByte(got + i)) {
        mism++;
      }
    }
    crc = crc32_update(crc, buf, n);
    got += (uint32_t)n;
  }
  fileClose(r);

  const uint32_t hash = crc32_end(crc);
  Serial.print(F("read "));
  Serial.print((unsigned long)got);
  Serial.print(F(" bytes, mismatches "));
  Serial.print((unsigned long)mism);
  Serial.print(F(", crc32 "));
  Serial.println((unsigned long)hash, HEX);

  // All three conditions must hold: right length, no mismatched byte, and a
  // checksum that covers the whole file.
  const bool ok = (got == kBytes) && (mism == 0) && (hash == 0xD660AF09UL);
  Serial.println(ok ? F("OK - 64 KB written and verified")
                    : F("FAILED - the file does not match what was written"));

  // Keep the card tidy: uncomment to delete the test file afterwards.
  // microSDexp.remove(path);
}

void loop() {}

/* NEXT
     * examples/OneShotFiles    - much shorter writes without a handle,
     * examples/AbruptRecovery  - what happens if power or the bus goes away
                                 mid-write, and how the module recovers.
*/
