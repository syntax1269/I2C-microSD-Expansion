# Wiring Guide

The module needs four connections and translates SDA/SCL bus logic levels for
you. Expansion pins are 3.3 V logic and are not 5 V tolerant.

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.

## Basic connection

| Host pin | Module pin |
|---|---|
| SDA | SDA |
| SCL | SCL |
| GND | GND |
| 3.3 V **or** 5 V | Power (choose one) |

- Power the module from **5 V or 3.3 V, never both**. SD writes cause brief
  current spikes, so use a short, well-decoupled supply lead.
- 3.3 kΩ pull-ups are fitted on the module; cut the underside trace if your host
  already provides pull-ups.
- Expansion pins (PA0, PA1, PA4, PA5, PA6, PA7) are direct 3.3 V MCU pins, are
  **not 5 V tolerant**, and have an absolute maximum of VDD + 0.3 V (3.6 V with
  the 3.3 V rail). A 5 V WS2812B strip needs a level shifter on DIN.
- The six-pin layout is the only supported layout: PA5, PA6, PA7, PA0, PA1 and
  PA4; PA6/PA7 have no PWM and PA0 is digital only. The `CAPABILITIES` frame
  reports each pin's valid modes. ID `7` is reserved.

## Default address and discovery

The module answers at `0x6E` by default and can be re-addressed to `0x6A`–`0x6F`
with `change_address()` (persist with `save_pin_mode()`). All six addresses are
advertised in the driver's `available_addresses` attribute, so Qwiic discovery
finds a module at any of them.

Common hosts:

- **Raspberry Pi / Jetson / Coral:** use the board's standard I²C pins; install
  `sparkfun_qwiic_i2c` so `qwiic_i2c.getI2CDriver()` finds the Linux backend.
- **MicroPython / CircuitPython:** the driver uses the `qwiic_i2c` bus driver for
  that platform; on CircuitPython, `busio.I2C` is detected for the fast path.
- **Any host:** pass your own driver with `QwiicSDExpansion(i2c_driver=bus)`.

## Raspberry Pi hosts (clock stretching)

The module uses standard I²C clock stretching (a few microseconds per byte).
Raspberry Pi hosts built on the **Broadcom BSC** peripheral
(**BCM2835–BCM2711**, Pi 1/2/3/4 and matching Compute Modules) have a **silicon
bug** that can corrupt transactions when a slave stretches the clock. Add
`dtoverlay=i2c-gpio` to `/boot/config.txt` (`/boot/firmware/config.txt` on
Bookworm) and reboot to use the bit-banged bus, or use a Pi 5, whose RP1
southbridge uses Synopsys DesignWare I²C and is unaffected. See
[Clock stretching and Raspberry Pi hosts](../wiki/Protocol-Reference.md#clock-stretching-and-raspberry-pi-hosts).

## Before you start

If the card is unformatted or has an unknown filesystem, call `format(0)` once
from your program. Auto mode selects FAT16/FAT32 up to 32 GiB and exFAT above;
`format(1)` forces FAT and `format(2)` forces exFAT. The module rebuilds the
card in place, with no PC. Then verify the module with an I²C scanner at
`0x6E`–`0x6F`, and check `version()` / `card_info()` before writing data. See
[Expansion Pins](../wiki/Expansion-Pins.md) for the raw pin commands.
