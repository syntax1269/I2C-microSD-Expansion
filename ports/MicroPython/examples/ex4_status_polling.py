"""Decode the STATUS frame and watch a real operation finish.

WHAT YOU WILL LEARN
    * what each STATUS field means and how to read the frame yourself;
    * why "ACK" is not "done": the module accepts bytes into RAM long before it
      commits them to the card;
    * how to poll ``op_done`` safely, including what happens when a poll fails;
    * why an operation counter must be compared with ``!=``, never ``<``.

WHAT YOU NEED
    * the module with a FAT-formatted card; this example writes one small file
      and leaves it in place (/STATUS.DEMO).

WHAT YOU SHOULD SEE
    A "before" line, a handful of poll lines whose state moves through BUSY_SD
    to COMPLETE (fast cards may skip straight to the end), then the write,
    sync and close results and a final IDLE line.

WHY IT MATTERS
    Every blocking call in the driver is this loop with a timeout added. If you
    write your own driver for another language, this is the algorithm to copy.

TRY NEXT
    ex5_large_file_stream.py uses the same fields to report commit progress on
    a 16 KiB file.
"""

import time
from machine import I2C, Pin
from i2c_microsd import (
    I2CmicroSD,
    ST_IDLE, ST_ACCEPTED, ST_BUSY_RX, ST_BUSY_SD,
    ST_TX_READY, ST_COMPLETE, ST_ERROR, ST_OVERFLOW,
    ST_ERR_NONE, ST_ERR_NO_FILE, ST_ERR_OPEN, ST_ERR_CARD,
    ST_ERR_QUEUE, ST_ERR_INVALID, ST_ERR_OVERFLOW,
)

# Name tables turn raw bytes into something readable in a log. They are built
# from the driver's constants, so they cannot drift from the wire values.
STATE = {
    ST_IDLE: "IDLE", ST_ACCEPTED: "ACCEPTED", ST_BUSY_RX: "BUSY_RX",
    ST_BUSY_SD: "BUSY_SD", ST_TX_READY: "TX_READY", ST_COMPLETE: "COMPLETE",
    ST_ERROR: "ERROR", ST_OVERFLOW: "OVERFLOW",
}
ERROR = {
    ST_ERR_NONE: "NONE", ST_ERR_NO_FILE: "NO_FILE", ST_ERR_OPEN: "OPEN",
    ST_ERR_CARD: "CARD", ST_ERR_QUEUE: "QUEUE", ST_ERR_INVALID: "INVALID",
    ST_ERR_OVERFLOW: "OVERFLOW",
}

SCL_PIN = 22
SDA_PIN = 21

i2c = I2C(0, scl=Pin(SCL_PIN), sda=Pin(SDA_PIN), freq=100000)
microSDexp = I2CmicroSD(i2c)
if not microSDexp.begin():
    raise SystemExit("no module: check the wiring and i2c.scan()")


def print_status(tag):
    """Read one STATUS frame, print it, and return it (or None on I2C error)."""
    st = microSDexp.read_status()
    if st is None:
        print("%s: STATUS read failed" % tag)
        return None
    print("%s: rev=%d state=%s(%d) opDone=%d error=%s(%d) "
          "rxFree=%d txAvail=%d result=%d" %
          (tag, st.rev, STATE.get(st.state, "?"), st.state, st.op_done,
           ERROR.get(st.error, "?"), st.error,
           st.rx_free, st.tx_avail, st.result))
    return st


# --- Baseline ---------------------------------------------------------------
# Capture op_done BEFORE submitting anything. Capturing it afterwards can miss
# an operation that finished during the submission and make the next poll look
# like a completion.
before = print_status("before")
if before is None:
    raise SystemExit("module answered begin() but not STATUS")

# --- Start an operation and watch it ---------------------------------------
if not microSDexp.open_write("/STATUS.DEMO"):
    raise SystemExit("open_write failed (error %d)" % microSDexp.last_error)

for i in range(20):
    time.sleep_ms(20)                 # be a polite bus citizen
    st = print_status("poll %02d" % i)
    # A lost STATUS frame is not a completion. Stop the demo and report it;
    # comparing against a None would raise instead of explaining.
    if st is None:
        break
    # op_done is an 8-bit counter that wraps at 255, so only inequality is
    # meaningful. A single change means "the operation that was pending when we
    # started has finished".
    if st.op_done != before.op_done:
        break

# --- Finish the file --------------------------------------------------------
# write() is flow-paced; sync() waits for the commit; close() releases the one
# file handle. Check each step instead of assuming the chain worked.
print("write 64 bytes:", microSDexp.write(b"X" * 64))
print("sync:", microSDexp.sync())
print("close:", microSDexp.close())
print_status("final")
