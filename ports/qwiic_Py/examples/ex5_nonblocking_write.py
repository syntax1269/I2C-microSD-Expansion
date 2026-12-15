#!/usr/bin/env python
# SPDX-FileCopyrightText: 2026 I2C microSD Expansion contributors
# SPDX-License-Identifier: MIT
"""Write a file without ever blocking your main loop.

WHAT THIS SHOWS
    The submit/poll API: ``begin_open_write()`` starts an operation,
    ``poll_op()`` performs one non-blocking status read, ``write_now()`` moves
    only the bytes the module can accept right now, and ``begin_close()``
    finishes the file.

WHY IT MATTERS
    The ordinary ``write()`` waits for the card. That is fine in a script and
    wrong in a UI loop, a robot control loop or anything with a deadline. This
    pattern turns a multi-second card operation into a state machine: every
    call returns immediately and the caller decides when to come back.

WHAT YOU NEED
    Module + FAT16/FAT32/exFAT card and the usual four wires.

WHAT YOU SHOULD SEE
    ``non-blocking write done`` after a fraction of a second, with ASYNC.BIN
    (512 bytes) on the card.
"""
import time

import qwiic_sd_expansion_py
from qwiic_sd_expansion_py import ASYNC_BUSY, ASYNC_OK, AsyncOp

# A deterministic payload makes a later verification easy: anyone can rebuild
# the same 512 bytes and compare.
PAYLOAD = bytes((i * 7 + 3) & 0xFF for i in range(512))

# Every wait below is bounded. A real application should always have a
# deadline: a module that never answers must become an error, not a hang.
WAIT_S = 10.0


def wait_op(microSDexp, op, what):
    """Poll one operation until it leaves ASYNC_BUSY, with a deadline."""
    deadline = time.monotonic() + WAIT_S
    while True:
        result = microSDexp.poll_op(op)
        if result != ASYNC_BUSY:
            if result != ASYNC_OK:
                print("%s failed (error %d)" % (what, microSDexp.last_error))
            return result == ASYNC_OK
        if time.monotonic() > deadline:
            print("%s timed out" % what)
            return False
        # This is where your program does useful work instead of sleeping.
        time.sleep(0.001)


microSDexp = qwiic_sd_expansion_py.QwiicSDExpansion()
if not microSDexp.begin():
    raise SystemExit("module not found")

# Submit the open and return immediately. The token (op) is how the driver
# tracks which operation you are polling; keep it alive until it completes.
op = AsyncOp()
if not microSDexp.begin_open_write("ASYNC.BIN", op):
    raise SystemExit("submit failed")
if not wait_op(microSDexp, op, "open"):
    raise SystemExit("open failed")

sent = 0
deadline = time.monotonic() + WAIT_S
while sent < len(PAYLOAD):
    # write_now() returns how many bytes were accepted this call. Zero is not
    # an error: it means "the module is busy, try again later".
    moved = microSDexp.write_now(PAYLOAD[sent:])
    if moved:
        sent += moved
        deadline = time.monotonic() + WAIT_S
    elif time.monotonic() > deadline:
        raise SystemExit("write stalled after %d bytes" % sent)
    else:
        time.sleep(0.001)

# committed_bytes() counts what the module has actually put on the card. Wait
# for it to catch up with what we pushed before closing, so the close is not
# doing the waiting for us.
target = microSDexp.committed_bytes()
deadline = time.monotonic() + WAIT_S
while microSDexp.committed_bytes() < target:
    if time.monotonic() > deadline:
        raise SystemExit("commit timed out")
    time.sleep(0.001)

op = AsyncOp()
if microSDexp.begin_close(op):
    wait_op(microSDexp, op, "close")
print("non-blocking write done")
