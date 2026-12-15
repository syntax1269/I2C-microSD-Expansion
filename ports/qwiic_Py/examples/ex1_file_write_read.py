#!/usr/bin/env python
# SPDX-FileCopyrightText: 2026 I2C microSD Expansion contributors
# SPDX-License-Identifier: MIT
"""Write a file, then read it back, using Qwiic discovery where available.

WHAT THIS SHOWS
    * How the ``qwiic`` package discovers this driver at runtime, so your code
      does not have to hard-code an address.
    * How to fall back to the driver on its own when ``qwiic`` is not installed.
    * The explicit open / write / close / open / read sequence, with every
      return value checked.

WHY IT MATTERS
    Discovery is the difference between an example that only runs on your desk
    and a library your users can drop into any Qwiic project. It also shows the
    one rule that prevents most "my data vanished" reports: close() waits for
    the card, so re-open only after it returns.

WHAT YOU NEED
    Module + FAT16/FAT32/exFAT card, four wires (SDA, SCL, GND, 3.3 V or 5 V - one only).
    ``sparkfun_qwiic_i2c`` (and optionally ``qwiic``) installed.

WHAT YOU SHOULD SEE
    Either ``Found: [...]`` and a round-trip print, or the standalone path with
    ``Module firmware:`` and ``Read back: b'HELLO-WORLD'``.
"""
import sys

# The qwiic package is optional. Import probing - rather than a hard import -
# keeps the example runnable in a bare Python environment, which is exactly how
# most people try a new board for the first time.
try:
    import qwiic
    _HAVE_QWIIC = True
except ImportError:
    _HAVE_QWIIC = False

# The driver itself is always required.
import qwiic_sd_expansion_py


def run_example():
    microSDexp = None

    if _HAVE_QWIIC:
        # list_devices() scans the bus and instantiates every driver it
        # recognises. It is a convenience, not a requirement: the loop below
        # only picks the entry whose device name matches this module.
        print("Scanning the I2C bus for Qwiic devices...")
        devices = qwiic.list_devices()
        print("Found:", devices)
        for device in devices:
            if device[1] == qwiic_sd_expansion_py.QwiicSDExpansion.device_name:
                microSDexp = qwiic.create_device(device)
                break
        if microSDexp is None:
            print("No I2C microSD Expansion found on the bus.")
            return

    if microSDexp is None:
        # Standalone path: the driver probes the default address (and the
        # other addresses the module can be re-addressed to) in begin().
        microSDexp = qwiic_sd_expansion_py.QwiicSDExpansion()

    if not microSDexp.begin():
        print("Module did not answer. Check the wiring and the I2C address.")
        return

    # version() returns the module's identification banner. Print it once at
    # startup: it is the first thing to ask for when a support case starts.
    print("Module firmware:", microSDexp.version())

    # Open for write. "w" creates the file or truncates an existing one. A
    # None return means the module rejected the path or the card is not there,
    # so report last_error instead of charging on.
    f = microSDexp.open("HELLO.TXT", "w")
    if f is None:
        print("Unable to open HELLO.TXT for writing (error %d)" % microSDexp.last_error)
        return
    f.write(b"HELLO-WORLD")
    # close() flushes, commits and closes; it returns only once the module
    # reports the bytes are on the card. Printing its result makes a failure
    # visible instead of leaving a silently empty file.
    print("HELLO.TXT closed on card:", f.close())

    # Re-open from scratch. If the text below appears, the commit really
    # happened - no amount of host-side buffering can fake this.
    r = microSDexp.open("HELLO.TXT", "r")
    if r is None:
        print("Unable to open HELLO.TXT for reading (error %d)" % microSDexp.last_error)
        return
    print("Read back:", r.read(32))
    r.close()


if __name__ == "__main__":
    # Ctrl-C should end the example quietly. Turning it into exit code 0 keeps
    # shell scripts and CI logs clean.
    try:
        run_example()
    except (KeyboardInterrupt, SystemExit):
        print("\nEnding ex1_file_write_read")
        sys.exit(0)
