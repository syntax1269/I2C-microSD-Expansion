#!/usr/bin/env python
# SPDX-FileCopyrightText: 2026 I2C microSD Expansion contributors
# SPDX-License-Identifier: MIT
"""Quick start: write one file, read it back. Nothing else.

WHAT THIS SHOWS
    The smallest useful program for the I2C microSD Expansion module: find the
    module on the I2C bus, create a file, write text into it, then open it
    again and read the text back.

WHY START HERE
    It exercises the whole path your application will use - bus probe, open,
    write, commit, close, re-open, read - without any extra features in the
    way. Once this prints your message, the wiring, power and card are all
    known good, and every other example will work.

WHAT YOU NEED
    * The module with a FAT16/FAT32/exFAT-formatted microSD card inserted.
    * Four wires: SDA, SCL, GND and power (3.3 V or 5 V - never both).
      Pull-ups are fitted on the module.
    * This library installed (``pip install .``) and a Qwiic/Blinka-capable
      Python host.

WHAT YOU SHOULD SEE
    ``Hello from I2C microSD Expansion!`` printed once, then the program ends.
    The file remains on the card as HELLO.TXT.
"""

# Import the driver as a plain module. Importing the module (rather than a
# name from it) keeps every call site explicitly namespaced, so a reader can
# always tell which library a function belongs to.
import qwiic_sd_expansion_py

# One object represents one module on the bus. The constructor does not touch
# the bus yet - it only binds an address and loads the platform I2C driver - so
# creating it early is safe and cheap.
microSDexp = qwiic_sd_expansion_py.QwiicSDExpansion()

# begin() is the first real bus traffic: it probes the module's status frame
# and, if the module is silent at the default address, scans the other
# addresses the product can use. Always check it: a missing module is the most
# common setup problem and every later call would fail confusingly.
if not microSDexp.begin():
    raise SystemExit("module not found")

# The file object is a context manager, so the file is closed for you even if
# the body raises. close() is not just bookkeeping here: it returns only after
# the bytes have been committed to the card, which is what makes the read
# below reliable.
with microSDexp.open("HELLO.TXT", "w") as f:
    f.write(b"Hello from I2C microSD Expansion!\n")

# Open the same path for reading. A fresh open is deliberate: it proves the
# data is on the card rather than still sitting in the module's RAM buffers.
with microSDexp.open("HELLO.TXT", "r") as f:
    # Decode only for display. The driver deals in bytes because files can
    # hold binary data; text is an application choice, not a driver one.
    print(f.read(64).decode().strip())
