# bitbang — a timed pin script played by the module

Loads a nine-byte script into the module's 256-byte bit-bang workspace and
executes it. The module blinks PA5 by itself, so the waveform survives scheduler
jitter and a busy host.

## Script format

The workspace is a flat byte stream; each opcode is followed by its own
operands:

```
0x01              SET_HIGH
0x04 200          DELAY_MS 200
0x02              SET_LOW
0x04 200          DELAY_MS 200
0x05 0x00 5       LOOP_GOTO offset 0, five passes
```

That is a 2 Hz blink repeated five times.

## Build

```sh
west build -p always -b <board> samples/bitbang \
  -- -DZEPHYR_EXTRA_MODULES=<path-to-this-directory>
west flash
```

## Wiring

An LED and resistor on PA5, the default bit-bang pin. Logical IDs 2 and 3 are
the alternatives (PB2/PB3 on the three-pin layout, PA6/PA7 on the six-pin
layout); `microsdexp_bitbang_set_mode()` selects one.

## What you will see

- one console line when the module accepts the script;
- five blinks on the LED over about two seconds.

## Next

`samples/pins` for the WS2812B frame profile.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
