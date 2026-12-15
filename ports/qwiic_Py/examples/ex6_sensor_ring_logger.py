#!/usr/bin/env python
# SPDX-FileCopyrightText: 2026 I2C microSD Expansion contributors
# SPDX-License-Identifier: MIT
"""Log a 500 Hz sensor stream to the card without dropping samples at stalls.

WHAT THIS SHOWS
    A producer/consumer pattern: the sampling loop writes into a small ring
    buffer, and a non-blocking drain pushes whatever the module will accept
    into the file. When the module pauses to erase a flash page,
    ``write_now()`` simply returns 0 and the samples wait in the ring instead
    of delaying the next sample.

WHY IT MATTERS
    SD writes are bursty. A naive "sample, then write, then sample" loop has a
    sample interval that follows the card's worst-case latency. Decoupling the
    two with a fixed-size buffer keeps the sampling cadence stable and bounds
    RAM use, which is the right trade for a small host.

WHAT YOU NEED
    Module + FAT16/FAT32/exFAT card and the usual four wires. Replace the simulated sample
    with a real sensor read where marked.

WHAT YOU SHOULD SEE
    ``sensor_ring_logger: DONE produced=... dropped=... pushed=...`` after ten
    seconds, and a SENSOR.CSV file containing four-byte records.
"""
import time

import qwiic_sd_expansion_py
from qwiic_sd_expansion_py import ASYNC_BUSY, ASYNC_OK, AsyncOp

SAMPLE_S = 0.002        # 500 Hz sampling interval
RUN_S = 10.0            # how long to log
RING_BYTES = 512        # power of two, so the wrap is a mask, not a modulo
MASK = RING_BYTES - 1
FINISH_TIMEOUT_S = 15.0


def poll_until_done(microSDexp, op, what):
    """Poll one async operation to completion with a deadline."""
    deadline = time.monotonic() + FINISH_TIMEOUT_S
    while True:
        result = microSDexp.poll_op(op)
        if result == ASYNC_OK:
            return True
        if result != ASYNC_BUSY:
            print("%s failed (error %d)" % (what, microSDexp.last_error))
            return False
        if time.monotonic() > deadline:
            print("%s timed out" % what)
            return False
        time.sleep(0.001)


def run_example():
    microSDexp = qwiic_sd_expansion_py.QwiicSDExpansion()
    if not microSDexp.begin():
        print("Module did not answer. Check the wiring and the I2C address.")
        return

    # Open asynchronously so even the open does not block the sampler.
    op = AsyncOp()
    if not microSDexp.begin_open_write("SENSOR.CSV", op):
        print("Open submit failed")
        return
    if not poll_until_done(microSDexp, op, "open"):
        return

    # Baseline lets us wait for exactly the bytes this run pushed, even if the
    # module had already committed something else.
    baseline = microSDexp.committed_bytes()
    ring = bytearray(RING_BYTES)
    head = tail = used = 0
    produced = dropped = pushed = 0
    next_sample = start = time.monotonic()

    print("sensor_ring_logger: sampling at 500 Hz for 10 s")
    while True:
        now = time.monotonic()

        # ---- Producer: one 4-byte record every 2 ms ----------------------
        if now >= next_sample:
            next_sample += SAMPLE_S
            # If the host was descheduled, resync instead of trying to catch
            # up in a burst - a burst is the one thing that fills the ring.
            if next_sample < now:
                next_sample = now + SAMPLE_S
            tick = int(now * 1000)
            # Replace this with a real sensor read; the shape (a few bytes per
            # sample) is what matters for the ring sizing.
            value = 512 + ((tick // 4) & 0x3FF)  # simulated 10-bit sensor
            sample = bytes((tick & 0xFF, (tick >> 8) & 0xFF,
                            value & 0xFF, (value >> 8) & 0xFF))
            if used + len(sample) <= RING_BYTES:
                for byte in sample:
                    ring[head] = byte
                    head = (head + 1) & MASK
                used += len(sample)
                produced += 1
            else:
                # The ring is full: the card has been busy for longer than the
                # buffer can cover. Count it rather than blocking the sampler.
                dropped += 1

        # ---- Consumer: push only what the module accepts right now ------
        if used:
            n = min(used, 64, RING_BYTES - tail)
            chunk = bytes(ring[tail:tail + n])
            accepted = microSDexp.write_now(chunk)
            if accepted:
                tail = (tail + accepted) & MASK
                used -= accepted
                pushed += accepted
            # 0 = module busy: leave the bytes in the ring and retry next pass.

        # ---- Finish: drain, wait for the commit, close -------------------
        if now - start >= RUN_S and used == 0:
            deadline = time.monotonic() + FINISH_TIMEOUT_S
            while microSDexp.committed_bytes() < baseline + pushed:
                if time.monotonic() > deadline:
                    print("sensor_ring_logger: commit timed out")
                    break
                time.sleep(0.001)
            op = AsyncOp()
            ok = False
            if microSDexp.begin_close(op):
                ok = poll_until_done(microSDexp, op, "close")
            print("sensor_ring_logger: %s produced=%d dropped=%d pushed=%d"
                  % ("DONE" if ok else "CLOSE ERROR", produced, dropped, pushed))
            break


if __name__ == "__main__":
    try:
        run_example()
    except (KeyboardInterrupt, SystemExit):
        pass
