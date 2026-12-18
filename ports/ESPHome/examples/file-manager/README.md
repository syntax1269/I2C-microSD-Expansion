# file-manager — ESPHome example

Write, append, read, check and delete a file on the card from the ESPHome
dashboard or Home Assistant, with no reflash between operations.

**What you will learn**

- how two text entities can hold the name and the contents of the next call
- how `write_file()`, `append_file()`, `read_file()`, `file_exists()`,
  `file_size()` and `remove_file()` differ in what they cost and what they keep
- why a failed query and a missing file are two different answers

**Hardware:** I²C microSD Expansion module with a FAT16/FAT32/exFAT-formatted microSD card;
SDA → GPIO21, SCL → GPIO22, GND, 3.3 V (or 5 V, never both). Add `api:` and
`wifi:` to use the entities from Home Assistant; the example also runs on a
desk with no network, where the log shows each result.

**Run**

```sh
esphome run file_manager.yaml
```

**Expected output.** Press **Save file** with the defaults, then **Read back**:

```text
[sd_files]: saved notes.txt, 18 bytes
[sd_files]: read 18 bytes from notes.txt
```

The `Read back` entity shows `hello from ESPHome`, and `File state` shows
`18 bytes` after **Check file**. **Append line** adds the contents again as a
second line, so the file grows by one line per press.

**The five buttons**

| Button | Call | What happens on the card |
|---|---|---|
| Save file | `write_file()` | Creates the file, or replaces it from byte 0 |
| Append line | `append_file()` | Adds the contents and a newline at the end |
| Read back | `read_file()` | Reads the first 160 bytes into the `Read back` entity |
| Check file | `file_exists()` then `file_size()` | Answers `missing` or the byte count |
| Delete file | `remove_file()` | Removes the file; the card keeps the freed cluster |

**Why the calls are separate**

- `write_file()` and `append_file()` open, write in blocks, flush and close.
  When the call returns `true`, the module has reported the bytes on the card.
- `read_file()` needs a buffer you own. This example uses 161 bytes on the stack
  and stops at the smaller of the buffer and the end of the file. A text entity
  holds 255 characters, so a large file is shown as its first part, not as an
  error.
- `file_exists()` returns `true` for a completed query and `false` for a failed
  one. The answer is in the second argument. Checking the return value alone
  would report a bus error as "the file is missing".

**Change it**

- Replace the text entities with a `number` entity and a fixed name to log
  values without a form. See [`../data-logger/`](../data-logger/).
- Add a `make_dir("logs")` call before the first write, and use `logs/x.csv` as
  the name, to keep the card tidy.
- Use `append_file()` with a checksum per line when a row must survive a power
  cut without ambiguity.

**Blocking budget**

Each button is one call. When the module is mid-reboot or the bus glitches, that
call can block the ESPHome loop for up to 15 s (operation), 30 s (commit) or
300 s (format). The guard at the top of each lambda skips the call when the hub
has no module, which covers the common fault. For unattended writes, use the
interval-batched append in [`../data-logger/`](../data-logger/): one short row
per interval, with the same guard.

**Limits worth knowing**

- The module matches 8.3 names case-insensitively and long names as stored.
  Reuse the spelling that created the file.
- One file is open at a time. A write from another lambda waits behind the
  first; it is not interleaved with it.
- `remove_file()` leaves the data in place on the card until the cluster is
  reused. Do not treat it as a secure erase.

See the [example index](../README.md) and the
[component README](../../README.md) for the rest of the set.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
