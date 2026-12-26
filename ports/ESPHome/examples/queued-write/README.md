# queued-write — ESPHome example

Write `CONFIG.TXT` from a button without blocking the ESPHome loop, and show
the queued operation state as a text sensor.

**What you will learn**

- how `submit_write_file()` copies a bounded payload and returns immediately
- how `loop()` moves the job forward one I²C transaction at a time
- how to poll `operation_state()` from an `interval` and publish the result

**Hardware:** I²C microSD Expansion module with a FAT16/FAT32/exFAT-formatted microSD card;
SDA → GPIO21, SCL → GPIO22, GND, 3.3 V (or 5 V, never both).

**Run**

```sh
esphome run queued_write.yaml
```

**Expected output.** Press **Save settings**. The **Operation state** entity
changes from `running` to `done`, and the card holds `CONFIG.TXT` with the
seven bytes `mode=1\n`. If no module is present, the submit is refused and the
log shows the error code from `last_error()`.

**What the lambda does**

1. The button lambda calls `submit_write_file()`. The payload is copied into a
   fixed 1024-byte buffer, so the data does not need to stay alive.
2. The interval polls `operation_state()` and publishes `running`, `done`,
   `error` or `idle`. It does not call any blocking storage helper.
3. The component performs at most one I²C transaction per `loop()` call (the
   call that finds the module chains its probe, banner and capabilities reads);
   the slow card write and commit wait no longer hold the main loop.

**Limits worth knowing**

- One queued operation at a time. A second submit while busy returns `false`
  with `last_error() == ERR_INVALID` (5).
- Payloads over `kQueuedPayloadBytes` (1024) are refused with `ERR_OVERFLOW`
  (6).
- `update()` only requests a refresh; card sensor reads happen incrementally in
  `loop()`. While the module is unavailable, numeric sensors publish `NaN`,
  text sensors publish `unknown` and `card_present` publishes `false`.
- The legacy helpers such as `write_file()` and `append_file()` are still
  blocking calls and can hold a lambda for up to 15 s, 30 s or 300 s depending
  on the operation.

See the [example index](../README.md) and the
[component README](../../README.md) for the rest of the set.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
