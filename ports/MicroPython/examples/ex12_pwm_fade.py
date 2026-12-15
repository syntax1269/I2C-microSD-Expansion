# ex12_pwm_fade.py -- fade an LED from a module expansion pin.
#
# WHAT YOU WILL LEARN
#   * the module can generate PWM itself, so the host needs no PWM-capable pin;
#   * the two-step sequence: select PWM mode once, then send duty values;
#   * which pins produce real PWM and which do not.
#
# WHAT YOU NEED
#   * the module with the I2C wires connected,
#   * an LED and a series resistor (about 330 ohm at 3.3 V) from the chosen pin
#     to GND -- the expansion pins are logic outputs, not LED drivers.
#
# WIRING
#   module PA5 --[ 330 ohm ]-- LED -- GND
#
# WHAT YOU SHOULD SEE
#   The LED brightens from off to full and back, roughly ten seconds per sweep.
#
# PIN NOTES
#   PA5 has PWM on every board layout. On the six-pin layout PA1 and PA4 also
#   produce PWM, while PA6 and PA7 have no PWM and PA0 is digital-only. On the
#   three-pin layout PB2 produces PWM and PB3 accepts PWM mode as a threshold
#   output: duty 0..127 drives low, 128..255 drives high. Use PA5 for this
#   example; it is present on every module. The driver checks the capability
#   frame's valid-mode mask before it sends a mode change.
#
# TRY NEXT
#   wiki/Expansion-Pins.md covers digital output, input modes and the ADC.

import time

from i2c_microsd import I2CmicroSD, PIN_PA5, PIN_MODE_PWM_OUTPUT
from machine import I2C, Pin

SCL_PIN = 22
SDA_PIN = 21

# --- Connect ---------------------------------------------------------------
# 400 kHz is plenty for a fade loop and keeps latency low on slow hosts.
i2c = I2C(0, scl=Pin(SCL_PIN), sda=Pin(SDA_PIN), freq=400000)
microSDexp = I2CmicroSD(i2c)
if not microSDexp.begin():
    raise SystemExit("Module did not answer. Check the wiring and I2C address.")

# --- Select PWM mode -------------------------------------------------------
# Mode changes apply in RAM immediately and never touch EEPROM, so it is safe
# to call this on every boot. A control write to a pin that is not in output
# mode is rejected, which is why the mode comes first.
if not microSDexp.set_pin_mode(PIN_PA5, PIN_MODE_PWM_OUTPUT):
    raise SystemExit("Unable to set PWM mode (error %d)" % microSDexp.last_error)

# --- Fade ------------------------------------------------------------------
# duty is the raw 0..255 control byte: 0 is off, 255 is full on. The direction
# flips at each end so the pattern repeats without a second loop.
print("Fading 0..255..0; measure the pin with an LED + resistor.")
duty, step = 0, 1
for _ in range(512):
    if not microSDexp.pwm_write(PIN_PA5, duty):
        # Stop on a real error instead of hammering a bus that stopped
        # answering; the error code tells you whether it was the pin or the
        # link.
        raise SystemExit("pwm_write failed (error %d)" % microSDexp.last_error)
    time.sleep_ms(20)
    duty += step
    if duty == 255:
        step = -1
    if duty == 0:
        step = 1
