"""Run the same driver code on hardware I2C and on a software bit-banged bus.

WHAT YOU WILL LEARN
    * the driver takes any object that speaks MicroPython's I2C interface, so
      ``I2C`` and ``SoftI2C`` are interchangeable at the application level;
    * the driver picks the correct read mechanism itself -- ``readfrom_mem()``
      on hardware I2C, an explicit repeated START on ``SoftI2C``;
    * how to release one bus before another takes the same pins.

WHY TWO BUSES
    Software I2C is the escape hatch when a host's hardware controller mangles
    clock stretching or repeated START. Having the same code work on both means
    you can switch without touching your application.

WHAT YOU NEED
    * the module wired to the pins below; both buses are tried in turn, so the
      example is read-only and safe for your card.

WHAT YOU SHOULD SEE
    --- hardware I2C ---
    devices: ['0x6E']
      version: v<version>
      capabilities: yes
    --- SoftI2C ---
    devices: ['0x6E']
      version: v<version>
      capabilities: yes

    A board that has no hardware I2C peripheral prints "begin failed" for the
    first block and still proves the second. That is a valid outcome.

TRY NEXT
    ex10_raw_i2c.py opens the same two buses without the driver, so you can
    see the transaction shapes underneath.
"""

from machine import I2C, Pin, SoftI2C
from i2c_microsd import I2CmicroSD

# Both buses are built from the same two pins, so the first one must be
# released before the second is created.
SCL_PIN = 22
SDA_PIN = 21
BUS_HZ = 100000

SCL, SDA = Pin(SCL_PIN), Pin(SDA_PIN)


def probe(label, bus):
    """Print what one bus can see and whether the driver binds to it."""
    print("--- %s ---" % label)

    # A scan is the fastest wiring check: an empty list means the module is not
    # answering, so there is no point constructing a driver yet.
    print("devices:", ["0x%02X" % a for a in bus.scan()])

    sd = I2CmicroSD(bus)
    if not sd.begin():
        print("  begin failed: %d" % sd.last_error)
        return

    print("  version:", sd.version().split("\n")[0])

    # Capability discovery is a second, independent transaction. If this works
    # too, both the write path and the read path are healthy.
    caps = sd.capabilities()
    print("  capabilities:", "yes" if caps else "no")


# --- Pass 1: hardware I2C ---------------------------------------------------
# This is the normal choice: the CPU handles the bus timing and the driver can
# use readfrom_mem() for true write-then-read transactions.
hw = I2C(0, scl=SCL, sda=SDA, freq=BUS_HZ)
probe("hardware I2C", hw)

# deinit() returns the pins to the GPIO block; without it the software bus
# below cannot drive them.
hw.deinit()
del hw

# --- Pass 2: software I2C ---------------------------------------------------
# SoftI2C bit-bangs the bus from Python. It is slower but predictable on hosts
# whose hardware controller has quirks.
soft = SoftI2C(scl=SCL, sda=SDA, freq=BUS_HZ)
probe("SoftI2C", soft)
soft.deinit()
