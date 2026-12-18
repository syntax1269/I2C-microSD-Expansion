# basic — ESP-IDF example

The guided tour: identity, capability discovery, one-shot helpers, a
streaming read, diagnostics, and both bus-ownership modes.

**What you will learn**
- what a capability frame tells you and why to check it
- the difference between one-shot and streaming file calls
- how to share an I²C bus your application already owns

**Hardware:** I²C microSD Expansion module with a FAT16/FAT32/exFAT-formatted microSD card;
SDA -> GPIO21, SCL -> GPIO22, GND, 3.3 V (or 5 V, never both). Those are the
classic ESP32 devkit pins and only the *default*: on a board that does not break
them out, pass the wiring you use at build time.

**Wiring overrides.** `main/CMakeLists.txt` turns these into compile
definitions; the ESP32-S3 Super Mini board used in this project runs

```sh
idf.py set-target esp32s3
idf.py -DMICROSDEXAMPLE_SDA=2 -DMICROSDEXAMPLE_SCL=1 build flash monitor
```

because that wiring puts the module on **SDA = IO2, SCL = IO1**, and a board
with no usable GPIO21/22 fails `Wire.begin()` on those pins outright. The app
logs the pins it was built with, so a capture shows which wiring was used.

**Run**

```sh
idf.py set-target esp32        # or esp32s3 / esp32c3
idf.py build flash monitor
```

**Console on an ESP32-S3.** The S3 has no USB-to-UART bridge: it is flashed
through its own USB Serial/JTAG on GPIO19/20, and a default build sends the
console to UART0 instead, which is not wired on a Super Mini — the app runs and
looks silent. `sdkconfig.defaults.esp32s3` routes the console to the port you
flash through, so `idf.py monitor` shows the output. Delete that file if your
board is wired to UART0.

```sh
```

**Expected output:** banner, capability line, file read, and the full
diagnostics report.

The component is referenced from `../../i2c_microsd_expansion`, so the example
builds from this source tree. A project that installs the component from the
ESP Component Registry uses the managed copy instead and does not need that
line.

See the [component README](../../README.md) and the
[example index](../README.md) for the rest of the set.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
