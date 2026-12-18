# MicroPython Driver Wiki

Technical documentation for the **I²C microSD Expansion MicroPython driver**.
The [README](../README.md) teaches installation and normal use; this wiki
covers the wire-level rules that matter when writing your own driver.

This port wraps the streaming file core, the directory and query commands, the
software clock, the expansion pins and the bit-bang engine. Everything on this
wiki is also reachable over raw I²C, so you can use the pages as a protocol
reference when writing your own driver; [Direct I²C Guide](Direct-I2C-Guide.md)
shows the transaction shapes.

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.

## Where to go

| I want to… | Go to |
|---|---|
| Install / quick start | [README](../README.md#quick-start) |
| API reference | [API docs](../docs/api.rst) |
| Wiring | [Wiring guide](../docs/wiring.md) |
| Full command set | [Protocol Reference](Protocol-Reference.md) |
| Protocol details | [Protocol overview](../docs/protocol.md) |
| Write / read files | [File Operations](File-Operations.md) |
| Understand ACK vs commit | [Status and Polling](Status-and-Polling.md) |
| Read capability bits | [Capability Discovery](Capability-Discovery.md) |
| Decode an error | [Error Codes](Error-Codes.md) |
| Write my own driver | [Direct I²C Guide](Direct-I2C-Guide.md) |
| Expansion pins (raw) | [Expansion Pins](Expansion-Pins.md) |
| Bit-bang engine (raw) | [Bit-Bang Engine](Bit-Bang-Engine.md) |
| Ready-to-run code | [Examples](../examples/README.md) |

## 60-second summary

```python
from machine import I2C, Pin
from i2c_microsd import I2CmicroSD

i2c = I2C(0, scl=Pin(22), sda=Pin(21), freq=100000)
microSDexp = I2CmicroSD(i2c)
if not microSDexp.begin():
    raise SystemExit("module not found")

microSDexp.open_write("HELLO.TXT")
microSDexp.write(b"HELLO-WORLD")
microSDexp.sync()
microSDexp.close()
```

The module is an I²C peripheral at `0x6E` (re-addressable to `0x6A`–`0x6F`)
that owns the FAT16/FAT32/exFAT filesystem. Two rules matter most:

1. **A command byte is discarded on STOP.** Every read must be a single
   write-then-read transaction with a repeated START. `readfrom_mem()` or an
   explicit `writeto(..., stop=False)` + `readfrom()` pair are the ways to do
   this in MicroPython; the driver selects automatically.
2. **ACK is not commit.** A WRITE ACK only means bytes reached module RAM.
   `sync()` waits for the STATUS `result` latch to reach the expected count.

## Page index

- **[Protocol Reference](Protocol-Reference.md)** — commands, frames, streams,
  banner, paths, timeouts.
- **[Direct I²C Guide](Direct-I2C-Guide.md)** — transaction shapes and recipes.
- **[File Operations](File-Operations.md)** — raw file sequences with flow control.
- **[Status and Polling](Status-and-Polling.md)** — opDone, result, NACKs, recovery.
- **[Expansion Pins](Expansion-Pins.md)** — raw pin modes, levels and EEPROM persist.
- **[Bit-Bang Engine](Bit-Bang-Engine.md)** — WS2812B and token script profiles.
- **[Error Codes](Error-Codes.md)** — enums and troubleshooting.
- **[Capability Discovery](Capability-Discovery.md)** — capability frames and feature bitmaps.
