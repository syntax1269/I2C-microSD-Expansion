"""Stream a 16 KiB file in small blocks and report commit progress.

WHAT YOU WILL LEARN
    * how to write a file larger than the RAM you want to reserve: build one
      block, send it, throw it away, repeat;
    * what backpressure looks like (write() returns 0) and how to recover;
    * how to read commit progress from ``STATUS.result`` without blocking on
      every block;
    * why sync() is still required after the last block.

WHAT YOU NEED
    * the module with a FAT-formatted card and at least 16 KiB free,
    * a working I2C link; at 100 kHz this takes a few seconds.

WHAT YOU SHOULD SEE
    commit baseline: <n>
    queued 32/256 blocks, committed ~.... B
    queued 64/256 blocks, committed ~.... B
    ...
    sync: True
    close: True
    final committed bytes: 16384

    The committed count may lag the queued count: that gap is the module's
    write buffer doing its job, not data loss.

TRY NEXT
    ex6_config_save_load.py shows the verify-then-promote pattern for files
    whose checksum must reject a half-written update.
"""

from machine import I2C, Pin
from i2c_microsd import I2CmicroSD, ST_ERROR

# --- Tuning -----------------------------------------------------------------
# 64 bytes is the driver's WRITE payload size. 256 blocks therefore make
# 16 KiB, large enough that the file cannot be held in one module buffer.
BLOCK = 64
BLOCKS = 256
PATH = "/STREAM.BIN"

SCL_PIN = 22
SDA_PIN = 21

i2c = I2C(0, scl=Pin(SCL_PIN), sda=Pin(SDA_PIN), freq=100000)
microSDexp = I2CmicroSD(i2c)

if not microSDexp.begin():
    raise SystemExit("no module: check the wiring and i2c.scan()")

if not microSDexp.open_write(PATH):
    raise SystemExit("open failed: %d" % microSDexp.last_error)

# --- Baseline the commit counter -------------------------------------------
# STATUS.result counts bytes committed during this session. Recording it now
# lets us report progress as a delta instead of an absolute number.
st = microSDexp.read_status()
baseline = st.result if st else 0
print("commit baseline:", baseline)

# --- Stream the blocks ------------------------------------------------------
for block_index in range(BLOCKS):
    # Generate the block just in time. Only this block is alive in RAM.
    payload = bytes(((block_index & 0xFF) + i) & 0xFF for i in range(BLOCK))

    written = 0
    while written < len(payload):
        n = microSDexp.write(payload[written:])
        if n == 0:
            # The module's RX buffers are full: backpressure, not an error.
            # Look at STATUS before retrying so a real card fault cannot spin
            # here forever.
            st = microSDexp.read_status()
            if st is None or st.state == ST_ERROR:
                raise SystemExit("write failed at block %d" % block_index)
            continue
        written += n

    # Reading STATUS costs a transaction, so sample it occasionally instead
    # of after every 64-byte block.
    if block_index % 32 == 0:
        st = microSDexp.read_status()
        committed = (st.result - baseline) if st else 0
        print("queued %d/%d blocks, committed ~%d B" %
              (block_index + 1, BLOCKS, committed))

# --- Finish -----------------------------------------------------------------
# sync() waits until every accepted byte is on the card. close() releases the
# handle and makes the final file length visible.
print("sync:", microSDexp.sync())
print("close:", microSDexp.close())

final_status = microSDexp.read_status()
print("final committed bytes:",
      (final_status.result - baseline) if final_status else "?")
