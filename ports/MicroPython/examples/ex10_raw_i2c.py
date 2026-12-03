"""Talk to the module without the driver, using plain MicroPython I2C.

WHAT YOU WILL LEARN
    * the transaction shape every command uses: write the command byte, then
      read the answer in the same bus transaction (a repeated START);
    * two ways to produce that shape in MicroPython: ``readfrom_mem()`` on
      hardware I2C, and an explicit ``writeto(stop=False)`` + ``readfrom()`` on
      ``SoftI2C``;
    * why a read split into two transactions returns zeros.

WHAT YOU NEED
    * the module connected; this example only reads, so it is safe.

WHAT YOU SHOULD SEE
    Both readers print a banner and a 12-byte STATUS frame. The banner starts
    with a version line and the STATUS frame's first byte is the protocol
    revision (2).

    On ESP32 hardware I2C the "explicit" row prints zeros. That is a documented
    MicroPython limitation, not a module fault: the command byte is discarded
    when the write transaction ends with STOP.

WHY IT IS WORTH KNOWING
    When a library misbehaves, you need to know whether the module answered at
    all. These two calls are the smallest possible probe, and they are what the
    driver uses underneath every other method.

TRY NEXT
    wiki/Direct-I2C-Guide.md documents the same shapes for writing a command
    with a payload, plus the streaming file sequence.
"""

from machine import I2C, Pin, SoftI2C

# The module's fixed details for this example. 0x6E is the 7-bit address the
# module answers on until it is re-addressed; only the host pins change.
ADDR = 0x6E
STATUS = 0x20
VERSION = 0x0F

SCL_PIN = 22
SDA_PIN = 21


def read_mem(bus, cmd, n):
    """Hardware-I2C read: one host transfer, command byte then data.

    addrsize=8 tells MicroPython the "memory address" is a single byte, which
    is exactly the module's command byte. The controller emits START, address,
    command, repeated START, address, data, STOP in one transaction.
    """
    return bytes(bus.readfrom_mem(ADDR, cmd, n, addrsize=8))


def read_explicit(bus, cmd, n):
    """Portable read: write the command without STOP, then read.

    The False argument suppresses the STOP, so the following read continues the
    same transaction. On a bus or host that cannot do this, the command byte is
    lost and the read returns zeros -- which is exactly what this example lets
    you see.
    """
    bus.writeto(ADDR, bytes([cmd]), False)
    return bytes(bus.readfrom(ADDR, n))


def run(label, bus):
    """Print what both mechanisms return on this bus."""
    print("---", label)
    for name, reader in (("readfrom_mem", read_mem), ("explicit", read_explicit)):
        try:
            # The banner is NUL-padded; reading 24 bytes is enough to show it.
            banner = reader(bus, VERSION, 24)
            status = reader(bus, STATUS, 12)
            print("  %-12s banner=%r status=%s" %
                  (name, banner[:16], status.hex()))
            if label == "hardware-I2C" and name == "explicit":
                print("               ^ zeros: this host ends the write with "
                      "STOP, discarding the command byte")
        except OSError as exc:
            # Not every bus object implements every method. Report and move on
            # instead of aborting the whole example.
            print("  %-12s unsupported (%s)" % (name, exc))


# --- Hardware bus -----------------------------------------------------------
hw = I2C(0, scl=Pin(SCL_PIN), sda=Pin(SDA_PIN), freq=100000)
run("hardware-I2C", hw)
hw.deinit()
del hw

# --- Software bus -----------------------------------------------------------
# SoftI2C does not implement readfrom_mem(), so only the explicit path works
# here -- which is exactly why the driver has to support both.
soft = SoftI2C(scl=Pin(SCL_PIN), sda=Pin(SDA_PIN), freq=100000)
run("SoftI2C", soft)
soft.deinit()
