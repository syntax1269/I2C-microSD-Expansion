# position — seek, tell, resume-open and 64-bit size

Opens an existing file without truncating it, seeks to an absolute offset,
overwrites four bytes in the middle, asks the module where the cursor really
is, and reads the 64-bit file size.

## What you will learn

- `microsdexp_open_read_write()` keeps the bytes and resumes the module's
  preserved cursor for the same path (clamped to the file size);
- `microsdexp_seek(dev, offset, origin)` moves the cursor (origin 0 = start);
- `microsdexp_tell()` asks the module for the real cursor and
  `microsdexp_position()` returns the cached value;
- an in-place overwrite keeps the file length; `microsdexp_file_size64()`
  reports it as a 64-bit number;
- capability byte 21 (`current_storage_mode`) reports the storage mode. Raw
  mode (`!= 0`) makes every file call fail with `MICROSDEXP_WRONG_MODE` before
  bus traffic, because this port has no raw-sector API.

## What you need

- the module with a formatted card (FAT16, FAT32 or exFAT);
- a board overlay with the module node (see `boards/`).

## Build and run

```sh
west build -p always -b <board> samples/position \
  -- -DZEPHYR_EXTRA_MODULES=<path-to-this-directory>
west flash
```

## What you will see

```text
storage mode: 0 (0=file, 1=raw)
size: 16 bytes
resumed cursor at: 16
seek(8) -> tell: 8
cursor after close: 12
read at 8: LATE
read at 12: CDEF
size after in-place write: 16 bytes
whole file: 01234567LATECDEF
OK - SEEK/TELL/OPEN_RDWR/FILE_SIZE64 work
```

The sample leaves `/posdemo.txt` on the card. If the module is in raw block
mode, it stops with an error; switch the module back to file mode from a
raw-capable host (`BLOCK_MODE 0`) before running it.

## Next

`samples/files` for one-shot and streaming file I/O with a directory listing.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
