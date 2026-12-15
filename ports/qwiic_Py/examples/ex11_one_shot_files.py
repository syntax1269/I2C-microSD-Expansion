#!/usr/bin/env python
# SPDX-FileCopyrightText: 2026 I2C microSD Expansion contributors
# SPDX-License-Identifier: MIT
"""Append one line per second with the one-shot file helpers.

WHAT THIS SHOWS
    ``write_text()`` / ``write_file()`` create or truncate, write, commit and
    close in a single call. ``append_text()`` / ``append_file()`` append one
    chunk, which the module commits and closes on its own - no handle to keep,
    no close() to forget.

WHY IT MATTERS
    Most real logging is "one line per event", not "one giant stream". The
    one-shot helpers make that case a single checked call, which removes the
    two classic bugs: a file left open (so the next open fails) and a write
    that was never committed before power loss.

WHAT YOU NEED
    Module + FAT16/FAT32/exFAT card and the usual four wires.

WHAT YOU SHOULD SEE
    ONESHOT.TXT created with a header and a small binary payload, then one
    new text line every second until you press Ctrl-C.
"""
import time

import qwiic_sd_expansion_py


def run_example():
    microSDexp = qwiic_sd_expansion_py.QwiicSDExpansion()
    if not microSDexp.begin():
        print("Module did not answer. Check the wiring and the I2C address.")
        return

    # Create or truncate the file with a text header. write_text() takes a
    # str and does the encoding for you; it returns True only once the module
    # has committed the bytes.
    if not microSDexp.write_text("ONESHOT.TXT", "header\n"):
        print("write_text failed (error %d)" % microSDexp.last_error)
        return

    # Binary payloads use append_file() and an explicit length. Mixing bytes
    # into a text file is allowed - the driver never interprets the content.
    if not microSDexp.append_file("ONESHOT.TXT", bytes([1, 2, 3])):
        print("append_file failed (error %d)" % microSDexp.last_error)
        return

    # One append per line. Each line fits one chunk, so the module commits it
    # whole and closes it: an interrupted run can lose at most the line being
    # written, and the next run does not need to repair anything. Card-level
    # persistence is not guaranteed. A larger buffer would span several chunks
    # and would not be all-or-nothing.
    line = 0
    while True:
        if not microSDexp.append_text("ONESHOT.TXT", "%d,%d\n" % (line, line * 2)):
            print("append_text failed (error %d)" % microSDexp.last_error)
            return
        line += 1
        time.sleep(1)


if __name__ == "__main__":
    try:
        run_example()
    except (KeyboardInterrupt, SystemExit):
        pass
