"""Survive the module's five-second idle auto-close.

WHAT YOU WILL LEARN
    * the module flushes and closes an open file after five seconds of I2C
      silence, so data is never lost when a host pauses or resets;
    * the host-side handle does not know this happened -- you must re-open;
    * how to detect the transition from STATUS instead of guessing.

WHAT YOU NEED
    * the module with a FAT-formatted card; the example writes /IDLE.LOG twice.

WHAT YOU SHOULD SEE
    status before pause: state=...
    sleeping 6 s (module will flush/close)...
    status after pause: state=... result=<n>
    auto-flushed contents: b'first record\n'
    file contents: b'second record\n'

    The second read shows only the second record because open_write() truncates
    by design. Use append_text() when you want to keep earlier records.

WHY THIS IS SAFE
    The auto-close commits before it closes. A paused host therefore loses at
    most the bytes it had not yet handed to the module; the module does not
    half-commit a chunk. Card-level persistence is still not guaranteed. What
    you do lose is the handle, which is why you re-open.

TRY NEXT
    ex11_reboot.py covers the harder recovery: a module left in an error state.
"""

import time
from machine import I2C, Pin
from i2c_microsd import I2CmicroSD

SCL_PIN = 22
SDA_PIN = 21

i2c = I2C(0, scl=Pin(SCL_PIN), sda=Pin(SDA_PIN), freq=100000)
microSDexp = I2CmicroSD(i2c)
if not microSDexp.begin():
    raise SystemExit("no module: check the wiring and i2c.scan()")

PATH = "/IDLE.LOG"

# --- Start a session, then go quiet ----------------------------------------
if not microSDexp.open_write(PATH):
    raise SystemExit("open failed: %d" % microSDexp.last_error)
microSDexp.write(b"first record\n")

# STATUS can fail; a missing frame here is a reporting problem, not a reason to
# continue with a half-known state.
st = microSDexp.read_status()
print("status before pause: state=%s" % (st.state if st else "?"))

print("sleeping 6 s (module will flush/close)...")
time.sleep(6)

# --- Observe the module's own close ---------------------------------------
# op_done has advanced and the file is closed, but the bytes are committed.
st = microSDexp.read_status()
if st is None:
    raise SystemExit("STATUS read failed after the pause")
print("status after pause: state=%d result=%d" % (st.state, st.result))

# --- Re-open to read -------------------------------------------------------
# The auto-close made the data durable, so a normal read sees the record.
if microSDexp.open_read(PATH):
    print("auto-flushed contents:", microSDexp.read(128))
    microSDexp.close()

# --- Start a new session ---------------------------------------------------
# open_write() always truncates. That is deliberate here: it shows the next
# session starts clean even though the host handle was stale.
if microSDexp.open_write(PATH):
    microSDexp.write(b"second record\n")
    microSDexp.sync()
    microSDexp.close()
    if microSDexp.open_read(PATH):
        print("file contents:", microSDexp.read(128))
        microSDexp.close()
else:
    print("reopen failed:", microSDexp.last_error)
