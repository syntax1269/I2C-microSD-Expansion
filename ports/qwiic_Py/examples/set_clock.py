#!/usr/bin/env python
# SPDX-FileCopyrightText: 2026 I2C microSD Expansion contributors
# SPDX-License-Identifier: MIT
"""Give new files a realistic timestamp, then print a health report.

WHAT THIS SHOWS
    ``set_clock()`` writes the module's software real-time clock, which is what
    FAT uses for file timestamps; ``read_clock()`` reads the same six bytes
    back. The example ends with ``diagnostics()`` so you can see the result in
    context.

WHY IT MATTERS
    A card full of files dated 1980 (or all dated the same) is very hard to use
    for troubleshooting. Set the clock once at boot from a time source you
    already trust - an RTC, NTP, the host clock - and every file from then on
    gets a timestamp that means something.

WHAT YOU NEED
    Module + FAT16/FAT32/exFAT card and the usual four wires.

WHAT YOU SHOULD SEE
    ``Current Date/Time:`` matching the values you set, followed by the full
    diagnostics report.
"""
import sys

import qwiic_sd_expansion_py


def run_example():
    microSDexp = qwiic_sd_expansion_py.QwiicSDExpansion()  # default address 0x6E
    if not microSDexp.begin():
        print("Module did not answer. Check the wiring and the I2C address.")
        return

    # year, month, day, hour, minute, second - edit to your local time, or
    # pass values from your own clock. The year is a full year (2000-2255);
    # the driver converts it to the single byte the wire format carries and
    # rejects an out-of-range value without touching the bus.
    if not microSDexp.set_clock(2026, 11, 22, 14, 30, 0):
        print("set_clock failed (error %d)" % microSDexp.last_error)
        return

    # Read it back rather than trusting the write: this also proves the clock
    # is running and that the bus is still healthy.
    now = microSDexp.read_clock()
    if now is None:
        print("read_clock failed (error %d)" % microSDexp.last_error)
        return
    print("Current Date/Time: %04d-%02d-%02d %02d:%02d:%02d" % now)

    # A full report puts the clock next to the card and pin state, which is
    # the context you want when something looks wrong.
    print(microSDexp.diagnostics())


if __name__ == "__main__":
    try:
        run_example()
    except (KeyboardInterrupt, SystemExit):
        print("\nEnding set_clock")
        sys.exit(0)
