# File operations

One active file per `struct microsdexp_dev`. Paths are byte strings with no
silent truncation; `CONFIG_MICROSDEXP_PATH_MAX` bounds the length. The driver
sends non-ASCII bytes as UTF-8 and never rejects them itself, but the module's
FAT layer only takes them once it advertises `MICROSDEXP_CAPB_UTF8_NAMES`
(bitmap B, bit 22) — every shipping firmware answers `OPEN` → `ERR_OPEN` while
that bit is clear. See the protocol reference §9.1.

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

## Directory and queries

`microsdexp_mkdir`, `microsdexp_rmdir`, `microsdexp_remove`,
`microsdexp_exists`, `microsdexp_is_directory`, `microsdexp_file_size` and
`microsdexp_list_dir`.

For `exists`, `is_directory` and `file_size`, pass an output pointer to separate
"not found" from a bus or card error. `list_dir` returns at most `out_cap`
entries; a result equal to `out_cap` may be truncated rather than exact.

## Non-blocking (CONFIG_MICROSDEXP_ASYNC)

`microsdexp_begin_open_write` / `_open_read` / `_close` / `_format` / `_query`
return an opaque token; `microsdexp_poll_op` performs one STATUS read and
returns `MICROSDEXP_ASYNC_BUSY`, `MICROSDEXP_ASYNC_OK` or
`MICROSDEXP_ASYNC_IOERR`. `microsdexp_write_now` / `microsdexp_read_now` never
sleep; zero means "try again later". Only one async operation may be pending at
a time. See `samples/async`.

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
