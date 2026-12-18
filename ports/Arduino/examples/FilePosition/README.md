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

* an I2C microSD Expansion module with a FAT16/FAT32/exFAT card,
* an Arduino-compatible board with an I2C (Wire) bus,
* four wires: SDA, SCL, GND and power (3.3 V **or** 5 V, one only).

## Run it

Open `FilePosition.ino` from **File > Examples > I2C_microSD_Expansion >
FilePosition** and watch the Serial Monitor at 115200 baud. The sketch header
lists the exact output. It leaves `POSDEMO.TXT` on the card.

If the module is in raw block mode, the sketch stops with a message. Switch the
module back to file mode from a raw-capable host (`BLOCK_MODE 0`) before running
this example.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
