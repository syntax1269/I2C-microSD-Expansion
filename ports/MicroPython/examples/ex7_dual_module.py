"""Drive two modules on one bus, one driver instance per module.

WHAT YOU WILL LEARN
    * each I2CmicroSD owns its own file handle and error state, so two modules
      never share a handle by accident;
    * how to address a second module that was re-addressed away from 0x6E;
    * how to degrade gracefully when only one module is present.

WHAT YOU NEED
    * one module at the default address 0x6E, and optionally a second one at
      0x6C (change its address with the module's set-address command, then
      persist it so the address survives a reset),
    * both modules wired in parallel to the same SDA/SCL/GND/power rails.

WHAT YOU SHOULD SEE
    With two modules:
        bus: ['0x6C', '0x6E']
        A at 0x6E: firmware <major>.<minor>.<patch>
          read back: b'hello from A'
        B at 0x6C: firmware <major>.<minor>.<patch>
          read back: b'hello from B'
    With one module the second block prints "not found" and the example still
    completes -- that is the intended way to write multi-device code.

TRY NEXT
    ex8_error_handling.py shows how to tell a missing module apart from a
    missing card.
"""

from machine import I2C, Pin
from i2c_microsd import I2CmicroSD, MicroSDExpError

SCL_PIN = 22
SDA_PIN = 21

i2c = I2C(0, scl=Pin(SCL_PIN), sda=Pin(SDA_PIN), freq=100000)

# A scan is cheap and tells you immediately whether the second module is
# really there before you build its driver.
print("bus:", ["0x%02X" % a for a in i2c.scan()])

# Label + address pairs. Add a third module here if your bus has one; each gets
# its own instance.
modules = (
    ("A", 0x6E),
    ("B", 0x6C),
)

for name, addr in modules:
    # Each instance keeps its own address, file handle and sticky error, and it
    # never reaches for another instance's state. That is what makes this loop
    # safe: the bus is shared, the bookkeeping is not.
    dev = I2CmicroSD(i2c, address=addr)
    if not dev.begin():
        # A missing second module is a normal configuration, not a crash.
        print("%s at 0x%02X not found (%d)" % (name, addr, dev.last_error))
        continue

    caps = dev.capabilities()
    fw = ("%d.%d.%d" % (caps.fw_major, caps.fw_minor, caps.fw_patch)
          if caps else "unknown")
    print("%s at 0x%02X: firmware %s" % (name, addr, fw))

    # Use a distinct path per module so the two writes cannot collide.
    path = "/MODULE%s.TXT" % name
    if not dev.open_write(path):
        # NO_CARD is worth naming explicitly: it is a user-actionable state,
        # unlike a generic open failure.
        if dev.last_error == MicroSDExpError.NO_CARD:
            print("  no card inserted")
        else:
            print("  open failed: %d" % dev.last_error)
        continue

    dev.write(("hello from %s" % name).encode())
    dev.close()

    if dev.open_read(path):
        print("  read back:", dev.read(64))
        dev.close()
