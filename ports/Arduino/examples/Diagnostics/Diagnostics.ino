/* ============================================================================
   Diagnostics — one page of health information for the module and card
   ============================================================================

   WHAT YOU WILL LEARN
     * diagnostics() prints everything a support conversation usually needs,
     * it is safe to call even when begin() failed,
     * which fields matter when something is wrong.

   WHAT YOU NEED
     * the module and a FAT16/FAT32/exFAT card ideally, but this sketch still reports
       useful information with no card and even with no module answering,
     * 2-wire I2C wiring and a serial console at 115200 baud.

   WHAT YOU WILL SEE
     A block like this, one row per field:

       I2C microSD Expansion
       ---------------------
       Module detected:   yes
       Protocol version:  2
       Firmware version:  v<version>
       SD card detected:  yes
       Filesystem:        FAT32
       ...

   HOW TO USE IT
     Run this first when a sketch misbehaves. "Module detected: no" is a
     wiring/address problem; "SD card detected: no" is a card-seating or
     card-format problem; a missing filesystem with a card present usually
     means the card needs format(). Fields that cannot be read print n/a
     or absent rather than failing the whole report.
   ========================================================================= */

#include <Wire.h>
#include <I2C_microSD_Expansion.h>

I2CmicroSD microSDexp;

void setup() {
  Serial.begin(115200);
  while (!Serial) {
    delay(10);
  }
  Wire.begin();

  // Try to start normally. The result only changes the explanation below:
  // diagnostics() itself never requires a successful begin().
  const bool found = microSDexp.begin(0x6E, 400000);
  if (!found) {
    Serial.println(F("No module answered at 0x6E."));
    Serial.println(F("Check power (3.3 V or 5 V, one only), GND, SDA/SCL,"));
    Serial.println(F("and that no other device on the bus uses 0x6E."));
    Serial.println(F("Printing what can still be read:"));
    Serial.println();
  }

  // diagnostics() writes to any Print stream - Serial here, but you can pass
  // a File or a network client. It holds no String and allocates nothing.
  microSDexp.diagnostics(Serial);
}

void loop() {}

/* NEXT
     * examples/SetClock        - the date/time row comes from the module's
                                 software RTC; this is how to set it,
     * examples/CheckedQueries  - distinguish "no" from "could not ask" in
                                 your own code.
*/
