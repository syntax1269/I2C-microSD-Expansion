# Changelog

All notable changes to the ESPHome component are recorded here. The format
follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the port
uses [semantic versioning](https://semver.org/).

## 0.1.16 - 2026-12-24

### Fixed

- Physical module power loss now publishes unavailable entities after three
  consecutive failed status polls. `update()` no longer decrements the failure
  counter each poll, so the threshold is reachable from module loss. While the
  module is absent, discovery probes one candidate address per `loop()` call so
  the loop stays responsive; later polls restore the published values when the
  module answers. The host tests cover power loss, the threshold, streak reset,
  non-blocking discovery and recovery.

## 0.1.15 - 2026-12-24

### Fixed

- A detached job recovered through the housekeeping re-close now clears
  `last_error()` to `ERR_NONE`; rediscovery and `reboot()` also clear it when
  they reset a busy job.

### Documentation

- The protocol reference and port wiki pages state that `CLOSE_FLUSH` with no
  open file succeeds without effect and advances `opDone`. The host tests now
  cover a detached append job whose recovery close has no open session.

## 0.1.14 - 2026-12-23

### Fixed

- A queued operation in `DETACHED` now recovers while the module is present.
  On the next update poll with a non-busy `STATUS`, the component sends
  `CLOSE_FLUSH` with a fresh baseline and clears the job to `IDLE` when the
  close completes. A failed or timed-out retry stays `DETACHED` and retries on
  the next poll. `reboot()` and rediscovery still clear the job.

### Added

- Queued operation failures, cancellations and detach log their state, error
  and durability; the detach warning names the recovery behavior and `reboot()`.

## 0.1.13 - 2026-12-23

### Added

- Cooperative cancellation for queued operations. `cancel_operation()` reports the real outcome: immediate `CANCELLED` before any mutating command is sent, `CANCEL_PENDING` while an accepted write or read waits for the in-flight command and closes its module file session, and `DETACHED` with `durability = UNKNOWN` when cleanup cannot be reconciled. `OperationState` adds `CANCEL_PENDING`, `CANCELLED` and `DETACHED`; `OperationResult` adds `remote_started` and `durability`. `FORMAT_CARD` is not cancellable after `FORMAT` is sent.

## 0.1.12 - 2026-12-22

### Fixed

- Metadata queries (`file_exists`, `file_size`, `file_size64`) stay refused
  locally with `INVALID` and no bus traffic after a read starts on a read/write
  handle.

## 0.1.11 - 2026-12-22

### Fixed

- Reads cap each I2C drain at 127 bytes, the ESPHome bus buffer payload after
  the command byte. Blocking `read_file`/`read`, queued `submit_read_file` and
  the host tests now read blocks above 127 bytes instead of failing with
  `CARD` on hardware.
- Close and operation waits accept `opDone` advancing with `TX_READY` when
  leftover prefetched read bytes keep STATUS out of `COMPLETE`; reading a
  prefix of a larger file and closing no longer times out.
- `reboot()` publishes unavailable entities immediately (`unknown`, `NAN`,
  `card_present=false`), so the restart button shows the module gap without
  racing discovery.

## 0.1.10 - 2026-12-21

### Fixed

- Metadata queries (`file_exists`, `file_size`, `file_size64`) are refused
  locally with `INVALID` and no bus traffic while a writable streaming file
  session is open; read-only and append handles may query.
- Queued operations are loop-safe and advance one transaction per loop step,
  unavailable entities publish `unknown` instead of stale values, blocking
  helper labels state their budgets, and two components can use modules at
  different addresses on one shared I2C bus.

## 0.1.9 - 2026-12-19

### Fixed

- **Automatic clock sync now retries until the time source is valid.** At
  boot the SNTP time source is not valid yet. The component tried the sync
  once, left its sync timestamp at zero, and then waited a full hour before
  trying again while the module kept its default date. The component now tracks
  a successful sync separately, retries on following polls until the time
  source is valid, and records the hourly interval only after a successful
  `set_clock()`. Rediscovery of a module also clears the synced state, so a
  module reboot is followed by a fresh clock sync instead of leaving the
  default date in place until the next hourly sync. A failed discovery scan
  now restores the previously known address, so the diagnostic warning names
  the configured address instead of the last candidate it probed.

## 0.1.8 - 2026-12-19

### Changed

- **Six-pin-only canonical pin layout.** `pin_name_scheme` is always 1 with
  logical IDs 0=PA0, 1=PA1, 2=PA6, 3=PA7, 4=PA4, 5=PA5 and wire slots 0..5 =
  PA5, PA6, PA7, PA0, PA1, PA4; any other scheme value is normalized to 1.
  Retired alternate layout table entries were removed. Non-zero mask blocks are
  authoritative; a zero-mask block with six pins uses `1F 1D 1D 0D 0F 1F`, any
  other count reports scheme 1 with all masks `0x00`, and a missing or invalid
  capability frame uses scheme 1 with all masks `0x1F`.
- Documentation, examples and wiring notes describe the six-pin layout and
  the voltage limits: VIN accepts 3.3 V or 5 V (one supply only), SDA/SCL are
  translated with the external side VIN-referenced, and expansion pins are
  direct 3.3 V MCU pins that are not 5 V tolerant (absolute maximum
  VDD + 0.3 V, 3.6 V at VDD = 3.3 V).

## 0.1.7 - 2026-12-18

### Fixed

- **Pin fallback corners follow the protocol reference.** A zero-mask
  pre-extension frame with an expansion pin count other than 6 now reports
  scheme 1 with every pin absent; without a valid capability frame, scheme 1
  and mask `1F` for every slot allow modes 0..4 locally.

## 0.1.6 - 2026-12-17

### Fixed

- **`features` text sensor read shifted masks from bitmap B.** The feature
  table used feature-word positions (`1 << 16` and above) against the raw
  `features_b` value, so bitmap-B features such as two open files, exFAT and
  NEO_LOOP were never reported. Masks now use wire bit numbers inside each
  bitmap, and the feature text also includes `block_mode_persist` and
  `block_erase_ioctl`. The feature text buffer now holds every possible name
  without truncation. Documentation uses bitmap B bit numbers (`bit 8` for
  exFAT).

## 0.1.5 - 2026-12-17

### Added

- **Wrong-mode guard for file-tier calls.** When the cached capabilities frame
  reports raw block mode (`storage_mode != 0`), every file, directory, query,
  format and positioning call fails locally with `ERR_WRONG_MODE` (11) before
  any bus traffic: `write_file()`, `append_file()`, `read_file()`,
  `remove_file()`, `make_dir()`, `remove_dir()`, `file_exists()`,
  `file_size()`, `file_size64()`, `open_write()`, `open_read()`,
  `open_read_write()`, `seek()`, `tell()`, `position()` and `format_card()`.
  There is no raw-sector API in this component; a module without a capability
  frame keeps the old behaviour.
- **`examples/file-position`** teaching example: `open_read_write()`, `seek()`,
  `tell()`, `file_size64()` and the storage-mode check, driven from a button.

## 0.1.4 - 2026-12-17

### Added

- **Offset-based file access.** `open_write(path)`, `open_read(path)` and
  `open_read_write(path)` open a handle; `read(buffer, capacity, &read_len)`,
  `write(data, len)` and `close()` transfer and close it. One file is open at a
  time, like the one-shot calls, and an open handle is closed before a one-shot
  call runs.
- `seek(offset, origin)` positions the open file. Only origin `0` (start) is
  accepted; a non-zero origin fails locally with `ERR_INVALID`, a closed handle
  fails with `ERR_NO_FILE`, and the module's error is returned for a refused
  seek (append handle, seek past EOF on a write handle, active read stream).
- `tell(&cursor)` reads the 64-bit cursor from the module and `position()`
  returns the cached cursor, refreshed with `TELL` when the cache is invalid or
  after 5 s of idle time.
- `file_size64(path, &size)` queries the 64-bit size with `FILE_SIZE64`
  (`0x3F`); a missing file reports `0`. `file_size()` remains as the deprecated
  32-bit query.
- Commands `SEEK (0x3C)`, `TELL (0x3D)`, `OPEN_RDWR (0x3E)` and
  `FILE_SIZE64 (0x3F)` and the `SeekOrigin` enum. `OPEN_RDWR` opens without
  truncating and restores the saved cursor when the path matches the previous
  file. These need firmware v19.12 or newer (capability bitmap A bits 2 and 3).

### Changed

- **Reads start on the first `read()`.** `open_read()` and `open_read_write()`
  no longer request the first block; `read()` primes the stream, so
  `open_read()` -> `seek()` -> `read()` works. A failed prime closes the file
  and clears the handle state. `write()` on a read-only or already-streaming
  handle fails locally with `ERR_INVALID`.

## 0.1.3 - 2026-12-15

### Added

- `format_card(2)` forces exFAT. Mode `0` remains automatic (FAT16/FAT32 up to
  32 GiB, exFAT above), mode `1` forces FAT, and modes above `2` are rejected
  locally with `ERR_INVALID`. Mode `2` needs exFAT support and a card of at
  least 512 MiB; older firmware rejects the mode byte.
- The CAPABILITIES frame now decodes `pin_name_scheme` (byte 23) and
  `pin_valid_modes[6]` (bytes 24–29), with the six-pin fallback masks when
  older firmware reports all six masks as zero. New helpers
  `pin_name(pin)`, `pin_mode_mask(pin)` and `pin_supports_mode(pin, mode)` resolve
  the layout; `capabilities()` exposes both fields.

### Changed

- `set_pin_mode()`, `write_pin()` and `pwm_write()` validate the pin and mode
  against the resolved capability mask before bus traffic and set `ERR_INVALID`
  on a local refusal. Six-pin boards report PA6/PA7 and reject PWM on them;
  PA0 rejects PWM and analog input; PA1 rejects analog input.
- Documentation, examples and logs describe the six-pin layout, per-pin valid
  modes, and all three format modes. The pin example uses PA5 for PWM and
  logical pin 2 (PA6) for the heartbeat.

## [0.1.2] - 2026-12-12

### Fixed

- **A read that runs out of time returns `false`.** `read_file()` reports
  success only when the module completed the stream or the caller's capacity
  was reached. A budget expiry keeps the bytes read so far
  and reports a failure instead of a clean short file.

### Changed

- The README states the worst-case block per call (15 s operation, 30 s commit,
  300 s format) and recommends short interval-batched appends. The file-manager
  buttons skip a call when the hub has no module.

## [0.1.1] - 2026-12-11

### Changed

- A failed discovery now says what to check: SDA, SCL, GND and power, and the
  I2C scan for an unexpected address. The paragraph is logged once per absence
  instead of on every poll. Discovery still runs on every update, so a module
  connected or powered later is found without a restart.

## [0.1.0] - 2026-12-11

### Added

- ESPHome external component (`i2c_microsd_expansion`) for the I²C microSD
  Expansion module, as a polling hub on the ESPHome `i2c` component.
- Address discovery: the hub scans `0x6A`–`0x6F`, and accepts a candidate only
  when it answers with a revision-2 STATUS frame and an identification banner
  that starts with `v<digit>` and names the product. No `address:` line is
  required; a configured address is probed first and the scan continues after
  it.
- Automatic configuration from the CAPABILITIES frame: validated with its
  CRC-16, the frame supplies the firmware triplet, both feature bitmaps, the
  path limit and the read and write block sizes. A module that predates the
  command falls back to the baseline protocol limits.
- Automatic FAT timestamp clock: with a `time` source configured, the module
  clock is set at start-up and once an hour.
- Automatic recovery: a module that stops answering is rediscovered on a later
  poll instead of needing a node restart. A module that is absent at boot is not
  fatal either: discovery keeps running on every update, so a module connected
  or powered later is found without a restart.
- Entities: `card_free_space`, `card_capacity`, `card_used`, `card_sck`,
  `temperature` and `module_clock` sensors; `card_present` binary sensor;
  `firmware_version`, `card_type`, `volume_name` and `features` text sensors;
  `reboot`, `save_config` and `sync_clock` buttons.
- Lambda-callable API: `write_file`, `append_file`, `read_file`,
  `file_exists`, `file_size`, `remove_file`, `make_dir`, `remove_dir`,
  `set_clock`, `read_clock`, `sync_clock_from_time`, `reboot`, `save_config`,
  `format_card`, `set_pin_mode`, `write_pin`, `pwm_write`, `card_present`,
  `card_info`, `firmware_banner`, `module_present`, `module_address`,
  `capabilities` and `last_error`.
- Address change from ESPHome: `change_address()` sends `0x16`, proves the
  move by probing the new address (with a settle window, because the module
  restarts its I²C peripheral), follows the module there and saves the address
  to EEPROM, so discovery finds it at the new address on the next boot.
- Flow-paced writes sized by the module's reported block limits, and a
  completion algorithm that reads `STATUS.op_done` before submitting and waits
  for it to advance.
- Examples with walkthroughs: `examples/quickstart.yaml` (discovery and every
  entity), `examples/address-change/` (move the module off `0x6E`),
  `examples/data-logger/` (one CSV row per interval), `examples/file-manager/`
  (write, append, read, check and delete from entities), `examples/expansion-pins/`
  (a PWM dimmer and a heartbeat output on the module's pins) and
  `examples/card-maintenance/` (card details, a guarded format and a restart),
  plus an example index.
- Sphinx documentation for the component, its entities, its lambda API and the
  address change.

### Fixed

- File writes, file queries and the pin, clock and EEPROM commands waited for
  the module's completion counter. Only commands that start an operation
  advance that counter, so these calls held the bus for their full timeout and
  then reported failure. Each command is now awaited on the mechanism the
  protocol defines for it: the counter for operations and queries, the bus
  answer for state changes.
- The read stream asks for a block and drains it in one transaction, and the
  drain length comes from the module's `txAvail` field. Earlier the read never
  requested a block, so a file read returned zero bytes.
- `read_file()` closes the file when it returns, including when the caller's
  buffer filled early. An open file blocked the next file call.
- A filename is sent with its NUL terminator, as the protocol requires.
- A write block is capped at 127 bytes, so the command byte and the block fit
  the 128-byte I2C transaction buffer of the bus component.
- A write checks the module's committed-byte counter after `CLOSE_FLUSH`, so a
  short commit is reported instead of a success.
- An operation timeout logs the module's last state and error code, so a stalled
  call says what the module was doing.

[0.1.2]: https://github.com/syntax1269/I2C-microSD-Expansion_ESPHome/releases/tag/v0.1.2
[0.1.1]: https://github.com/syntax1269/I2C-microSD-Expansion_ESPHome/releases/tag/v0.1.1
[0.1.0]: https://github.com/syntax1269/I2C-microSD-Expansion_ESPHome/releases/tag/v0.1.0
