# Compatibility matrix

All seven host libraries implement the same wire protocol, revision 2: the same
command set definition, STATUS frame, error codes, path rules and timeout
scaling. They differ in host language, package layout, API naming and exposed
feature surface.

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.

## Feature-by-port matrix

Cells name the public API surface (`Yes`), an absent feature (`No`), or a
feature the port deliberately does not expose (`Not exposed`). The
[capability frame](Protocol-Reference.md#capabilities-0x45) remains the wire
authority for firmware-dependent features.

| Feature | Arduino | CircuitPython | Qwiic Python | MicroPython | ESP-IDF | Zephyr | ESPHome |
|---|---|---|---|---|---|---|---|
| File/dir/query | Yes | Yes | Yes | Yes | Yes | Yes | Yes |
| Positioning (SEEK/TELL/OPEN_RDWR/FILE_SIZE64) | Yes | Yes | Yes | Yes | Yes | Yes | Yes |
| Async submit/poll | Yes | Yes | Yes | Yes | Yes | Yes | Yes |
| VFS facade | No | Yes | Yes | Yes | No | No | No |
| Raw block access | Not exposed | Yes | Yes | Yes | Not exposed | Not exposed | Not exposed |
| Directory listing | Yes | Yes | Yes | Yes | Yes | Yes | No |
| Bit-bang/NeoPixel | Yes | Yes | Yes | Yes | Yes | Yes | No |
| Capability discovery | Yes | Yes | Yes | Yes | Yes | Yes | Yes |
| Hardware-tested | [Arduino](validation-evidence.md#arduino) | [CircuitPython](validation-evidence.md#circuitpython) | [Qwiic Python](validation-evidence.md#qwiic-python) | [MicroPython](validation-evidence.md#micropython) | [ESP-IDF](validation-evidence.md#esp-idf) | [Zephyr](validation-evidence.md#zephyr) | [ESPHome](validation-evidence.md#esphome) |

`Async submit/poll` means the public API lets the application submit an
operation and poll its completion without blocking; it does not require a token
object. Six ports expose caller-polled tokens or handles; ESPHome exposes one
queued job at a time (`submit_*()` with `operation_state()` / `operation_busy()`)
advanced by `loop()`.

Labels: **Hardware tested** means a dated physical run exists at the stated
version; **Mock tested** and **Build/compile checked** are automated checks and
never imply hardware testing; **Procedure pending** means no dated result exists
 yet; **Not exposed** means the port does not expose the feature. See the
[validation evidence index](validation-evidence.md) for the dated rows and
anchors. [The hardware test record template](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/validation/HARDWARE-TEST-LOG.md)
is a **record template, not evidence**.

The raw block access row above records the feature surface. The raw-mode guard
(refusal of file commands while raw mode is active) is **Hardware tested** on
CircuitPython 1.0.31, Qwiic Python 1.0.33 and MicroPython 1.0.23; the
MicroPython 1.0.24 raw-mode runs on 22–23 December 2026 also passed. The
raw-sector data path and recovery are **Hardware tested, partial** at those
versions: guards, sector read/write verification, invalid LBAs, block-device
I/O and format recovery passed. On 23 December 2026, a MicroPython 1.0.24
manual bench also passed the raw power-cut mode-switch and block-write rows,
plus file-mode power-cut and card-removal tests (14 PASS / 0 FAIL; see the
[bench summary](bench.md#manual-power-cut-and-card-removal-bench--23-december-2026)).
CircuitPython and Qwiic Python manual power-cut rows remain pending, and the
MicroPython 1 GB card run still fails the last-sector read/verify. See the
[raw block mode safety procedure](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/validation/RAW-MODE-SAFETY.md)
for the dated rows. The [VFS facade contract](vfs-facade.md) documents the shared support table and
exception mapping for CircuitPython, Qwiic Python and MicroPython. ESPHome
exposes file and query helpers but no directory listing; use `file_exists()`
per path instead of listing.

## Call semantics and data integrity

The [protocol reference §3](Protocol-Reference.md#3-status-frame-the-heartbeat-of-every-operation)
defines when an operation completes. The table maps those rules to each port's
public API; exact names, timeout budgets and error codes live in the linked API
pages.

| Port | Direct file calls | Non-blocking submit/poll | Completion / error rule |
|---|---|---|---|
| Arduino | Blocking calls wait for `STATUS` completion; one-shot helpers open, write, commit and close | `begin*()` + `pollOp()`, `writeNow()` / `readNow()` | `pollOp()` returns `MicroSDExpOpStatus`; failed `STATUS` read returns `IoError` and leaves the token pending; finished token latched; `lastError()` |
| CircuitPython | Blocking calls poll `STATUS` until completion or timeout; failures return `False`/`None`/`0` and set `last_error` | `AsyncOp`, `begin_*()`, `poll_op()`, `write_now()`, `read_now()`, `committed_bytes()` | `ASYNC_BUSY` (-1), `ASYNC_OK` (0), module error code, or `ASYNC_IOERR` (-2) with token pending; finished token latched; VFS raises `OSError` |
| Qwiic Python | Blocking calls poll `STATUS` in a sleep loop; failures return `False`/`None` and set `last_error` | `AsyncOp`, `begin_*()`, `poll_op()`, `write_now()`, `read_now()`, `committed_bytes()` | `ASYNC_BUSY` (-1), `ASYNC_OK` (0), module error code, or `ASYNC_IOERR` (-2) with token pending; finished token latched; VFS raises `OSError` |
| MicroPython | Blocking calls poll `STATUS` in a sleep loop; failures return `False`/`None` and set `last_error` | `AsyncOp`, `begin_*()`, `poll_op()`, `write_now()`, `read_now()`, `committed_bytes()`, `committed_bytes_checked()` | `ASYNC_BUSY` (-1), `ASYNC_OK` (0), module error code, or `ASYNC_IOERR` (-2) with token pending; finished token latched; VFS raises `OSError` |
| ESP-IDF | Blocking `open*`, `write`, `read`, `sync`, `close` poll `STATUS` until completion or timeout | `beginOpen*`/`beginClose`/`beginFormat`/`beginQuery`, `pollOp`, `writeNow`, `readNow`, `committedBytes` | `MICROSDEXP_ASYNC_BUSY` (-1), `MICROSDEXP_ASYNC_OK` (0), module error 1..6, or `MICROSDEXP_ASYNC_IOERR` (-2) with token pending; finished token latched |
| Zephyr | Blocking `microsdexp_*` calls poll `STATUS` and block the calling thread | With `CONFIG_MICROSDEXP_ASYNC=y`: `microsdexp_begin_*()`, `microsdexp_poll_op()`, `microsdexp_write_now()`, `microsdexp_read_now()` | `MICROSDEXP_ASYNC_BUSY` (-1), `MICROSDEXP_ASYNC_OK` (0), module error 1..6, or `MICROSDEXP_ASYNC_IOERR` (-2) with token pending; finished token latched |
| ESPHome | Component polls state on `update_interval`; lambda helpers block with fixed 15 s / 30 s / 300 s budgets | Queued API: `submit_write_file()`, `submit_append_file()`, `submit_read_file()`, `submit_format_card()`, `operation_busy()`, `operation_state()`, `cancel_operation()`; `loop()` advances one I²C transaction per call (the call that finds the module chains its probe, banner and capabilities reads) | Submit returns `bool` and refuses a concurrent job with `ERR_INVALID`; `operation_state()` is `IDLE`/`RUNNING`/`DONE`/`ERROR`/`CANCEL_PENDING`/`CANCELLED`/`DETACHED`; `operation_busy()` includes cleanup and detach; `cancel_operation()` is cooperative host cleanup with honest `CANCELLED`/`CANCEL_PENDING`/`DETACHED`, byte count, `remote_started` and `durability`; a detached job recovers to `IDLE` through a housekeeping re-close while the module answers; queued failures, cancellations and detach log state and error, and the detach warning names the close retry and `reboot()` remedy; failed jobs latch `ERROR` and clear busy; `last_error()` holds the module/bus code and clears on a clean completion, detached recovery, or a rediscovery or `reboot()` that resets a busy job; three consecutive failed status polls mark entities unavailable and later polls rediscover the module to restore them; absent-module discovery probes one candidate address per `loop()` call; entities publish state |

Port API pages:
[Arduino](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/ports/Arduino/README.md#non-blocking-api-arduino),
[CircuitPython](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/ports/CircuitPython/README.md#non-blocking-api),
[Qwiic Python](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/ports/qwiic_Py/README.md#non-blocking-api),
[MicroPython](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/ports/MicroPython/README.md#non-blocking-writes),
[ESP-IDF](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/ports/ESP-IDF/README.md#non-blocking-api-esp-idf),
[Zephyr](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/ports/Zephyr/README.md#non-blocking-api),
[ESPHome](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/ports/ESPHome/docs/api.md).

`sync()` and `close()` are committed-data barriers: they return after the module
reports the committed byte count (and, for `close()`, after `CLOSE_FLUSH` closes
the file), so a clean restart sees the data. They are not a power-failure
transaction guarantee: the SD card may still be finishing internal flash work,
and power loss during a directory or FAT metadata update can damage the
filesystem and may require filesystem repair or a reformat. Append mode commits
each chunk independently, so an interrupted multi-chunk append or streaming
write leaves a committed prefix, not an all-or-nothing write. The protocol
defines no automatic repair; use a staged, checksummed file for all-or-nothing
updates. See [durability and interrupted operations](Protocol-Reference.md#durability-and-interrupted-operations)
and [protocol conformance](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/protocol/conformance.md).

**Query and sync contract.** `STATUS.result` is both the query latch and the
write-commit counter in revision 2. While a writable streaming file session is
open (opened for write or read/write, not append, not read-only, and not an
active read-only stream), the host libraries refuse `FILE_SIZE`, `FILE_SIZE64`,
`FILE_EXISTS` and `IS_DIRECTORY` locally with `INVALID` and no I²C traffic, so a
query cannot replace the commit counter that `sync()` watches. Read-only and
append handles may query. With zero bytes written in the current streaming
write session and an error already latched, `sync()` returns `True` without
polling and preserves that error; `close()` still performs the close barrier.
While an asynchronous operation is pending, `sync()` refuses locally with
`INVALID`. ESPHome exposes `file_exists`, `file_size` and `file_size64` (no
`is_directory` or public `sync()`); the same query guard applies, and its close
barrier remains the commit barrier. Protocol revision `2` and the wire layout are
unchanged.

## Automated test coverage

Automated checks differ by port and do not imply hardware testing:

| Port | Automated checks in CI (Mock tested / Build/compile checked) |
|---|---|
| Arduino | Mock tested: 30 full host stub tests covering all 23 shared conformance scenarios plus 1 Tiny test. Build/compile checked: three PlatformIO compile flavours. |
| CircuitPython | Mock tested: mock driver suite and all 23 shared conformance scenarios. |
| Qwiic Python | Mock tested: mock driver unittest suite and all 23 shared conformance scenarios. |
| MicroPython | Mock tested: mock driver suite and all 23 shared conformance scenarios. |
| ESP-IDF | Mock tested: 39 host stub tests covering all 23 shared conformance scenarios plus transport errors, frames, recovery, instances and capability gates. Build/compile checked: basic example build. |
| Zephyr | Mock tested: 40 host stub tests covering all 23 shared conformance scenarios plus transport errors, frames, polling, recovery, instances, capability gates, metadata guard and zero-write sync. Build/compile checked: quickstart build. |
| ESPHome | Build/compile checked: `esphome config` on all examples and test configs and quickstart compile. Mock tested: 53 host stub tests covering all 23 shared conformance scenarios plus cancellation cleanup, detach recovery, unavailable-on-loss, non-blocking absent-module discovery and failure paths. |

Hardware behaviour and timing remain pending until recorded in the validation
records; see [protocol/conformance.md](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/protocol/conformance.md) for the
per-scenario validation matrix.

## Baseline and optional capabilities

The protocol has a mandatory revision-2 baseline and optional
firmware-dependent capabilities. See [baseline requirements versus optional
capabilities](Protocol-Reference.md#baseline-requirements-versus-optional-capabilities)
for the normative lists and fallback rules. A capability bit that is clear, or
a missing or malformed capability frame, is never treated as an optional
feature; the host either refuses locally with `UNSUPPORTED` or uses the
documented baseline path.

| Library | Language | Version | Install through |
|---|---|---|---|
| Arduino | C++ | 0.1.77 | Arduino Library Manager |
| CircuitPython | Python | 1.0.32 | [PyPI](https://pypi.org/project/i2c-microsd-expansion-circuitpython/) |
| Qwiic Python | Python | 1.0.34 | [PyPI](https://pypi.org/project/qwiic-sd-expansion-py/) |
| MicroPython | Python | 1.0.25 | Python package |
| ESP-IDF | C++ | 0.1.19 | ESP Component Registry |
| Zephyr | C | 1.0.17 | Zephyr module |
| ESPHome | C++ | 0.1.16 | ESPHome external component |

## Protocol

| Property | Value |
|---|---|
| Wire protocol revision | 2 |
| Default address | `0x6E` (7-bit) |
| Address range | `0x6A`–`0x6F` |
| Bus speeds | 100 kHz, 400 kHz, 1 MHz |
| Logic | 3.3 V, 5 V tolerant bus |

The module and every library share the same protocol definition: command set,
STATUS frame, error codes, path rules and timeout scaling. Each library exposes
the feature tier listed above. See the
[protocol reference](Protocol-Reference.md).

## Filesystems

The module reads and writes FAT12, FAT16, FAT32 and exFAT; `CARD_INFO.fat_type`
reports `64` for exFAT. `FORMAT` mode `0` selects FAT16/FAT32 on cards up to
32 GiB and exFAT above 32 GiB; mode `1` forces FAT; mode `2` forces exFAT.
Mode `2` needs firmware with the exFAT capability bit (bitmap B bit 8) and a
card of at least 512 MiB. All format modes destroy the card contents.

## Capability bits

Capability bit numbers on this page and in the protocol reference are wire bit
numbers: bitmap A bit N is `1 << N` in `features_a`, and bitmap B bit N is
`1 << N` in `features_b`. The C++ ports (Arduino, ESP-IDF) expose typed
`CapABit` and `CapBBit` enumerations with `supportsA()` and `supportsB()`; the
Zephyr and Python ports expose `supports_a`/`supports_b` helpers with the same
wire numbering. The legacy `supports()` mask mapping (shared by Arduino,
ESP-IDF, Zephyr, CircuitPython, MicroPython and Qwiic Python) is stated once in
the [protocol reference](Protocol-Reference.md#capabilities-0x45). Arduino,
ESP-IDF and Zephyr keep legacy shifted `MICROSDEXP_CAPB_*` masks for
`supports()`, while the Python `MICROSDEXP_CAPB_*` constants are wire masks
for `features_b`.

## Expansion-pin capabilities

The `CAPABILITIES` frame (`0x45`) reports `pin_name_scheme` in byte `23` and six
`pin_valid_modes[]` bytes in offsets `24`–`29`, in `PIN_MODE_READ` wire order.
The six-pin layout is the only supported layout: `pin_name_scheme` is always `1`
and the slot names are PA5, PA6, PA7, PA0, PA1, PA4. Any other scheme value is
normalized to `1`. Each mode byte is a bitmask of modes `0`–`4` (digital output,
PWM output, digital input, input pull-up, analog input).

A six-pin board advertises masks `1F 1D 1D 0D 0F 1F`: PA5 and PA4 accept all
modes; PA6 and PA7 accept digital and analog input but no PWM; PA0 is digital
only; PA1 accepts digital and PWM. Non-zero masks are authoritative for all six
slots regardless of `expansion_pin_count`; a conforming module writes `0x00`
above its own count, hosts keep the advertised masks, and any scheme byte other
than `1` is normalized to `1`. Firmware that leaves bytes `23`–`29` zero (pre-extension frames,
including v19.9.50) uses the six-pin masks when `expansion_pin_count` is 6 and
reports every slot absent for any other count. With no valid capability frame,
hosts use scheme `1` and mask `1F` for every slot: every pin ID accepts modes
`0`–`4` locally, and the module remains the authority. Host libraries validate
pin modes against these masks before sending a command.

## Electrical

| Domain | Limits |
|---|---|
| Board input supply | 3.3 V **or** 5 V, one supply only; an on-board 3.3 V regulator powers the controller and card |
| I²C bus (SDA/SCL) | Bidirectional level translator with the external side referenced to the board input supply and the controller side at 3.3 V: accepts 3.3 V or 5 V host bus logic |
| Expansion pins (PA0, PA1, PA4, PA5, PA6, PA7) | Direct 3.3 V controller pins: 3.3 V logic, **not 5 V tolerant**; absolute maximum VDD + 0.3 V (3.6 V with the 3.3 V rail) |
| Pull-ups | 3.3 kΩ fitted on the module; cut CT1/CT2 to remove them when the host already supplies pull-ups |

Never apply 5 V to an expansion pin. A 5 V WS2812B/NeoPixel data input needs a
level shifter. The I²C bus tolerance does not extend to the expansion pins.

## File positioning

Firmware that sets capability bit A2 (`SEEK`) supports `SEEK` (`0x3C`),
`OPEN_RDWR` (`0x3E`) and `FILE_SIZE64` (`0x3F`); bit A3 (`TELL`) reports `TELL`
(`0x3D`). Hosts check these bits before using the positioning API; calls return
`UNSUPPORTED` when they are clear, and an application can fall back to close
and reopen. `SEEK` and `TELL` move and report the
cursor of the open file, `OPEN_RDWR` opens an existing file read/write without
truncating it, and `FILE_SIZE64` returns the 64-bit file size. The capability
frame layout and protocol revision are unchanged (revision 2).

## Raw block mode

See the [raw block mode guide](raw-block-mode.md) for commands, persistence,
recovery, warnings and examples. The module reports the active storage mode in `CAPABILITIES` byte 21: `0` = file
mode, `1` = raw block mode. Firmware that sets capability bits A20
(`RAW_READ_SECTOR`, `0x50`), A21 (`RAW_WRITE_SECTOR`, `0x51`), A23
(`BLOCK_MODE`, `0x53`) and B4 (`BLOCK_MODE_PERSIST`) can switch modes with
`BLOCK_MODE`; the choice persists in module EEPROM across power cycles, and
the module reboots and rebuilds the capability frame. Raw mode exposes fixed
512-byte sectors and bypasses the filesystem; file commands are refused while
it is active. The MicroPython, CircuitPython and Qwiic Python libraries expose
it through `set_block_mode()` / `raw_read_sector()` / `raw_write_sector()` and
`I2CSDBlockDev`. While raw mode is active the module file API is disabled
(`WRONG_MODE`) and the host owns the card; only one side owns the filesystem at
a time. The Arduino, ESP-IDF, Zephyr and ESPHome ports have no raw-sector calls;
instead, when the cached capability frame reports raw mode they refuse every
file, directory, query, format and positioning call locally (error code `11`,
`MICROSDEXP_WRONG_MODE` / `ERR_WRONG_MODE`) before any bus traffic. A frame
that is absent (older firmware) keeps their old behaviour. Never use the module file API and a host-mounted filesystem
concurrently. A host must re-read capability byte 21 after a switch and restore
file mode (`set_block_mode(0)`) only after unmounting and syncing any host
filesystem, or when none was mounted. Do not switch while a host filesystem is
mounted.

## File names

Paths are FAT names: `/` separates components, an entry can carry an 8.3 short
name and a long name at once, and a component is limited to the module's reported
`max_name_bytes` counted in bytes (protocol reference §9.1–§9.2). Leading `/`
is optional, a trailing `/` marks a directory, and `/` alone is the root path.
Hosts reject empty or overlong paths before bus traffic and send all other bytes
unchanged; see the path contract in [§9.1](Protocol-Reference.md#91-syntax).

The module's FAT layer is byte-ASCII, so host and module do not agree on the full
character set while `UTF8_NAMES` (bitmap B bit 6) is clear — which is the case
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
intended carrier — so test bitmap B bit 6 (`supportsB(CapBBit::UTF8_NAMES)` or
`supports_b(1 << 6)`) instead of assuming it from the
module model.

## Root directory limit

On a FAT16 volume, the root directory is a fixed-size table of 512 slots. One
object uses one slot for its 8.3 name, plus one slot for each 13 characters of
its long name. So a FAT16 root fills at 512 short-named objects, but at 128
objects whose names are 36 characters long. FAT32 and exFAT root directories
are cluster chains and do not have this fixed ceiling.

| Root objects created before the failure | Name length | Slots per object | Result of the next create |
|---|---|---|---|
| 512 | 12 characters (`ABCD1234.TXT`) | 1 | `open failed(2)` |
| 128 | 36 characters (`RootFill_0128_IS0Q6S0R_benchmark.txt`) | 4 | `open failed(2)` |

When the table is full, a new object in the root is refused: `OPEN` answers
`ERR_OPEN` (STATUS `error` = 2, shown as `open failed`). Nothing else breaks.
Files already in the root still open for read, and a new file in a subdirectory
is created normally, because a subdirectory grows with its cluster chain.

Measured on a FAT16 card (1.88 GiB, firmware v18.12.86, formatted by the
module) after a fresh format, one file at a time through open, write and close.
Both limits held on three retries, so they are a ceiling and not a busy-window
glitch.

Two consequences for a test harness on FAT16: give each run its own subdirectory
when it creates many files, and do not trust the free-space report as a fit test
— it counts clusters, and clusters stay free while the root is full.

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

The protocol is shared; the host API names and feature tiers are native to each
ecosystem. For example, Python libraries use Python naming, the Arduino library
follows Arduino C++ conventions, and ESP-IDF, Zephyr and ESPHome follow their
framework conventions. The feature-tier table above lists which surfaces each
library exposes; the guard and ownership rules for raw mode are described under
Raw block mode.

## Versioning

Libraries are versioned independently. A newer CircuitPython release does not
imply that the Arduino or Zephyr library has changed. Install the current version
for your host from its package channel.

A host library release states the protocol revision it targets. A protocol change
that adds commands without changing existing behaviour keeps the current revision
until a library opts in; a breaking wire change increments the revision and
requires every library to be updated before the next coordinated release.


## Ownership and concurrency

One active host controller per module/address; one active file session and one async operation per module; multiple instances may control modules at different addresses on one shared I²C bus; the library supplies no shared-bus lock across instances, so the application serializes bus access, never calls from an ISR, and is not reentrant. See the [ownership and concurrency contract](concurrency-and-ownership.md) for the per-port matrix.
