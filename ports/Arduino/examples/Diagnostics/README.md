# Diagnostics

Prints a one-page health report to the Serial monitor: module presence,
protocol version, the full three-line firmware banner, card/filesystem state
and volume name, capacity and free space (from the module's real
`freeClusters` value), the bound I²C address and configured clock, the measured
module clock, the six expansion-pin modes, and a communication verdict. Pin
names come from the capability frame: a three-pin board prints PA5/PB2/PB3 and
a six-pin board prints PA5/PA6/PA7/PA0/PA1/PA4. The example below is a three-pin
board.

```cpp
I2CmicroSD microSDexp;
void setup() {
  Serial.begin(115200);
  Wire.begin();
  microSDexp.begin(0x6E, 400000);
  microSDexp.diagnostics(Serial);
}
```

Example output:

```text
I2C microSD Expansion
---------------------
Module detected:   yes
Protocol version:  2
Firmware version:  v<version>
I2C microSD Expansion
Copyright (C) 2026 syntax1269@gmail.com
SD card detected:  yes
Filesystem:        FAT32
Volume Name:       <label or (none)>
Capacity:          3810.0 MiB / 3.72 GiB
Free space:        3801.9 MiB / 3.71 GiB
I2C address:       0x6E
I2C speed:         400 kHz (shared bus)
Module Clock:      20000000 Hz
PIN PA5:           DIGITAL_OUTPUT
PIN PB2:           DIGITAL_OUTPUT
PIN PB3:           DIGITAL_OUTPUT
PIN PA0:           absent
PIN PA1:           absent
PIN PA4:           absent
Communication:     OK
```

`diagnostics()` takes any `Print` stream (`Serial`, a `File`, `Client`, ...),
so it never pulls `Serial` or `String` into the library. It is safe to call
before `begin()`; unreadable fields are shown as `n/a`. In `I2CSDMODULE_MINIMAL`
and `Tinyi2cStorage` builds the firmware/card/clock/pin fields are shown as
`n/a (build flavor)` because those commands are compiled out of the library.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
