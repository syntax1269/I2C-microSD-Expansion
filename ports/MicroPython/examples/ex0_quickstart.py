"""Quick start -- prove the module answers, then round-trip one file.

WHAT YOU WILL LEARN
    * the four calls that make a file: open_write(), write(), sync(), close();
    * how to check that the module really answered (begin(), version());
    * why you read the capability frame instead of parsing a version string;
    * why the write path ends with sync() before the file is read back.

WHAT YOU NEED
    * an I2C microSD Expansion module with a FAT-formatted microSD card,
    * any MicroPython board with a free I2C bus,
    * four wires: SDA, SCL, GND, and one supply (3.3 V or 5 V -- never both).

WIRING
    Only the two data pins are board-specific. Set SCL_PIN and SDA_PIN to the
    pins your board uses; the module end of the cable never changes.

        board SDA  ->  module SDA
        board SCL  ->  module SCL
        board GND  ->  module GND
        board 3V3  ->  module VCC      (or 5 V instead -- pick one)

    The module has pull-ups fitted, so no external resistors are needed.

WHAT YOU SHOULD SEE
    version: v<version>
    firmware <major>.<minor>.<patch>, path=259, name=255
    read back: b'Hello from I2C microSD Expansion!'

TRY NEXT
    ex1_file_write_read.py verifies a whole pattern file, byte for byte.
"""

from machine import I2C, Pin
from i2c_microsd import I2CmicroSD

# --- 1. Choose the bus -------------------------------------------------------
# 100 kHz is the safe default on every host. Raise it to 400000 or 1000000 only
# after the basic examples work, and only with short, well-decoupled wiring.
SCL_PIN = 22
SDA_PIN = 21
BUS_HZ = 100000

i2c = I2C(0, scl=Pin(SCL_PIN), sda=Pin(SDA_PIN), freq=BUS_HZ)
microSDexp = I2CmicroSD(i2c)

# --- 2. Probe the module -----------------------------------------------------
# begin() reads the STATUS frame once. It returns False for "no answer at this
# address" -- which is a wiring/power problem, not a card problem.
if not microSDexp.begin():
    print("module not found (error %d)" % microSDexp.last_error)
    print("check SDA/SCL/GND and power, then run i2c.scan() for 0x6E")
    raise SystemExit

# The identification banner is three lines: version, product name, copyright.
# Only the first line is printed here so the example stays short.
print("version:", microSDexp.version().split("\n")[0])

# --- 3. Ask what this module can do -----------------------------------------
# The capability frame is the authoritative feature list. Older modules NACK
# it, in which case capabilities() returns None and begin() still succeeds.
caps = microSDexp.capabilities()
if caps is not None:
    print("firmware %d.%d.%d, path=%d, name=%d" %
          (caps.fw_major, caps.fw_minor, caps.fw_patch,
           caps.max_path, caps.max_file_name))
else:
    print("capabilities unavailable on this module (error %d)"
          % microSDexp.last_error)

# --- 4. Write a file ---------------------------------------------------------
# open_write() creates or truncates the file. write() only copies bytes into
# the module's RAM; sync() waits until they are committed to the card, and
# close() finishes the file so other hosts and readers see the final length.
if not microSDexp.open_write("/HELLO.TXT"):
    raise SystemExit("open_write failed (error %d)" % microSDexp.last_error)

payload = b"Hello from I2C microSD Expansion!"
if microSDexp.write(payload) != len(payload):
    raise SystemExit("short write (error %d)" % microSDexp.last_error)

microSDexp.sync()      # durability: the bytes are on the card now
microSDexp.close()     # release the single file handle

# --- 5. Read it back ---------------------------------------------------------
# read() returns up to the requested number of bytes and b"" at end of file.
# Always close: the module allows one open file at a time.
if not microSDexp.open_read("/HELLO.TXT"):
    raise SystemExit("open_read failed (error %d)" % microSDexp.last_error)

print("read back:", microSDexp.read(len(payload)))
microSDexp.close()
