# quickstart — write a file, read it back

The shortest complete path through the driver: initialise the module from
devicetree, print its identification banner, write and append a text file, read
it back, query its size and print a health report.

Use this sample as the template for a new application. It shows the four habits
every other sample relies on: check that the module and card are ready, check
every call that touches the bus, keep "written" and "committed" separate, and
close the file when you are done.

## Build

```sh
west build -p always -b <board> samples/quickstart \
  -- -DZEPHYR_EXTRA_MODULES=<path-to-this-directory>
west flash
```

This sample is build-checked for `nucleo_f103rb` and
`esp32s3_devkitc/esp32s3/procpu`. Copy a file from `boards/` to
`boards/<your-board>.overlay` and change the bus label if your board does not
use the one in the sample overlay.

## What you will see

- the three-line identification banner;
- the file size and whether the file exists;
- the two lines you wrote, read back;
- a one-page diagnostics report.

## Next

`samples/files` for streaming I/O and directory listings.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
