# ESP-IDF Component Wiki

Welcome to the technical documentation for the **I²C microSD Expansion ESP-IDF
component**. The [component README](../README.md) is the place to start; this
wiki goes deeper — including how to talk to the module directly with raw I²C
commands if you would rather write your own driver.

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.

## Quick orientation

| I want to… | Go to |
|---|---|
| Install and wire the module | [Component README](../README.md) · [Wiring guide](../docs/wiring.md) |
| Write / read a file | [File Operations](File-Operations.md) · [examples](../examples/README.md) |
| Understand the raw command set | [Protocol Reference](Protocol-Reference.md) |
| Send my own I²C commands | [Direct I²C Guide](Direct-I2C-Guide.md) |
| Know when an operation is really done | [Status and Polling](Status-and-Polling.md) |
| Control the expansion pins and read their valid modes | [Expansion Pins](Expansion-Pins.md) |
| Drive WS2812B or play a pin script | [Bit-Bang Engine](Bit-Bang-Engine.md) |
| Decode an error | [Error Codes](Error-Codes.md) |
| Component size / build notes | [Build & Memory Matrix](Build-and-Memory-Matrix.md) |

## The 60-second summary

The module is an I²C peripheral at address **`0x6E`** (re-addressable to
`0x6A`–`0x6F`). It owns the SD card and the FAT16/FAT32/exFAT filesystem, so the
host never runs a FAT/exFAT stack. Every exchange is one command byte plus an optional payload; reads use
a repeated START after the command byte. The ESP-IDF port uses
`driver/i2c_master.h` and has no Arduino dependency.

```cpp
#include "I2C_microSD_Expansion.h"

I2CmicroSD microSDexp;

extern "C" void app_main(void) {
  // Component creates and owns the bus on SDA 21 / SCL 22.
  if (!microSDexp.begin(21, 22, 0x6E, 400000)) return;
  microSDexp.writeText("HELLO.TXT", "HELLO-WORLD");
  microSDexp.end();  // optional; the destructor calls it too
}
```

A caller-owned bus works too: `begin(i2c_master_bus_handle_t, addr, hz)`.

The most important fact about the protocol:

> **ACK ≠ committed.** A WRITE ACK only means the bytes reached the module's RAM.
> Track the `opDone` counter in the STATUS frame and wait for the `result` latch
> to reach your committed-byte target before you trust the write.

[Status and Polling](Status-and-Polling.md) explains this in detail.
