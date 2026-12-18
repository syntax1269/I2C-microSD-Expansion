# I²C microSD Expansion — Zephyr driver wiki

The I²C microSD Expansion module owns the SD card and the FAT16/FAT32/exFAT filesystem. This
library is the native Zephyr host driver: plain C, configured through
devicetree and Kconfig, with no heap use and no C++ requirement.

The protocol is the same on every hardware revision and in every host port —
only the host side differs. If you have used the Arduino, ESP-IDF or Python
library, the file API, error codes and behaviour will feel familiar.

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.

## Start here

- [[Getting-Started]] — add the module, wire it, build and flash a sample.
- [[Devicetree-Guide]] — bus, address, clock and the module's compatible string.
- [[Examples]] — the nine samples and what each one shows.
- [[File-Operations]] — one-shot, streaming and non-blocking file APIs.
- [[Expansion-Pins]] — digital modes, PWM, ADC and WS2812B bit-bang.
- [[Capability-Discovery]] — capability frame and feature bits.
- [[Status-and-Polling]] — STATUS frame, async tokens and committed bytes.
- [[Error-Codes]] — error enum and reporting.
- [[Performance-Guide]] — how fast the bus runs and how to tune it.
- [[Memory-Footprint]] — what the driver costs and how to shrink it.

The API reference is in [`docs/api.rst`](../docs/api.rst); wiring and
devicetree guides are in [`docs/`](../docs/index.rst).
