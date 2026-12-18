# capabilities — ask the module what it supports

Reads the capability frame, tests feature bits, and prints the card and module
state: card geometry, the negotiated card SPI clock, the volume label, the
expansion-pin modes and the die temperature.

Hard-coding limits makes an application break on the next module revision. This
sample shows how to size buffers and choose features from what the hardware
reports. Older modules may not implement the frame; the driver then reports
`MICROSDEXP_UNSUPPORTED` and everything else keeps working.

## Build

```sh
west build -p always -b <board> samples/capabilities \
  -- -DZEPHYR_EXTRA_MODULES=<path-to-this-directory>
west flash
```

## What you will see

- feature bitmaps A and B;
- maximum path length, read/write block sizes and the open-file limit;
- pin count, pin-name scheme, card-detect presence and exFAT support;
- card mount state, FAT type, sectors, free clusters and card SPI clock;
- volume label and each slot's resolved pin name, current mode and valid-mode mask;
- temperature in kelvin and Celsius.

## Next

`samples/basic` for the human-readable diagnostics report.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
