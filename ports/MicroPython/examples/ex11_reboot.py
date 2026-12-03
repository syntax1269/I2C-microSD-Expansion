"""Reboot the module and rebuild the host handle.

WHAT YOU WILL LEARN
    * when a reboot is the right tool: a module stuck in an error state that
      retries cannot clear;
    * what a reboot invalidates on the host side -- the capability cache and
      any open file;
    * the correct order afterwards: wait, begin(), then normal file calls.

WHAT YOU NEED
    * the module with a FAT-formatted card; the example writes /REBOOT.TXT
      after the module comes back.

WHAT YOU SHOULD SEE
    before reboot: v<version>
    reboot: True
    after reboot: v<version>
    read back: b'back online'

WHEN NOT TO USE IT
    A reboot drops the open file and re-mounts the card, which costs a second
    and can surprise other code on the bus. Exhaust the cheap options first:
    re-open, then check the card, then reboot.

TRY NEXT
    ex8_error_handling.py lists the errors you can act on without rebooting.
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

print("before reboot:", microSDexp.version().split("\n")[0])

# --- Send the reboot --------------------------------------------------------
# reboot() writes one command byte and closes the transaction; the module
# latches it on STOP, acknowledges, and restarts. There is no payload and no
# completion status to poll. Do not send file commands during
# this window; they would be lost or NACKed.
print("reboot:", microSDexp.reboot())

# Wait for the card to re-mount. One second is generous for a healthy card and
# still shorter than a user notices.
time.sleep(1)

# --- Rebuild the host state -------------------------------------------------
# begin() re-probes STATUS and re-reads the capability frame. Until it succeeds
# the driver has no valid feature information and no useful handle.
if microSDexp.begin():
    print("after reboot:", microSDexp.version().split("\n")[0])

    if microSDexp.open_write("/REBOOT.TXT"):
        microSDexp.write(b"back online")
        microSDexp.close()
        if microSDexp.open_read("/REBOOT.TXT"):
            print("read back:", microSDexp.read(32))
            microSDexp.close()
else:
    print("module did not return:", microSDexp.last_error)
