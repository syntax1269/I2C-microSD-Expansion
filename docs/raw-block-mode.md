# Raw block mode

> **Warning:** Raw block mode gives the host whole-card block access. It
> overwrites partitions and filesystems, including everything on the card.
> Back up the card first and use a disposable card for experiments.

## 1. What it is and when to use it

Raw block mode turns the module into a 512-byte-sector block device. The host
reads and writes sectors directly; the module does not mount or parse a
filesystem. Use it when the host will mount its own filesystem or own the
card's sectors. Use file mode for ordinary file and directory operations:
file mode is simpler, keeps FAT/exFAT handling inside the module, and does not
require the host to understand the card layout.

## 2. Filesystem mode versus raw mode

Only one side owns the card at a time. The module reports the active mode in
`CAPABILITIES` byte 21 (`storage_mode`: `0` = file mode, `1` = raw block
mode).

- In raw mode, the module refuses file, directory, `FORMAT`, `COPY` and
  free-space commands at the command byte. Only `READ` (`0x23`) remains
  available to drain a staged raw sector read.
- In file mode, `RAW_READ_SECTOR` (`0x50`) and `RAW_WRITE_SECTOR` (`0x51`) are
  NACKed at the command byte.
- Host libraries that expose raw block access cache the capability frame and
  refuse file calls locally with `WRONG_MODE` (`11`) when byte 21 is `1`; they
  refuse raw calls in file mode with `WRONG_MODE` (`11`) before any bus
  traffic.
- Never use the module file API and a host-mounted filesystem concurrently.

## 3. Capabilities required

A module offers raw block mode only when its capability frame advertises all of
these bits together:

| Bitmap | Bit | Name | Meaning |
|---|---|---|---|
| A | 20 | `RAW_READ_SECTOR` | `0x50` reads one sector |
| A | 21 | `RAW_WRITE_SECTOR` | `0x51` writes one sector |
| A | 23 | `BLOCK_MODE` | `0x53` switches modes |
| B | 4 | `BLOCK_MODE_PERSIST` | mode choice persists in EEPROM |

Older firmware that does not implement the function returns a NACK for the
command. Host libraries refuse the operation locally with `WRONG_MODE` or
`UNSUPPORTED` before sending a raw command when the cached frame lacks the
required bit or reports the wrong mode.

## 4. Commands and exact values

| Cmd | Name | Direction | Payload / response |
|---|---|---|---|
| `0x53` | `BLOCK_MODE` | W | 1 B target: `0` = file mode, `1` = raw block mode |
| `0x50` | `RAW_READ_SECTOR` | W | 4 B little-endian LBA; read 512 B through `READ` (`0x23`) drain |
| `0x51` | `RAW_WRITE_SECTOR` | W | One 516 B transaction: 4 B little-endian LBA + 512 B data |

`0x52` is not implemented; do not send it. The sector size is fixed at 512
bytes. LBAs are zero-based and must be below the card's `sector_count` from
`CARD_INFO` (`0x29`).

`BLOCK_MODE` (`0x53`) flushes and closes an open file when switching from file
mode, writes the target to module EEPROM slot 7 with a bounded wait, rebuilds
the capability frame, completes the operation and reboots the module. If the
EEPROM write fails, the old mode is kept and the operation reports an error.
The host waits for the module to reboot, then re-reads `CAPABILITIES` until
byte 21 equals the requested mode. A command switch is refused while another
operation, stream or buffered RX/TX data is active.

For `RAW_READ_SECTOR`, remember `STATUS.opDone`, wait for it to advance, then
drain exactly 512 bytes through `READ` (`0x23`) while `STATUS.txAvail > 0` or
the state is `TX_READY`. `0x23` never starts a file read in raw mode; it only
drains the staged sector. For `RAW_WRITE_SECTOR`, send the command and the
complete 516-byte payload in one transaction, read `STATUS.opDone` first and
poll until it advances. A short or oversized payload is rejected with
`ERROR`/`INVALID`; wait for completion before sending another raw command.

## 5. Persistence and reboot

The selected mode is stored in module EEPROM and survives reset and power
cycles until another `BLOCK_MODE` (`0x53`) command changes it. Switch back to
file mode (`target = 0`) only after unmounting and syncing any host-mounted
filesystem, or when no host filesystem was mounted. Never switch to file mode
while a host filesystem is mounted.

## 6. Interrupted switching and power loss

The switch is not atomic across the card and the host. If power is lost during
a switch, the mode last successfully committed to EEPROM is what the module
reports after reboot. A card modified through raw mode may hold a
host-created filesystem or partial writes that the module's file API cannot
repair. Recovery steps:

1. Boot the module and read capability byte 21 to confirm its committed mode.
2. Return to file mode with `BLOCK_MODE` (`0x53`) target `0` if needed.
3. Repair or reformat the card from the host; do not assume a switch is
   atomic or that interrupted raw writes left the filesystem consistent.

No stronger guarantee exists beyond the protocol reference.

## 7. Safe examples

Create `sd` for your Python port first, then use the same raw-sector calls.

MicroPython:

```python
import i2c_microsd

sd = i2c_microsd.I2CmicroSD()
sd.begin()
```

CircuitPython:

```python
import busio
import board
from i2c_microsd_module import I2CmicroSD

sd = I2CmicroSD(busio.I2C(board.SCL, board.SDA))
sd.begin()
```

Qwiic Python:

```python
from qwiic_sd_expansion_py import QwiicSDExpansion

sd = QwiicSDExpansion()
sd.begin()
```

Read sector 0 and print its first 16 bytes in hex (read-only):

```python
if sd.capabilities() is None or sd.capabilities().current_storage_mode != 1:
    raise SystemExit("module is not in raw block mode")
sector = sd.raw_read_sector(0)
if sector is None:
    raise SystemExit("raw read failed: %s" % sd.last_error)
print(sector[:16].hex())
```

> **Warning:** The next example overwrites the filesystem and all data at the
> target sector. Use a disposable card, back up anything important, and confirm
> the LBA before running it.

```python
# Replace lba with the sector you intend to overwrite; this destroys data.
lba = 2048
payload = bytes(512)
if not sd.raw_write_sector(lba, payload):
    raise SystemExit("raw write failed: %s" % sd.last_error)
```

Switching modes uses the same method names on the three Python ports that expose
raw block access (`set_block_mode(mode)`): the call returns after the module
reboots and the capability cache is refreshed, or returns `False` on failure.
When the requested mode is already active, `set_block_mode()` is a no-op and
leaves an open file open. The MicroPython, CircuitPython and Qwiic Python
ports also expose `I2CSDBlockDev` as a block-device facade over
`raw_read_sector()` and `raw_write_sector()`. The module itself accepts
direct `BLOCK_MODE`, `RAW_READ_SECTOR` and `RAW_WRITE_SECTOR` frames; always
re-read `CAPABILITIES` byte 21 after a switch before issuing file or raw
calls.

The bench matrix for validating raw mode on physical hardware is in
[the raw block mode safety procedure](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/validation/RAW-MODE-SAFETY.md).

## 8. Warnings

- Raw block mode is destructive by design: it bypasses the filesystem and can
  overwrite partitions, filesystems and backup data.
- Use disposable test media for write examples and back up the card first.
- The module file API and a host-mounted filesystem must never run
  concurrently. Only one side owns the card at a time.
- Do not switch to file mode while a host filesystem is mounted. Unmount and
  sync first.

## 9. Port support

| Port | Raw-sector API | File calls in cached raw mode |
|---|---|---|
| Arduino | Not exposed | Refused locally with `MICROSDEXP_WRONG_MODE` (`11`) |
| CircuitPython | `set_block_mode()`, `raw_read_sector()`, `raw_write_sector()`, `I2CSDBlockDev` | Refused locally with `WRONG_MODE` (`11`) |
| Qwiic Python | `set_block_mode()`, `raw_read_sector()`, `raw_write_sector()`, `I2CSDBlockDev` | Refused locally with `WRONG_MODE` (`11`) |
| MicroPython | `set_block_mode()`, `raw_read_sector()`, `raw_write_sector()`, `I2CSDBlockDev` | Refused locally with `WRONG_MODE` (`11`) |
| ESP-IDF | Not exposed | Refused locally with `MICROSDEXP_WRONG_MODE` (`11`) |
| Zephyr | Not exposed | Refused locally with `ERR_WRONG_MODE` (`11`) |
| ESPHome | Not exposed | Refused locally with `ERR_WRONG_MODE` (`11`) |

The three Python ports can switch modes and read or write sectors. The four
compiled ports expose no raw-sector calls; when the cached capability frame
reports raw mode they refuse file, directory, query, format and positioning
calls locally before any bus traffic.
