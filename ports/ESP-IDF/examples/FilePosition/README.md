# FilePosition

Seek into a file, overwrite bytes in the middle without truncating it, ask the
module where the cursor is, and read the 64-bit file size.

## What you will learn

* `openReadWrite()` opens an existing file without truncating it and resumes the
  module's preserved cursor for the same path;
* `seek(offset)` moves the cursor to an absolute byte offset (origin 0 = start);
* `tell(&cursor)` asks the module for the real cursor, and `position()` returns
  the cached value;
* an in-place overwrite keeps the file length; `fileSize64()` reports it as a
  64-bit number;
* capability byte 21 (`currentStorageMode`) reports the storage mode. Raw mode
  (`!= 0`) makes every file call fail with `MICROSDEXP_WRONG_MODE` (11) before
  bus traffic, because this port has no raw-sector API.

## What you need

* an I²C microSD Expansion module with a FAT16/FAT32/exFAT-formatted card,
* an ESP32-series board with SDA on GPIO21 and SCL on GPIO22 (change
  `kPinSda` / `kPinScl` for another board).

## Build and run

```sh
idf.py set-target esp32
idf.py build flash monitor
```

The example prints the storage mode, the size, the resumed cursor, the two
reads at offsets 8 and 12, and a final `OK` line. It leaves `POSDEMO.TXT` on
the card. If the module is in raw block mode, the example stops with an error;
switch the module back to file mode from a raw-capable host (`BLOCK_MODE 0`)
before running it.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
