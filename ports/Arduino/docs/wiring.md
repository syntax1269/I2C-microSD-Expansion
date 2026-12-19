# Wiring Guide

The module needs only four connections to your host. SDA and SCL pass through
an on-module level translator: the external side is referenced to VIN (3.3 V or
5 V) and the MCU side is 3.3 V, so 3.3 V and 5 V host logic is accepted without
an external shifter on the I²C lines.

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.

## Basic connection

| Host pin | Module pin | Notes |
|---|---|---|
| SDA | SDA | I²C data |
| SCL | SCL | I²C clock |
| GND | GND | Must be common between host and module |
| 3.3 V **or** 5 V | VIN | Choose **one** supply; never connect both |

### Power rules

- Power the module from **5 V or 3.3 V**, but never both at the same time
  (VIN accepts one supply only).
- The SD card draws short current peaks while writing. Use a short, adequately
  sized power lead; brown-outs under write load show up as truncated large files.
- Do not back-feed 5 V into the module's 3.3 V rail.

### Pull-ups

The module ships with **3.3 kΩ** I²C pull-ups fitted. They are sized for 1 MHz
(Fm+) operation. If your host already has pull-ups, you can disable the module's
by cutting the underside trace. Do not stack too many pull-up resistances — the
total bus capacitance matters at 1 MHz.

## Expansion pins

The six-pin layout brings out PA5, PA6, PA7, PA0, PA1 and PA4. The
`CAPABILITIES` frame reports `pinNameScheme` (always `1`) and a valid-mode mask
for every pin; the library checks that mask before it sends a mode command.

| Pin | Valid modes |
|---|---|
| PA5 | all five modes and ADC read (`0x18`) |
| PA6 | digital + analog input; no PWM, no ADC read command |
| PA7 | digital + analog input; no PWM, no ADC read command |
| PA0 | digital only |
| PA1 | digital + PWM |
| PA4 | all five modes and ADC read (`0x34`) |

Modes are `0` digital output, `1` PWM output, `2` digital input, `3` input with
pull-up and `4` analog input. ADC read commands exist only for PA5 and PA4. A
zero-mask block with six pins falls back to `1F 1D 1D 0D 0F 1F`; other counts
report every pin absent; a missing or invalid frame uses mask `1F` on every
slot. Any non-zero mask block is authoritative.

Logical pin IDs are 0=PA0, 1=PA1, 2=PA6, 3=PA7, 4=PA4, 5=PA5. The `PIN_MODE_READ`
wire slots 0..5 are PA5, PA6, PA7, PA0, PA1, PA4. The command names
`PA6_SET_MODE` / `PA6_CONTROL` (`0x12` / `0x13`) and `PA7_SET_MODE` /
`PA7_CONTROL` (`0x14` / `0x15`) address PA6 and PA7. ID `7` is reserved.

Expansion pins are direct 3.3 V MCU pins and are **not 5 V tolerant**; the
absolute maximum is VDD + 0.3 V (3.6 V at VDD = 3.3 V). To drive a 5 V WS2812B
strip, use a level shifter on the strip's DIN. See
[Expansion Pins](../wiki/Expansion-Pins.md) for the raw commands.

## Board notes

- **Uno / Nano (ATmega328P):** SDA = A4, SCL = A5. Use the Minimal build
  (`-DI2CSDMODULE_MINIMAL`) if flash is tight, or the tiny file core on Wire
  with `-DTinyi2cStorage -DI2CMICROSD_TINY_TRANSPORT_WIRE=1` if it is tighter
  still. Wire default pins are used, so plain `Wire.begin()` works.
- **ESP32 / ESP32-S3:** default Wire pins vary by board; call
  `Wire.begin(sda, scl)` with the pins you wired before `microSDexp.begin()`.
  For 256-byte reads, call `Wire.setBufferSize(256)` before `Wire.begin()`.
- **ESP8266:** default SDA = GPIO4 (D2), SCL = GPIO5 (D1). The slim web example
  in `examples/WebSDModuleEsp8266/` shows a complete setup. An ESP-01s exposes
  neither: its only spare pins are GPIO0 and GPIO2, so call
  `Wire.begin(0, 2)` before `microSDexp.begin()`. The tiny file core on Wire is
  verified on that board with the same two pins.
- **ATtiny85/84:** use TinyWireM and build with `-DTinyi2cStorage` for the whole
  sketch (not only a `#define` in it); filenames are 8.3 only. Add
  `-DI2CMICROSD_TINY_PINS=1` to drive the module's own pins, or
  `-DI2CMICROSD_TINY_APPEND=0` to drop append. On a board without USI the same
  core runs on `Wire` with `-DTinyi2cStorage -DI2CMICROSD_TINY_TRANSPORT_WIRE=1`.
  See `examples/Tiny85_16B/`.
- **Other boards (SAMD, RP2040, etc.):** call `Wire.begin()` (or the platform's
  equivalent) before `microSDexp.begin()`.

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

1. Insert a microSD card. FAT16, FAT32 and exFAT are supported. If the card is unformatted or unknown, call `format()` once from your sketch: mode `0` chooses FAT16/FAT32 up to 32 GiB and exFAT above, mode `1` forces FAT and mode `2` forces exFAT. The module rebuilds the filesystem in place, with no PC.
2. Verify the module is visible with an I²C scanner — it should answer at
   `0x6E` (or one of `0x6A`–`0x6F` if re-addressed).
3. Check `version()` and `cardInfo()` in your sketch to confirm firmware and
   card mounting before writing data.

If `begin()` fails, the [troubleshooting table](../README.md#troubleshooting)
covers the usual causes.
