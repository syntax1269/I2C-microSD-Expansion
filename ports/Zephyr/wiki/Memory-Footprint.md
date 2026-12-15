# Memory footprint

The driver allocates nothing at run time. All state lives in the caller-owned
`struct microsdexp_dev`, and the sizes are Kconfig values you can tune for your
board.

## What lives in the context

| Member | Size | Purpose |
|---|---|---|
| `scratch` | `CONFIG_MICROSDEXP_SCRATCH_BYTES` (128) | STATUS, capability and card-info reads, filename staging |
| `append_path` | `CONFIG_MICROSDEXP_PATH_MAX` (260) | Append bookkeeping |
| `pin_last_mode` | 8 bytes | Avoids redundant mode writes to the module's EEPROM |
| `caps`, file handle, counters | ~90 bytes | Cached capability frame (including pin names/masks) and bookkeeping |
| `k_mutex` | kernel-defined | Only with `CONFIG_MICROSDEXP_THREAD_SAFE=y` |

Write payloads are **not** copied into the context: the command byte is sent
separately, so a 128-byte write block does not need a matching internal buffer.

## Shrinking it

If flash or RAM is tight, in order of impact:

- `CONFIG_MICROSDEXP_THREAD_SAFE=n` — removes the per-instance mutex. Only for
  single-threaded applications.
- `CONFIG_MICROSDEXP_ASYNC=n` — removes the submit/poll API.
- `CONFIG_MICROSDEXP_PATH_MAX` — lower it if you never use long paths (8.3
  names fit in 16 bytes; the default allows long names and nested directories).
- `CONFIG_MICROSDEXP_SCRATCH_BYTES` — 32 is enough for a capability frame;
  larger values only help with long file names during open.

The driver's code size is dominated by the file, directory and bit-bang APIs;
there is no separate feature flag for PWM or bit-bang in this release.

## Measuring

Build with the footprint report to see the driver's contribution next to your
application:

```sh
west build -p always -b <board> samples/quickstart \
  -- -DZEPHYR_EXTRA_MODULES=<module>
west build -t ram_report
west build -t rom_report
```

The `microsdexp` library target and `dev->scratch` are the two entries to look
for.
