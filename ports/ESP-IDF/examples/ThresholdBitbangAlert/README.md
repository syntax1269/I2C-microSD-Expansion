# ThresholdBitbangAlert — ESP-IDF example

Log a CSV row every second and strobe an LED from the module's bit-bang
engine every tenth row.

**What you will learn**
- running a timed pin script on the module, not the host
- a strobe that cannot be delayed by a slow card write
- loading the script once and triggering it with one command

**Hardware:** I²C microSD Expansion module with a FAT16/FAT32/exFAT-formatted microSD card;
SDA -> GPIO21, SCL -> GPIO22, GND, 3.3 V (or 5 V, never both). Change the pin
constants at the top of `main/app_main.cpp` if your board is wired differently.

**Run**

```sh
idf.py set-target esp32        # or esp32s3 / esp32c3
idf.py build flash monitor
```

**Expected output:** one appended row per second and a visible strobe every
ten rows.

The component is referenced from `../../i2c_microsd_expansion`, so the example
builds from this source tree. A project that installs the component from the
ESP Component Registry uses the managed copy instead and does not need that
line.

See the [component README](../../README.md) and the
[example index](../README.md) for the rest of the set.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
