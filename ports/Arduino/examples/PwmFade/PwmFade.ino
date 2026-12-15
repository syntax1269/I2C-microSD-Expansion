/* ============================================================================
   PwmFade — dim an LED from the module's expansion pin
   ============================================================================

   WHAT YOU WILL LEARN
     * how to turn an expansion pin into a PWM output,
     * how to send a duty value and why the host needs no PWM pin,
     * which pins support real PWM and which do not.

   WHAT YOU NEED
     * an LED and a series resistor (220-1000 ohm) from the chosen expansion
       pin to GND - never drive an LED without a resistor,
     * the module, power and 2-wire I2C wiring,
     * a serial console to see the fade progress.

   WHAT YOU WILL SEE
     The LED fades up and down continuously. The serial console prints a
     reminder once, then stays quiet so the fade is easy to watch.

   WHY THIS IS USEFUL
     The module generates the PWM itself, so the fade keeps running even while
     your sketch is busy with the SD card or the network. Your host does not
     need a spare timer or a PWM-capable pin - useful on small boards where
     every timer is already taken.

   PIN CHOICE
     PA5 is a real PWM pin on every layout and is the default here. On a
     three-pin layout PB2 and PB3 accept PWM (PB3 gives a threshold output:
     below half duty it is low, at or above half it is high). On a six-pin
     layout PA1 and PA4 are also real PWM pins, while PA6 and PA7 reject PWM
     mode. PA0 is digital-only on every layout. The library checks the pin's
     CAPABILITIES mask and rejects an unsupported mode.
   ========================================================================= */

#include <Wire.h>
#include <I2C_microSD_Expansion.h>

// Change these two lines if you wired the LED to a different expansion pin.
#define PWM_PIN MICROSDEXP_PIN_PA5
#define PWM_MODE MICROSDEXP_PIN_MODE_PWM_OUTPUT  // 1 = PWM output

I2CmicroSD microSDexp;

// Fade state: duty climbs to 255, then falls back to 0 and repeats.
uint8_t duty = 0;
int8_t step = 1;

void setup() {
  Serial.begin(115200);
  while (!Serial) {
    delay(10);
  }
  Wire.begin();

  if (!microSDexp.begin(0x6E, 400000)) {
    Serial.println(F("module not found - check wiring, power and address"));
    while (true) {
      delay(10);
    }
  }

  // Select PWM mode once. Modes apply immediately in RAM; the module does not
  // write EEPROM here, so this is safe to call on every boot. Call
  // savePINMode() once at the end if you want the mode to survive a reset.
  if (!microSDexp.setPinMode(PWM_PIN, PWM_MODE)) {
    Serial.println(F("setPinMode failed - check the pin and its CAPABILITIES mask; try PA5, PA1 or PA4"));
    while (true) {
      delay(10);
    }
  }

  Serial.println(F("fading 0..255..0 - measure the pin or watch the LED"));
}

void loop() {
  // pwmWrite() sends the raw duty byte (0 = off, 255 = full). It returns false
  // only on a bus error, so report it and keep going: a dropped frame is not
  // a reason to stop the fade.
  if (!microSDexp.pwmWrite(PWM_PIN, duty)) {
    Serial.println(F("pwmWrite failed - check the bus"));
  }

  delay(20);  // ~5 s per full fade; shorten for a faster sweep

  // Bounce between the two ends instead of wrapping, so the LED never jumps.
  duty = (uint8_t)(duty + step);
  if (duty == 255) {
    step = -1;
  } else if (duty == 0) {
    step = 1;
  }
}

/* NEXT
     * examples/NeoPixelBlit          - many LEDs, still one pin,
     * examples/ThresholdBitbangAlert - use a pin as an alarm output that the
                                       module drives on its own.
*/
