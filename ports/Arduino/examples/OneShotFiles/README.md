# OneShotFiles

Store a log line with one call: `writeText()` for the first write, `appendText()` after that.

## What you need

* an I2C microSD Expansion module with a formatted microSD card (FAT16, FAT32 or exFAT),
* an Arduino-compatible board with an I2C (Wire) bus,
* four wires: SDA, SCL, GND and power (3.3 V **or** 5 V, one only).

## Run it

Open `OneShotFiles.ino` from **File > Examples > I2C_microSD_Expansion > OneShotFiles**
and watch the Serial Monitor at 115200 baud. The sketch header explains
what it prints and why each step is written the way it is.

The same sketch directory ships with a full walkthrough in the
[documentation](../../docs/index.rst).

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
