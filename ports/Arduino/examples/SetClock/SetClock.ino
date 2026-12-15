/* ============================================================================
   SetClock — give new files the right date and time
   ============================================================================

   WHAT YOU WILL LEARN
     * write the module's software date/time and read it back,
     * why that matters for the timestamps a PC shows for your files,
     * how to check the result instead of assuming it worked.

   WHAT YOU NEED
     * the module, a FAT16/FAT32/exFAT card and 2-wire I2C wiring,
     * a serial console at 115200 baud.

   WHAT YOU WILL SEE
       SetClock: date/time written
       SetClock: readClock() -> 2026-11-22 09:30:00
       SetClock: wrote CLOCK.TXT
       ... followed by the one-page diagnostics report

   HOW IT WORKS
     CMD_CLOCK (0x0E) carries six bytes: year-2000, month, day, hour, minute,
     second. Writing them applies the value at the STOP condition; reading the
     command byte alone returns the same six bytes. The module uses that value
     for the FAT timestamp of newly created files, and it keeps advancing once
     set. It defaults to 2026-11-01 00:00:00 after a power-up.

   IN A REAL PRODUCT
     Set it at startup from an RTC, a network time source, or the compile-time
     __DATE__/__TIME__ - then every file the device writes is dated correctly
     without a PC. Years outside 2000..2255 are rejected with an INVALID error.

   Full build only: setClock() and readClock() are compiled out of the minimal
   and Tiny flavors.
   ========================================================================= */

#include <Wire.h>
#include <I2C_microSD_Expansion.h>

I2CmicroSD microSDexp;

// Fixed two-digit print, no String and no snprintf in the sketch.
static void print2(uint8_t v) {
  if (v < 10) Serial.print('0');
  Serial.print((unsigned int)v);
}

void setup() {
  Serial.begin(115200);
  while (!Serial) { delay(10); }
  Wire.begin();

  if (!microSDexp.begin(0x6E, 400000)) {
    Serial.println(F("SetClock: module not found"));
    return;
  }

  // A realistic date/time for the demo. In a real product, replace these
  // constants with values from your own RTC, a network time source, or the
  // compile-time __DATE__ / __TIME__ macros.
  const uint16_t year = 2026;
  const uint8_t month = 11, day = 22;
  const uint8_t hour = 9, minute = 30, second = 0;

  if (!microSDexp.setClock(year, month, day, hour, minute, second)) {
    Serial.print(F("SetClock: setClock() FAILED, error "));
    Serial.println((int)microSDexp.lastError());
    return;
  }
  Serial.println(F("SetClock: date/time written"));

  // Read back the same six bytes to verify them (year-2000 -> full year).
  uint16_t ry = 0;
  uint8_t rmo = 0, rd = 0, rh = 0, rmi = 0, rs = 0;
  if (microSDexp.readClock(&ry, &rmo, &rd, &rh, &rmi, &rs)) {
    Serial.print(F("SetClock: readClock() -> "));
    Serial.print(ry);
    Serial.print('-'); print2(rmo);
    Serial.print('-'); print2(rd);
    Serial.print(' '); print2(rh);
    Serial.print(':'); print2(rmi);
    Serial.print(':'); print2(rs);
    Serial.println();
  } else {
    Serial.print(F("SetClock: readClock() FAILED, error "));
    Serial.println((int)microSDexp.lastError());
  }

  // Create a file now: its FAT timestamp comes from the clock set above.
  if (microSDexp.openWrite("CLOCK.TXT")) {
    const char msg[] = "Written with the module's software RTC date/time\r\n";
    microSDexp.write((const uint8_t *)msg, sizeof(msg) - 1);
    microSDexp.close();
    Serial.println(F("SetClock: wrote CLOCK.TXT"));
  } else {
    Serial.println(F("SetClock: could not write CLOCK.TXT"));
  }

  // diagnostics() also prints a "Current Date/Time" row after "Module detected".
  microSDexp.diagnostics(Serial);
}

void loop() {}
