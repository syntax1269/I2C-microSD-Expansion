# Wiring (ESP-IDF targets)

Four wires connect the host to the module:

| Host | Module |
|---|---|
| SDA (any GPIO, e.g. 21) | SDA |
| SCL (any GPIO, e.g. 22) | SCL |
| GND | GND |
| 3.3 V **or** 5 V | Power (choose one — never both) |

- The module handles 3.3 V and 5 V bus logic; no external level shifter is
  needed for the I²C lines.
- 3.3 kΩ pull-ups are fitted on the module. If your board already supplies
  pull-ups, remove the module's via the underside trace cut.
- Power from 3.3 V **or** 5 V, never both at once.
- Expansion pin outputs are 3.3 V logic. A 5 V WS2812B strip needs a level
  shifter on DIN. The board layout uses either PA5/PB2/PB3 (three-pin) or
  PA5/PA6/PA7/PA0/PA1/PA4 (six-pin); the `CAPABILITIES` frame reports the pin
  names and the valid modes for each pin.

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.

## Pin selection in firmware

Pass the pins to `begin()`; the component creates the bus for you:

```cpp
// Component-owned bus:
I2CmicroSD a;
a.begin(21, 22, 0x6E, 400000);

// Or share an existing bus:
i2c_master_bus_handle_t bus = /* your app created this */;
I2CmicroSD b;
b.begin(bus, 0x6C, 1000000);
```

Supported I²C speeds are 100 kHz, 400 kHz and 1 MHz. The default module
address is `0x6E`; `begin()` also probes `0x6A`–`0x6F` for a module whose
address was changed earlier.
