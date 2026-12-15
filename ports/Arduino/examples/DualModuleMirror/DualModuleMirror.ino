/* ============================================================================
   DualModuleMirror — write every record twice, keep going when one fails
   ============================================================================

   WHAT YOU WILL LEARN
     * drive two modules from one sketch without cross-talk,
     * mirror a record to both, and
     * fail over cleanly using stickyError().

   WHAT YOU NEED
     * two modules on the same bus, one re-addressed to 0x6C (0x6E is the
       factory address of both),
     * one FAT16/FAT32/exFAT card per module,
     * a serial console at 115200 baud.

   WHAT YOU WILL SEE
       A: UP   addr=0x6E sticky=0
       B: UP   addr=0x6C sticky=0
       frame 1 -> A+B
       ...
       DualModuleMirror: Card A FAILED -> failing over to B
       frame 42 -> B only

   WHY stickyError() AND NOT lastError()
     lastError() describes the most recent call and any internal call can
     overwrite it. stickyError() remembers the first failure since
     clearError(), which is what "this card is unreliable" means. Latch it
     once and stop writing to that card, instead of retrying forever.

   PROVISIONING (one time)
     Both modules ship at 0x6E, so this sketch can set module B to 0x6C itself
     - see PROVISION_MODULE_B below. The safe sequence is ALWAYS: disconnect
     module A, provision the remaining module, reconnect A, press reset.
     Changing the address with both attached would move both to 0x6C.

   RAM NOTE
     This sketch needs per-instance state. Do not build it with
     -DI2CMICROSD_GLOBAL_STATE=1.
   ========================================================================= */

#include <Wire.h>
#include <I2C_microSD_Expansion.h>

// One-time address provisioning. DISABLED by default. Uncomment the next
// line ONLY after disconnecting module A, run once, then comment it out
// again (or just leave it off and reconnect A + reset before normal use).
// #define PROVISION_MODULE_B

I2CmicroSD cardA;   // 0x6E
I2CmicroSD cardB;   // 0x6C

static bool aUp = false, bUp = false;
static uint32_t frameNo = 0;

static bool appendFrame(I2CmicroSD &m, const char *frame) {
  // Each 64 B chunk is its own committed APPEND on the module, so close()
  // needs no flush. A frame fits one chunk, so an interrupted run costs at most
  // that frame, not a half-committed one. Card-level power-loss persistence is
  // still not guaranteed. openAppend() keeps the path in this instance's RAM.
  if (!m.openAppend("MIRROR.CSV")) return false;
  size_t len = strlen(frame), off = 0;
  while (off < len) {
    size_t n = m.write((const uint8_t *)frame + off, len - off);
    if (n == 0) break;
    off += n;
  }
  m.close();
  return off == len && m.lastCallOk();
}

static void status(const char *label, I2CmicroSD &m, bool up) {
  char b[96];
  snprintf(b, sizeof(b), "%s %s addr=0x%02X sticky=%u",
           label, up ? "UP  " : "DOWN", m.address(), (unsigned)m.stickyError());
  Serial.println(b);
}

#ifdef PROVISION_MODULE_B
// Changes EVERY module still answering at 0x6E, hence the explicit confirm.
bool provisionModuleB() {
  Serial.println(F("PROVISION: disconnect module A from the I2C bus now."));
  Serial.println(F("Type Y and Enter within 10 s to set the remaining module to 0x6C."));
  char answer = 0;
  uint32_t t0 = millis();
  while (millis() - t0 < 10000UL) {
    if (Serial.available()) { answer = (char)Serial.read(); break; }
    delay(10);
  }
  if (answer != 'Y' && answer != 'y') {
    Serial.println(F("PROVISION: cancelled — no address was changed"));
    return false;
  }

  Wire.beginTransmission(0x6E);
  Wire.write((uint8_t)MICROSDEXP_CMD_I2C_SET_ADDR);
  Wire.write((uint8_t)0x6C);
  if (Wire.endTransmission() != 0) {
    Serial.println(F("PROVISION: SET_ADDR not acknowledged at 0x6E"));
    return false;
  }
  delay(20);  // the module applies the new address from the STOP condition
  Wire.beginTransmission(0x6C);
  Wire.write((uint8_t)MICROSDEXP_CMD_SAVEEEPROM);
  if (Wire.endTransmission() != 0) {
    Serial.println(F("PROVISION: SAVEEEPROM failed at 0x6C"));
    return false;
  }
  Serial.println(F("PROVISION: module B is now 0x6C (saved to EEPROM)."));
  Serial.println(F("PROVISION: reconnect module A, then press Reset."));
  return true;
}
#endif

void setup() {
  Serial.begin(115200);
  while (!Serial) { delay(10); }
  Wire.begin();

#ifdef PROVISION_MODULE_B
  if (!provisionModuleB()) {
    Serial.println(F("DualModuleMirror: provisioning aborted — stopping"));
    while (1) { delay(1000); }
  }
#endif

  // One I2C controller, one clock. Setting it per module would leave the last
  // begin() call deciding the speed for both; configure the bus once instead.
  I2CmicroSD::configureBus(400000);
  aUp = cardA.begin(0x6E);
  bUp = cardB.begin(0x6C);
  if (!aUp) Serial.println(F("DualModuleMirror: module A (0x6E) not found"));
  if (!bUp) Serial.println(F("DualModuleMirror: module B (0x6C) not found"));

  // Start with a clean latch so the first real failure is easy to spot.
  cardA.clearError();
  cardB.clearError();
  status("A:", cardA, aUp);
  status("B:", cardB, bUp);
}

void loop() {
  if (!aUp && !bUp) {
    Serial.println(F("DualModuleMirror: no module available — stopping"));
    while (1) { delay(1000); }
  }

  char frame[64];
  snprintf(frame, sizeof(frame), "%lu,%lu\n",
           (unsigned long)++frameNo, (unsigned long)millis());

  if (aUp) {
    bool ok = appendFrame(cardA, frame);
    if (!ok || cardA.stickyError() != MICROSDEXP_OK) {
      aUp = false;  // latch once: from here on Card B serves every frame
      Serial.println(F("DualModuleMirror: Card A FAILED -> failing over to B"));
      status("A:", cardA, aUp);
    }
  }

  if (bUp) {
    bool ok = appendFrame(cardB, frame);
    if (!ok || cardB.stickyError() != MICROSDEXP_OK) {
      bUp = false;
      Serial.println(F("DualModuleMirror: Card B FAILED"));
      status("B:", cardB, bUp);
    }
  }

  Serial.print(F("frame "));
  Serial.print(frameNo);
  Serial.println(aUp ? F(" -> A+B") : F(" -> B only"));
  delay(500);
}
