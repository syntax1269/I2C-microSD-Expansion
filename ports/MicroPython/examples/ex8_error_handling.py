"""Tell failures apart: missing module, missing card, bad path, bad frame.

WHAT YOU WILL LEARN
    * the difference between ``last_error`` (this call) and ``sticky_error``
      (the first real fault since you last cleared it);
    * why UNSUPPORTED and INVALID are deliberately different answers;
    * how a rejected open is cleaned up for you, so the next call still works;
    * how a MicroPython bus exception reaches your code.

WHAT YOU NEED
    * the module connected. The example is safe: it only writes a zero-length
      file after an intentional failure.

WHAT YOU SHOULD SEE
    begin: True OK
    expected open failure: OPEN_FAIL
    recovered; zero-length write: 0

    On a module without card detect, the card-detect block is skipped with an
    explanation instead of an error.

TRY NEXT
    ex9_idle_recovery.py handles the one failure mode the driver cannot prevent
    -- a host that pauses for longer than five seconds mid-file.
"""

from machine import I2C, Pin
from i2c_microsd import I2CmicroSD, MicroSDExpError

# MicroPython has no vars(), so keep an explicit reverse map for printing.
NAMES = {
    MicroSDExpError.OK: "OK",
    MicroSDExpError.NO_MODULE: "NO_MODULE",
    MicroSDExpError.NO_FILE: "NO_FILE",
    MicroSDExpError.OPEN_FAIL: "OPEN_FAIL",
    MicroSDExpError.CARD_ERR: "CARD_ERR",
    MicroSDExpError.QUEUE_FULL: "QUEUE_FULL",
    MicroSDExpError.INVALID: "INVALID",
    MicroSDExpError.OVERFLOW: "OVERFLOW",
    MicroSDExpError.TIMEOUT: "TIMEOUT",
    MicroSDExpError.NO_CARD: "NO_CARD",
    MicroSDExpError.UNSUPPORTED: "UNSUPPORTED",
}

SCL_PIN = 22
SDA_PIN = 21

i2c = I2C(0, scl=Pin(SCL_PIN), sda=Pin(SDA_PIN), freq=100000)
microSDexp = I2CmicroSD(i2c)

# --- Bus-level failure ------------------------------------------------------
# A wiring fault can surface as an OSError from the I2C driver itself. Catch it
# so the program explains the problem instead of printing a traceback.
try:
    ok = microSDexp.begin()
except OSError as exc:
    print("I2C exception during begin:", exc)
    raise SystemExit

print("begin:", ok, NAMES.get(microSDexp.last_error))

if ok:
    # --- Capability failure ------------------------------------------------
    # Two distinct answers: the module does not have the command (UNSUPPORTED)
    # or it answered with a frame that failed validation (INVALID). Treating
    # both as "old firmware" hides corruption; treating both as corruption
    # blames a module that simply lacks the feature.
    caps = microSDexp.capabilities()
    if caps is None:
        if microSDexp.last_error == MicroSDExpError.UNSUPPORTED:
            print("older module: capability command not implemented")
        elif microSDexp.last_error == MicroSDExpError.INVALID:
            print("capability frame failed CRC / malformed")
        else:
            print("capability query failed:", NAMES.get(microSDexp.last_error))

    # --- Card detect is optional hardware --------------------------------
    # Ask the capability frame first. On boards without the pin, the command
    # is not implemented and a blind call would look like a dead module.
    if caps is not None and caps.card_detect_present:
        print("card present:", microSDexp.card_present(),
              NAMES.get(microSDexp.last_error))
    else:
        print("card detect not fitted on this module (skipped)")

    # --- A path the card cannot resolve ----------------------------------
    # This is a deliberate failure. The driver sends CLOSE for you after a
    # rejected open, so the next open in this program still works.
    if not microSDexp.open_write("/NO-SUCH-DIR/X.TXT"):
        print("expected open failure:", NAMES.get(microSDexp.last_error))

    if microSDexp.open_write("/EMPTY.BIN"):
        # A zero-length write is legal and returns 0. It is a cheap way to
        # prove the handle recovered after the failure above.
        print("recovered; zero-length write:", microSDexp.write(b""))
        microSDexp.close()
    else:
        print("recovery failed:", NAMES.get(microSDexp.last_error))
