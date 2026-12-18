# AbruptRecovery — ESP-IDF example

Interrupt a write mid-stream, reboot the module, and recover cleanly.

**What you will learn**
- what a reset does to an open file
- the recovery sequence: `end()` then `begin()`
- verifying the rewritten file instead of assuming success

**Hardware:** I²C microSD Expansion module with a FAT16/FAT32/exFAT-formatted microSD card;
SDA -> GPIO21, SCL -> GPIO22, GND, 3.3 V (or 5 V, never both). Change the pin
constants at the top of `main/app_main.cpp` if your board is wired differently.

**Run**

```sh
idf.py set-target esp32        # or esp32s3 / esp32c3
idf.py build flash monitor
```

**Expected output:** an interruption notice, then the recovered file's size
and contents.

The component is referenced from `../../i2c_microsd_expansion`, so the example
builds from this source tree. A project that installs the component from the
ESP Component Registry uses the managed copy instead and does not need that
line.

See the [component README](../../README.md) and the
[example index](../README.md) for the rest of the set.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
