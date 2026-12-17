"""Read the module's capability frame and test individual feature bits.

WHAT YOU WILL LEARN
    * why feature detection beats guessing from a version string: a module can
      advertise exactly the commands and algorithms it implements;
    * how the two bitmaps are laid out (A = commands, B = algorithms/modes);
    * how bytes 23..29 report pin names and each pin's valid modes;
    * the one sharp edge in supports(): bits above A15 must be tested on the
      frame directly, because the helper uses high bits for bitmap B.

WHAT YOU NEED
    * the module connected and powered; no card operations are performed, so
      this example is safe on a card you care about.

WHAT YOU SHOULD SEE
    A map of the frame fields followed by a short yes/no list, for example:

        rev=2 fw=<major>.<minor>.<patch>
        featuresA=0x........ featuresB=0x........
        maxPath=259 maxFileName=255 rx=128 tx=128
        pins=6 cardDetect=1 maxOpenFiles=1 storageMode=0
        pinScheme=1 names=PA5/PA6/PA7/PA0/PA1/PA4
        pinMasks=1F 1D 1D 0D 0F 1F
          RENAME           no
          COPY             yes
          CAPABILITIES     yes
          TWO_OPEN_FILES     no
          EXFAT              yes

    The exact yes/no answers depend on the module's feature set; that is the
    point of asking instead of assuming. UTF8_NAMES reads "no" on every
    firmware to date - the bit is reserved for the day a module implements
    non-ASCII names.

TRY NEXT
    ex8_error_handling.py shows what UNSUPPORTED and INVALID mean when the
    frame cannot be read at all.
"""

from machine import I2C, Pin
from i2c_microsd import I2CmicroSD, MicroSDExpError

SCL_PIN = 22
SDA_PIN = 21

i2c = I2C(0, scl=Pin(SCL_PIN), sda=Pin(SDA_PIN), freq=100000)
microSDexp = I2CmicroSD(i2c)

if not microSDexp.begin():
    raise SystemExit("no module: check the wiring and i2c.scan()")

# --- Ask for the capability frame -------------------------------------------
# capabilities() validates the CRC over the frame before parsing it. None is
# returned when the module does not implement the command (UNSUPPORTED) or the
# frame did not arrive intact (INVALID).
caps = microSDexp.capabilities()
if caps is None:
    print("capabilities unsupported (error %d)" % microSDexp.last_error)
    if microSDexp.last_error == MicroSDExpError.UNSUPPORTED:
        print("  -> this module predates capability discovery; begin() still works")
    raise SystemExit

# --- Decode the fixed fields ------------------------------------------------
# The frame reports the module's own limits. Use max_path and max_file_name to
# size your own buffers instead of hard-coding numbers.
print("rev=%d fw=%d.%d.%d" % (caps.rev, caps.fw_major, caps.fw_minor, caps.fw_patch))
print("featuresA=0x%08X featuresB=0x%08X" % (caps.features_a, caps.features_b))
print("maxPath=%d maxFileName=%d rx=%d tx=%d" %
      (caps.max_path, caps.max_file_name,
       caps.rx_block_bytes, caps.tx_block_bytes))
# storageMode is capability byte 21: 0 = file mode, 1 = raw block mode.
# In raw block mode the module file API is disabled (WRONG_MODE) and the host
# owns the card; only one side owns the filesystem at a time.
print("pins=%d cardDetect=%d maxOpenFiles=%d storageMode=%d" %
      (caps.expansion_pin_count, caps.card_detect_present,
       caps.max_open_files, caps.current_storage_mode))
print("pinScheme=%d names=%s" %
      (caps.pin_name_scheme, "/".join(caps.pin_names())))
print("pinMasks=" + " ".join("%02X" % mask for mask in caps.pin_valid_modes))

# --- Test named features ----------------------------------------------------
# Bit numbers are wire bit numbers inside each bitmap (bit N is 1 << N).
# supports_a() tests bitmap A; supports_b() tests bitmap B with the same
# numbering that the Protocol Reference table uses.
for name, check, bit in (("RENAME", microSDexp.supports_a, 1 << 0),
                        ("COPY", microSDexp.supports_a, 1 << 8),
                        ("CAPABILITIES", microSDexp.supports_a, 1 << 11),
                        ("CARD_PRESENT", microSDexp.supports_a, 1 << 24),
                        ("BLOCK_MODE_PERSIST", microSDexp.supports_b, 1 << 4),
                        ("UTF8_NAMES", microSDexp.supports_b, 1 << 6),
                        ("TWO_OPEN_FILES", microSDexp.supports_b, 1 << 7),
                        ("EXFAT", microSDexp.supports_b, 1 << 8),
                        ("NEO_LOOP", microSDexp.supports_b, 1 << 10)):
    print("  %-18s %s" % (name, "yes" if check(bit) else "no"))

# --- The legacy one-argument helper -----------------------------------------
# supports(bit) tests bitmap A below 1<<16 and bitmap B at bit (bit >> 16)
# above it: supports(1 << 24) means bitmap B bit 8 (exFAT), not bitmap A
# bit 24. Prefer supports_a() / supports_b() for new code.
if caps.features_a & (1 << 24):
    print("bitmap A bit 24 (card-present command) is advertised")
