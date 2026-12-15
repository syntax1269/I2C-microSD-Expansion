/* ============================================================================
   AsyncWrite — write a file without ever blocking your loop()
   ============================================================================

   WHAT YOU WILL LEARN
     * the submit/poll pattern: begin*() starts an operation, pollOp() checks
       it without waiting,
     * writeNow() moves only the bytes the module can take right now,
     * committedBytes() tells you when the data is really on the card.

   WHAT YOU NEED
     * the module, a FAT16/FAT32/exFAT card and 2-wire I2C wiring,
     * a serial console at 115200 baud.

   WHAT YOU WILL SEE
       open submitted
       writing 18 bytes
       close submitted
       DONE - file committed

   WHY THIS EXISTS
     Most library calls wait for the module (open, sync, close). That is fine
     for a sketch whose only job is storage, but it is not fine when the same
     loop must also read a sensor, service a network client or keep a display
     alive. The non-blocking calls never sleep: each one does one I2C
     transaction and returns, so your loop stays responsive.

   THE PROTOCOL, IN FOUR LINES
     1. beginOpenWrite() submits OPEN and returns a token.
     2. pollOp(token) answers BUSY / OK / error - call it from loop().
     3. writeNow() pushes what fits; zero means "try again next pass".
     4. beginClose() + pollOp() commit and close.

   Only one async operation may be pending at a time. This example keeps the
   whole state machine in an enum so the intent of each phase is obvious.
   ========================================================================= */

#include <Wire.h>
#include <I2C_microSD_Expansion.h>

I2CmicroSD microSDexp;

// The token returned by the begin*() call and passed to pollOp(). Treat it as
// opaque: it records which operation is in flight.
MicroSDExpOp op;

// A tiny state machine keeps the non-blocking flow readable. Each loop()
// pass advances at most one step; nothing here waits.
enum Phase { PHASE_IDLE, PHASE_OPEN, PHASE_WRITE, PHASE_CLOSE };
Phase phase = PHASE_IDLE;

// The payload is a plain array in flash: no String, no heap, fixed size.
static const uint8_t kPayload[] = "NON-BLOCKING HELLO";
size_t sent = 0;          // bytes accepted by writeNow() so far
uint32_t expected = 0;    // commit counter value before our payload
MicroSDExpOpStatus verdict = MICROSDEXP_ASYNC_BUSY;  // pollOp() result of the close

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

  // Submit the open. This returns immediately; the module works on it while
  // this sketch continues.
  if (!microSDexp.beginOpenWrite("ASYNC.TXT", op)) {
    Serial.println(F("could not submit the open (another async op pending?)"));
    return;
  }
  phase = PHASE_OPEN;
  Serial.println(F("open submitted"));
}

void loop() {
  switch (phase) {
    case PHASE_IDLE:
      // Nothing in flight. A real sketch would do its other work here.
      break;

    case PHASE_OPEN: {
      // One STATUS read per pass. BUSY means "call me again", not an error.
      const MicroSDExpOpStatus r = microSDexp.pollOp(op);
      if (r == MICROSDEXP_ASYNC_BUSY) {
        break;
      }
      if (r != MICROSDEXP_ASYNC_OK) {
        // FAILED carries no number: the mapped code is in lastError().
        Serial.print(F("open failed: "));
        Serial.println(r == MICROSDEXP_ASYNC_IOERR ? F("no answer")
                                                   : F("module error, see lastError()"));
        phase = PHASE_IDLE;
        break;
      }
      // Remember the commit counter at the start, so we can tell when our
      // own bytes (and not older ones) have reached the card.
      expected = microSDexp.committedBytes();
      phase = PHASE_WRITE;
      Serial.print(F("writing "));
      Serial.print((unsigned)sizeof(kPayload) - 1);
      Serial.println(F(" bytes"));
      break;
    }

    case PHASE_WRITE:
      // writeNow() moves whatever fits in this pass and returns the count.
      // 0 is normal back-pressure, not a failure - the next pass retries.
      sent += microSDexp.writeNow(kPayload + sent, sizeof(kPayload) - 1 - sent);

      // Close only after every byte was accepted AND the module reports them
      // committed. Closing early would leave the tail of the payload out.
      if (sent == sizeof(kPayload) - 1 &&
          microSDexp.committedBytes() >= expected + sizeof(kPayload) - 1) {
        if (microSDexp.beginClose(op)) {
          phase = PHASE_CLOSE;
          Serial.println(F("close submitted"));
        } else {
          Serial.println(F("could not submit the close"));
          phase = PHASE_IDLE;
        }
      }
      break;

    case PHASE_CLOSE: {
      const MicroSDExpOpStatus r = microSDexp.pollOp(op);
      if (r == MICROSDEXP_ASYNC_BUSY) {
        break;
      }
      verdict = r;
      Serial.println(r == MICROSDEXP_ASYNC_OK ? F("DONE - file committed")
                                              : F("CLOSE ERROR - file may be short"));
      phase = PHASE_IDLE;
      break;
    }
  }
}

/* NEXT
     * examples/SensorRingLogger - a realistic producer/consumer loop where
                                   the async write drains a sample ring,
     * examples/BasicReadWrite   - the same job with the simple blocking API.
*/
