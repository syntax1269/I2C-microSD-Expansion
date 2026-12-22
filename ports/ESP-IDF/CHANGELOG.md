# Changelog

All notable changes to the ESP-IDF component are recorded here. The format
follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the
component uses [semantic versioning](https://semver.org/).

## [0.1.19] - 2026-12-21

### Fixed

- Metadata queries (`FILE_SIZE`, `FILE_SIZE64`, `FILE_EXISTS`, `IS_DIRECTORY`)
  are refused locally with `INVALID` and no bus traffic while a writable
  streaming file session is open. Read-only and append handles may query.
- `sync()` refuses locally with `INVALID` while an asynchronous operation is
  pending; a zero-write write session returns true without polling and
  preserves the latched error. `close()` still performs its close barrier.
- Host tests cover the metadata-query guard, zero-write sync contract and two
  instances at different addresses on one shared bus.

## [0.1.18] - 2026-12-21

### Fixed

- `sync()` preserves a card error reported by the commit wait instead of
  replacing it with `TIMEOUT`.
- Operation waits require a completion state (`TX_READY`, `COMPLETE` or
  `ERROR`) before treating an `opDone` change as completion, so a module reset
  is not reported as success.

## [0.1.17] - 2026-12-20

### Added

- **Registry README.** Include `README.md` in the component package so the
  ESP Component Registry shows the component documentation. Links in the README
  use absolute URLs that resolve from the registry page.

## [0.1.16] - 2026-12-20

### Fixed

- **Registry license text.** Include the MIT `LICENSE` file in the component
  package so the ESP Component Registry serves the license text alongside the
  manifest's `license: "MIT"` declaration.

## [0.1.15] - 2026-12-20

### Added

- **Component manifest license.** `idf_component.yml` now declares the MIT
  license so the component archive passes ESP Component Registry validation.

## [0.1.14] - 2026-12-19

### Changed

- **Six-pin-only canonical pin layout.** `pinNameScheme` is always 1 with
  logical IDs 0=PA0, 1=PA1, 2=PA6, 3=PA7, 4=PA4, 5=PA5 and wire slots 0..5 =
  PA5, PA6, PA7, PA0, PA1, PA4. Retired alternate layout tables and constants
  were removed. Non-zero mask blocks are authoritative; a zero-mask block with
  six pins uses `1F 1D 1D 0D 0F 1F`, any other count reports everything absent,
  and a missing or invalid capability frame uses scheme 1 with all masks `1F`.
- Documentation, examples and wiring notes describe the six-pin layout and
  the voltage limits: VIN accepts 3.3 V or 5 V (one supply only), SDA/SCL are
  translated with the external side VIN-referenced, and expansion pins are
  direct 3.3 V MCU pins that are not 5 V tolerant (absolute maximum
  VDD + 0.3 V, 3.6 V at VDD = 3.3 V).

## [0.1.13] - 2026-12-18

### Fixed

- **Reserved pin-mask bits no longer suppress the fallback.** Capability bytes
  24–29 are masked with `0x1F` before deciding whether the frame advertises pin
  modes; a frame whose only set bits are reserved is treated as a zero-mask
  pre-extension frame, matching the other six ports and the protocol reference.

## [0.1.12] - 2026-12-18

### Fixed

- **Pin fallback corners follow the protocol reference.** A zero-mask
  pre-extension frame with an expansion pin count other than 6 now reports
  scheme 1 with every pin absent; without a valid capability frame, scheme 1
  and mask `1F` on every slot allow modes 0..4 locally.

## [0.1.11] - 2026-12-18

### Fixed

- Legacy queries (`exists`, `isDirectory`, `fileSize`, `listDir`) refuse
  locally with `MICROSDEXP_INVALID` while an async operation is pending; they
  no longer interleave a command with the pending operation.

## [0.1.10] - 2026-12-17

### Added

- **Typed bitmap-B bits: `CapBBit` and `supportsB(CapBBit)`.** Bitmap B uses
  wire bit numbers (`EXFAT` = bit 8, `BLOCK_MODE_PERSIST` = bit 4,
  `NEO_LOOP` = bit 10). `supportsB()` now takes `CapBBit`, so a legacy shifted
  `MICROSDEXP_CAPB_*` mask or a `CapABit` value fails to compile. The legacy
  shifted masks remain for `supports()`, whose mapping is stated once in the
  protocol reference next to the wire-numbered tables.
- **`MICROSDEXP_CAPB_BLOCK_MODE_PERSIST` and
  `MICROSDEXP_CAPB_BLOCK_ERASE_IOCTL`** legacy `supports()` masks.

### Fixed

- **Documentation and example use bitmap B wire bit numbers** (`bit 8` for
  exFAT, `bit 6` for `UTF8_NAMES`). The basic example calls
  `supportsB(CapBBit::EXFAT)` and `supportsB(CapBBit::UTF8_NAMES)`.

## [0.1.9] - 2026-12-17

### Fixed

- **A finished async token is latched.** `pollOp()` stores the completion result
  on the `MicroSDExpOp` token and returns it on later polls without reading a
  STATUS frame, so a later operation's frame cannot answer an earlier token. A
  failed STATUS read still leaves the operation pending. `pollOp()` takes the
  token by non-const reference because the library writes the latch.

## [0.1.8] - 2026-12-17

### Added

- **Wrong-mode guard for file-tier calls.** When the cached CAPABILITIES frame
  reports raw block mode (byte 21 != 0), every file, directory, query, format
  and positioning call fails locally with `MICROSDEXP_WRONG_MODE` (11) before
  any bus traffic: `openWrite()`, `openRead()`, `openReadWrite()`,
  `openAppend()`, `exists()`, `isDirectory()`, `fileSize()`, `fileSize64()`,
  `listDir()`, `format()`, `seek()`, `tell()`, `position()`, `mkdir()`,
  `rmdir()`, `remove()`, the legacy query/append path and the async
  `beginOpen*()` / `beginFormat()` / `beginQuery()` calls. There is no
  raw-sector API in this port; a module without a capability frame keeps the
  old behaviour.
- **`examples/FilePosition`** teaching example: `openReadWrite()`,
  `seek()`, `tell()`, `position()`, `fileSize64()` and the storage-mode check.

## [0.1.7] - 2026-12-17

### Added

- **SEEK / TELL / OPEN_RDWR / FILE_SIZE64 (firmware v19.12+).**
  `openReadWrite()` opens a read/write handle without truncating (creating a
  missing file) and resumes the saved cursor when it reopens the same path.
  `seek(offset, origin)` moves the cursor from the start of the file, with
  64-bit offsets. `tell(&cursor)` reads the 8-byte cursor from the module and
  `position()` returns a cached cursor that refreshes with `TELL` after a 5 s
  idle gap. `fileSize64(path)` and `fileSize64(path, &size)` return the full
  64-bit size; `fileSize()` (0x05) stays as a deprecated 32-bit query. The new
  calls are refused locally with `MICROSDEXP_UNSUPPORTED` when the cached
  capability frame does not advertise bitmap A bit 2 (`SEEK`) or bit 3
  (`TELL`). In raw storage mode the module NACKs the new commands like the
  other file commands.

### Changed

- **Lazy read priming.** `openRead()` (and `beginOpenRead()` / `pollOp()`) no
  longer sends `READ` at open time; the first `read()` or `readNow()` primes
  the stream. This lets `openRead()` -> `seek()` -> `read()` work and keeps
  read-only handles refusing `write()`.

## [0.1.6] - 2026-12-15

### Added

- **`FORMAT` mode 2 (force exFAT).** `format()` and `beginFormat()` accept
  modes `0` (auto), `1` (force FAT) and `2` (force exFAT). Other values are
  rejected with `MICROSDEXP_INVALID` before bus traffic. Mode `0` chooses
  FAT16/FAT32 on cards up to 32 GiB and exFAT above 32 GiB.
- **Per-pin capability discovery.** `Capabilities` now exposes
  `pinNameScheme` and `pinValidModes[6]` from bytes 23..29 of the
  `CAPABILITIES` frame, with the fallback by pin count for pre-extension
  frames. `pinSlotName()`, `pinName()`, `pinModeMask()` and
  `pinSupportsMode()` resolve names and valid modes.
- **Local pin-mode validation.** `setPinMode()`, `pwmWrite()` and `adcPin()`
  reject a pin or mode the board does not advertise with
  `MICROSDEXP_INVALID` before sending a command. `diagnostics()` prints pin
  names from the capability frame.

### Changed

- Documentation and examples describe the six-pin layout
  (PA5/PA6/PA7/PA0/PA1/PA4) and exFAT formatting.

## [0.1.5] - 2026-12-13

### Fixed

- **A rejected read prime no longer reports a successful async open.** When
  `beginOpenRead()` completes and the `READ` that primes the stream is NACKed,
  `pollOp()` returns `MICROSDEXP_ASYNC_IOERR`: it sends `CLOSE_FLUSH`, clears
  the handle and keeps `NO_FILE`, instead of reporting the open as finished.

## [0.1.4] - 2026-12-12

### Fixed

- **A failed post-open STATUS no longer seeds the commit baseline.**
  `openWrite()` and `openRead()` set the baseline only when the STATUS read
  succeeds; a read open whose prime is rejected closes the module file and
  returns `NO_FILE`.
- **A write on a read handle is refused** with `MICROSDEXP_INVALID` and no bus
  transfer.
- **ADC reads ask for two bytes**, so a trailing byte cannot reach the next
  frame.
- **`begin()` creates the bus on the controller you request**, default
  `I2C_NUM_0`.

## [0.1.3] - 2026-12-05

### Fixed

- **A bitmap-A bit above 15 could be answered from bitmap B.** `supports()`
  picks the bitmap from the mask magnitude, and bitmap A's bits 24-27 are
  numerically bitmap B's 8-11, so `supports(1 << 24)` tested B8 (`EXFAT`) and
  `supports(caps.FILE_CRC32_RESULT)` would have answered `NEO_LOOP`. Measured in
  hardware testing: an A24-only frame returned false, a B8-only frame returned true, and
  the module's own frame lost `COPY_PROGRESS` (A27) to reserved B11.

### Added

- **`CapABit` + `supportsA()` / `supportsB()`.** Bitmap A bits 16..31 are named
  by `CapABit::CARD_PRESENT`, `FILE_CRC32_BEGIN`, `FILE_CRC32_RESULT` and
  `COPY_PROGRESS`, and read with `supportsA()`; `supportsB(1 << 8)` reaches
  bitmap B without the `1<<16` offset. `MICROSDEXP_CAP_CRC32` and
  `MICROSDEXP_CAP_COPY_PROGRESS` are gone: they named A25/A27 with plain mask
  values, which `supports()` could only answer from bitmap B. `supports()`
  keeps its behaviour and remains the entry point for A bits 0..15 and B bits
  16..31, so existing sketches compile unchanged.

## [0.1.2] - 2026-12-05

### Added

- **`MICROSDEXP_CAPB_NEO_LOOP` — bitmap B, bit 26** (bit-bang NeoPixel loop
  profile `0x03`). It was on bit 22 in firmware up to v18.12.80, which
  collided with `MICROSDEXP_CAPB_UTF8_NAMES`; v18.12.81 and v19.9.2 publish it on bit 26.
- The example prints both raw bitmaps next to the formatted answers, so a frame
  that disagrees with its own firmware is visible instead of prettified.

### Fixed

- **`MICROSDEXP_CAPB_UTF8_NAMES` is documented as unset.** The 0.1.1 note claimed
  every shipping firmware clears bit 22, which the frames contradicted;
  the firmware now clears it. Banner identifies the firmware, frame describes
  features, reserved bits may be set — `supports()` is advisory, not a gate.

## [0.1.1] - 2026-12-05

### Added

- **`MICROSDEXP_CAPB_UTF8_NAMES` — bitmap B, bit 22.** The protocol bit a
  firmware sets once its FAT layer accepts non-ASCII UTF-8 paths. Every shipping
  firmware clears it as of v18.12.81 / v19.9.2 (frames up to
  v18.12.80 set it while refusing the path - corrected in 0.1.2), so a path
  containing a byte >= 0x80
  still fails with the component's open error (`ERR_OPEN` on the wire); query it
  with `supports()` rather than assuming the capability from the module model. No
  wire change.

## [0.1.0] — initial public release

### Added

- Native ESP-IDF host library (`i2c_microsd_expansion`) for the I²C microSD
  Expansion module, built on `driver/i2c_master.h` (ESP-IDF 5.2+).
- Streaming and one-shot file API: `openWrite` / `openRead` / `openAppend`,
  `write` / `read` / `sync` / `close`, and `writeText` / `writeFile` /
  `appendText` / `appendFile`.
- Directory operations (`mkdir`, `rmdir`, `remove`, `listDir`) and checked
  query overloads for `exists`, `fileSize` and `isDirectory`.
- Card and module information: `cardInfo`, `volumeName`, `moduleClockHz`,
  `temperatureK`, `adcPA5` / `adcPin`, and the three-line identification
  banner through `version()` / `firmwareBanner()`.
- Capability discovery with feature bits, so firmware can adapt to the module
  revision instead of guessing from a version string.
- Expansion-pin control (digital output, input, pull-up, PWM), persistence via
  `savePINMode()`, and the module-side bit-bang engine for WS2812B frames and
  timed pin scripts.
- Non-blocking submit/poll API (`beginOpenWrite`, `pollOp`, `writeNow`,
  `readNow`, `beginClose`) that never sleeps.
- One-page diagnostics report, both as a caller-owned buffer and through
  `ESP_LOGI`.
- Two bus-ownership modes: a component-owned bus created from pins, or a
  caller-owned `i2c_master_bus_handle_t` shared with other devices.
- 22 example projects covering storage, robustness, pins, multiple modules and
  browser-based file managers, each heavily commented for first-time users.
- Sphinx documentation for Read the Docs, plus a technical wiki covering the
  wire protocol, status polling, error codes and the bit-bang engine.

[0.1.0]: https://github.com/syntax1269/I2C_microSD_Expansion_ESP-IDF/releases/tag/v0.1.0
