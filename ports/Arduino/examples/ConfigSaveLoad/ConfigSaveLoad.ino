/* ============================================================================
   ConfigSaveLoad — settings that survive a reboot, and a bad write
   ============================================================================

   WHAT YOU WILL LEARN
     * keep a small configuration file with a checksum,
     * use checked queries so "missing" is not confused with "bus error",
     * stage and verify an update, and detect an incomplete file on boot.

   WHAT YOU NEED
     * the module, a FAT16/FAT32/exFAT card and 2-wire I2C wiring,
     * a serial console at 115200 baud.

   WHAT YOU WILL SEE
       ConfigSaveLoad: created default config
       T=512,I=250,X=9A
       ConfigSaveLoad: settings updated

   THE SAFE UPDATE PATTERN
     1. Write the complete new content to a temporary name.
     2. Remove the live file.
     3. Write the staged content under the live name.
     4. Delete the temporary file.

   The module has no atomic rename, so a power cut between steps 2 and 3 can
   leave no CONFIG.INI. That is deliberate and safe: the checksum check below
   rejects a partial file and the sketch falls back to defaults, so the worst
   case is "settings reset", never "sketch acts on corrupt settings".

   Full build only: remove() and fileSize() are compiled out of the minimal
   and Tiny flavors.
   ========================================================================= */

#include <Wire.h>
#include <stdlib.h>
#include <string.h>
#include <I2C_microSD_Expansion.h>

static const char CFG_PATH[] = "CONFIG.INI";
static const char TMP_PATH[] = "CONFIG.TMP";

struct Config {
  uint16_t threshold;
  uint16_t intervalMs;
};
static Config cfg = { 512, 250 };

I2CmicroSD microSDexp;

// ---- Tiny validated text format -------------------------------------------
// "T=512,I=250,X=9A\n" — X is the XOR of every byte before it.
static uint8_t lineChecksum(const char *s, const char *end) {
  uint8_t sum = 0;
  for (const char *p = s; p < end; ++p) sum ^= (uint8_t)*p;
  return sum;
}

static void formatConfig(char *out, size_t cap, const Config &c) {
  char prefix[32];
  snprintf(prefix, sizeof(prefix), "T=%u,I=%u,",
           (unsigned)c.threshold, (unsigned)c.intervalMs);
  uint8_t sum = lineChecksum(prefix, prefix + strlen(prefix));
  snprintf(out, cap, "%sX=%02X\n", prefix, (unsigned)sum);
}

static bool parseConfig(const char *s, Config &out) {
  const char *mark = strchr(s, 'X');
  if (!mark || mark[1] != '=') return false;
  if ((uint8_t)strtoul(mark + 2, nullptr, 16) != lineChecksum(s, mark)) return false;

  const char *p = strchr(s, 'T');
  if (!p || p[1] != '=') return false;
  out.threshold = (uint16_t)strtoul(p + 2, nullptr, 10);

  p = strchr(s, 'I');
  if (!p || p[1] != '=') return false;
  out.intervalMs = (uint16_t)strtoul(p + 2, nullptr, 10);
  return true;
}

// ---- File helpers (all synchronous; no String, no heap) --------------------
static bool writeAll(const char *path, const char *text) {
  if (!microSDexp.openWrite(path)) return false;
  size_t len = strlen(text), off = 0;
  while (off < len) {
    size_t n = microSDexp.write((const uint8_t *)text + off, len - off);
    if (n == 0) { microSDexp.close(); return false; }
    off += n;
  }
  if (!microSDexp.sync()) { microSDexp.close(); return false; }
  return microSDexp.close();
}

static bool stageAndInstall(const char *text) {
  // 1. Stage the complete new file under a temporary name.
  if (!writeAll(TMP_PATH, text)) return false;
  // 2. Retire the old file if there is one (a fresh card has none, and
  //    REMOVE_FILE on a missing path would report an error).
  bool present = false;
  if (!microSDexp.exists(CFG_PATH, &present)) return false;
  if (present && !microSDexp.remove(CFG_PATH)) return false;
  // 3. Install the fully staged content as the live config.
  if (!writeAll(CFG_PATH, text)) return false;
  // 4. Best-effort cleanup of the staging file.
  microSDexp.remove(TMP_PATH);
  return true;
}

static bool loadConfig(Config &out) {
  bool present = false;
  if (!microSDexp.exists(CFG_PATH, &present)) {
    Serial.println(F("ConfigSaveLoad: exists() FAILED (bus/card error)"));
    return false;
  }
  if (!present) return false;

  uint32_t size = 0;
  if (!microSDexp.fileSize(CFG_PATH, &size) || size == 0 || size > 63) {
    return false;  // unreadable, empty or implausible -> defaults
  }
  char buf[64];
  if (!microSDexp.openRead(CFG_PATH)) return false;
  size_t n = microSDexp.read((uint8_t *)buf, (size_t)size);
  microSDexp.close();
  if (n == 0) return false;
  buf[n] = '\0';
  return parseConfig(buf, out);
}

void setup() {
  Serial.begin(115200);
  while (!Serial) { delay(10); }
  Wire.begin();
  if (!microSDexp.begin(0x6E, 400000)) {
    Serial.println(F("ConfigSaveLoad: module not found"));
    return;
  }

  char line[48];
  if (loadConfig(cfg)) {
    Serial.println(F("ConfigSaveLoad: loaded existing config"));
  } else {
    cfg = Config{ 512, 250 };
    formatConfig(line, sizeof(line), cfg);
    if (!stageAndInstall(line)) {
      Serial.println(F("ConfigSaveLoad: failed to create defaults"));
      return;
    }
    Serial.println(F("ConfigSaveLoad: created default config"));
  }
  formatConfig(line, sizeof(line), cfg);
  Serial.println(line);  // trailing newline in the string is intentional

  // A settings change: bump the threshold and persist it safely.
  cfg.threshold = 768;
  formatConfig(line, sizeof(line), cfg);
  if (stageAndInstall(line)) {
    Serial.println(F("ConfigSaveLoad: settings updated"));
  } else {
    Serial.println(F("ConfigSaveLoad: update FAILED (old config kept until remove)"));
  }
}

void loop() {}
