# pins — digital output, PWM, ADC and a WS2812B frame

Expansion-pin functions on PA5, which is present on both board layouts, in one
run:

- print every slot's resolved pin name, current mode and valid-mode mask;
- toggle PA5 as a digital output;
- read PA5 as an analog input, with the pin in analog mode;
- sweep PWM duty on PA5;
- latch a three-pixel WS2812B frame on PA5;
- persist the final pin configuration to the module's EEPROM.

The module drives the pins itself, so the feature costs a couple of I²C
transactions rather than a host timer, PWM peripheral or LED library.

## Build

```sh
west build -p always -b <board> samples/pins \
  -- -DZEPHYR_EXTRA_MODULES=<path-to-this-directory>
west flash
```

## Wiring

- An LED and resistor on PA5 to see the blink.
- A meter or an LED on PA5 to see the PWM ramp.
- A three-pixel WS2812B strip on PA5, with its own 5 V supply and a level
  shifter on the data line. The strip and the module must share ground.

## What you will see

- each slot's resolved pin name, mode and valid-mode mask before the demo;
- a slow PA5 blink;
- a PA5 ADC reading in counts, or a warning if the channel is unavailable;
- a PWM ramp from off to full, then back to off;
- dim red, green and blue pixels — the frame is raw GRB, so the order is
  obvious.

## Next

`samples/bitbang` delegates a timed waveform to the module.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
