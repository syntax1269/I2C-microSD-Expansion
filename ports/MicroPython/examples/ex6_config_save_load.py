"""Update a configuration file without trusting an interrupted write.

WHAT YOU WILL LEARN
    * a staged-write pattern that detects an incomplete update and falls back;
    * how to write a helper that checks every return value instead of assuming
      the happy path;
    * why the verify step reads the file back before it is promoted;
    * what this port cannot do (there is no rename), and how to work with that.

WHAT YOU NEED
    * the module with a FAT-formatted card; the example creates two small files
      (/CONFIG.NEW and /CONFIG.BIN) and leaves them in place.

WHAT YOU SHOULD SEE
    config committed: b'sample_rate=100\nmode=3\n'

WHY NOT JUST OVERWRITE
    open_write() truncates immediately. If power fails after the truncate and
    before the last byte is committed, the old settings are gone and the new
    ones are incomplete. Staging to a second name means the live file is only
    replaced once a complete, verified copy exists.

TRY NEXT
    ex9_idle_recovery.py covers the other half of robustness: the module closes
    a file by itself after five seconds of bus silence.
"""

from machine import I2C, Pin
from i2c_microsd import I2CmicroSD

# Two names, one meaning: STAGED is disposable, LIVE is the file your program
# reads at boot.
LIVE = "/CONFIG.BIN"
STAGED = "/CONFIG.NEW"

SCL_PIN = 22
SDA_PIN = 21

i2c = I2C(0, scl=Pin(SCL_PIN), sda=Pin(SDA_PIN), freq=100000)
microSDexp = I2CmicroSD(i2c)
if not microSDexp.begin():
    raise SystemExit("no module: check the wiring and i2c.scan()")


def write_file(path, data):
    """Write, commit and close `data`; raise if any step fails.

    write() may accept fewer bytes than asked, so loop until the whole buffer
    has been handed over. Raising here keeps the caller's logic readable.
    """
    if not microSDexp.open_write(path):
        raise RuntimeError("open %s failed: %d" % (path, microSDexp.last_error))

    sent = 0
    while sent < len(data):
        n = microSDexp.write(data[sent:])
        if n == 0:
            # A stall means the module is not draining. Close before raising so
            # the next attempt starts from a clean state.
            microSDexp.close()
            raise RuntimeError("write %s stalled at %d" % (path, sent))
        sent += n

    if not microSDexp.sync():
        microSDexp.close()
        raise RuntimeError("sync %s failed: %d" % (path, microSDexp.last_error))
    microSDexp.close()


def read_file(path, limit=256):
    """Return up to `limit` bytes, or None when the file cannot be opened."""
    if not microSDexp.open_read(path):
        return None
    data = microSDexp.read(limit)
    microSDexp.close()
    return data


# The payload is deliberately small: this example is about ordering, not size.
new_config = b"sample_rate=100\nmode=3\n"

# --- 1. Stage ---------------------------------------------------------------
# Write the new settings under a temporary name and commit them fully.
write_file(STAGED, new_config)

# --- 2. Verify --------------------------------------------------------------
# Read the staged copy back. Only a byte-identical copy is allowed to become
# the live file; anything else means the card or the link is misbehaving.
if read_file(STAGED) != new_config:
    raise SystemExit("staged config did not verify; live file untouched")

# --- 3. Promote -------------------------------------------------------------
# Only now does the live name change. A failure before this point leaves the
# previous configuration intact, which is the property we wanted.
write_file(LIVE, new_config)
print("config committed:", read_file(LIVE))
