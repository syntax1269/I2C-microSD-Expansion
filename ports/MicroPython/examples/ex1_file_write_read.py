"""Write a known pattern, commit it, read it back and compare.

WHAT YOU WILL LEARN
    * the streaming write loop: call write() until it has accepted everything;
    * why a short return is normal and must be retried, not treated as failure;
    * how to read a file back in a loop and prove the bytes survived the card;
    * the clean-up habit: every open is paired with a close.

WHAT YOU NEED
    * the module with a FAT-formatted card and the four I2C wires connected,
    * roughly 256 bytes of free space on the card (this file is tiny).

WHY A PATTERN
    Pattern bytes make a corrupted transfer obvious. A run of zeroes can hide
    a stall; bytes that change every position cannot.

WHAT YOU SHOULD SEE
    accepted 256/256
    sync: True
    close: True
    read 256 bytes, match=True

TRY NEXT
    ex5_large_file_stream.py raises the size to 16 KiB and reports progress.
"""

from machine import I2C, Pin
from i2c_microsd import I2CmicroSD

SCL_PIN = 22
SDA_PIN = 21

i2c = I2C(0, scl=Pin(SCL_PIN), sda=Pin(SDA_PIN), freq=100000)
microSDexp = I2CmicroSD(i2c)

if not microSDexp.begin():
    raise SystemExit("no module: check the wiring and i2c.scan()")

# --- Build a recognisable payload -------------------------------------------
# 256 bytes, each one different from its neighbours. `bytes((...))` builds the
# whole object in one go, which keeps the example portable across boards with
# different amounts of free RAM.
data = bytes((i * 13 + 7) & 0xFF for i in range(256))

# --- Open, then stream ------------------------------------------------------
if not microSDexp.open_write("/PATTERN.BIN"):
    raise SystemExit("open_write failed: %d" % microSDexp.last_error)

written = 0
while written < len(data):
    # write() returns how many bytes the module accepted this time. It is
    # allowed to be fewer than requested -- that is flow control, not an error.
    n = microSDexp.write(data[written:])
    if n == 0:
        # Zero means the module's buffers were full and stayed full. Check the
        # sticky error before giving up: a card fault looks different from
        # backpressure.
        raise SystemExit("write stalled at %d (error %d)"
                         % (written, microSDexp.sticky_error))
    written += n
    print("accepted %d/%d" % (written, len(data)))

# sync() is the durability barrier: only now are the bytes on the card.
print("sync:", microSDexp.sync())
print("close:", microSDexp.close())

# --- Re-open and verify -----------------------------------------------------
if not microSDexp.open_read("/PATTERN.BIN"):
    raise SystemExit("open_read failed: %d" % microSDexp.last_error)

buf = bytearray()
while len(buf) < len(data):
    chunk = microSDexp.read(len(data) - len(buf))
    if not chunk:
        break                       # EOF before the expected size
    buf += chunk

# Compare lengths as well as bytes: a match on a short read is not a pass.
if len(buf) != len(data):
    print("read %d of %d bytes" % (len(buf), len(data)))
print("read %d bytes, match=%s" % (len(buf), bytes(buf) == data))
microSDexp.close()
