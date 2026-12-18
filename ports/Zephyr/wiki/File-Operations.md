# File operations

One active file per `struct microsdexp_dev`. Paths are byte strings with no
silent truncation; `CONFIG_MICROSDEXP_PATH_MAX` bounds the length. The driver
sends non-ASCII bytes as UTF-8 and never rejects them itself, but the module's
FAT layer only takes them once it advertises bitmap B bit 6 (`UTF8_NAMES`;
`MICROSDEXP_CAPB_UTF8_NAMES` is its shifted `supports()` mask) — every shipping
firmware answers `OPEN` → `ERR_OPEN` while that bit is clear. See the protocol
reference §9.1.

## One-shot helpers

`microsdexp_write_text`, `microsdexp_write_file`, `microsdexp_append_text` and
`microsdexp_append_file` open, write, commit and close in one call. Use them for
whole files: there is no handle to leak and no close to forget.

```c
microsdexp_write_text(&sd, "/config.txt", "mode=fast\n");
microsdexp_append_text(&sd, "/log.csv", "1,2,3\n");
```

## Streaming

```c
microsdexp_open_write(&sd, "/dir/file.txt");
microsdexp_write(&sd, data, len);
microsdexp_sync(&sd);        /* commit without closing */
microsdexp_close(&sd);       /* sync + close, then release the handle */

microsdexp_open_read(&sd, "/dir/file.txt");
size_t n = microsdexp_read(&sd, buf, sizeof(buf));
microsdexp_close(&sd);

microsdexp_open_append(&sd, "/log.txt");   /* each chunk is an independent commit */
```

`microsdexp_write()` returns the bytes accepted and flow-paces automatically.
`microsdexp_read()` returns the bytes moved in that call and `0` at end of file.

## Positioning and 64-bit size

Firmware v19.12 adds offset-based I/O (capability bitmap A bits 2 and 3):

```c
uint64_t size = 0;
microsdexp_file_size64(&sd, "/log.bin", &size);   /* full 64-bit size */

microsdexp_open_read(&sd, "/log.bin");            /* lazy: no READ sent yet */
microsdexp_seek(&sd, 1024, MICROSDEXP_SEEK_ORIGIN_START);
microsdexp_read(&sd, buf, sizeof(buf));

/* Resume without truncating: same-path OPEN_RDWR restores the cursor. */
microsdexp_open_read_write(&sd, "/log.bin");
uint64_t at = 0;
microsdexp_tell(&sd, &at);                         /* always queries TELL */
uint64_t cached = microsdexp_position(&sd);        /* refresh after 5 s idle */
```

Only origin `0` (`START`) is defined; any other value fails locally with
`MICROSDEXP_INVALID`. A closed handle fails locally with `MICROSDEXP_NO_FILE`
and an append handle with `MICROSDEXP_INVALID`. The module refuses a seek while
a read stream is active and a seek past EOF on a write or read/write handle
(`offset == file size` is allowed); a read handle may seek past EOF and the
next read then reports EOF. Read prefetch advances the module cursor, so
`microsdexp_position()` refreshes with `TELL` when its cache is invalid or
older than 5 seconds. `microsdexp_file_size()` (0x05) remains as a deprecated
32-bit query; `microsdexp_file_size64()` (0x3F) is authoritative.

## Directory and queries

`microsdexp_mkdir`, `microsdexp_rmdir`, `microsdexp_remove`,
`microsdexp_exists`, `microsdexp_is_directory`, `microsdexp_file_size` and
`microsdexp_list_dir`.

For `exists`, `is_directory` and `file_size`, pass an output pointer to separate
"not found" from a bus or card error. `list_dir` returns at most `out_cap`
entries; a result equal to `out_cap` may be truncated rather than exact.

## Non-blocking (CONFIG_MICROSDEXP_ASYNC)

`microsdexp_begin_open_write` / `_open_read` / `_close` / `_format` / `_query`
return an opaque token; `microsdexp_poll_op` reads STATUS while the operation
runs and returns `MICROSDEXP_ASYNC_BUSY`, `MICROSDEXP_ASYNC_OK`,
`MICROSDEXP_ASYNC_IOERR` or a module error code. A failed STATUS read leaves the
operation pending; a finished token is latched, so later polls return the same
result without reading STATUS.
`microsdexp_write_now` / `microsdexp_read_now` never sleep; zero means "try again
later". Only one async operation may be pending at a time. While an async
operation is pending, synchronous queries and `microsdexp_list_dir()` are
refused locally with `MICROSDEXP_INVALID` and send no bus traffic. See `samples/async`.

## Formatting

`microsdexp_format(&sd, mode)` rebuilds the card filesystem and destroys every
file on it. Mode `0` is automatic (FAT16/FAT32 up to 32 GiB, exFAT above
32 GiB); mode `1` forces FAT; mode `2` forces exFAT. ExFAT mode needs firmware
with exFAT support and a card of at least 512 MiB. Any mode above `2` is
rejected with `MICROSDEXP_INVALID` before bus traffic. `begin_format()` submits
the same modes without waiting; poll the token with `microsdexp_poll_op()`.

## Durability

An I²C ACK is not a commit. `microsdexp_sync()` waits for the committed byte
counter, and `microsdexp_close()` syncs before closing. That is the module's
committed-data point: a clean restart sees those bytes. It does not guarantee
that the card finished its internal flash work, or that a cut during a
FAT/directory metadata update left the filesystem consistent. Append mode
commits each chunk as it arrives, so a power loss costs at most the chunk in
flight, not a torn chunk — but the card-level caveat still applies.
