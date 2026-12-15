#!/usr/bin/env python
# SPDX-FileCopyrightText: 2026 I2C microSD Expansion contributors
# SPDX-License-Identifier: MIT
"""Mirror a log to two modules and fail over when one card stops answering.

WHAT THIS SHOWS
    * Two modules on one bus, each with its own driver object, so their file
      handles and buffers stay independent.
    * ``sticky_error``: the first fault since the last ``clear_error()``, which
      internal traffic cannot overwrite. That is what a failover decision must
      be based on.
    * A one-time provisioning step: modules ship at the same address, so the
      second one has to be re-addressed before both can share the bus.

WHY IT MATTERS
    Redundant logging is the cheapest way to make a field device reliable. The
    pattern is simple but the details matter: a failover that keys off a
    transient ``last_error`` will flap, and a re-address command sent while both
    modules are attached changes both of them.

WHAT YOU NEED
    Two modules + FAT16/FAT32/exFAT cards, both wired to the same SDA/SCL/GND/power.

WHAT YOU SHOULD SEE
    Both modules reported UP, a frame counter that increments across A+B, and -
    if you unplug one card - a single failover message and continued logging on
    the survivor.
"""
import time

import qwiic_sd_expansion_py

# One-time provisioning switch. Set this to True ONLY for one run, with module
# A physically disconnected: SET_ADDR reaches every module still at 0x6E.
PROVISION_MODULE_B = False


def provision_module_b():
    """Set the single attached module's address to 0x6C and persist it."""
    print("PROVISION: disconnect module A from the I2C bus now.")
    answer = input("Type Y and Enter to set the remaining module to 0x6C: ")
    if answer.strip().upper() != "Y":
        print("PROVISION: cancelled - no address was changed")
        return False
    dev = qwiic_sd_expansion_py.QwiicSDExpansion(address=0x6E)
    if not dev.begin():
        print("PROVISION: no module answered at 0x6E")
        return False
    if not dev.change_address(0x6C):
        print("PROVISION: address change failed")
        return False
    # The new address lives in RAM until it is persisted in EEPROM.
    dev.save_pin_mode()
    print("PROVISION: module B is now 0x6C (saved to EEPROM).")
    print("PROVISION: reconnect module A, then restart this example.")
    return True


def run_example():
    if PROVISION_MODULE_B and not provision_module_b():
        print("dual_module_mirror: provisioning aborted")
        return

    # Two independent objects. Each owns its own file handle, so opening a
    # file on one does not affect the other.
    card_a = qwiic_sd_expansion_py.QwiicSDExpansion(address=0x6E)
    card_b = qwiic_sd_expansion_py.QwiicSDExpansion(address=0x6C)

    a_up = card_a.begin()
    b_up = card_b.begin()
    if not a_up:
        print("dual_module_mirror: module A (0x6E) not found")
    if not b_up:
        print("dual_module_mirror: module B (0x6C) not found")

    # Start from a clean error window so the first real failure is unambiguous.
    card_a.clear_error()
    card_b.clear_error()
    print("A: %s addr=0x%02X sticky=%d"
          % ("UP" if a_up else "DOWN", card_a.address, card_a.sticky_error))
    print("B: %s addr=0x%02X sticky=%d"
          % ("UP" if b_up else "DOWN", card_b.address, card_b.sticky_error))

    frame_no = 0
    while a_up or b_up:
        frame_no += 1
        frame = ("%d,%f\n" % (frame_no, time.monotonic())).encode("ascii")

        if a_up:
            # One append per frame: the module commits and closes each chunk,
            # so an interrupted run costs at most the frame in flight, not a
            # half-committed one. Card-level persistence is not guaranteed.
            try:
                with card_a.open("MIRROR.CSV", "a") as f:
                    f.write(frame)
            except OSError:
                pass
            # Failover keys off sticky_error, not last_error: a single failed
            # internal call must not take a healthy card out of service.
            if not card_a.last_ok or card_a.sticky_error != 0:
                a_up = False
                print("dual_module_mirror: Card A FAILED -> failing over to B")
                print("A: DOWN sticky=%d" % card_a.sticky_error)

        if b_up:
            try:
                with card_b.open("MIRROR.CSV", "a") as f:
                    f.write(frame)
            except OSError:
                pass
            if not card_b.last_ok or card_b.sticky_error != 0:
                b_up = False
                print("dual_module_mirror: Card B FAILED")
                print("B: DOWN sticky=%d" % card_b.sticky_error)

        print("frame %d -> %s" % (frame_no, "A+B" if a_up else "B only"))
        time.sleep(0.5)

    if not (a_up or b_up):
        print("dual_module_mirror: no module available")


if __name__ == "__main__":
    try:
        run_example()
    except (KeyboardInterrupt, SystemExit):
        pass
