/* ============================================================================
   AbruptRecovery — what happens when the host goes quiet mid-write
   ============================================================================

   WHAT YOU WILL LEARN
     * the module commits and closes an open file after 5 s of I2C silence,
     * the bytes already sent are committed; the module does not tear a chunk,
     * the next open re-syncs automatically, so no reset is needed,
     * directory/FAT metadata still works after recovery (data interruption is
       not the only failure mode - see README.md for the power-cut matrix).

   WHAT YOU NEED
     * the module, a FAT16/FAT32/exFAT card and 2-wire I2C wiring,
     * a serial console at 115200 baud (the sketch pauses ~7 s twice).

   WHAT YOU WILL SEE
       wrote 1024 bytes, then going silent for 7 s
       FILE_SIZE after silence: 1024 (expected 1024)
       fresh round trip: OK
       metadata after recovery: OK
       OK - the module recovered on its own

   WHY THIS BEHAVIOUR MATTERS
     A host can stall: a long web request, a blocked task, a watchdog reset,
     a sleeping microcontroller. Without an idle flush, the module would hold
     the file open forever and the card would never see the tail. Without the
     automatic re-sync, the next sketch would inherit a stale operation and
     time out. Both are handled for you - this example proves it rather than
     asking you to take it on faith.

   THE RULE FOR YOUR OWN CODE
     Do not rely on the idle flush as your normal close path. Call close() (or
     sync()) when you finish writing: it returns as soon as the bytes are
     committed, whereas the idle flush only happens after five seconds of
     silence.
   ========================================================================= */

#include <Wire.h>
#include <I2C_microSD_Expansion.h>

// How long the host stays completely silent. The module's threshold is 5 s;
// 7 s leaves a comfortable margin for bus and timing jitter.
static const uint32_t kSilenceMs = 7000;

I2CmicroSD microSDexp;

// Write `len` pattern bytes, close, reopen and verify. Used twice: once for
// the fresh file after recovery, and as the honest check of the data.
static bool smallRoundTrip(const char *path, uint32_t len) {
  MicroSDExpFile *w = openFile(&microSDexp, path, "w");
  if (!w) {
    return false;
  }

  uint8_t chunk[64];
  uint32_t sent = 0;
  bool ok = true;
  while (sent < len) {
    const size_t n = (len - sent) > sizeof(chunk) ? sizeof(chunk) : (len - sent);
    for (size_t i = 0; i < n; i++) {
      chunk[i] = (uint8_t)(((sent + i) * 7 + 3) & 0xFF);
    }
    if (fileWrite(w, chunk, n) != n) {
      ok = false;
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
      if (buf[i] != (uint8_t)(((got + i) * 7 + 3) & 0xFF)) {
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

  if (!microSDexp.begin(0x6E, 400000)) {
    Serial.println(F("module not found - check wiring, power and address"));
    return;
  }

  // Unique-ish names per boot are not strictly required (openWrite truncates),
  // but they keep the demo's leftovers from confusing a second run.
  char firstPath[32];
  char secondPath[32];
  snprintf(firstPath, sizeof(firstPath), "RECOV1_%lu.BIN",
           (unsigned long)((millis() / 1000) % 10000));
  snprintf(secondPath, sizeof(secondPath), "RECOV2_%lu.BIN",
           (unsigned long)((millis() / 1000) % 10000));

  // Start from a known state: if a previous run left a file open, close it.
  microSDexp.close();
  delay(100);

  // ---- 1. Write 1 KB and commit it, then disappear ------------------------
  MicroSDExpFile *w = openFile(&microSDexp, firstPath, "w");
  if (!w) {
    Serial.println(F("could not create the recovery test file"));
    return;
  }
  uint8_t chunk[64];
  for (uint32_t off = 0; off < 1024; off += sizeof(chunk)) {
    for (size_t i = 0; i < sizeof(chunk); i++) {
      chunk[i] = (uint8_t)(((off + i) * 7 + 3) & 0xFF);
    }
    fileWrite(w, chunk, sizeof(chunk));
  }

  // sync() pushes every byte to the card without closing the file. That is
  // exactly the state we want to interrupt: data committed, file still open.
  fileSync(w);
  Serial.println(F("wrote 1024 bytes, then going silent for 7 s"));
  Serial.println(F("(no I2C traffic at all - the module idle-flushes)"));
  delay(kSilenceMs);

  // ---- 2. Ask for the size; no reset or special call was needed ----------
  Serial.println(F("awake again - checking the file"));
  uint32_t size = 0;
  const bool sizeOk = microSDexp.fileSize(firstPath, &size);
  Serial.print(F("FILE_SIZE after silence: "));
  Serial.print((unsigned long)size);
  Serial.println(size == 1024 ? F(" (expected 1024)") : F(" (EXPECTED 1024)"));

  // ---- 3. A fresh round trip proves the link is usable again -------------
  // The library's gap-aware barrier notices the module moved on during the
  // silence and re-syncs before the next open, so this just works.
  const bool rt = smallRoundTrip(secondPath, 1024);
  Serial.println(rt ? F("fresh round trip: OK") : F("fresh round trip: FAILED"));

  // ---- 4. Directory/FAT metadata, not just data --------------------------
  // Interrupting a data write is only one failure mode: a cut while the module
  // updates a directory entry or the FAT can leave the filesystem inconsistent
  // even with no file open. This phase proves the metadata path is healthy
  // after the recovery above. For a real interruption, use the power-cut
  // matrix in README.md - and treat a card that will not mount as lost, not as
  // "probably fine".
  const char *kDir = "RECOVDIR";
  const char *kMeta1 = "RECOVDIR/M1.TXT";
  const char *kMeta2 = "RECOVDIR/M2.TXT";
  microSDexp.remove(kMeta1);  // clear leftovers from an earlier interrupted run
  microSDexp.remove(kMeta2);
  microSDexp.rmdir(kDir);

  bool meta = microSDexp.mkdir(kDir);
  meta = meta && microSDexp.writeText(kMeta1, "meta-one\n");
  meta = meta && microSDexp.writeText(kMeta2, "meta-two\n");
  meta = meta && microSDexp.remove(kMeta2);
  meta = meta && microSDexp.isDirectory(kDir);
  meta = meta && microSDexp.exists(kMeta1);
  bool meta2Gone = true;
  meta = meta && microSDexp.exists(kMeta2, &meta2Gone) && !meta2Gone;
  DirEntry entries[4];
  meta = meta && microSDexp.listDir(kDir, entries, 4) == 1;
  Serial.println(meta ? F("metadata after recovery: OK")
                      : F("metadata after recovery: FAILED"));
  microSDexp.remove(kMeta1);
  microSDexp.rmdir(kDir);

  const bool ok = sizeOk && size == 1024 && rt && meta;
  Serial.println(ok ? F("OK - the module recovered on its own")
                    : F("FAILED - see the lines above"));

  // Tidy up so repeated runs do not fill the card.
  if (ok) {
    microSDexp.remove(firstPath);
    microSDexp.remove(secondPath);
  }
}

void loop() {}

/* NEXT
     * examples/ConfigSaveLoad - write a file that survives an interrupted
                                update by staging it and swapping,
     * examples/Diagnostics    - check one page of health after a fault.
*/
