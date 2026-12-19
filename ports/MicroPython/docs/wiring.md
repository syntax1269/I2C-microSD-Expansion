# Wiring

The module has a 4-pin host connector: VCC, GND, SDA and SCL.

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.

| Host signal | Typical ESP32 GPIO | Note |
|---|---|---|
| SDA | 21 | Set in your sketch via `I2C`/`SoftI2C` |
| SCL | 22 | Set in your sketch via `I2C`/`SoftI2C` |
| VCC | 3.3 V or 5 V | Pick one supply — never both |
| GND | GND | Common ground with the host |

SDA/SCL are translated and accept 3.3 V or 5 V host bus logic. Expansion pins
(PA0, PA1, PA4, PA5, PA6, PA7) are direct 3.3 V MCU pins, are **not 5 V
tolerant**, and have an absolute maximum of VDD + 0.3 V (3.6 V with the 3.3 V
rail). A 5 V WS2812B strip needs a level shifter on its data input.

Pull-ups
--------

The module has 3.3 kΩ pull-ups fitted on the host side. Use them as shipped.
Only cut the underside CT1/CT2 traces if the host also supplies pull-ups.

I²C address
-----------

Default is `0x6E`. Valid addresses are `0x6A`–`0x6F`. Pass the address to
`I2CmicroSD(i2c, address=0x6C)` if the module was re-addressed.

Bus speed
---------

100 kHz is the safe default and is used in all examples. The module also works
at 400 kHz and 1 MHz on many hosts; do not raise the speed until the basic
suite passes.

SD card
-------

Use FAT16, FAT32 or exFAT. The module mounts the card at boot; allow a moment
before the first file operation. If the card is unformatted or needs a rebuild,
`format(0)` selects FAT16/FAT32 up to 32 GiB and exFAT above 32 GiB,
`format(1)` forces FAT and `format(2)` forces exFAT (needs firmware with exFAT
support and a card of at least 512 MiB).
