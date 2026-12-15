/* ============================================================================
   OneShotFiles — the shortest way to store a line of data
   ============================================================================

   WHAT YOU WILL LEARN
     * writeText() / writeFile() create or replace a file in one call,
     * appendText() / appendFile() add to the end without reopening it,
     * why append is the right pattern for logs and counters.

   WHAT YOU NEED
     * the I2C microSD Expansion module, a FAT16/FAT32/exFAT card, and 2-wire I2C wiring,
     * power from 3.3 V or 5 V (one only), common GND.

   WHAT YOU WILL SEE
       header written
       binary sample appended
       then one "row,uptime" line per second on the card and in the console

   WHEN TO USE THIS AND WHEN NOT TO
     The one-shot helpers open, write, wait for the commit and close for you.
     That is perfect for configuration, a single JSON document or one log
     line. If you have a lot of data, or you produce it faster than you can
     send it, keep the file open instead: examples/BasicReadWrite and
     examples/SensorRingLogger show the streaming API.
   ========================================================================= */

#include <Wire.h>
#include <I2C_microSD_Expansion.h>

I2CmicroSD microSDexp;

// A running line counter, so each appended row is easy to follow.
uint32_t line = 0;

void setup() {
  Serial.begin(115200);
  while (!Serial) {
    delay(10);
  }
  Wire.begin();

  if (!microSDexp.begin(0x6E, 400000)) {
    Serial.println(F("module not found - check wiring, power and address"));
    while (true) {
      delay(10);  // no point continuing without the module
    }
  }

  // writeText() creates/truncates the file, writes the string, waits for the
  // commit and closes. Use it when the file should contain exactly this.
  if (!microSDexp.writeText("ONESHOT.TXT", "time_ms,value\n")) {
    Serial.print(F("writeText failed, error "));
    Serial.println((int)microSDexp.lastError());
  } else {
    Serial.println(F("header written"));
  }

  // Binary data needs an explicit length - there is no NUL to scan for.
  // appendFile() adds these three bytes after the header above.
  const uint8_t sample[3] = {0x01, 0x02, 0x03};
  if (microSDexp.appendFile("ONESHOT.TXT", sample, sizeof(sample))) {
    Serial.println(F("binary sample appended"));
  } else {
    Serial.print(F("appendFile failed, error "));
    Serial.println((int)microSDexp.lastError());
  }
}

void loop() {
  // Build one CSV row with snprintf: fixed buffer, no String, no heap.
  // millis() is the sketch uptime, which is enough to prove the order of
  // the rows when you open the file on a PC.
  char row[32];
  snprintf(row, sizeof(row), "%lu,%lu\n", (unsigned long)line, (unsigned long)millis());

  // This row fits one 64 B append chunk, so the module commits it whole: a
  // reset mid-call leaves either the row or none of it, not a half-committed
  // line. Card-level power-loss persistence is still not guaranteed, and a
  // buffer larger than one chunk is not all-or-nothing.
  if (!microSDexp.appendText("ONESHOT.TXT", row)) {
    Serial.print(F("appendText failed, error "));
    Serial.println((int)microSDexp.lastError());
  } else {
    Serial.print(F("appended: "));
    Serial.print(row);  // row already ends with a newline
  }

  line++;
  delay(1000);  // one row per second keeps the demo readable
}

/* NEXT
     * examples/BasicReadWrite     - stream a large file and verify it,
     * examples/SetClock           - give new files the right FAT timestamp.
*/
