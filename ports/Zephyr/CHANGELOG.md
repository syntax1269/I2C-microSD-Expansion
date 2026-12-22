# Changelog

All notable changes to this library are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and the project uses
[semantic versioning](https://semver.org/).

## v1.0.17 - 2026-12-21

- Metadata queries (`FILE_SIZE`, `FILE_SIZE64`, `FILE_EXISTS`, `IS_DIRECTORY`)
  are refused locally with `MICROSDEXP_INVALID` and no bus traffic while a
  writable streaming file session is open. Read-only and append handles may
  query.
- `microsdexp_sync()` refuses locally with `MICROSDEXP_INVALID` while an
  asynchronous operation is pending; a zero-write write session returns true
  without polling and preserves the latched error. `microsdexp_close()` still
  performs its close barrier.
- Host tests cover the metadata-query guard, zero-write sync contract and two
  instances at different addresses on one shared bus.

## v1.0.16

- `microsdexp_sync()` preserves a card error reported by the commit wait
  instead of replacing it with `TIMEOUT`.
- Operation waits require a completion state (`TX_READY`, `COMPLETE` or
  `ERROR`) before treating an `opDone` change as completion, so a module reset
  is not reported as success.

## v1.0.15

- Advertised non-zero pin masks are kept for all six slots regardless of
  `expansion_pin_count`; the capability scheme is normalized to 1.

## v1.0.14

- Synchronous `microsdexp_open_write()`, `microsdexp_open_read()` and
  `microsdexp_open_append()` refuse locally with `MICROSDEXP_INVALID` while an
  async operation is pending, without sending bus traffic or clearing pending
  state.

## v1.0.13

- **Six-pin-only canonical pin layout.** `pin_name_scheme` is always 1 with
  logical IDs 0=PA0, 1=PA1, 2=PA6, 3=PA7, 4=PA4, 5=PA5 and wire slots 0..5 =
  PA5, PA6, PA7, PA0, PA1, PA4; any other scheme value is normalized to 1.
  Retired alternate layout table entries were removed. Non-zero mask blocks are
  authoritative; a zero-mask block with six pins uses `1F 1D 1D 0D 0F 1F`, any
  other count reports scheme 1 with all masks `0x00`, and a missing or invalid
  capability frame uses scheme 1 with all masks `0x1F`.
- Documentation, samples and wiring notes describe the six-pin layout and the
  voltage limits: VIN accepts 3.3 V or 5 V (one supply only), SDA/SCL are
  translated with the external side VIN-referenced, and expansion pins are
  direct 3.3 V MCU pins that are not 5 V tolerant (absolute maximum
  VDD + 0.3 V, 3.6 V at VDD = 3.3 V).

## v1.0.12

- **Pin fallback corners follow the protocol reference.** `resolve_pin_metadata()`
  now reports every pin absent, with scheme 1, for a zero-mask pre-extension
  frame whose pin count is not 6; without a valid capability frame, scheme 1
  and mask `1F` on every slot allow modes 0..4 locally.

## v1.0.11

- Legacy queries (`exists`, `is_dir`, `file_size`, `list_dir`) refuse locally
  with `MICROSDEXP_INVALID` while an async operation is pending; they no longer
  interleave a command with the pending operation.

## v1.0.10

- **Bitmap-B vocabulary and constants aligned to the protocol reference.**
  Add `MICROSDEXP_CAPB_BLOCK_MODE_PERSIST` (B4) and
  `MICROSDEXP_CAPB_BLOCK_ERASE_IOCTL` (B5) shifted `supports()` masks.
  Documentation and samples now use wire bit numbers (`bit 8` for exFAT,
  `bit 10` for NEO_LOOP) and show `microsdexp_supports_b()` with wire masks;
  the `MICROSDEXP_CAPB_*` macros remain the legacy `1 << (16 + N)` masks for
  `microsdexp_supports()`.

## v1.0.9

- **A finished async token is latched.** `microsdexp_poll_op()` stores the
  completion result on the `struct microsdexp_op` token and returns it on later
  polls without reading a STATUS frame, so a later operation's frame cannot
  answer an earlier token. A failed STATUS read still leaves the operation
  pending. `microsdexp_poll_op()` takes a non-const token pointer because the
  library writes the latch.

## v1.0.8

- **Wrong-mode guard for file-tier calls.** When the cached capability frame
  reports raw block mode (`caps.current_storage_mode != 0`), every file,
  directory, query, format and positioning call fails locally with
  `MICROSDEXP_WRONG_MODE` before any bus traffic: opens, one-shot helpers,
  `exists()`, `is_directory()`, `file_size()`, `file_size64()`, `list_dir()`,
  `format()`, `seek()`, `tell()`, `position()`, `mkdir()`, `rmdir()`,
  `remove()` and the async `begin_open_*()` / `begin_format()` /
  `begin_query()` calls. There is no raw-sector API in this port; a module
  without a capability frame keeps the old behaviour.
- **`samples/position`** teaching sample: `open_read_write()`, `seek()`,
  `tell()`, `position()`, `file_size64()` and the storage-mode check, with
  overlays for the ESP32 DevKitC.

## v1.0.7

- **SEEK / TELL / OPEN_RDWR / FILE_SIZE64 (firmware v19.12+).**
  `microsdexp_open_read_write()` opens a read/write handle without truncating
  (creating a missing file) and resumes the saved cursor when it reopens the
  same path. `microsdexp_seek()` moves the cursor from the start of the file
  with 64-bit offsets, `microsdexp_tell()` reads the 8-byte cursor from the
  module and `microsdexp_position()` returns a cached cursor that refreshes
  with `TELL` after a 5 s idle gap. `microsdexp_file_size64()` returns the
  full 64-bit size; `microsdexp_file_size()` (0x05) stays as a deprecated
  32-bit query. The new calls fail locally with `MICROSDEXP_UNSUPPORTED` when
  the cached capability frame does not advertise bitmap A bit 2 (`SEEK`) or
  bit 3 (`TELL`). In raw storage mode the module NACKs the new commands like
  the other file commands.
- **Lazy read priming.** `microsdexp_open_read()` and `begin_open_read()` /
  `poll_op()` no longer send `READ` at open time; the first `microsdexp_read()`
  or `microsdexp_read_now()` primes the stream. This lets `open_read()` ->
  `seek()` -> `read()` work and keeps read-only handles refusing writes.

## v1.0.6

- `FORMAT` accepts mode `2` to force exFAT in both `microsdexp_format()` and
  `microsdexp_begin_format()`. Mode `0` is automatic (FAT16/FAT32 up to
  32 GiB, exFAT above 32 GiB) and mode `1` forces FAT; other modes are rejected
  locally with `MICROSDEXP_INVALID`.
- `struct microsdexp_caps` now parses `pin_name_scheme` (byte 23) and
  `pin_valid_modes[6]` (bytes 24–29) from the capability frame, with the
  documented fallback for frames that leave those bytes zero. Add
  `microsdexp_pin_name()`, `microsdexp_pin_valid_modes()` and
  `microsdexp_pin_mode_supported()`.
- Pin mode validation uses the capability masks: a pin or mode it does not
  advertise is rejected with `MICROSDEXP_INVALID` before bus traffic. The
  diagnostics report uses the resolved pin names (PA5, PA6, PA7, PA0, PA1,
  PA4).
- Documentation and samples cover the two pin layouts, the capability pin
  fields and exFAT formatting.

## v1.0.5

- A rejected read prime no longer reports a successful async open:
  `microsdexp_poll_op()` returns `MICROSDEXP_ASYNC_IOERR` when the `READ` that
  primes the stream is NACKed, sends `CLOSE_FLUSH` and clears the handle.

## v1.0.4

- A write on a read handle is refused with `MICROSDEXP_INVALID`; no frame is
  sent.
- ADC reads ask for the two bytes the reply carries, so a trailing byte cannot
  reach the next frame.

## v1.0.3

- Add `microsdexp_supports_a()` / `microsdexp_supports_b()` and the
  `MICROSDEXP_CAPA_*` names. `microsdexp_supports()` resolves its argument by
  magnitude, and bitmap A's bits 24-27 are numerically bitmap B's 8-11, so an
  A-high request was answered from bitmap B (the module's `COPY_PROGRESS` read as
  false). `MICROSDEXP_CAP_CRC32` and `MICROSDEXP_CAP_COPY_PROGRESS` are replaced
  by `MICROSDEXP_CAPA_FILE_CRC32_BEGIN` and `MICROSDEXP_CAPA_COPY_PROGRESS`.

## v1.0.2

- Add `MICROSDEXP_CAPB_NEO_LOOP` (bitmap B, bit 26) for the bit-bang NeoPixel
  loop profile. Firmware up to v18.12.80 reported it on bit 22, which the
  header reserves for `UTF8_NAMES`; v18.12.81 and v19.9.2 use
  bit 26, so `microsdexp_supports()` now answers correctly on current firmware.
- Correct the `UTF8_NAMES` note: it is clear on every firmware the 0x45 frame
  reports from v18.12.81 / v19.9.2 (frames up to v18.12.80 set
  it without implementing non-ASCII paths).
- `samples/capabilities` prints `neoLoop` alongside `exFAT` and the raw bitmaps.

## v1.0.1

- Add `MICROSDEXP_CAPB_UTF8_NAMES` (bitmap B, bit 22), the bit a firmware sets
  once its FAT layer accepts non-ASCII UTF-8 paths. Every shipping firmware
  clears it as of v18.12.81 / v19.9.2 (frames up to v18.12.80
  set it while refusing the path - corrected in v1.0.2), so such a path still
  fails to open; query it
  with `microsdexp_supports()` rather than assuming it from the module model. No
  wire change.

## v1.0.0

- Initial native Zephyr C driver (Zephyr 3.7 LTS baseline).
- Devicetree-based bus, address and clock configuration, with a module-specific
  compatible string and binding.
- Zero-heap caller-owned context, fixed buffers, no C++ dependency.
- Synchronous file API plus one-shot write, append and read helpers.
- Optional submit/poll (non-blocking) API via `CONFIG_MICROSDEXP_ASYNC`.
- Directory queries, card information, capability discovery and
  buffer-plus-log diagnostics.
- Expansion-pin digital modes, PWM, ADC and WS2812B bit-bang output.
- Samples: `quickstart`, `basic`, `files`, `async`, `capabilities`, `clock`,
  `pins`, `bitbang`, `throughput`.
