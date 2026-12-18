# file-position — ESPHome example

Seek into a file, overwrite bytes in the middle without truncating it, ask the
module where the cursor is, and read the 64-bit file size — all from one
button press, with the result in a text sensor.

**What you will learn**

- how `open_read_write()` opens an existing file without truncating it and
  resumes the module's preserved cursor for the same path
- how `seek(offset)` moves the cursor (origin 0 = start) and `tell(&cursor)`
  asks the module where the cursor really is; `position()` returns the cached
  value
- why an in-place overwrite keeps the file length, read back with
  `file_size64()`
- how capability byte 21 (`capabilities().storage_mode`) reports the storage
  mode: `0` = file mode, `1` = raw block mode. In raw mode every file call
  fails with `ERR_WRONG_MODE` (11) before any bus traffic, because this
  component has no raw-sector API.

**Hardware:** I²C microSD Expansion module with a FAT16/FAT32/exFAT-formatted
microSD card; SDA → GPIO21, SCL → GPIO22, GND, 3.3 V (or 5 V, never both).

**Run**

```sh
esphome run file_position.yaml
```

**Expected output.** Press **Run position demo**; the **Position result** text
sensor shows:

```text
storage mode 0, size 16 bytes
resumed cursor 16
seek(8), wrote 4 bytes, cursor after close 12
read at 8: LATE
read at 12: CDEF
size 16 bytes, whole file: 01234567LATECDEF
OK - SEEK/TELL/OPEN_RDWR/FILE_SIZE64 work
```

The example leaves `/posdemo.txt` on the card. If the module is in raw block
mode, the button reports `raw mode (1): file calls refused, use BLOCK_MODE 0
from a raw-capable host`; switch it back from a raw-capable host first.

**What the lambda does, step by step**

1. It checks `module_present()` and then capability byte 21 before any file
   call. A module in raw mode is reported instead of failing later.
2. `write_file()` creates the 16-byte file. `file_size64()` confirms the size.
3. `open_read_write()` reopens it without truncating; `tell()` shows the resumed
   cursor. `seek(8)` and `write()` overwrite four bytes; a second `tell()`
   shows the cursor at 12; `close()` commits.
4. Two short reads use `open_read()` → `seek()` → `read()` → `close()`. The
   read stream primes on the first `read()`, so the seek before it is valid.
5. A final `file_size64()` and whole-file read prove the length stayed 16 bytes
   and the contents match.

**Adapt it**

- Change `path` and the fixed strings to target your own record. A write or
  read/write handle cannot seek past end of file; a read handle may, and the
  next read returns 0 bytes.
- Use `position()` for a cheap cached cursor when you do not need a fresh TELL.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
