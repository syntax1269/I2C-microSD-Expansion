# Compatibility matrix

All seven host libraries implement the same wire protocol, revision 2. They differ
only in host language, package layout and API naming.

| Library | Language | Version | Install through |
|---|---|---|---|
| Arduino | C++ | 0.1.63 | Arduino Library Manager |
| CircuitPython | Python | 1.0.21 | [PyPI](https://pypi.org/project/i2c-microsd-expansion-circuitpython/) |
| Qwiic Python | Python | 1.0.22 | [PyPI](https://pypi.org/project/qwiic-sd-expansion-py/) |
| MicroPython | Python | 1.0.9 | Python package |
| ESP-IDF | C++ | 0.1.5 | ESP Component Registry |
| Zephyr | C | 1.0.5 | Zephyr module |
| ESPHome | C++ | 0.1.2 | ESPHome external component |

## Protocol

| Property | Value |
|---|---|
| Wire protocol revision | 2 |
| Default address | `0x6E` (7-bit) |
| Address range | `0x6A`–`0x6F` |
| Bus speeds | 100 kHz, 400 kHz, 1 MHz |
| Logic | 3.3 V, 5 V tolerant bus |

The module and every library use the same command set, STATUS frame, error codes,
path rules and timeout scaling. See the
[protocol reference](Protocol-Reference.md).

## File names

Paths are FAT names: `/` separates components, an entry can carry an 8.3 short
name and a long name at once, and a component is limited to the module's reported
`max_name_bytes` (protocol reference §9.1–§9.2).

The module's FAT layer is byte-ASCII, so host and module do not agree on the full
character set while `UTF8_NAMES` (bitmap B, bit 22) is clear — which is the case
for every firmware shipping today, v18.12.81 and v19.9.2 included. (Frames from
v18.12.80 and earlier *set* the bit while refusing the path; that defect is fixed
in v18.12.81 and later, so never infer UTF-8 support from an older frame:

| Situation | Behaviour |
|---|---|
| ASCII path, 8.3 or long | works |
| Path containing a byte ≥ 0x80 | the host puts the bytes on the wire unchanged; the module answers `OPEN` → `ERR_OPEN` |
| Listing an entry that contains such a character | `LIST_DIR` renders the character as `?` |

The libraries never transliterate: they send the bytes exactly as given and report
the refusal as a failed open (`OPEN_FAIL` or the port's equivalent). Two
consequences: names the module creates are always ASCII, and a card written by a
phone or a desktop can hold entries the module cannot open until the firmware
sets the bit. The bit is reserved for that change — the module firmware is the
intended carrier — so test it with `supports()` instead of assuming it from the
module model.

## Root directory limit

The module formats and mounts the card as FAT16. A FAT16 root directory is a
fixed-size table of 512 slots. One object uses one slot for its 8.3 name, plus
one slot for each 13 characters of its long name. So the root fills at 512
short-named objects, but at 128 objects whose names are 36 characters long.

| Root objects created before the failure | Name length | Slots per object | Result of the next create |
|---|---|---|---|
| 512 | 12 characters (`ABCD1234.TXT`) | 1 | `open failed(2)` |
| 128 | 36 characters (`RootFill_0128_IS0Q6S0R_benchmark.txt`) | 4 | `open failed(2)` |

When the table is full, a new object in the root is refused: `OPEN` answers
`ERR_OPEN` (STATUS `error` = 2, shown as `open failed`). Nothing else breaks.
Files already in the root still open for read, and a new file in a subdirectory
is created normally, because a subdirectory grows with its cluster chain.

Measured on the bench harness (ESP32-S3, 1.88 GiB FAT16 card, firmware
v18.12.86) after a fresh `aformat`, one file at a time through `aopen`,
`awrite` and `aclose`. Both limits held on three retries, so they are a ceiling
and not a busy-window glitch.

Two consequences for a test harness: give each run its own subdirectory when it
creates many files, and do not trust the free-space report as a fit test — it
counts clusters, and clusters stay free while the root is full.

## Identification versus capability frame

Two answers, two sources, and they are not interchangeable:

| Question | Source | Why |
|---|---|---|
| Which firmware is this? | the `VERSION` (`0x0F`) banner | the frame's firmware triplet was hand-maintained before v18.12.81 / v19.9.2 and could be stale (v18.12.80 reported `18.12.61`) |
| What can it do? | the `CAPABILITIES` (`0x45`) frame | the banner is free text; the frame is the wire contract |

A host that needs both reads both. Reserved bits may be set by a future (or
buggy older) firmware, so test the capability you need rather than the absence
of one you do not understand, and never make a capability bit a hard
requirement for a command that the baseline protocol already defines.

## API naming

The protocol is shared; the host API names are native to each language. For
example, Python libraries use Python naming while the Arduino library follows
Arduino C++ conventions. The capability set and wire behaviour are the same.

## Versioning

Libraries are versioned independently. A newer CircuitPython release does not
imply that the Arduino or Zephyr library has changed. Install the current version
for your host from its package channel.

A host library release states the protocol revision it targets. A protocol change
that adds commands without changing existing behaviour keeps the current revision
until a library opts in; a breaking wire change increments the revision and
requires every library to be updated before the next coordinated release.
