/* ============================================================================
   ThresholdBitbangAlert — log a sensor and strobe an alarm pin
   ============================================================================

   WHAT YOU WILL LEARN
     * read the module's ADC, die temperature and clock in one sketch,
     * log samples to CSV while watching a threshold,
     * let the module play a timed pin script so the pulse is exact.

   WHAT YOU NEED
     * an analog sensor on the module's PA5 input (or a pot for testing),
     * an LED + resistor, or a scope probe, on ID 2 (PB2 on three-pin, PA6 on six-pin),
     * the module, a FAT16/FAT32/exFAT card and 2-wire I2C wiring,
     * a serial console at 115200 baud.

   WHAT YOU WILL SEE
       ThresholdBitbangAlert: logging to ALERT.CSV
       ... one row every 500 ms, with a 300 ms strobe on ID 2 when the
       sensor crosses THRESHOLD ...
       ThresholdBitbangAlert: DONE alerts=7

   WHY THE MODULE PLAYS THE PATTERN
     Precise, timed edges come from the module, so I2C latency cannot blur
     them, and the host is free for other work while the script runs. The one
     rule is to keep the bus quiet until the script finishes: the script
     engine and the I2C slave share the module's interrupt context.

   Full build only: adcPA5() and temperatureK() are not in the Tiny or
   minimal flavors.
   ========================================================================= */

#include <Wire.h>
#include <I2C_microSD_Expansion.h>

#ifndef THRESHOLD
#define THRESHOLD 3000U
#endif
#ifndef RUN_MS
#define RUN_MS 30000UL
#endif

#define ALERT_PIN MICROSDEXP_PIN_PB2

// Strobe: 3 x (50 ms high, 50 ms low) = 300 ms.
// Offsets: 0 SET_HIGH, 1 DELAY_MS(50), 3 SET_LOW, 4 DELAY_MS(50),
//          6 LOOP_GOTO(target 0, 3 passes).
static const uint8_t STROBE[] = {
  0x01, 0x04, 50,
  0x02, 0x04, 50,
  0x05, 0x00, 3
};
static const uint16_t STROBE_MS = 310;  // script + a little slack

I2CmicroSD microSDexp;
static uint32_t startMs = 0, alerts = 0;

// Non-I²C work the host can do while the module plays the script.
static volatile uint32_t workSink;  // one volatile write; no -Wvolatile warning
static void localWork(uint16_t ms) {
  uint32_t until = millis() + ms;
  uint32_t acc = 0;
  while (millis() < until) { acc++; }  // stand-in for real computation
  workSink = acc;
}

static bool playStrobe() {
  if (!microSDexp.bitbangBuffer(0, STROBE, (uint8_t)sizeof(STROBE))) return false;
  if (!microSDexp.bitbangExecute(MICROSDEXP_BITBANG_PROFILE_SCRIPT)) return false;
  localWork(STROBE_MS);  // NO I2C until the module has finished the script
  return true;
}

void setup() {
  Serial.begin(115200);
  while (!Serial) { delay(10); }
  Wire.begin();
  if (!microSDexp.begin(0x6E, 400000)) {
    Serial.println(F("ThresholdBitbangAlert: module not found"));
    while (1) { delay(1000); }
  }

  // Pin must be an output and selected for the bit-bang engine first.
  if (!microSDexp.setPinMode(ALERT_PIN, 0) ||
      !microSDexp.bitbangSetMode(ALERT_PIN)) {
    Serial.println(F("ThresholdBitbangAlert: pin setup failed"));
    while (1) { delay(1000); }
  }
  microSDexp.bitbangClear();  // no stale tokens behind the strobe

  if (!microSDexp.openWrite("ALERT.CSV")) {
    Serial.println(F("ThresholdBitbangAlert: open failed"));
    while (1) { delay(1000); }
  }
  static const uint8_t HEADER[] = "millis,adc,tempK,alert\n";
  microSDexp.write(HEADER, sizeof(HEADER) - 1);
  startMs = millis();
  Serial.println(F("ThresholdBitbangAlert: logging to ALERT.CSV"));
}

void loop() {
  if ((millis() - startMs) >= RUN_MS) {
    microSDexp.sync();
    microSDexp.close();
    char b[64];
    snprintf(b, sizeof(b), "ThresholdBitbangAlert: DONE alerts=%lu",
             (unsigned long)alerts);
    Serial.println(b);
    while (1) { delay(1000); }
  }

  uint16_t adc = microSDexp.adcPA5();
  uint16_t tempK = microSDexp.temperatureK();
  bool alert = (adc != 0xFFFF && adc >= THRESHOLD);

  char row[64];
  int n = snprintf(row, sizeof(row), "%lu,%u,%u,%u\n",
                   (unsigned long)millis(), (unsigned)adc,
                   (unsigned)tempK, (unsigned)(alert ? 1 : 0));
  if (n > 0) microSDexp.write((const uint8_t *)row, (size_t)n);

  if (alert) {
    alerts++;
    if (!playStrobe()) {
      Serial.println(F("ThresholdBitbangAlert: strobe FAILED"));
    }
  }
  delay(500);  // ~2 Hz sample cadence when no alert is firing
}
