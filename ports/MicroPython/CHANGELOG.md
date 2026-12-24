# Changelog — MicroPython host port

All notable changes to the MicroPython port are documented here.

## [1.0.25] - 2026-12-24

### Fixed

- A bus `OSError` during `RAW_READ_SECTOR` (`0x50`), `RAW_WRITE_SECTOR`
  (`0x51`) or `BLOCK_MODE` (`0x53`) now leaves `last_error == NO_MODULE`
  instead of overwriting it with `INVALID`.

### Added

- `committed_bytes_checked()` returns `(ok, count)` from one `STATUS` read so
  a failed or short read is distinguishable from a real zero count;
  `committed_bytes()` and `committed_bytes_checked()` set `NO_MODULE` on a
  failed read and `OK` on success.

### Tests

- The raw-sector last-LBA bytes, local refusals and command transport error
  classification are pinned in the fake-module suite.

## [1.0.24] - 2026-12-22

### Fixed

- Metadata queries (`FILE_SIZE`, `FILE_SIZE64`, `FILE_EXISTS`, `IS_DIRECTORY`)
  stay refused locally with `INVALID` and no bus traffic after a read starts on
  a read/write streaming handle.
- VFS `stat()` maps write-session query refusal to `EIO` (`5`).

## [1.0.23] - 2026-12-21

### Fixed

- Metadata queries (`FILE_SIZE`, `FILE_SIZE64`, `FILE_EXISTS`, `IS_DIRECTORY`)
  are refused locally with `INVALID` and no bus traffic while a writable
  streaming file session is open. Read-only and append handles may query.
- `sync()` refuses locally with `INVALID` while an asynchronous operation is
  pending; a zero-write write session returns true without polling and
  preserves the latched error. `close()` still performs its close barrier.
- The VFS facade checks file mode on `sync()`, closes the handle and releases
  the host guard after a failed `flush()` or `close()` (`EIO`), and documents
  the shared support table, exception mapping and raw-mode refusal.

## [1.0.22] - 2026-12-21

### Fixed

- Operation waits require a completion state (`TX_READY`, `COMPLETE` or
  `ERROR`) before treating an `opDone` change as completion, so a module reset
  is not reported as success.

## [1.0.21] - 2026-12-21

### Fixed

- Advertised non-zero pin masks are kept for all six slots regardless of
  `expansion_pin_count`; the capability scheme is normalized to `1`.

## [1.0.20] - 2026-12-21

### Fixed

- Synchronous `open_write()`, `open_read()`, `open_read_write()`, `seek()`,
  `close()` and `format()` refuse locally with `INVALID` while an async
  operation is pending, without sending bus traffic or clearing pending state.

## [1.0.19] - 2026-12-19

### Changed

- **Six-pin layout only.** Removed the retired legacy internal layout from
  constants, pin tables and fallback handling. `pin_name_scheme` is always `1`
  with the six-pin PA5, PA6, PA7, PA0, PA1, PA4 names; any other scheme value
  is normalized to `1`. Zero-mask fallback uses six-pin masks for pin count 6
  and reports every slot absent for any other count. A missing or invalid
  capability frame uses scheme `1` with permissive mask `0x1F`.
- Clarified that expansion pins are 3.3 V logic and not 5 V tolerant.

## [1.0.18] - 2026-12-18

### Fixed

- **Pin fallback corners follow the protocol reference.** Without a
  CAPABILITIES frame every pin allows modes 0..4 locally (permissive baseline
  masks `1F`); a zero-mask pre-extension frame with a pin count other than 6
  reports every pin absent.

## [1.0.17] - 2026-12-18

### Fixed

- **Async `begin_open_read()` is lazy like the sync and sibling ports.**
  `poll_op()` no longer sends `READ` at completion, so `begin_open_read()` →
  `poll_op()` → `seek()` → `read()` works; the first `read()`/`read_now()`
  primes the stream and a NACKed prime releases the handle with `NO_FILE`.

## [1.0.16] - 2026-12-18

### Fixed

- Legacy queries (`exists`, `is_directory`, `file_size`, `file_size64`,
  `list_dir`) refuse locally with `INVALID` while an async operation is pending;
  they no longer interleave a command with the pending operation.

## [1.0.15] - 2026-12-18

### Fixed

- **`set_block_mode()` keeps an open file on a no-op.** When the module
  already reports the requested storage mode, the call returns `True` without
  closing the open file or sending `BLOCK_MODE`. A real switch still closes
  the file first. `tests/test_driver.py` covers the no-op case.

## [1.0.14] - 2026-12-17

### Fixed

- **`supports_b()` rejects shifted masks.** Bitmap-B wire masks at or above
  `1 << 16` now return `False`, so a shifted `supports()` mask cannot silently
  test a reserved bitmap-B bit.
- **Capability documentation uses wire bit numbers.** The capability wiki
  table, API docs, README and `ex2_capabilities.py` now list bitmap B bits
  0/1/4/5/6/7/8/10 and show `supports_a()` / `supports_b()` instead of shifted
  `supports()` masks for bitmap B.

## [1.0.13] - 2026-12-17

### Fixed

- **VFS read-open queries before opening the file session.** `I2CmicroSDVfs`
  now checks `FILE_EXISTS` and `FILE_SIZE` before `OPEN_READ`, matching the
  CircuitPython and Qwiic Python facades. A failed query raises `OSError`
  without leaving the module's single file session open, so the next open is
  not refused with `EMFILE`.
- **VFS facade host tests.** `tests/test_driver.py` now covers the VFS
  read/write/append round trip, stat/statvfs, directory operations, the
  single-file guard, read-only and raw-mode refusals, and failed or refused
  pre-open queries.

## [1.0.12] - 2026-12-17

### Added

- **File positioning: `SEEK` (`0x3C`), `TELL` (`0x3D`), `OPEN_RDWR` (`0x3E`)
  and `FILE_SIZE64` (`0x3F`).** `seek(offset, origin=0)` moves the active
  file cursor to an absolute offset (origin `0` = start only); `tell()`
  reads the 64-bit cursor from the module and `position()` returns the
  cached cursor, refreshed with `TELL` when it is unknown or after a 5 s
  idle gap. `open_read_write(path)` opens a read/write handle without
  truncating, resuming the preserved cursor when the path matches the last
  open file (clamped to the file size) and starting at 0 for a new path.
  `file_size64_checked(path)` and `file_size64(path)` return the 64-bit
  size from any file, open or not, for FAT and exFAT volumes; `FILE_SIZE`
  (`0x05`) stays as the deprecated 32-bit query. The calls are gated on
  capability bitmap A bit 2 (`SEEK`) and bit 3 (`TELL`) and refused with
  `UNSUPPORTED` when the frame does not advertise them. In raw block mode
  they fail with `WRONG_MODE` before any bus traffic. New constants:
  `CMD_SEEK`, `CMD_TELL`, `CMD_OPEN_RDWR`, `CMD_FILE_SIZE64`,
  `SEEK_ORIGIN_START`, `CAP_FEAT_SEEK`, `CAP_FEAT_TELL`. `MicroSDExpFile`
  adds `seek()`, `tell()` and `position()`.

### Changed

- **Read streams prime on the first `read()`.** `open_read()` no longer
  sends `READ`, so `open_read()` → `seek()` → `read()` works. A write on a
  read-only handle is refused with `INVALID` before the first read as well.

## [1.0.11] - 2026-12-16

### Added

- **Filesystem-style facade (`I2CmicroSDVfs`).** A VFS-style wrapper over an
  `I2CmicroSD` instance provides `mount()`, `umount()`, `open()`, `ilistdir()`,
  `listdir()`, `stat()`, `statvfs()`, `mkdir()`, `remove()`, `rmdir()`, `sync()`
  and `ioctl()`, plus context-manager file handles. It enforces the
  single-open-file rule and maps driver failures to `OSError`. It can be
  mounted with `vfs.mount()` or called directly. Only file mode is supported.
- **Raw block mode and block device.** `set_block_mode(mode)` (alias
  `set_storage_mode(mode)`) switches between file mode `0` and raw block mode
  `1` with `BLOCK_MODE (0x53)`, waits for the module reboot and refreshes the
  capability cache. `raw_read_sector(lba)` and `raw_write_sector(lba, data)`
  access 512-byte sectors. `I2CSDBlockDev` adds `readblocks()`,
  `writeblocks()`, `ioctl()` and `sync()` for `VfsFat`/`VfsLfs2` or direct
  sector I/O, including optional `start_block` and `block_count` windows.
  Feature bits A20/A21/A23 and B4 gate the raw calls. While raw mode is active
  the module file API is disabled (`WRONG_MODE`) and the host owns the card;
  only one side owns the filesystem at a time. Raw mode persists in EEPROM;
  switch back to file mode only after unmounting and syncing any host
  filesystem, or when none was mounted.
- **Storage mode reporting.** `Capabilities.current_storage_mode` (byte 21)
  reports `0` for file mode and `1` for raw block mode. File calls are refused
  with `WRONG_MODE` (11) while the cached mode is raw, and raw calls are refused
  while it is file mode.
- **Tuned transfer defaults.** Write chunks auto-size from the capability frame
  up to 512 bytes, read chunks up to 1024 bytes, and flow/read polling defaults
  to 1 ms unless overridden.

### Fixed

- **`_wait_op()` reports the firmware error code on `ST_ERROR`.** An OPEN
  failure now maps to `OPEN_FAIL` instead of `TIMEOUT`.

## [1.0.10] - 2026-12-15

### Added

- **`FORMAT` mode 2 forces exFAT.** `format()` and `begin_format()` accept
  modes `0` (auto), `1` (force FAT) and `2` (force exFAT) and reject every
  other value with `INVALID` before any bus traffic. Mode `0` selects
  FAT16/FAT32 on cards up to 32 GiB and exFAT above 32 GiB.
- **Capability-frame pin metadata.** `Capabilities` parses bytes 23–29:
  `pin_name_scheme` (six-pin names PA5, PA6, PA7, PA0, PA1, PA4)
  and `pin_valid_modes` (six mode bitmasks in `PIN_MODE_READ` order). It adds
  `pin_names()`, `pin_name(pin_id)`, `pin_mode_mask(pin_id)` and
  `pin_supports_mode(pin_id, mode)`; `I2CmicroSD` exposes the same helpers.
  Pre-extension frames with all masks zero fall back by `expansion_pin_count`,
  and a missing capability frame keeps a usable baseline.

### Changed

- **Pin names follow the board layout.** `pin_modes()` and `diagnostics()` use
  the resolved scheme names: PA5/PA6/PA7/PA0/PA1/PA4 on a six-pin board instead
  of the legacy PA6/PA7 labels.
- **Pin mode checks use the advertised masks.** `set_pin_mode()`, `pwm_write()`
  and `adc_pin()` reject an absent pin or a mode the pin does not advertise
  locally with `INVALID`. On the six-pin layout PA6/PA7 reject PWM, PA0 is
  digital-only and PA1 has no analog-input mode.

## [1.0.9] - 2026-12-13

### Fixed

- **A finished async operation is latched on its token.** `poll_op()` now sets
  `op.complete` and the code that finished the operation, so polling the same
  `AsyncOp` again returns that answer instead of reading a later operation's
  STATUS frame. A STATUS read that fails answers `ASYNC_IOERR` and leaves the
  operation pending, so the next poll can still see it finish.
- **A failed async read prime is not a success.** The `begin_open_read()` path
  checks the `READ` command that primes the stream. A NACK sends `CLOSE_FLUSH`,
  releases the host file state and answers `ASYNC_IOERR` with `NO_FILE`.
- **A NACKed read prime is not an empty file.** `read()` checks the `READ` it
  sends to prime a stream, releases the handle and keeps `NO_FILE`.
- **`format()` rejects an invalid mode.** A negative value passed the old
  `mode > 1` check and reached the wire as `255`; only `0` (auto) and `1`
  (force FAT) are accepted.
- **`bitbang_set_mode()` accepts only the pins the engine drives** (PA5, PA6,
  PA7). Any other pin is refused with `INVALID` and no bus traffic.
- **`bitbang_clear()` returns a result** (`True` on ACK, `False` on NACK), and
  `reboot()` returns its result and releases the file state the reset dropped.
- **`valid_path()` rejects an embedded NUL**, and `read()` / `read_now()`
  refuse a negative count with `INVALID` before any bus traffic.
- **`set_pin_mode()` rejects an out-of-range mode** (`0..4`), and `open()`
  refuses an unknown or non-string mode with `INVALID` instead of returning
  `None` silently.
- **File-state cleanup lives in one place.** A close, a failed open, a card
  error and a module reset all clear the handle, the append mode, the primed
  read stream and the pending async operation together.
- **A legacy operation whose result cannot be read is a failure.**
  `_legacy_op()` reports the failed STATUS read instead of success with a
  result of `0`.

### Changed

- `AsyncOp` carries `result` beside `complete`, so one token reports one
  answer.

## [1.0.8] - 2026-12-12

### Fixed

- **`list_dir()` keeps a failed read a failure.** Its drain sets `OK` only when
  the stream completed or the caller's buffer filled, so a timeout stays a
  timeout.
- **A pin mode is cached only after the module confirms it.** A rejected
  `set_pin_mode()` leaves the cache unchanged, so a retry reaches the bus.
- **`begin()` scans when the bound address is not plausible.** It steps
  `0x6A` to `0x6F` and adopts a module only with a revision-2 STATUS frame and
  a product banner.
- **A write on a read handle is refused** with `INVALID` and no bus transfer.
- **A transient NACK no longer disables the memory-read path for the session.**
- **ADC reads ask for two bytes**, so a trailing byte cannot reach the next
  frame.

## [1.0.7] - 2026-12-05

### Changed

- **The packaged description is the README.** `setup.py` read a four-paragraph
  `DESCRIPTION.rst`, so the package metadata said almost nothing about the
  driver. It now reads `README.md` as Markdown — the same source and content
  type the CircuitPython and Qwiic ports use — and `DESCRIPTION.rst` is gone.
  `MANIFEST.in` ships `README.md`, so installing from the source distribution
  keeps working. This port has no PyPI project, so the change shows up in the
  source distribution and in any package built from the repository.
- **Links in `README.md` are absolute repository URLs** (`docs/wiring.md`, the
  wiki pages, `examples/` and `LICENSE`), so they resolve in the rendered
  description as well as on GitHub. No code changes.

## [1.0.6] - 2026-12-05

### Fixed

- **`version()` raised `AttributeError` on builds without `str.splitlines`.**
  The banner check called `text.splitlines()`, which the ESP8266 build does not
  implement, so the call died with `AttributeError: 'str' object has no
  attribute 'splitlines'` instead of returning the banner. It now normalises
  CR/CRLF and uses `split("
")`, which every build provides.

## [1.0.5] - 2026-12-05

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

## [1.0.4] - 2026-12-05

### Fixed

- **The capability example told the right story about the wrong bits.**
  `ex2_capabilities.py` now names `UTF8_NAMES` (bit 22) and `NEO_LOOP` (bit 26)
  and says plainly that UTF-8 reads "no" on every firmware to date. Firmware up
  to v18.12.80 advertised `NEO_LOOP` on bit 22 and a UTF-8 path it could
  not open; v18.12.81 and v19.9.2 publish `NEO_LOOP` on bit 26
  and leave bit 22 clear. No driver behaviour changed: `supports()` was
  and remains advisory, and the `0x0F` banner identifies the firmware.

## [1.0.3] - 2026-12-04

### Fixed

- **`list_dir()` no longer raises `NotImplementedError` on hardware.**
  The end-of-stream test was `LIST_END in buf` with `LIST_END = 0xFF`, which
  CPython accepts and MicroPython rejects for an integer tested against a
  `bytearray`, so a listing aborted at the terminator after a completed 64 KiB
  round trip. It is now `buf.find(b"\\xff")`. No desktop test can catch this
  class, because CPython implements int-in-bytes; the hardware run is the guard.
- **A failed STATUS pre-read no longer reads as a completed operation.** Four
  sites baselined `op_done` with `0` when the STATUS read returned `None`, which
  let a later nonzero `op_done` satisfy the wait and turn a transient bus error
  into a false success. `_op_done_before()` returns `None` and every caller now
  aborts instead of submitting.
- **Timeouts scale with the bus clock.** `_wait_op()` defaulted to 5000 ms no
  matter what `scl_hz` was, so a 10 kHz bus timed out on operations that were
  still progressing. `bus_hz()` reads `i2c.freq()` when the driver exposes it and
  `scale_timeout()` implements protocol reference §8 — `base * 100000 / scl_hz`,
  never shorter than `base`, doubled below 50 kHz, capped at 120 s. The wait,
  the read drain, `sync()` and the listing drain use it; `format()` keeps its
  own unscaled 300 s budget.

### Changed

- `reboot()` sends `CMD_REBOOT` instead of a literal `0x2F`, and the unused
  `MicroSDExpFile.nil` attribute is gone.

## [1.0.2] - 2026-12-04

### Fixed

- **`list_dir()` works on MicroPython.** The drain loop measured its 30-second
  deadline with `time.monotonic()`, which the MicroPython `time` module does not
  provide, so every directory listing raised `AttributeError` before parsing a
  single entry on real hardware. It now uses `ticks_ms()` / `ticks_diff()` like
  the rest of the driver, so the deadline is also wrap-safe.

### Tests

- `tests/test_driver.py` runs without pytest: `PYTHONPATH=. python
  tests/test_driver.py` discovers and executes every test and exits non-zero on
  failure, instead of exiting 0 without running any test.
- New regression tests drive `list_dir()` against a stub carrying MicroPython's
  real `time` surface (no `monotonic`), so a desktop-only timer call fails in
  the suite instead of on a board.

## [1.0.1] - 2026-12-04

### Fixed

- **An overlong path is rejected, not truncated.** `_path_bytes()` silently cut
  anything past 258 bytes, so `open_write()` / `open_read()` on a 300-character
  path quietly addressed a file under a shortened name. Every path-taking call
  (`open_write`, `open_read`, the one-shot helpers, `mkdir`/`rmdir`/`remove`,
  `exists`, `file_size`, `is_directory`, `list_dir`) now validates the encoded
  length against `PATH_MAX` — 259 bytes, NUL not counted — returns `False` (or
  an empty list) with `last_error == MicroSDExpError.INVALID`, and sends no I²C
  traffic. This matches the other five ports and §9 of the protocol reference.
- A path of exactly 259 bytes is now accepted; the previous gate rejected
  anything from 259 characters up, including paths the module itself allows.
- `valid_path()` now rejects the same inputs as the calls that use it, so it no
  longer disagrees with what `open_write()` / `open_read()` accept.

## [1.0.0] - 2026-11-23

### Added

- **One-shot file helpers**: `write_text()` / `write_file()` create or truncate,
  write, commit and close in one call; `append_text()` / `append_file()` append
  atomically (no `close()` needed). Streaming API is unchanged.
- **`pwm_write(pin, duty)`** — raw duty `0..255` for a pin already in
  `PIN_MODE_PWM_OUTPUT`. `write_pin()` now passes its value through unchanged
  instead of coercing it to `0/1`. PA0 is rejected; PA7 is threshold-only.
  New `examples/ex12_pwm_fade.py`.

- Initial MicroPython driver using `machine.I2C` or `SoftI2C`: protocol rev 2
  streaming file core (`open_write` / `open_read` / `write` / `read` / `sync` /
  `close`), `version`, `card_present`, `reboot` and `read_status`.
- **capability discovery**: `CMD_CAPABILITIES (0x45)`, `Capabilities`,
  `capabilities()` and `supports(bit)`, with CRC-16/CCITT-FALSE validation over
  frame bytes 0..29.
- `MicroSDExpError.UNSUPPORTED` for modules that do not implement a command;
  a NACK on `0x45` is non-fatal in `begin()`.
- Automatic read-path selection: `readfrom_mem()` for hardware I²C (true
  write-then-read repeated START), explicit repeated START for `SoftI2C`.
- Sphinx documentation (`docs/`) and a fourteen-example teaching set (`examples/`),
  each with a header, wiring notes and expected output.

### Fixed

- A rejected `open_write()` / `open_read()` left the module in ERROR state, so
  every later open failed until a CLOSE was sent. The driver now sends CLOSE
  automatically on a failed open while preserving the original `last_error`.
- `card_present()` documentation now notes that boards without card detect do
  not implement the command; examples check `card_detect_present` first.
- `docs/api.rst` used non-existent `featuresA` / `featuresB` names and listed a
  reserved `DirEntry` class. Both corrected; only implemented APIs are shown.

### Documentation

- Full capability reference: all capability-frame bitmap A (0–27) and B (0–8) bits, a
  "used by this port" column, and the `supports()` high-A-bit limitation.
- README sections for capabilities in use, blocking behaviour / timeouts and
  troubleshooting; `docs/api.rst` gained module constants and timing tables.
- `examples/ex11_reboot.py` covers the previously undocumented `reboot()` call.
