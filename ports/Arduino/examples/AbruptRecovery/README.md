# AbruptRecovery

Shows what happens when the host disappears in the middle of a write, then
checks that directory/FAT metadata still works afterwards.

The module watches the bus: after 5 seconds of silence it flushes pending bytes,
closes the open file, and advances its `opDone` counter on its own. This sketch
starts a write, deliberately stops talking to the module, then reconnects and
reads STATUS to resynchronize. The file keeps the committed prefix; the sketch
verifies the exact bytes rather than assuming the file is intact.

This is a committed-data check, not a power-failure transaction guarantee. The
module reporting a write does not prove the SD card finished its internal flash
programming, and a cut during a metadata update can still damage the filesystem
and may require filesystem repair or a reformat.
See the main README's file section for the four stages.

The library's close barrier is gated on a >4 s activity gap so the first wait
after a crash is never mis-tracked. See
[Status and Polling](../../wiki/Status-and-Polling.md) for the mechanism and the
raw-driver equivalent.

## Power-cut test matrix

The sketch's phase 1 covers an in-flight data write; phase 4 checks that
directory and FAT metadata operations still work after recovery. A true
interruption during metadata is a separate failure mode and has to be tested by
cutting the module's power. Use a card you can discard and record what you see:

| Cut power during | After power returns, check |
|---|---|
| `mkdir()` of a new directory | The card mounts; the directory is fully present or absent; `listDir("/")` works |
| Creating many files in one directory | No duplicate or orphan names; the card mounts; files that exist read back correctly |
| `remove()` / `rmdir()` | The target is gone and its parent lists, or the operation was not applied |
| A staged config update (write/rename-by-copy/remove) | The live file passes its checksum, or the sketch falls back to defaults |
| `format()` | Reformat if the mount fails; a partially formatted card is not a usable filesystem |

Do not read "the card mounts" as proof that the filesystem is consistent. If a
cut leaves the card unmountable or files unreadable, reformat it and treat the
old contents as lost. That is exactly why settings should be checksummed and
staged (`ConfigSaveLoad`), while logs should accept losing the chunk in flight.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
