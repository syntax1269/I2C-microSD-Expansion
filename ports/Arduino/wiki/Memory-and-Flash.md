# Will it fit? Memory and flash on common boards

The short answer: yes on almost anything. The library uses fixed buffers, no
heap, no `String` and no `Serial`, so its cost is a few hundred bytes of SRAM and
a few kilobytes of flash. This page shows what that means on the boards people
actually use, so you can pick a build flavor with confidence.

## What you get for the cost

| Flavor | Choose it when | What changes |
|---|---|---|
| **Default** | Any board with 2 KB+ SRAM and 32 KB+ flash | Full API: streaming files, directories, card info, pins, bit-bang, diagnostics, non-blocking calls |
| **`I2CSDMODULE_MINIMAL`** | Uno/Nano, or flash is tight | File core plus `exists`/`fileSize`/`isDirectory`; 16-byte blocks, 31-character paths |
| **`Tinyi2cStorage`** | ATtiny85/84 with TinyWireM, or a Wire board with `I2CMICROSD_TINY_TRANSPORT_WIRE=1` | File core only (open/write/read/append/close, exists/fileSize/remove); 8.3 names, 16-byte blocks, static buffers only |

The pin and bit-bang API is present in the default and minimal flavors; the Tiny
flavor is the file core alone and takes expansion-pin control as an opt-in
switch. Where it is present, only the workspace size per write changes with the
host's I2C buffer.

## Typical footprint

These numbers come from building the example sketches for each board with a
current toolchain. Treat them as a guide, not a contract: your compiler version
and your own code will move them a little. "Free" is what remains for your
application.

| Board | Flavor | SRAM used | Flash used | Leaves you |
|---|---|---:|---:|---|
| Arduino Uno (ATmega328P) | Minimal | ~0.6 KB | ~12 KB | ~1.4 KB SRAM, ~18 KB flash |
| Arduino Nano (ATmega328P) | Minimal | ~0.6 KB | ~12 KB | ~1.4 KB SRAM, ~18 KB flash |
| Arduino Mega 2560 | Default | ~0.1 KB + sketch | small | plenty |
| ESP32 | Default | ~24 KB (1.8 KB library) | ~330 KB (13 KB library) | most of 320 KB SRAM |
| ESP8266 | Default | ~31 KB with web stack | ~279 KB with web stack | depends on the sketch |
| RP2040 (Pico) | Default | ~41 KB with SDK | ~4 KB | megabytes |
| SAMD21 | Default | ~3.5 KB | ~13 KB | ~29 KB SRAM |
| ATtiny85 | `Tinyi2cStorage` | 148 B with the example | ~4.8 KB with the example | 364 B SRAM, ~3.4 KB flash |

The ATtiny85 row is the tightest real case: an 8 KB part running the example
with 364 bytes of SRAM left. That is why the Tiny flavor exists, and why it is a
separate reduced implementation rather than the full core with pieces switched
off. Two switches in the config header tune it per sketch:
`-DI2CMICROSD_TINY_APPEND=0` drops `openAppend()` and the append helpers (4818
to 4588 bytes of flash, 148 to 123 bytes of SRAM on the example), and
`-DI2CMICROSD_TINY_PINS=1` adds expansion-pin control for 284 bytes in a sketch
that uses all four calls. On the same part, a sketch that logs DS18B20 readings
and drives a 128×64 status display builds at 7932 bytes, which only the reduced
implementation leaves room for. Timeouts there are fixed poll budgets rather
than `millis()` scaling, because the USI runs at one clock.

## Rules of thumb

- **Budget about 2 KB of flash** for the library itself in a default build, and
  a few hundred bytes of SRAM for its buffers and one file handle.
- **A second module costs one more handle and buffer**, not a second library.
  Two instances are only a few dozen bytes more than one on AVR.
- **Unused calls cost nothing.** Link-time garbage collection removes functions
  you never call, so the non-blocking API being present does not enlarge a
  sketch that only uses the blocking calls.
- **The web examples are dominated by the network stack**, not by this library.
  If an ESP32 web explorer is too large, remove a route before blaming storage.
- **On AVR, keep your own buffers small.** The library's buffers are fixed; the
  rest of your SRAM is yours to spend on the sketch.

## Checking your own build

Every Arduino and PlatformIO build prints the totals at the end:

```text
Sketch uses 12520 bytes (40%) of program storage space.
Global variables use 615 bytes (30%) of dynamic memory.
```

If you are close to the limit, switch to the minimal flavor first, then reduce
your own buffers. `examples/NanoMinimal` and `examples/Tiny85_16B` show the two
small-footprint paths in full.

## Related reading

- [Home](Home.md) — wiki index
- [Build flavors](../README.md#build-flavors) — what each flavor includes
- [Blocking behavior](../README.md#blocking-behavior-important) — timeouts and
  the non-blocking API
