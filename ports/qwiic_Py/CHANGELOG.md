# Changelog

All notable changes to the Qwiic Python driver are documented here.

## [1.0.34] - 2026-12-22

### Fixed

- Metadata queries (`FILE_SIZE`, `FILE_SIZE64`, `FILE_EXISTS`, `IS_DIRECTORY`)
  stay refused locally with `INVALID` and no bus traffic after a read starts on
  a read/write streaming handle.
- `sync()` waits for written bytes after a read starts on a read/write handle.
- The VFS `stat()` contract states that `stat()` raises `EIO` while a writable
  facade handle is open, including after a read starts on a read/write handle,
  and host tests cover the behavior.

## [1.0.33] - 2026-12-21

### Fixed

- Metadata queries (`FILE_SIZE`, `FILE_SIZE64`, `FILE_EXISTS`, `IS_DIRECTORY`)
  are refused locally with `INVALID` and no bus traffic while a writable
  streaming file session is open. Read-only and append handles may query.
- `sync()` refuses locally with `INVALID` while an asynchronous operation is
  pending; a zero-write write session returns true without polling and
  preserves the latched error. Version 1.0.32 shipped this zero-write sync
  contract; 1.0.33 keeps it and adds the metadata-query guard.
- The VFS facade closes the handle and releases the host guard after a failed
  `flush()` or `close()` (`EIO`), and documents the shared support table,
  exception mapping and raw-mode refusal.

## [1.0.32] - 2026-12-21

### Fixed

- `wait_for_committed()` checks the module error state before the sticky
  committed-byte result, so `sync()` fails with `CARD_ERR` during a card error.
- `sync()` preserves a card error reported by the wait helper instead of
  replacing it with `TIMEOUT`.
- `set_flow_poll_ms()` documentation states the 1 ms default.

## [1.0.31] - 2026-12-19

### Changed

- **Package metadata is project-owned.** Author and maintainer are
  `syntax1269 <syntax1269@users.noreply.github.com>`, the development-status
  classifier is `4 - Beta`, repository URLs point to the Qwiic driver
  repository and the umbrella project, and vendor template URLs/support
  addresses were removed. The README and headers state that this is an
  independent driver, not authored, published or endorsed by SparkFun.

## [1.0.30] - 2026-12-19

### Changed

- **Six-pin layout only.** Removed the retired legacy internal layout from
  constants, pin tables and fallback handling. `pin_name_scheme` is always `1`
  with the six-pin PA5, PA6, PA7, PA0, PA1, PA4 names; any other scheme value
  is normalized to `1`. Zero-mask fallback uses six-pin masks for pin count 6
  and reports every slot absent for any other count. A missing or invalid
  capability frame uses scheme `1` with permissive mask `0x1F`.
- Clarified that expansion pins are 3.3 V logic and not 5 V tolerant.

## [1.0.29] - 2026-12-18

### Fixed

- **Pin fallback corners follow the protocol reference.** Without a
  CAPABILITIES frame every pin allows modes 0..4 locally (permissive baseline
  masks `1F`); a zero-mask pre-extension frame with a pin count other than 6
  reports every pin absent.

## [1.0.28] - 2026-12-18

### Fixed

- Legacy queries (`exists`, `is_directory`, `file_size`, `file_size64`,
  `list_dir`) refuse locally with `INVALID` while an async operation is pending;
  they no longer interleave a command with the pending operation.

## [1.0.27] - 2026-12-18

### Fixed

- **`set_block_mode()` keeps an open file on a no-op.** When the module
  already reports the requested storage mode, the call returns `True` without
  closing the open file or sending `BLOCK_MODE`. A real switch still closes
  the file first. `tests/test_qwiic_sd_expansion_py.py` covers the no-op case.

## [1.0.26] - 2026-12-17

### Fixed

- **`supports_b()` rejects shifted masks.** Bitmap-B wire masks at or above
  `1 << 16` now return `False`, so a shifted `supports()` mask cannot silently
  test a reserved bitmap-B bit. The docstrings and API table state bitmap B
  wire numbering (`supports_b(1 << 8)` is exFAT).

## [1.0.25] - 2026-12-17

### Added

- **File positioning and 64-bit sizes (firmware v19.12+).** New protocol
  constants `MICROSDEXP_CMD_SEEK` (`0x3C`), `MICROSDEXP_CMD_TELL` (`0x3D`),
  `MICROSDEXP_CMD_OPEN_RDWR` (`0x3E`), `MICROSDEXP_CMD_FILE_SIZE64` (`0x3F`),
  `MICROSDEXP_SEEK_ORIGIN_START`, `MICROSDEXP_CAP_SEEK` (bitmap A bit 2) and
  `MICROSDEXP_CAP_TELL` (bitmap A bit 3).
- **`seek(offset, origin=0)`** moves the open file's cursor. Only origin `0`
  (start of file) is defined; other origins, negative or out-of-range offsets
  are refused with `INVALID` before any bus traffic, and a closed handle is
  refused with `NO_FILE`. Read handles may seek past EOF (the next read
  reports EOF); write and read/write handles refuse a seek past EOF. An
  append handle or an active read stream is refused with `INVALID`.
- **`tell()`** queries the module's 64-bit cursor with `TELL` and returns an
  integer (or `None` on error). **`position()`** returns the cached cursor
  and refreshes it with `TELL` when the cache is invalid or older than 5 s.
- **`open_read_write(path)`** opens (or creates) a file for reading and
  writing without truncating. The same path resumes the preserved cursor,
  clamped to the file size; a different path starts at offset 0.
- **`file_size64_checked(path)` / `file_size64(path)`** return the full
  64-bit size through `FILE_SIZE64`; a missing file returns `0` with
  `ok=True`, the same convention as `0x05`. `file_size_checked()` and
  `file_size()` stay available as the deprecated 32-bit query.

### Changed

- **Lazy read priming.** `open_read()` no longer sends `READ` immediately;
  the first `read()` or `read_now()` primes the stream. This lets
  `open_read()` → `seek()` → `read()` work and matches the other ports. A
  NACKed prime still releases the handle and reports `NO_FILE`. The async
  `begin_open_read()`/`poll_op()` path is lazy in the same way.
- All new file operations are refused with `WRONG_MODE` while the cached
  capability frame reports raw block mode.

## [1.0.24] - 2026-12-16

### Added

- **Filesystem-style facade (`I2CmicroSDVfs`).** A VFS-style wrapper over a
  `QwiicSDExpansion` instance provides `mount()`, `umount()`, `open()`,
  `ilistdir()`, `listdir()`, `stat()`, `statvfs()`, `mkdir()`, `remove()`,
  `rmdir()`, `ioctl()` and context-manager file handles. It keeps the
  single-open-file rule, maps driver failures to `OSError`, and rejects calls
  while the module reports raw storage mode.
- **Raw block mode and block device.** `set_block_mode(mode)` switches between
  file mode `0` and raw block mode `1` through `BLOCK_MODE (0x53)`, waits for
  the module reboot and refreshes the capability frame. `raw_read_sector(lba)`
  and `raw_write_sector(lba, data)` access 512-byte sectors. `I2CSDBlockDev`
  exposes `readblocks()`, `writeblocks()`, `ioctl()` and `sync()` for a
  filesystem layer or direct sector I/O, with optional `start_block` and
  `block_count` windows. Feature bits A20/A21/A23 and B4 gate the calls. While
  raw mode is active the module file API is disabled (`WRONG_MODE`) and the
  host owns the card; only one side owns the filesystem at a time. Raw mode
  persists in EEPROM; switch back to file mode only after unmounting and
  syncing any host filesystem, or when none was mounted.
- **Storage mode reporting.** `Capabilities.current_storage_mode` (byte 21)
  reports `0` for file mode and `1` for raw block mode. File-tier calls are
  refused with `WRONG_MODE` (11) while the cached mode is raw; raw calls are
  refused while it is file mode.
- **Raw protocol constants:** `MICROSDEXP_CMD_RAW_READ_SECTOR` (`0x50`),
  `MICROSDEXP_CMD_RAW_WRITE_SECTOR` (`0x51`), `MICROSDEXP_CMD_BLOCK_MODE`
  (`0x53`), `MICROSDEXP_RAW_SECTOR_SIZE` and the raw capability bits.

### Changed

- **Tuned transfer path.** Writes auto-size up to `WRITE_CHUNK_MAX` (512 B) on
  the raw backend and clamp to the advertised RX block; reads auto-size up to
  `READ_CHUNK_MAX` (1024 B) from the TX block size. Flow/read poll defaults are
  1 ms, and the write and raw-read loops reuse command, status and data
  buffers instead of rebuilding boxed lists per transaction.
- **Streaming write path unified.** Raw-bus and portable backends share one
  ACK-paced write loop.

## [1.0.23] - 2026-12-15

### Added

- **`FORMAT` mode `2` forces exFAT.** `format()` and `begin_format()` accept
  modes `0` (auto), `1` (force FAT) and `2` (force exFAT), and send the mode
  unchanged. Auto selects FAT16/FAT32 on cards up to 32 GiB and exFAT above
  32 GiB; mode `2` needs firmware with the exFAT capability bit and a card of
  at least 512 MiB. Other values are refused with `INVALID` before any bus
  traffic.
- **Per-pin capability metadata.** `Capabilities` now parses
  `pin_name_scheme` (byte 23) and `pin_valid_modes[6]` (bytes 24–29) from the
  `CAPABILITIES` frame. New `pin_names()`, `pin_name(pin)`,
  `pin_supports_mode(pin, mode)` and `valid_mode_mask(pin)` helpers resolve the
  board's labels and mode masks. The six-pin layout reports
  PA5/PA6/PA7/PA0/PA1/PA4. Pre-extension frames with zero masks use the
  documented fallback by `expansion_pin_count`.
- **Pin modes are validated against the board.** `set_pin_mode()`, `pwm_write()`
  and `adc_pin()` reject an absent pin or a mode the pin does not advertise,
  with `INVALID` and no bus traffic. On a six-pin board this rejects PWM on
  PA6/PA7 and analog input on PA0/PA1; `pin_modes()` uses the resolved names.

### Changed

- Documentation now describes the six-pin layout, the capability-frame fields
  and the three `FORMAT` modes.

## [1.0.22] - 2026-12-13

### Fixed

- **A finished async operation is latched on its token.** `poll_op()` now sets
  `op.complete` and the code that finished the operation, so polling the same
  `AsyncOp` again returns that answer instead of reading a later operation's
  STATUS frame. A STATUS read that fails answers `ASYNC_IOERR` and leaves the
  operation pending, so the next poll can still see it finish.
- **A failed async read prime is not a success.** The `begin_open_read()` path
  checks the repeated-START `READ` that primes the stream. A NACK releases the
  module's one open file, clears the stream and answers `ASYNC_IOERR` with
  `NO_FILE`, instead of leaving a handle that looks readable.
- **`begin_close()` on an append handle reports success.** It clears the file
  state, marks the token complete and returns `True`, so the caller is not told
  the close failed when it did not.
- **`format()` and `begin_format()` reject an invalid mode.** A negative value
  passed the old `mode > 1` check and reached the wire as `255`; only `0`
  (auto) and `1` (force FAT) are accepted now.
- **`bitbang_set_mode()` accepts only the pins the engine drives** (PA5, PA6,
  PA7). Any other pin is refused with `INVALID` and no bus traffic.
- **`valid_path()` rejects an embedded NUL**, and `read()` / `read_now()`
  refuse a negative count with `INVALID` before any bus traffic.
- **`set_pin_mode()` rejects an out-of-range mode** (`0..4`), and `open()`
  refuses an unknown or non-string mode with `INVALID` instead of returning
  `None` silently.
- **File-state cleanup lives in one place.** A close, a failed open, a card or
  bus error and a module reset all clear the handle, the append mode, the
  primed read stream and the pending async operation together.
- **A legacy operation whose result cannot be read is a failure.**
  `_legacy_op()` reports the failed STATUS read instead of success with a
  result of `0`, so `exists()` and `file_size()` no longer answer "not found"
  or "size 0" for a result they never read.

## [1.0.21] - 2026-12-12

### Fixed

- **Error paths keep their error.** `read_now()` and `open_read()` report `OK`
  only when the call got the bytes it asked for or the module reported the end
  of the stream; a timeout or a short frame stays a failure.
- **A pin mode is cached only after the module confirms it.** A rejected
  `set_pin_mode()` leaves the cache unchanged, so a retry reaches the bus.
- **A scan adopts only a plausible module.** `begin()` checks the revision, the
  bounded state and error values, and the product banner before it accepts an
  address, so a decoy device is skipped.
- **A write on a read handle is refused** with `INVALID` and no bus transfer.
- **The constructor fails cleanly.** It raises when no I2C driver loads instead
  of returning a half-initialised object.
- **A failed scan leaves the address the caller set in place.**
- **`write_now()` caps at the configured chunk size.**
- **The banner docstring matches the banner the module sends**, and `version()`
  and `adc_pa5()` delegate to `firmware_banner()` and `adc_pin()`.
- **ADC reads ask for two bytes**, so a trailing byte cannot reach the next
  frame.

### Changed

- The web explorer states in its docstring that it has no authentication and is
  for a network you control.

## [1.0.20] - 2026-12-08

### Fixed

- **A read that timed out looked like the end of the file.** `read()` set
  `last_error` to `OK` whenever it returned any bytes, even when its wait had
  expired, so a caller could not tell "the stream ended" from "the host gave up
  waiting". It now reports `OK` only when it returned everything it asked for or
  the module reported the stream complete, and leaves `TIMEOUT` in place
  otherwise.
- **`Webi2cmicroSD.py` no longer cuts a download short.** The example treated an
  empty read as the end of the stream: it closed a handle that was still open,
  reopened the file and re-walked it from byte zero, and after four such events
  closed the socket with part of the body promised by `Content-Length` unsent,
  which `curl` reports as exit 18 at a size that is not the file's. It now keeps
  reading the same open stream while `last_error` is `TIMEOUT`, bounded by
  `STALL_LIMIT`, and reopens only when the stream has really ended. The response
  body also goes out non-blocking and every wait polls the module's `STATUS`, so
  a slow client no longer lets the module close a stream that is still being
  read.

### Changed

- **The explorer builds its Qwiic bus at 400 kHz and reads 256 bytes per call.**
  `qwiic_i2c` creates the bus at 100 kHz, so the example's `scl_hz` label
  described a clock the bus never ran at, and it asked for 128 bytes where the
  driver's read chunk is 256. A 512 KiB download now runs at about 22.8 KiB/s
  instead of 7.6. The label is taken from `bus.frequency` where the bus reports
  one, and is otherwise the rate the driver was asked to build.
- **`free_bytes` is a property.** It derives the cluster size from
  `sector_count` and `cluster_count` and answers `None` until the FAT has been
  scanned, instead of a method that only restated the raw cluster count.
- **The download names the file it saves.** `/download` answers with
  `Content-Disposition: attachment` and the file's own base name, so the browser
  no longer saves every download as "download".
- The package metadata uses the project address.

## [1.0.19] - 2026-12-05

### Changed

- **The PyPI page now carries the full README.** `setup.py` read the
  four-paragraph `DESCRIPTION.rst` as its long description, so
  https://pypi.org/project/qwiic-sd-expansion-py/ said almost nothing about the
  driver while the CircuitPython page showed its whole README. It now reads
  `README.md` as Markdown, the same source and content type the CircuitPython
  port uses: features, install, Qwiic discovery, the file API, pins and
  NeoPixel, diagnostics, timing, examples and troubleshooting all appear on the
  project page. `DESCRIPTION.rst` is removed and dropped from `MANIFEST.in`;
  `README.md` was already shipped in the sdist.

### Fixed

- **Links in `README.md` work away from GitHub.** Relative targets
  (`docs/wiring.md`, the wiki pages, `LICENSE`) became absolute repository URLs,
  and the documentation line's reStructuredText link
  (`` `Sphinx <…>`_ ``) became a Markdown link, so every link resolves on PyPI as
  well as on GitHub.

## [1.0.18] - 2026-12-05

### Fixed

- **A bitmap-A bit above 15 could be answered from bitmap B.** `supports()`
  picks the bitmap from the mask magnitude, and bitmap A's bits 24-27 are
  numerically bitmap B's 8-11, so `supports(1 << 24)` tested B8 (`EXFAT`) and
  `supports(caps.FILE_CRC32_RESULT)` would have answered `NEO_LOOP`. Measured in
  hardware testing: an A24-only frame returned false, a B8-only frame returned true, and
  the module's own frame lost `COPY_PROGRESS` (A27) to reserved B11.

### Added

- **`supports_a()` / `supports_b()`.** Bitmap A bits 16..31 are named
  by `supports_a(1 << 24)` etc.; `supports_b(1 << 8)` reaches
  bitmap B without the `1<<16` offset. `supports()`
  keeps its behaviour (A 0..15, B 16..31) so existing scripts run unchanged.

## [1.0.17] - 2026-12-05

### Fixed

- **Capability-map documentation corrected.** Bitmap B bit 22 is
  `UTF8_NAMES` (clear on v18.12.81 and v19.9.2, wrongly set by
  frames up to v18.12.80); `NEO_LOOP` is bit 26, not 22; `CARD_PRESENT` is
  bitmap A bit 24. Driver behaviour is unchanged — `supports()` is advisory and
  the `0x0F` banner is the identification source.

## [1.0.16] - 2026-12-04

### Fixed

- **The driver no longer crashes in its constructor on CircuitPython.**
  `_ErrorSlot.__set__` recorded the error through `obj.__dict__[name]`, and
  CircuitPython exposes an instance `__dict__` as a read-only mapping, so
  construction raised `TypeError` where CPython happened to accept it. The
  descriptor and the `sticky_error` / `clear_error()` paths now use
  `setattr`/`getattr`, and the new `test_error_slot_needs_no_instance_dict`
  drives the descriptor against a `__slots__` host that has no `__dict__`.
- **A failed STATUS pre-read no longer reads as a completed operation.** Seven
  sites baselined `op_done` with `0` when the read returned `None`, so a later
  nonzero `op_done` satisfied the wait and a transient bus error was reported as
  success. `_op_done_before()` returns `None` and each caller aborts with its own
  failure value; `test_done_before_aborts_on_status_failure` asserts that no
  non-STATUS byte reaches the bus.
- **`list_dir()` straight after a failed open returns the directory again.**
  The module latches an error and clears it by consuming the next operation, so
  a listing submitted immediately after a failed `open()` came back empty with
  `last_error` left `OK`. When STATUS reports `ST_ERROR`, `list_dir()`
  spends the clearing operation on a throwaway listing of `/` and then lists the
  requested path.
- **`adc_pin()` and `card_present()` no longer raise on a bus error.**
  `_read()` returns `None` when the transfer fails, and both took `len()` of it
  before checking, so a NACK surfaced as `TypeError` instead of `INVALID`. Both
  now guard `buf is None`, matching `temperature_k()` and `adc_pa5()`.

### Changed

- Removed the unused `MicroSDExpFile.nil` attribute.

## [1.0.15] - 2026-12-04

### Fixed

- **Non-ASCII paths are accepted.** The path-submission sites encoded with ASCII
  and returned `INVALID` on anything outside it, so a file created as
  `diá-with-acute.txt` through another host could not be opened, sized, listed
  or removed here — the call failed before any bus traffic. Paths are UTF-8 on
  the wire (protocol reference §9.1), and the local length gate counts encoded
  bytes in both `valid_path()` and the senders, so an overlong path is still
  rejected locally.
- **`list_dir()` returns usable names for those files.** Stream names are
  decoded as UTF-8 instead of ASCII-with-replacement, so a listed non-ASCII name
  can be passed straight back to `open()`.
- **The raw-bus fast path runs on the documented construction call.** The
  CircuitPython bus was detected on the `i2c_driver` argument, which is `None`
  when the driver is loaded for you, so `QwiicSDExpansion()` never used the
  allocation-free buffers and stayed on the portable path. Detection now reads
  the driver the constructor loaded; backends without a raw bus still take the
  portable path.

## [1.0.14] - 2026-12-04

### Release

- Republished after the 1.0.13 distribution tree kept 1.0.12 version strings in
  `setup.py` and the module: the export used `rsync -a`, whose size+mtime check
  skips files that a version bump leaves the same size. The publishing workflow
  now copies with `--checksum` and fails if the exported tree does not declare
  the requested version. No library code changes.

## [1.0.13] - 2026-12-04

### Release

- First release published through the chained `Publish port` → `Publish to
  PyPI` workflow, so the GitHub tag and the PyPI upload come from one run. No
  code changes.

## [1.0.12] - 2026-12-04

### Added

- **Packaging metadata**: `python_requires='>=3.8'` and `project_urls` (source,
  documentation, changelog, umbrella project).

### Fixed

- **The sdist could not be built or installed.** `setup.py` reads
  `DESCRIPTION.rst` at build time, and without a `MANIFEST.in` setuptools left
  that file out of the tarball, so `pip install` of the sdist failed with
  `FileNotFoundError: DESCRIPTION.rst`. `MANIFEST.in` now ships
  `DESCRIPTION.rst`, `README.md`, `CHANGELOG.md` and `LICENSE`.

### Release

- First release published to PyPI as `qwiic_sd_expansion_py`.

## [1.0.11] - 2026-12-04

### Changed

- **Development status is `5 - Production/Stable`.** The Beta marker introduced
  in 1.0.10 described the independent packaging change, not the driver's
  maturity; the API, protocol revision and test coverage are unchanged.

## [1.0.10] - 2026-12-04

### Changed

- **The package metadata no longer claims SparkFun authorship.** Author and
  maintainer are now `syntax1269 <syntax1269@gmail.com>`; the previous vendor
  support contact came from SparkFun's driver template, not from this project.
- **Distribution name is `qwiic_sd_expansion_py`** (was
  `sparkfun_qwiic_sd_expansion_py`). The module that is imported was already
  `qwiic_sd_expansion_py`, so no code changes: imports, examples and the Qwiic
  discovery contract are unaffected.
- **Development status is `4 - Beta`** instead of `5 - Production/Stable`, which
  describes an independent driver rather than a SparkFun-vetted release.
- Headers, `README.md`, `DESCRIPTION.rst` and the documentation now state that
  this is an independent driver, not a SparkFun product, while keeping the
  factual references to the `sparkfun_qwiic_i2c` transport it depends on.

## [1.0.9] - 2026-11-23

### Added

- **Capability discovery**: `MICROSDEXP_CMD_CAPABILITIES (0x45)`, a
  `Capabilities` value object, `capabilities()` and `supports(bit)`, with
  CRC-16/CCITT-FALSE validation over frame bytes 0..29. A NACK from older
  firmware reports `MicroSDExpError.UNSUPPORTED` (10) and is non-fatal in
  `begin()`.

## [Unreleased]

### Added

- **One-shot file helpers**: `write_text()` / `write_file()` create or truncate,
  write, commit and close in one call; `append_text()` / `append_file()` append
  atomically (no `close()` needed). Streaming API is unchanged.
- **`pwm_write(pin, duty)`** — raw duty `0..255` for a pin already in
  `MICROSDEXP_PIN_MODE_PWM_OUTPUT`. `write_pin()` now passes its value through
  unchanged instead of coercing it to `0/1`, so PWM works through either method.
  PA0 is rejected; PA7 is threshold-only. New `examples/ex10_pwm_fade.py`.
- Wire constants and methods for the new firmware commands:
  `MICROSDEXP_CMD_MODULE_CLOCK` (`0x1B`), `MICROSDEXP_CMD_PIN_MODE_READ`
  (`0x1E`) and `MICROSDEXP_CMD_VOLUME_NAME` (`0x1F`).
- **`module_clock_hz()`** — read the measured CPU clock directly (4 B LE).
  `firmware_clock_hz()` is now a deprecated alias of it; neither parses the
  banner any more.
- **`pin_mode(pin_id)`** / **`pin_modes()`** — read the configured mode (0..4)
  of one or all six expansion pins (PA5, PA6, PA7, PA0, PA1, PA4) from a single
  `0x1E` read; pins absent on the board report `0xFF` / `None`.
- **`volume_name()`** — read the NUL-terminated FAT volume label (`0x1F`).
- **`MICROSDEXP_CMD_CLOCK` (`0x0E`)** — the current firmware makes the clock
  command bidirectional: it now returns the same six bytes it writes.
  `CLOCK_SET` remains as a legacy alias.
- **`set_clock(year, month, day, hour, minute, second)`** — set the software RTC
  date/time, converting the full year to the one-byte `year - 2000` offset;
  invalid fields set `INVALID` without bus traffic. **`read_clock()`** reads the
  six bytes back as `(year, month, day, hour, minute, second)`, or `None` with
  `INVALID` on a short frame. The clock is a software RTC used for FAT file
  timestamps; it keeps advancing once set. The module boots at `2026-11-01 00:00:00`.
- **`examples/set_clock.py`** — set a realistic date/time at startup, print
  `read_clock()` and `diagnostics()`.

### Changed

- **`version()` now returns the whole 3-line firmware banner** (version, product
  name, copyright), stripping NUL padding and trailing whitespace but keeping
  internal newlines. The banner no longer contains the clock, so the old
  dotted-token scan is gone. `firmware_banner()` is unchanged.
- **`diagnostics()`** now prints the banner's extra lines on their own rows and
  reports the volume name, module clock and all six pin modes in a fixed order.
  It also prints `Current Date/Time: YYYY-MM-DD HH:MM:SS` (or `n/a`) immediately
  after `Module detected:`.
- Refreshed the in-memory mock, tests, README, API docs and wiki protocol
  reference (new commands, bidirectional clock command and new banner format).
  The mock now boots at `2026-11-01 00:00:00` and reports a placeholder
  banner version.

## [1.0.8] - 2026-11-20

### Added (expansion pins)

- Pin IDs `MICROSDEXP_PIN_PA0` (0), `PA1` (1), `PA4` (4) and reserved `PF7` (7)
  join PA5/PA6/PA7; `set_pin_mode` / `write_pin` dispatch to commands
  `0x32`–`0x38`. New `adc_pin(pin)` reads PA5 or PA4.

### Added

- **`card_present()`** — check whether a card is inserted before file I/O,
  with a dedicated `NO_CARD` error. The module itself NACKs card commands
  while no card is inserted.
- **`ex0_quickstart.py`** — the first example: write a short file and read it back.
- Four new examples: `ex6_sensor_ring_logger.py` (500 Hz sampling into a
  512-byte ring, drained with `write_now()` / `committed_bytes()`),
  `ex7_config_save_load.py` (checked queries plus a staged settings update),
  `ex8_dual_module_mirror.py` (two modules on one bus with `sticky_error`
  failover) and `ex9_threshold_bitbang_alert.py` (CSV logging plus a
  module-side strobe script).

### Fixed

- **`poll_op()` no longer leaves a phantom open file.** A failed async OPEN
  now clears `_file_open` / `_read_started` instead of applying the success
  side effects (including the spurious stream-priming READ).
- **Abandoned async ops no longer wedge an instance.** `begin()` and `reboot()`
  reset `_async_pending` and the optimistic file state; synchronous file calls
  made while an op is pending return `INVALID` instead of interleaving.
- **Mutating housekeeping now respects the single open handle.** `mkdir()`,
  `rmdir()` and `remove()` return `INVALID` while a file is open (or an async
  op is pending). Read-only queries are unchanged.
- **Zero-length `write()` / `read()` are clean no-ops** (`last_ok` stays true
  instead of reporting `NO_FILE`). Added boundary round-trip tests at
  1/63/64/65/255/256 bytes with 64 B and 16 B chunks.

## [1.0.7] - 2026-11-19

### Added

- **Checked query variants**: `exists_checked`, `file_size_checked` and
  `is_directory_checked` return `(ok, value)` so "not found" is distinct from
  a failed I²C transaction. Added `last_ok` shorthand. Original methods
  unchanged.

## [1.0.6] - 2026-11-19

### Added

- **Non-blocking submit/poll API**: `begin_open_write`, `begin_open_read`,
  `begin_close`, `begin_format`, `begin_query`, `poll_op`, `write_now`,
  `read_now`, `committed_bytes`, plus the `AsyncOp` token and `ASYNC_*` result
  constants. No sleeps; one STATUS read per poll; only one pending operation.
  No feature flag needed; the blocking API is unchanged.
- Example `ex5_nonblocking_write.py` and updated README/RTD documentation.

## [1.0.5] - 2026-11-19

### Changed

- Documented blocking behavior and worst-case timeouts for every high-level
  method in README and RTD docs. The Python ports remain synchronous; use a
  background thread/task if your application cannot block.

## [1.0.4] - 2026-11-19

### Added

- **`diagnostics()`** returns a one-page health report (module, firmware and
  protocol version, card/filesystem, capacity and free space, I²C address,
  communication verdict) for customer troubleshooting. Safe before `begin()`
  (`n/a` for unreadable fields) and leaves `last_error` unchanged. Uses the
  module's real `free_clusters` value.
- `examples/ex4_diagnostics.py` and an API entry for the new method.

## [1.0.3] - 2026-11-19

### Added

- **Sticky error API.** `sticky_error` reports the first failure since
  `clear_error()`; `last_error` keeps its per-call semantics. Internal calls can
  no longer hide a real fault from a caller that checks the sticky value.
- **Version parse signal.** `version()` now sets `INVALID` when no dotted token
  can be parsed from the answered banner.

## [1.0.2] - 2026-11-18

### Fixed

- **Consistent sensor error sentinel.** `temperature_k()` and `adc_pa5()` now
  both return `0xFFFF` on any failure (bus error or short read), matching the
  Arduino and CircuitPython ports. `temperature_k()` previously returned `0`.

## [1.0.1] - 2026-11-18

### Fixed

- **`version()` against the multi-line banner.** The driver now parses the 112-byte
  version banner for the dotted version token (a dotted version token verified), falling back
  to the legacy bare string. Added `firmware_banner()` and `firmware_clock_hz()`.
- **`format()` timing.** Now waits on a dedicated 300 s budget instead of the
  15 s operation timeout.
- **Allocation-free CircuitPython fast path.** Streams through the underlying
  `busio.I2C` via reusable buffers when qwiic_i2c exposes `_i2cbus`, with a
  portable fallback on other backends.

### Changed

- Standardized identifiers across the three host ports (`MICROSDEXP_*`,
  `MicroSDExpError`, `MicroSDExpFile`, `microSDexp`).

## [1.0.0] - 2026-11-16

### Added

- Full file/directory API, Qwiic discovery, expansion-pin and bit-bang API.
- 256-byte read chunk and ACK-paced writes.
