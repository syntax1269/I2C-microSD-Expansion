#!/usr/bin/env python
# SPDX-FileCopyrightText: 2026 I2C microSD Expansion contributors
# SPDX-License-Identifier: MIT
"""Drive the module's expansion pins, then latch a WS2812B frame on ID 2.

WHAT THIS SHOWS
    * A plain digital output: set the mode, then drive the level.
    * PWM output on the same pin family (see ex10_pwm_fade.py for the fade).
    * The bit-bang engine: the module clocks out a NeoPixel frame itself, so
      the host does not touch a GPIO and does not need a real-time loop.
    * Persisting the pin configuration to the module's EEPROM with
      save_pin_mode().

WHY IT MATTERS
    These pins are what turn a storage module into a small I/O expander. The
    bit-bang path in particular is the reason a WS2812B strip can be driven
    from a machine that has no spare PWM or RMT hardware.

WHAT YOU NEED
    Module + the usual four wires. For the visual half: an LED (with resistor)
    on logical ID 2, a WS2812B strip with its DIN on ID 2, or a scope on ID 2.
    ID 2 is PB2 on a three-pin board and PA6 on a six-pin board; both are
    digital outputs and bit-bang data pins. A 5 V strip needs a level shifter;
    the expansion pins are 3.3 V logic.

WHAT YOU SHOULD SEE
    ID 2 toggling four times, then the strip latching red, green, blue and off
    at half-second intervals. With only an LED you will see it blink and then
    follow the colour changes as brightness steps.
"""
import sys
import time

import qwiic_sd_expansion_py
from qwiic_sd_expansion_py import MICROSDEXP_PIN_PB2

# Raw GRB triplets: three bytes per pixel, green first. These frames describe
# four pixels, so the strip's first pixel shows the colour and the rest stay
# dark. Writing the bytes yourself keeps the example honest about the wire
# format - there is no hidden colour object to mislead you.
FRAME_BYTES = 4 * 3


def run_example():
    microSDexp = qwiic_sd_expansion_py.QwiicSDExpansion()
    if not microSDexp.begin():
        print("Module did not answer. Check the wiring and the I2C address.")
        return

    # Mode 0 is digital output. The change applies in the module's RAM
    # immediately; nothing is written to EEPROM until save_pin_mode() below.
    if not microSDexp.set_pin_mode(MICROSDEXP_PIN_PB2, 0):
        print("Unable to set ID 2 as an output (error %d)" % microSDexp.last_error)
        return

    # Blink a plain output pin. This is the simplest possible proof that the
    # pin is wired to what you think it is.
    for _ in range(4):
        microSDexp.write_pin(MICROSDEXP_PIN_PB2, 1)
        time.sleep(0.25)
        microSDexp.write_pin(MICROSDEXP_PIN_PB2, 0)
        time.sleep(0.25)

    # Persist the pin modes (and the I2C address). Do this once, when the
    # configuration is final: the module's EEPROM has a finite write budget,
    # so the library never saves on its own.
    microSDexp.save_pin_mode()

    # A frame is at most 85 pixels (255 of the 256-byte workspace). Four is
    # plenty to prove the path without needing a long strip.
    frames = {
        "red": bytes([0, 255, 0] + [0] * (FRAME_BYTES - 3)),
        "green": bytes([255, 0, 0] + [0] * (FRAME_BYTES - 3)),
        "blue": bytes([0, 0, 255] + [0] * (FRAME_BYTES - 3)),
        "off": bytes(FRAME_BYTES),
    }
    for name, frame in frames.items():
        # show_neopixels() pushes the buffer and starts the bit-bang engine in
        # one call. The bytes leave the module at roughly 30 us per pixel, so
        # keep the I2C bus quiet until the frame has been latched.
        if not microSDexp.show_neopixels(MICROSDEXP_PIN_PB2, frame, 4):
            print("NeoPixel frame %s failed (error %d)" % (name, microSDexp.last_error))
            return
        print("Latched", name)
        time.sleep(0.5)


if __name__ == "__main__":
    try:
        run_example()
    except (KeyboardInterrupt, SystemExit):
        print("\nEnding ex3_pins_and_neopixel")
        sys.exit(0)
