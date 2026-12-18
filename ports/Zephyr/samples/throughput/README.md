# throughput — measure your own bus and card

Writes a 128 KiB pattern file, reads it back, verifies it byte for byte, and
reports the sustained rates. Run it on your hardware before choosing a bus
speed: pull-ups, cable length, card and the negotiated SPI clock all change the
result.

## Build

```sh
west build -p always -b <board> samples/throughput \
  -- -DZEPHYR_EXTRA_MODULES=<path-to-this-directory>
west flash
```

For the 1 MHz run, set `clock-frequency = <1000000>` on the I²C bus node in your
overlay and confirm that your wiring supports it.

## What you will see

- `WRITE ... KiB/s`, including the commit time;
- `READ ... KiB/s`;
- `payload verification: byte-identical` when the read-back matches.

A fast run that corrupts data is worse than a slow one: keep the byte-identical
check in your own tests. The sample leaves `/throughput.bin` on the card; delete
it when you are finished.

## Next

`samples/async` if the measured latency does not fit your application loop.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
