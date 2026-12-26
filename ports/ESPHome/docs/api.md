# Lambda API

Every call below is a member of the hub, so from YAML it is
`id(microsd).<call>(...)`. The component never allocates, so the buffers are
yours.

**BLOCKING — avoid in frequent lambdas/loop:** every file, handle, housekeeping,
pin and information helper outside the queued API section waits on the bus and
can hold the ESPHome loop for up to 15 s (operation), 30 s (commit) or 300 s
(format). Prefer the queued non-blocking operations for work started from a
lambda or `loop()`.

## Files

| Call | Returns | Notes |
|---|---|---|
| `write_file(path, data, len)` | `bool` | Create or truncate, write in blocks sized by the module's reported limit, flush and close |
| `append_file(path, data, len)` | `bool` | Append in blocks; each block is one append-and-close on the module |
| `read_file(path, buffer, capacity, &read_len)` | `bool` | Open, stream until end of file, close; `read_len` is the byte count written into `buffer`. A smaller `capacity` stops the read early and still closes the file |
| `file_exists(path, &exists)` | `bool` | `false` means the query failed, not "the file is missing" |
| `file_size(path, &size)` | `bool` | Byte size in `size` (32-bit, deprecated; use `file_size64`) |
| `file_size64(path, &size)` | `bool` | 64-bit byte size in `size`; `0` for a missing file |
| `remove_file(path)` | `bool` | Delete a file |
| `make_dir(path)` | `bool` | Create one directory level |
| `remove_dir(path)` | `bool` | Remove an empty directory |

A path is a NUL-terminated ASCII string. The component rejects an empty path and
one longer than the module's reported `max_path` (259 bytes on current
firmware) before any bus traffic. The module matches 8.3 names
case-insensitively and long names as stored, so reuse the spelling that created
the entry.

## File handles and seeking

Firmware v19.12+ adds offset-based file access (`SEEK 0x3C`, `TELL 0x3D`,
`OPEN_RDWR 0x3E`, `FILE_SIZE64 0x3F`; capability bitmap A bits 2 and 3). When a
valid capability frame clears those bits, the gated calls refuse locally with
`ERR_UNSUPPORTED` (10) and send no bus traffic. One file is open at a time;
opening or closing through these calls closes any handle that is already open,
and a one-shot call (`write_file`, `append_file`, `read_file`) closes an open
handle first. Directory, remove and format calls refuse locally with
`ERR_INVALID` while a file handle is open. While a queued operation is busy
(`operation_busy()` is true for `RUNNING`, `CANCEL_PENDING` or `DETACHED`), the
blocking helpers refuse locally with `ERR_INVALID` and send no transaction.

| Call | Returns | Notes |
|---|---|---|
| `open_write(path)` | `bool` | Create or truncate; cursor 0 |
| `open_read(path)` | `bool` | Read-only; the first `read()` starts the stream, so `seek()` can run first |
| `open_read_write(path)` | `bool` | Open without truncating (a missing file is created); the same path restores the saved cursor clamped to the file size, another path starts at 0 |
| `write(data, len)` | `bool` | Write at the cursor; call `close()` to flush and commit |
| `read(buffer, capacity, &read_len)` | `bool` | Read up to `capacity` bytes at the cursor; `read_len` is the byte count. A full buffer keeps the stream open for the next call; EOF returns `true` with 0 new bytes |
| `seek(offset, origin)` | `bool` | Origin `0` only. A closed handle gives `ERR_NO_FILE`; a non-zero origin fails locally with `ERR_INVALID`; refused seeks carry the module's error (`ERR_INVALID` for an append handle, a write past EOF or an active read stream). A read handle may seek past EOF and then reads 0 bytes |
| `tell(&cursor)` | `bool` | Always queries the module: 64-bit cursor, including bytes prefetched for a read |
| `position()` | `uint64_t` | Cached cursor; refreshed with `TELL` when invalid or after 5 s idle |
| `close()` | `bool` | Flush and close; the cursor stays for a same-path `open_read_write()`. Repeated calls on a closed handle return `true` without traffic |

Example:

```yaml
lambda: |-
  uint8_t block[64];
  size_t got = 0;
  if (id(microsd).open_read("data.bin") && id(microsd).seek(1024)) {
    if (id(microsd).read(block, sizeof(block), &got)) {
      // block[0..got) is the data at offset 1024
    }
  }
  id(microsd).close();
```

The cursor belongs to the module: it advances by bytes written and by read
prefetch, so `tell()` can be ahead of the bytes already drained. `file_size()`
remains the deprecated 32-bit query; `file_size64()` reads the full 64-bit size.

## Queued non-blocking operations

These calls copy their arguments into fixed buffers and return at once. The
component performs at most one I²C transaction per `loop()` call (the call that
finds the module chains its probe, banner and capabilities reads); `update()`
only requests a refresh and never calls storage. One operation runs at a time:
a second submit while `operation_busy()` is true returns `false` with
`last_error() == ERR_INVALID` (5) and leaves the running job unchanged.
Payloads are capped at `kQueuedPayloadBytes` (1024 bytes); a larger write or
read request is refused with `ERR_OVERFLOW` (6).

| Call | Returns | Notes |
|---|---|---|
| `submit_write_file(path, data, len)` | `bool` | Queue create/truncate, write in blocks, commit and close |
| `submit_append_file(path, data, len)` | `bool` | Queue chunked append-and-close operations |
| `submit_read_file(path, max_len)` | `bool` | Queue open, bounded read into `operation_data()`, close; `max_len` ≤ 1024 |
| `submit_format_card(mode)` | `bool` | **Destructive.** Queue format with the 300 s budget |
| `operation_busy()` · `operation_state()` | `bool` · `OperationState` | `OperationState` is `IDLE`, `RUNNING`, `DONE`, `ERROR`, `CANCEL_PENDING`, `CANCELLED` or `DETACHED`. `operation_busy()` is true for `RUNNING`, `CANCEL_PENDING` and `DETACHED` |
| `last_operation()` | `const OperationResult &` | `kind` (`NONE`, `WRITE_FILE`, `APPEND_FILE`, `READ_FILE`, `FORMAT_CARD`), `state`, `error`, `bytes`, `overflow`, `remote_started`, `durability` (`NOT_APPLICABLE`, `KNOWN`, `UNKNOWN`) |
| `operation_data()` · `operation_data_size()` | `const uint8_t *` · `size_t` | Captured read bytes (or the copied job payload) and byte count |
| `cancel_operation()` | `void` | Cooperative host cleanup, not a remote abort. Check `operation_state()` for the outcome; see the cancellation contract below |

`append_file()` sets the filename before every appended chunk, so a failed
call cannot reuse another path. The job copies at most 1024 bytes, so a longer
write never partially queues. `operation_state()` becomes `DONE` when the module reports the committed bytes
(or the read closes cleanly) and `ERROR` on a bus NACK, timeout, card error or
format timeout. Protocol STATUS errors are passed through in `last_error()`
(`ERR_QUEUE`, `ERR_OVERFLOW`, and so on); bus NACKs, operation/format timeouts
and short commits map to `ERR_CARD` (3); invalid arguments and a busy job map
to `ERR_INVALID` (5). The legacy blocking helpers below remain available for
short occasional calls, with the blocking budgets stated at the top.

### Cancellation contract

`cancel_operation()` keeps its `void` signature; read `operation_state()` and
`last_operation()` for the outcome. Cancellation is cooperative host cleanup,
not a remote abort, and the protocol has no remote cancel command.

* Before any mutating command is sent (`remote_started == false`), cancellation
  is immediate: state becomes `CANCELLED` with `bytes == 0`,
  `durability == NOT_APPLICABLE`, `error == ERR_NONE` and no bus traffic.
* After append chunks have completed, cancellation between chunks is immediate:
  `CANCELLED` with `bytes` equal to the committed prefix,
  `durability == KNOWN`, `error == ERR_NONE` and no bus traffic.
* Otherwise for a write or read, state becomes `CANCEL_PENDING`. The job stops
  new chunks or reads, waits for the in-flight command to settle, sends
  `CLOSE_FLUSH` for the module file session and waits for close completion
  before releasing ownership. Write cancellation reports the module-reported
  committed delta on close with `durability == KNOWN`; read cancellation reports
  the drained byte count with `durability == NOT_APPLICABLE`. A new submit and
  blocking helpers stay refused with `ERR_INVALID` while cleanup is pending.
* Append in flight stays `CANCEL_PENDING` until that chunk settles. A completed
  chunk is counted and finishes `CANCELLED` with `durability == KNOWN`; a module
  error finishes `CANCELLED` with that error, the prior confirmed bytes and
  `durability == UNKNOWN`.
* `FORMAT_CARD` cannot be cancelled once `FORMAT` is sent: `cancel_operation()`
  leaves the job `RUNNING` and it completes normally. Before `FORMAT` is sent,
  cancellation is immediate `CANCELLED`.
* Bus or status failure during cleanup, a failed close, or a cleanup timeout
  enters `DETACHED` with `error` set, `durability == UNKNOWN` and `bytes` at
  the last known transferred or committed count. `DETACHED` is busy and blocks
  submits and blocking helpers with `ERR_INVALID`. The component reconciles on
  its own: on the next update poll whose `STATUS` is not busy, it sends one
  `CLOSE_FLUSH` with a fresh baseline and clears the job to `IDLE` when the
  close completes; a failed or timed-out close attempt stays `DETACHED` and
  retries on the next poll. `reboot()` or successful rediscovery also clears
  the job to `IDLE`.
* `CANCELLED` and `DETACHED` are distinct from `IDLE`; the operation kind,
  error, byte count, `remote_started` and `durability` are preserved. Repeated
  calls after cancellation or detach are no-ops with no bus traffic.

Three consecutive failed housekeeping `STATUS` polls mark the module
unavailable and publish `NaN` to every numeric sensor, `"unknown"` to every
text sensor and `false` to `card_present`. Later polls keep discovering the
module, probing one candidate address per `loop()` call so a missing module
does not block the loop; when it answers again, the banner and features are
republished at discovery and the card sensors refresh on the next housekeeping
cycle. The
regular blocking helpers are labelled **BLOCKING — avoid
in frequent lambdas/loop**; the queued API is the loop-safe path.

The metadata queries `file_exists()`, `file_size()` and `file_size64()` refuse
locally with `ERR_INVALID` and no bus traffic while a writable streaming handle
is open, so they cannot disturb the commit counter. Read-only handles may query.

## Housekeeping

All calls in this section are **BLOCKING — avoid in frequent lambdas/loop**.

| Call | Returns | Notes |
|---|---|---|
| `set_clock(year, month, day, hour, minute, second)` | `bool` | FAT timestamps for new files; months `1`–`12`, year `2000`–`2255` |
| `read_clock(&year, &month, &day, &hour, &minute, &second)` | `bool` | Any pointer may be `nullptr` |
| `sync_clock_from_time()` | `bool` | Sets the module clock from the configured `time` source |
| `reboot()` | `bool` | Restarts the module; it stops answering for a moment |
| `save_config()` | `bool` | Persists pin modes and the I²C address to EEPROM |
| `change_address(new_address)` | `bool` | Moves the module to `0x6A`–`0x6F`, follows it there and saves the address. Discovery finds it at the new address on the next boot |
| `format_card(mode)` | `bool` | **Destructive.** `0` = auto (FAT16/FAT32 up to 32 GiB, exFAT above), `1` = force FAT, `2` = force exFAT. Up to 300 s |

`format_card(2)` requires exFAT support (CAPABILITIES bitmap B bit 8) and a card
of at least 512 MiB; older firmware rejects it. Every format mode erases the
card.

## Expansion pins

| Call | Returns | Notes |
|---|---|---|
| `set_pin_mode(pin, mode)` | `bool` | Modes: `0` digital output, `1` PWM, `2` digital input, `3` input with pull-up, `4` analog input. The mode must be in the pin's valid mode mask |
| `write_pin(pin, level)` | `bool` | Digital level on a present pin configured as output |
| `pwm_write(pin, duty)` | `bool` | Duty `0`–`255`; only a pin whose capability mask includes mode `1` |

Pin numbers are logical IDs `0`–`5`: 0=PA0, 1=PA1, 2=PA6, 3=PA7, 4=PA4,
5=PA5. Names and valid modes are taken from the CAPABILITIES frame
(`pin_name_scheme`, always `1`, and `pin_valid_modes[0..5]`). Use
`pin_name(pin)`, `pin_mode_mask(pin)` and `pin_supports_mode(pin, mode)` on the
hub to resolve them. The masks are in `PIN_MODE_READ` wire slot order
(PA5, PA6, PA7, PA0, PA1, PA4); bit `m` means mode `m` is valid and `0` means
absent.

| ID | Pin | Valid modes |
|---|---|---|
| `0` | PA0 | digital only |
| `1` | PA1 | digital, PWM |
| `2` | PA6 | digital, analog input (no PWM, no ADC read) |
| `3` | PA7 | digital, analog input (no PWM, no ADC read) |
| `4` | PA4 | digital, PWM, analog input; ADC read |
| `5` | PA5 | digital, PWM, analog input; ADC read |

PA6 and PA7 accept analog-input mode but have no ADC read command; ADC read
commands exist only for PA5 and PA4. All five modes: `0` digital output,
`1` PWM, `2` digital input, `3` input with pull-up, `4` analog input.

A frame with any non-zero mask is authoritative for all six slots. When old
firmware reports all six masks as zero, the component applies the six-pin
fallback for `expansion_pin_count` 6 (`1F 1D 1D 0D 0F 1F`) and reports scheme 1
with all masks `0x00` for any other count. Without a valid capability frame,
scheme 1 and mask `1F` for every slot allow modes 0..4 locally. An
absent pin or a mode outside
the mask is refused before bus traffic with `false` and `ERR_INVALID` (5).
These pin calls still report the module's bus answer when the command is valid
locally: `true` means the module took the command.

Pin modes take effect in module RAM immediately. Nothing is written to EEPROM
until you press `save_config` or call it.

## Information

| Call | Returns | Notes |
|---|---|---|
| `card_present(&present)` | `bool` | A card is inserted |
| `card_info(&info)` | `bool` | `mounted`, `fat_type`, `card_type`, `sector_count`, `free_clusters`, `cluster_count`, `sck_hz`, `err_code`, `err_data` |
| `firmware_banner(buffer, capacity)` | `bool` | The full identification banner, truncated to the buffer |
| `read_temperature_k(&kelvin)` | `bool` | Whole kelvin |
| `module_clock_hz(&hz)` | `bool` | Measured module CPU frequency |
| `volume_name(buffer, capacity)` | `bool` | FAT volume label |
| `module_present()` | `bool` | A module has answered and been configured |
| `module_address()` | `uint8_t` | The address discovery settled on, `0` before that |
| `capabilities()` | `const Capabilities &` | `valid`, firmware triplet, both feature bitmaps, `max_path`, `max_rx_block`, `max_tx_block`, `max_open_files`, `storage_mode`, `max_name_bytes`, `expansion_pin_count`, `pin_name_scheme`, `pin_valid_modes[6]` |
| `pin_name(pin)` | `const char *` | Resolved pin name from the layout, e.g. `PA6` on six-pin |
| `pin_mode_mask(pin)` | `uint8_t` | Valid mode bitmask for a pin; `0` means absent |
| `pin_supports_mode(pin, mode)` | `bool` | True when the pin exists and its mask allows the mode |
| `last_error()` | `uint8_t` | Protocol error of the last failed call: `0` none, `1` no file, `2` open failed, `3` card, `4` queue full, `5` invalid, `6` overflow; cleared to `0` on a clean queued completion or cancellation, detached reconciliation, or a rediscovery or `reboot()` that resets a busy job |

See the [raw block mode guide](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/docs/raw-block-mode.md) for the full mode-switch contract and safety warnings. `capabilities().storage_mode` is capability byte 21: `0` = file mode, `1` =
raw block mode. This component has no raw-sector calls; in cached raw mode it refuses file calls locally with `ERR_WRONG_MODE` (11). While raw mode is active the module file API is disabled and
the host owns the card; only one side owns the filesystem at a time. Raw mode
persists in EEPROM; switch back to file mode only after unmounting and syncing
any host filesystem, or when none was mounted.

## Example

```yaml
interval:
  - interval: 60s
    then:
      - lambda: |-
          char row[64];
          snprintf(row, sizeof(row), "%.1f,%u\n",
                   id(room_temperature).state, (unsigned) millis() / 1000);
          if (!id(microsd).append_file("log.csv",
                                       reinterpret_cast<const uint8_t *>(row),
                                       strlen(row))) {
            ESP_LOGW("logger", "append failed, error %u", id(microsd).last_error());
          }
```

## Completion and errors

Every call follows the protocol's completion algorithm: read `STATUS.op_done`
before submitting, then wait for it to advance. A call that cannot read STATUS
before submitting returns `false` instead of assuming a baseline, because a
recovered module would otherwise report the next operation's completion as this
one's.

`last_error()` reports the protocol error code of the last failure. It is
overwritten by later traffic, and a clean queued completion or cancellation,
detached reconciliation, or a rediscovery or `reboot()` that resets a busy job
clears it to `ERR_NONE`; check it immediately after the call that failed.


## Ownership and concurrency

Multiple modules at different addresses on one bus are supported with separate `i2c_microsd_expansion` component ids. One active host controller owns each module/address; one active file session and one async operation are allowed per module. ESPHome is single-threaded loop code: call only from main/loop/lambda context, never from an ISR; the queued API rejects a concurrent submit; blocking helpers block the loop. See the [central contract](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/docs/concurrency-and-ownership.md).
