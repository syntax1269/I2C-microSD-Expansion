# data-logger — ESPHome example

Append one CSV row to the card every 30 seconds, from a lambda, and show the
result of the last write as an entity.

**What you will learn**

- how `append_file()` turns a formatted line into one I²C write
- why one record per line survives a power cut
- how to surface a failed write instead of losing data silently

**Hardware:** I²C microSD Expansion module with a FAT16/FAT32/exFAT-formatted microSD card;
SDA → GPIO21, SCL → GPIO22, GND, 3.3 V (or 5 V, never both).

**Run**

```sh
esphome run data_logger.yaml
```

**Expected output.** After two intervals the card holds `log.csv`:

```text
0,26.5
30,26.5
60,26.6
```

The `Last write` entity reads `ok` after each row. `failed, error 3` means the
module reported a card error; `no module` means the hub has not found the module.

**What the lambda does**

1. It skips the row when the hub has no module, or when the first poll has not
   produced a temperature yet — a row of `nan` is worse than no row.
2. It formats the row into a fixed 64-byte buffer with `snprintf` and checks the
   return value, so a long row cannot overflow the buffer.
3. It calls `append_file()`, which opens the file, appends the block, flushes and
   closes it. A short append is already durable when the call returns.
4. On failure it publishes the module's `last_error()` code.

**Adapt it**

- Change `interval:` to log faster or slower. The module writes in blocks, so a
  slower interval costs less bus time per row.
- Add columns by extending the `snprintf` format and the buffer size together.
- Rotate the file by writing `log-1.csv`, `log-2.csv` and so on, or call
  `remove_file()` once `file_size()` passes a limit.
- Add a `time` source and `time_id:` on the hub, and the card timestamps of new
  files follow real time.

**Limits worth knowing**

- One file is open at a time — that is the module's design. A second
  `append_file()` call from another lambda in the same second is queued behind
  the first, not interleaved with it.
- A power cut during a FAT metadata update can still damage the filesystem and
  may require filesystem repair or a reformat. One record per line keeps the
  damage to the last record.
- The interval action is one short append. A fault can still block it for up to
  15 s; the `module_present()` guard skips the row when the hub has no module.

See the [example index](../README.md) and the
[component README](../../README.md) for the rest of the set.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
