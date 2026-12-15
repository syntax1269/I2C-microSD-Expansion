#!/usr/bin/env python
# SPDX-FileCopyrightText: 2026 I2C microSD Expansion contributors
# SPDX-License-Identifier: MIT
"""Dim an LED with PWM generated on the module, not on your host.

WHAT THIS SHOWS
    ``set_pin_mode(pin, PWM_OUTPUT)`` followed by ``pwm_write(pin, duty)`` with
    a duty of 0..255, swept up and down to make a fade.

WHY IT MATTERS
    A host with no spare PWM channel, or with one already used by audio, can
    still dim a load: the module owns the timer. The host only sends the duty
    value, so the waveform's timing is independent of Python's scheduling.

WHAT YOU NEED
    Module + the usual four wires, and an LED with a series resistor on PA5
    (or a scope, if you prefer numbers to light).

WHAT YOU SHOULD SEE
    The LED fading up and down about twice, then the program ending.
"""
import time

import qwiic_sd_expansion_py
from qwiic_sd_expansion_py import (
    MICROSDEXP_PIN_MODE_PWM_OUTPUT,
    MICROSDEXP_PIN_PA5,
)

PIN = MICROSDEXP_PIN_PA5
DUTY_MAX = 255
STEP_S = 0.02


def run_example():
    microSDexp = qwiic_sd_expansion_py.QwiicSDExpansion()
    if not microSDexp.begin():
        print("Module did not answer. Check the wiring and the I2C address.")
        return

    # PWM is a mode, not just a write: the pin must be switched to it first.
    # PA5 has PWM on both layouts. On a six-pin board PA1/PA4 also have PWM;
    # PA6/PA7 and PA0 do not. On a three-pin board PB2 has PWM and PB3 is a
    # threshold output rather than a smooth fade.
    if not microSDexp.set_pin_mode(PIN, MICROSDEXP_PIN_MODE_PWM_OUTPUT):
        print("Unable to set PWM mode (error %d)" % microSDexp.last_error)
        return

    print("Fading 0..255..0; measure the pin with an LED + resistor.")
    duty, step = 0, 1
    for _ in range(2 * DUTY_MAX):
        # Each call sets the duty immediately; the module keeps generating the
        # waveform between calls, so the host can sleep instead of busy-loop.
        if not microSDexp.pwm_write(PIN, duty):
            print("pwm_write failed (error %d)" % microSDexp.last_error)
            return
        time.sleep(STEP_S)
        duty += step
        # Reverse at the ends. Clamping rather than wrapping keeps the fade
        # smooth and makes the direction obvious in the code.
        if duty >= DUTY_MAX:
            step = -1
        elif duty <= 0:
            step = 1


if __name__ == "__main__":
    try:
        run_example()
    except (KeyboardInterrupt, SystemExit):
        pass
