# File Operations

The MicroPython port implements the **streaming (rev 2) file API**. One file can
be open at a time per `I2CmicroSD` instance.

## The streaming cycle

```python
microSDexp.open_write("/LOG.BIN")     # create/truncate
microSDexp.write(b"record 1\n")       # ACCEPTED into module RAM
microSDexp.sync()                     # wait for commit to the card
microSDexp.close()                    # flush + close
```

Reading is symmetrical:

```python
microSDexp.open_read("/LOG.BIN")
data = microSDexp.read(64)            # b"" at EOF
microSDexp.close()
```

`write()` returns the number of bytes **accepted into module RAM**, not the
number committed. Only `sync()` / `close()` guarantee durability. Always check
the return value and retry partial writes.

## Flow control

The module has fixed RX buffers and NACKs a WRITE when they are full. The
driver retries with a short poll, so `write()` normally completes. If it
returns fewer bytes than requested, check `last_error` and retry the remainder
(see `examples/ex5_large_file_stream.py`).

A NACK from full buffers is **backpressure, not an error**. `STATUS.state ==
OVERFLOW` with `error == OVERFLOW` is the module's way of reporting it, and the
accepted bytes are preserved.

## Paths

- `/` is the separator; `/DIR/FILE` and `DIR/FILE` are equivalent.
- Comparison is case-insensitive 8.3; long filenames up to 259 characters are
  supported on full firmware builds.
- The driver rejects paths longer than 259 bytes locally before any I²C traffic.

## Formatting

`format(mode=0)` rebuilds the filesystem and destroys every file on the card.

- `0` — automatic: FAT16/FAT32 on cards up to 32 GiB, exFAT above 32 GiB.
- `1` — force FAT (FAT16/FAT32).
- `2` — force exFAT; needs firmware with exFAT support and a card of at least
  512 MiB.

`format()` waits on its own 300 s budget. `begin_format(mode, op)` submits the
same command asynchronously. Check `card_info().fat_type` afterwards (`64` means
exFAT). Values outside 0..2 are rejected locally with `INVALID`.

## Staged updates

This port has no `rename()`, so a config update cannot be a single atomic swap.
Use the pattern in `examples/ex6_config_save_load.py`:

1. Write and `sync()` a new file (`.NEW`).
2. Re-open and verify its contents.
3. Only then rewrite the live path.

Before step 3 the previous config is still the live file. After any unclean cut,
verify its checksum before use: the card may have been mid-metadata-update, so
"the file exists" is not by itself proof that it is intact.

## Idle auto-close

After 5 seconds of I²C silence the module flushes, closes the open file and
advances `opDone` itself. If your host pauses between writes, re-open before
continuing — the host-side handle is stale even though the module's data is
safe. See `examples/ex9_idle_recovery.py`.
