# Performance guide

Throughput is set by the I²C bus and by the card's negotiated SPI clock
(`microsdexp_card_info().sck_hz`) — not by the card's capacity or FAT type.

## Typical rates

| Bus | Typical sustained write | Typical sustained read |
|---|---|---|
| 100 kHz (Sm) | ~8 KiB/s | ~9 KiB/s |
| 400 kHz (Fm) | ~28 KiB/s | ~28 KiB/s |
| 1 MHz (Fm+) | ~45–49 KiB/s | ~45–46 KiB/s |

These are typical figures for short, well-decoupled wiring and a recent card.
Treat them as guidance for choosing a bus speed, not as a specification.

## Choosing a bus speed

1. Start at 400 kHz. It is reliable on almost any board and wiring.
2. Move to 1 MHz only if your pull-ups, cable length and card support it.
3. Verify the new speed with `samples/throughput`: it writes a 128 KiB file,
   reads it back and compares every byte. A fast run that corrupts data is worse
   than a slow one.

The I²C speed comes from the bus node's `clock-frequency` in devicetree; the
driver also uses that value to scale its operation timeouts.

## Chunk sizes

- `CONFIG_MICROSDEXP_WRITE_CHUNK` defaults to 128 bytes, which is the module's
  write block. Keep it there: a larger chunk cannot be accepted by the module,
  and a smaller one adds round trips. A chunk is only sent when STATUS reports
  enough free space.
- `CONFIG_MICROSDEXP_READ_CHUNK` defaults to 128 bytes for the same reason. The
  API allows up to 256, but 128 is the safe choice on every host.
- Write payloads are not buffered in the driver's scratch buffer, so large
  chunks do not collide with internal state.

## Patterns that help

- Batch data: small writes are dominated by per-transaction latency.
- Use `microsdexp_sync()` when you need a durability point without closing, and
  `microsdexp_close()` when you are done.
- Prefer append mode for logs: each chunk commits independently, so a reset
  costs at most the current chunk. A single call larger than one chunk is not
  transactional; keep each record inside a chunk.
- The first file written after a module reset is slower while the card
  re-trains. Do not measure from a cold start.
- If a blocking call is too long for your loop, switch to the non-blocking API
  (see [[File-Operations]]).

## What does not matter much

Card capacity, the filesystem type (FAT16, FAT32 or exFAT) and the volume label
have little effect next to the negotiated card clock. If a card feels slow,
check `sck_hz` before replacing it.
