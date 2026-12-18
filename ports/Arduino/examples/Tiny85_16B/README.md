# Tiny85_16B

Runs the library on an ATtiny85 using TinyWireM and the Tiny build flavor.

The sketch creates a file, writes four 16-byte blocks, closes it, checks the
file size, reads it back, verifies it, and removes it. It uses about 64 bytes of
stack and blinks a PB1 LED to show progress.

This example defines `Tinyi2cStorage` to select the tiny build: 8.3-only
filenames, 16-byte chunks, and a reduced file-core API. It builds at 4818 bytes
of flash and 148 bytes of SRAM on an ATtiny85 at 8 MHz internal.

The flavor needs `-DTinyi2cStorage` for the whole build, not just the `#define`
at the top of the sketch. On a board without USI the same core runs on `Wire`:
build with `-DTinyi2cStorage -DI2CMICROSD_TINY_TRANSPORT_WIRE=1`. Two switches
change what it compiles:
`-DI2CMICROSD_TINY_APPEND=0` drops the append calls (this sketch uses none, and
the build falls to 4588 bytes / 123 bytes of SRAM), and
`-DI2CMICROSD_TINY_PINS=1` adds expansion-pin control so a sketch can blink an
LED on a module pin. The full table is in the README's
[Tiny build switches](../../README.md#tiny-build-switches).

See the README's [Build flavors](../../README.md#build-flavors) for the other
options.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
