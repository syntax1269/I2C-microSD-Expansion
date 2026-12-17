/* ============================================================================
   FilePosition — seek, tell, resume-open and 64-bit size on one file
   ============================================================================

   WHAT YOU WILL LEARN
     * how openReadWrite() opens an existing file without truncating it,
     * how seek() moves the cursor to an absolute offset and tell() asks the
       module where the cursor really is,
     * how overwriting four bytes in the middle keeps the file's length,
     * how fileSize64() reports the size as a 64-bit number,
     * how capability byte 21 (currentStorageMode) reports the storage mode:
       0 = file mode, 1 = raw block mode. If the module is in raw mode the
       file API refuses every call with MICROSDEXP_WRONG_MODE (11) before
       any bus traffic. This port has no raw-sector calls, so the module must
       be put back in file mode by a host that does (BLOCK_MODE 0).

   WHAT YOU NEED
     * the module, a FAT16/FAT32/exFAT card and 2-wire I2C wiring,
     * a serial console at 115200 baud.

   WHAT YOU WILL SEE
       storage mode: 0 (0=file, 1=raw)
       size: 16 bytes
       resumed cursor at: 16
       seek(8) -> tell: 8
       cursor after close: 12
       read at 8: LATE
       read at 12: CDEF
       size after in-place write: 16 bytes
       whole file: 01234567LATECDEF
       OK - SEEK/TELL/OPEN_RDWR/FILE_SIZE64 work

   WHY THIS MATTERS
     Sequential writes only append or replace a whole file. A settings block,
     a log header or a fixed-size record in the middle needs a cursor you can
     move without rewriting the rest. OPEN_RDWR does not truncate, SEEK moves
     to a byte offset, TELL proves where the module ended up, and FILE_SIZE64
     keeps the size correct past 4 GiB. Only origin 0 (start) is defined.
   ========================================================================= */

#include <Wire.h>
#include <I2C_microSD_Expansion.h>

I2CmicroSD microSDexp;

static const char kPath[] = "POSDEMO.TXT";
static const char kInitial[] = "0123456789ABCDEF";
static const char kPatch[] = "LATE";
static const char kExpected[] = "01234567LATECDEF";
static const size_t kSize = 16;

static void showError(const __FlashStringHelper *what) {
  Serial.print(what);
  Serial.print(F(" failed, error "));
  Serial.println((int)microSDexp.lastError());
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

  // ---- 1. Check the storage mode before touching a file --------------------
  // CAPABILITIES byte 21 is the authoritative mode. When it is not 0 this
  // library refuses file calls locally with MICROSDEXP_WRONG_MODE (11); no
  // command reaches the module. There is no mode-switch call in this port.
  Capabilities caps;
  if (!microSDexp.capabilities(&caps)) {
    showError(F("capabilities"));
    return;
  }
  Serial.print(F("storage mode: "));
  Serial.print((unsigned)caps.currentStorageMode);
  Serial.println(F(" (0=file, 1=raw)"));
  if (caps.currentStorageMode != 0) {
    Serial.println(F("module is in raw mode: use BLOCK_MODE 0 from a raw-capable host first"));
    return;
  }

  // ---- 2. Create a 16-byte file --------------------------------------------
  if (!microSDexp.writeText(kPath, kInitial)) {
    showError(F("writeText"));
    return;
  }

  uint64_t size = 0;
  if (!microSDexp.fileSize64(kPath, &size)) {
    showError(F("fileSize64"));
    return;
  }
  Serial.print(F("size: "));
  Serial.print((unsigned long)size);
  Serial.println(F(" bytes"));
  if (size != kSize) {
    Serial.println(F("unexpected size after create"));
    return;
  }

  // ---- 3. Reopen without truncating and read the resumed cursor ------------
  // OPEN_RDWR (0x3E) keeps the bytes and resumes the module's preserved
  // cursor for the same path (clamped to the file size). TELL asks the module
  // for the real number instead of assuming it.
  if (!microSDexp.openReadWrite(kPath)) {
    showError(F("openReadWrite"));
    return;
  }
  uint64_t cursor = 0;
  if (!microSDexp.tell(&cursor)) {
    showError(F("tell"));
    return;
  }
  Serial.print(F("resumed cursor at: "));
  Serial.println((unsigned long)cursor);

  // ---- 4. Seek to offset 8 and overwrite four bytes ------------------------
  if (!microSDexp.seek(8)) {
    showError(F("seek"));
    return;
  }
  if (!microSDexp.tell(&cursor)) {
    showError(F("tell after seek"));
    return;
  }
  Serial.print(F("seek(8) -> tell: "));
  Serial.println((unsigned long)cursor);

  const size_t wrote = microSDexp.write((const uint8_t *)kPatch, 4);
  if (wrote != 4) {
    showError(F("write at offset"));
    return;
  }
  // TELL reads the worker's published cursor snapshot; it moves when the
  // write is committed, so close() first and then ask.
  if (!microSDexp.close()) {
    showError(F("close"));
    return;
  }
  if (!microSDexp.tell(&cursor)) {
    showError(F("tell after close"));
    return;
  }
  Serial.print(F("cursor after close: "));
  Serial.println((unsigned long)cursor);

  // ---- 5. Read the patched bytes at offsets 8 and 12 -----------------------
  // A read handle primes its stream on the first read(), so seek() works
  // between openRead() and read(). Close after each short read.
  uint8_t buf[32];
  if (!microSDexp.openRead(kPath) || !microSDexp.seek(8)) {
    showError(F("openRead/seek 8"));
    return;
  }
  size_t got = microSDexp.read(buf, 4);
  buf[got] = 0;
  microSDexp.close();
  Serial.print(F("read at 8: "));
  Serial.println((const char *)buf);

  if (!microSDexp.openRead(kPath) || !microSDexp.seek(12)) {
    showError(F("openRead/seek 12"));
    return;
  }
  got = microSDexp.read(buf, 4);
  buf[got] = 0;
  microSDexp.close();
  Serial.print(F("read at 12: "));
  Serial.println((const char *)buf);

  // ---- 6. The in-place write did not change the file length ---------------
  if (!microSDexp.fileSize64(kPath, &size)) {
    showError(F("fileSize64"));
    return;
  }
  Serial.print(F("size after in-place write: "));
  Serial.print((unsigned long)size);
  Serial.println(F(" bytes"));

  // ---- 7. Read the whole file back and compare ----------------------------
  if (!microSDexp.openRead(kPath)) {
    showError(F("openRead"));
    return;
  }
  got = microSDexp.read(buf, sizeof(buf) - 1);
  microSDexp.close();
  buf[got] = 0;
  Serial.print(F("whole file: "));
  Serial.println((const char *)buf);

  bool ok = (size == kSize) && (got == kSize);
  for (size_t i = 0; ok && i < kSize; i++) {
    if (buf[i] != (uint8_t)kExpected[i]) {
      ok = false;
    }
  }
  Serial.println(ok ? F("OK - SEEK/TELL/OPEN_RDWR/FILE_SIZE64 work")
                    : F("MISMATCH - the file does not match what was written"));
}

void loop() {}

/* NEXT
     * examples/FileSizeCheck - fileSize() and sizing a read from it,
     * examples/OneShotFiles - writeText() / appendText() helpers.
*/
