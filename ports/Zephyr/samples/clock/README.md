# clock — correct FAT timestamps

Sets the module's software RTC, reads it back, and prints the module's measured
CPU clock. The RTC is what the FAT/exFAT filesystem uses for file creation and
modification times, so setting it at boot is what makes a later directory
listing useful.

The sample uses a fixed date so its output is deterministic. In a product, take
the values from your own time source: a host RTC, a network time server, or a
value the user enters.

## Build

```sh
west build -p always -b <board> samples/clock \
  -- -DZEPHYR_EXTRA_MODULES=<path-to-this-directory>
west flash
```

## What you will see

- the date and time you set, read back;
- the module clock in Hz — a diagnostic value, not a setting.

Years outside 2000..2255 are rejected with `MICROSDEXP_INVALID` rather than
clamped, so a bad date cannot silently produce wrong timestamps.

## Next

`samples/files` writes files that now carry correct timestamps.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
