# ConfigSaveLoad — ESP-IDF example

Stage, verify, then promote a settings file - the safe way to replace a
config without losing the last good copy.

**What you will learn**
- writing to a temporary file first
- reading the file back and comparing it byte for byte
- promoting only after verification, then cleaning up

**Hardware:** I²C microSD Expansion module with a FAT16/FAT32/exFAT-formatted microSD card;
SDA -> GPIO21, SCL -> GPIO22, GND, 3.3 V (or 5 V, never both). Change the pin
constants at the top of `main/app_main.cpp` if your board is wired differently.

**Run**

```sh
idf.py set-target esp32        # or esp32s3 / esp32c3
idf.py build flash monitor
```

**Expected output:** a verified staged file and the promoted `CONFIG.INI`
size.

The component is referenced from `../../i2c_microsd_expansion`, so the example
builds from this source tree. A project that installs the component from the
ESP Component Registry uses the managed copy instead and does not need that
line.

See the [component README](../../README.md) and the
[example index](../README.md) for the rest of the set.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
