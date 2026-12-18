# basic — status, capabilities and diagnostics

A read-only tour of the module: whether it answers, what the STATUS frame
reports, which capabilities it advertises, and what the full health report
contains.

This is the first sample to run on new hardware. It changes no files and no
state, so it separates "my wiring is wrong" from "my code is wrong" without
side effects.

## Build

```sh
west build -p always -b <board> samples/basic \
  -- -DZEPHYR_EXTRA_MODULES=<path-to-this-directory>
west flash
```

## What you will see

- the identification banner;
- one STATUS line: protocol revision, state, error, free write space and
  staged read bytes;
- a capability summary (maximum path length, open-file limit);
- the diagnostics report with card, volume, pin and bus details.

## Next

`samples/capabilities` reads the rest of the capability frame and the card
geometry.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
