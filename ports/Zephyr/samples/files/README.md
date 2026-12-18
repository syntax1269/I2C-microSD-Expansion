# files — one-shot and streaming file I/O

Two write styles, checked queries and a directory listing:

- `microsdexp_write_text()` opens, writes, commits and closes in one call;
- `microsdexp_open_write()` / `microsdexp_write()` / `microsdexp_close()` streams
  a file and gives you control over when it is committed;
- `microsdexp_file_size()` and `microsdexp_exists()` use checked queries, so
  "not found" is distinct from a bus or card error.

## Build

```sh
west build -p always -b <board> samples/files \
  -- -DZEPHYR_EXTRA_MODULES=<path-to-this-directory>
west flash
```

## What you will see

- the size of `/hello.txt`;
- the result of a small streamed write to `/stream.bin`;
- the text read back;
- the root directory listing, with `D` and `F` markers.

The listing reports "possibly truncated" when the array fills: a return value
equal to the capacity means there may be more entries, not that the count is
exact.

## Next

`samples/async` does the same work without blocking.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
