I²C microSD Expansion — MicroPython driver
==========================================

Add FAT file storage to any MicroPython host with just two wires.

The I²C microSD Expansion module owns the SD card and the FAT filesystem. This
driver exposes a small streaming file API (open_write / open_read / write /
read / sync / close), identity and capability queries, and card-detect status
over the I²C bus. No FAT stack, SPI driver or level shifter is needed in the
host code.

Works with both hardware ``machine.I2C`` and ``SoftI2C``. Uses only the
MicroPython standard library.
