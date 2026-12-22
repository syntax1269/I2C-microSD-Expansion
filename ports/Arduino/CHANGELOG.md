# Changelog

All notable changes to the Arduino host library are documented here. The format
is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the
project follows [Semantic Versioning](https://semver.org/spec/v2.0.0.html).


## [0.1.77] - 2026-12-22

### Fixed

- Metadata queries (`FILE_SIZE`, `FILE_SIZE64`, `FILE_EXISTS`, `IS_DIRECTORY`)
  stay refused locally with `INVALID` and no bus traffic after a read starts on
  a read/write streaming handle.
- `sync()` waits for written bytes after a read starts on a read/write handle.

## [0.1.76] - 2026-12-21

### Fixed

- Metadata queries (`FILE_SIZE`, `FILE_SIZE64`, `FILE_EXISTS`, `IS_DIRECTORY`)
  are refused locally with `INVALID` and no bus traffic while a writable
  streaming file session is open, so a query cannot replace the commit counter
  that `sync()` watches. Read-only and append handles may query.
- `sync()` refuses locally with `INVALID` while an asynchronous operation is
  pending; a zero-write streaming session returns true without polling and
  preserves any latched error; `close()` still performs its close barrier.
- Host tests cover the metadata-query guard, zero-write sync contract and two
  modules at different addresses on one shared bus.

## [0.1.75] - 2026-12-21

### Fixed

- `sync()` preserves a card error reported by `waitForCommitted()` instead of
  replacing it with `TIMEOUT`.
- Operation waits require a completion state (`TX_READY`, `COMPLETE` or
  `ERROR`) before treating an `opDone` change as completion, so a module reset
  is not reported as success. Applies to the full and Tiny builds.

## [0.1.74] - 2026-12-21

### Fixed

- `pinNameScheme` is always stored as `1`, normalizing any other scheme byte,
  and non-zero advertised pin masks are kept for all six slots regardless of
  `expansionPinCount`.

## [0.1.73] - 2026-12-19

### Changed

- **Six-pin-only canonical pin layout.** The library now always reports
  `pinNameScheme` 1 with logical IDs 0=PA0, 1=PA1, 2=PA6, 3=PA7, 4=PA4,
  5=PA5 and wire slots 0..5 = PA5, PA6, PA7, PA0, PA1, PA4. Retired alternate
  layout constants and tables were removed. Non-zero mask blocks are
  authoritative; a zero-mask block with six pins uses `1F 1D 1D 0D 0F 1F`, a
  zero-mask block with any other count reports everything absent, and a
  missing or invalid capability frame uses scheme 1 with all masks `1F`.
- Documentation, examples and wiring notes describe the six-pin layout and
  the voltage limits: VIN accepts 3.3 V or 5 V (one supply only), SDA/SCL are
  translated with the external side VIN-referenced, and the expansion pins
  are direct 3.3 V MCU pins that are not 5 V tolerant (absolute maximum
  VDD + 0.3 V, 3.6 V at VDD = 3.3 V).

## [0.1.72] - 2026-12-18

### Fixed

- **Pin fallback corners follow the protocol reference.** `fallbackPinModeMask()`
  now reports every pin absent for a zero-mask pre-extension frame whose pin
  count is not 6; a missing capability frame uses scheme 1 with mask `1F` on
  every slot.

## [0.1.71] - 2026-12-18

### Fixed

- **`pushWriteBlock()` has a wall-clock bound.** A write path that keeps
  NACKing now stops at `scaleTimeout(I2CMICROSD_COMMIT_TIMEOUT_MS)` with
  `MICROSDEXP_TIMEOUT` instead of retrying through the full 400/1200-attempt
  schedule; the final wait is clamped to the remaining budget.

## [0.1.70] - 2026-12-18

### Fixed

- Legacy queries (`exists`, `isDirectory`, `fileSize`, `listDir`) refuse
  locally with `MICROSDEXP_INVALID` while an async operation is pending; they
  no longer interleave a command with the pending operation.

## [0.1.69] - 2026-12-18

### Fixed

- **`writePushes()` and `writeNacks()` reset in `begin()`.** A re-begin starts
  a new session, so the counters no longer include pushes and NACKs from a
  previous connection. `_pushAttempts` resets with them; the adaptive pacing
  wait is kept across a reconnect.
- **Write-pacing counters documented.** `docs/api.rst` now describes
  `writePushes()` and `writeNacks()`, `README.md` mentions them next to
  `write()`, and `keywords.txt` lists both methods.

## [0.1.68] - 2026-12-17

### Added

- **Typed bitmap-B bits: `CapBBit` and `supportsB(CapBBit)`.** Bitmap B uses
  wire bit numbers (`EXFAT` = bit 8, `BLOCK_MODE_PERSIST` = bit 4,
  `NEO_LOOP` = bit 10). `supportsB()` now takes `CapBBit`, so a legacy shifted
  `MICROSDEXP_CAPB_*` mask or a `CapABit` value fails to compile. The legacy
  shifted masks remain for `supports()`, whose mapping is stated once in the
  protocol reference next to the wire-numbered tables.
- **`MICROSDEXP_CAPB_BLOCK_MODE_PERSIST` and
  `MICROSDEXP_CAPB_BLOCK_ERASE_IOCTL`** legacy `supports()` masks.

## [0.1.67] - 2026-12-17

### Fixed

- **A finished async token is latched.** `pollOp()` stores the completion result
  on the `MicroSDExpOp` token and returns it on later polls without reading a
  STATUS frame, so a later operation's frame cannot answer an earlier token. A
  failed STATUS read still leaves the operation pending. `pollOp()` takes the
  token by non-const reference because the library writes the latch.

## [0.1.66] - 2026-12-17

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

## [0.1.65] - 2026-12-17

### Added

- **File positioning: `seek()`, `tell()`, `position()` and `openReadWrite()`.**
  `seek(offset, origin)` moves the open file's cursor to a 64-bit byte offset
  from the start (`MICROSDEXP_SEEK_ORIGIN_START`, the only origin; anything
  else is rejected with `MICROSDEXP_INVALID` before bus traffic). A read
  handle may seek past EOF (the next `read()` returns 0 bytes); a write or
  read/write handle may seek at most to the file size. Append handles, active
  read streams and closed handles are refused. `tell(uint64_t*)` reads the
  module's authoritative 64-bit cursor; `position()` returns the cached cursor
  and refreshes it with `TELL` when the cache is invalid or older than 5 s.
  `openReadWrite(path)` opens `CMD_OPEN_RDWR` (`0x3E`) without truncating and
  resumes the module's preserved cursor when the path matches the previous
  file (clamped to the file size); a missing file is created and a different
  path starts at offset 0. Requires firmware with capability A bits 2
  (`SEEK`) and 3 (`TELL`), such as v19.12+; when the cached capability frame
  lacks them the calls fail with `MICROSDEXP_UNSUPPORTED`.
- **`fileSize64(path)` and `fileSize64(path, uint64_t*)`.** 64-bit file size
  through `CMD_FILE_SIZE64` (`0x3F`): path plus STOP enqueues the query, then
  8 bytes little-endian are read. Authoritative for files at or above 4 GiB; a
  missing file reports 0 with a successful return. `fileSize()` stays as the
  deprecated 32-bit query.

### Changed

- **`openRead()` primes the read stream lazily.** Opening no longer sends
  `READ`; the first `read()` (or `readNow()` in the non-blocking API) primes
  it, so `openRead()` -> `seek()` -> `read()` works. A failed prime closes the
  module's file and reports `MICROSDEXP_NO_FILE`, as before. `write()` on a
  read-only handle stays refused. The same lazy priming applies to
  `openReadWrite()`.

## [0.1.64] - 2026-12-15

### Added

- **`FORMAT` mode `2` forces exFAT.** `format()` and `beginFormat()` accept
  modes `0` (auto), `1` (force FAT) and `2` (force exFAT); other values are
  rejected with `MICROSDEXP_INVALID` before any bus traffic. Auto selects
  FAT16/FAT32 up to 32 GiB and exFAT above; mode 2 needs firmware with exFAT
  support and a card of at least 512 MiB.
- **Per-pin capability metadata.** `Capabilities` now exposes
  `pinNameScheme` (byte 23) and `pinValidModes[6]` (bytes 24–29).
  `pinName()` resolves the board labels (PA6/PA7 for logical IDs 2/3), and
  `pinModeMask()` / `pinSupportsMode()` resolve the valid modes, including the
  six-pin fallback when older firmware leaves bytes 23–29 zero.
  `setPinMode()`, `pwmWrite()` and `adcPin()` check the mask locally before
  sending a command; `diagnostics()` prints the resolved pin names.

### Fixed

- **Pin-mode validation matches the hardware.** PA6 and
  PA7 reject PWM mode `1`; PA0 rejects PWM and analog input; PA1 rejects analog
  input. Unsupported pins and modes return `MICROSDEXP_INVALID` with no traffic.

## [0.1.63] - 2026-12-14

### Changed

- **Streamed writes pace themselves from the module's drain time.**
  `pushWriteBlock()` kept its retry wait in a local variable, so every 64 B
  block restarted the ramp at 2 ms and paid several NACKs before it reached the
  real drain time. The wait is now an instance value: seeded from the measured
  drain time, +2 ms on a NACK, -1 ms on every accepted push, and never reset
  per block. The `rxFree` gate is gone; a STATUS read every 16 pushes still
  reports `ST_ERROR`. Reading STATUS on the first attempt of every block cost
  0.3-0.6 ms of that block; it now runs once per 16 pushes. A 128 KiB stream
  through `openWrite()`/`write()` reads 41-49 KB/s (was 35-42).

### Added

- `writePushes()` and `writeNacks()` report the WRITE pushes a streamed write
  made and how many the module NACKed, so a host can measure the pacing cost.

### Removed

- `I2CMICROSD_FLOW_POLL_MS` and the unused `_flowPollMs` member. The self-paced
  write no longer polls `rxFree`.

## [0.1.62] - 2026-12-13

### Fixed

- **`length()` now reports real byte counts.** `fileWrite()` and `fileRead()`
  add the bytes they moved to the handle, and the count is 32-bit, so it does
  not wrap inside a card-sized file. The accessor returned 0 before.
- **A second `openFile()` no longer leaves a stale open handle.** One handle
  per instance is rebound by the next successful open, so a pointer taken before
  it names the new file and must be treated as invalid; `api.rst` and the C-API
  block now say that instead of claiming the old handle reports `isOpen() ==
  false`. A failed `openFile()` now marks the handle closed.

## [0.1.61] - 2026-12-13

### Fixed

- **A rejected read prime no longer reports a successful async open.** When
  `beginOpenRead()` completes and the `READ` that primes the stream is NACKed
  (a bus glitch, or a module still restarting), `pollOp()` now reports
  `IoError`: it sends `CLOSE_FLUSH`, clears the handle and keeps `NO_FILE`.
  Before, it reported `Ok` for a handle whose stream was never started.

## [0.1.60] - 2026-12-13

### Changed

- **The public header carries API only, not layout.** The file handle moved to
  `src/detail/MicroSDExpFile.h` and lost the internal `_pad` and `dummy`
  fields. A sketch now treats `MicroSDExpFile *` as an opaque token: the
  instance owns it, and `isOpen()`, `lastError()` and `length()` are the only
  supported reads.
- **`pollOp()` returns `MicroSDExpOpStatus`, not `int`.** The poll outcome
  (`Busy`, `IoError`) and the operation outcome (`Ok`, `Failed`) are separate
  enumerators, so a module error code can no longer look like "busy". After
  `Failed`, `lastError()` holds the mapped code. `MICROSDEXP_ASYNC_BUSY`,
  `MICROSDEXP_ASYNC_OK`, `MICROSDEXP_ASYNC_IOERR` and the new
  `MICROSDEXP_ASYNC_FAILED` alias the enumerators, so older sketches still
  compile.
- **The async token is library-owned.** `MicroSDExpOp` keeps its four bytes in
  the caller (still zero heap) but no longer exposes `doneBefore`, `kind` and
  `reserved`. Only the library writes the token; `kind()` reports the
  operation it names.

### Added

- **Documented contracts for the file calls.** `openWrite`, `openRead`,
  `openAppend`, `write`, `read`, `sync`, `close`, `writeFile`, `writeText`,
  `appendFile` and `appendText` now state path limits, whether `len == 0`
  succeeds, what a short count means, and which state they need.
- **Documented ownership for the C-style layer.** `openFile()` and its helpers
  now say who owns the handle, how long the pointer stays valid, and that the
  instance passed to `openFile()` must be the one the handle came from.

### Fixed

- **The C-style helpers report the close error.** `fileClose()` now stores the
  module error code in the handle before it marks it closed, so
  `lastError()` reflects a failed close.
- **`SensorRingLogger` polls each token once.** It polls the open result into a
  saved value instead of reading the same token twice.

## [0.1.59] - 2026-12-12

### Fixed

- **A read that runs out of time reports a failure.** The tiny core now sets
  `MICROSDEXP_TIMEOUT` when its budget expires, instead of returning the bytes
  received with a success code.
- **A failed post-open STATUS no longer seeds the commit baseline.** The
  baseline is set only when the STATUS read succeeds. A read open whose prime
  is rejected closes the module file and returns `NO_FILE`; it does not report
  an open handle with no stream.
- **A write on a read handle is refused.** `write()` and `writeNow()` return
  `MICROSDEXP_INVALID` without a bus transfer.
- **ADC reads ask for the two bytes the reply carries**, so a trailing byte
  cannot reach the next frame.
- **AVR diagnostics use integer math**, and `listDir()` writes its terminator
  once.

## [0.1.58] - 2026-12-08

### Added

- **`I2CMICROSD_TINY_TRANSPORT_WIRE` — the tiny file core on `Wire`.** The
  flavor no longer needs a USI part: build with
  `-DTinyi2cStorage -DI2CMICROSD_TINY_TRANSPORT_WIRE=1` and the same reduced
  core (8.3 names, 16-byte chunks, poll budgets) drives `Wire`, which is what a
  Nano/Uno, ESP8266 or ESP32 already has. The switch changes the transport
  object, not the API; on an Uno, `examples/Tiny85_16B` builds at 7094 bytes of
  flash and 341 bytes of SRAM. Verified on an ESP8266 ESP-01s (1 MB, SDA on
  GPIO0 and SCL on GPIO2): 243,780 bytes of flash, and a 64-byte write,
  read-back and remove round trip passes.
- **A wrong pairing fails at the include.** `-DTinyi2cStorage` on a target with
  no USI now stops on a header `#error` that names the supported part class and
  `I2CMICROSD_TINY_TRANSPORT_WIRE`, instead of a missing `TinyWireM.h` that
  reads like a library bug. The USI path is unchanged: TinyWireM is included
  unconditionally there, so arduino-cli still discovers the dependency.

### Fixed

- **Tiny error codes come from the transport that produced them.** Wire numbers
  its failures 1 = data too long, 2 = NACK on address, 3 = NACK on data, 5 =
  timeout; USI/TinyWireM numbers them 1 = NACK on address, 2 = NACK on data, 5
  = data collision, with 3/4/8/9 as other bus or staging-buffer states. The
  tiny core had the Wire table hard-coded, so an absent module on an ATtiny
  reported `MICROSDEXP_OVERFLOW` where it should report `MICROSDEXP_NO_MODULE`.
  Each transport now maps its own table; the ATtiny example is unchanged at
  4720 bytes of flash and 147 bytes of SRAM.

## [0.1.57] - 2026-12-08

### Added

- **`I2CMICROSD_TINY_PINS` — expansion-pin control in the tiny flavor.**
  Opt-in with `-DI2CMICROSD_TINY_PINS=1`: `setPinMode()`, `writePin()`,
  `pwmWrite()` and `savePINMode()` then drive the module's six spare pins, so a
  tiny sketch can blink an LED without spending one of its own five GPIO pins.
  Measured on an ATtiny85 at 8 MHz internal: 284 bytes of flash in a sketch that
  sets a mode, drives a pin, writes a PWM duty and saves the configuration
  (1262 → 1546 bytes), and no SRAM.
- **`I2CMICROSD_TINY_APPEND` — drop append from the tiny flavor.** Set `0` to
  remove `openAppend()`, `appendFile()`, `appendText()` and the saved append
  path. Measured on the same part with `examples/Tiny85_16B`: 4720 → 4478 bytes
  of flash and 147 → 122 bytes of SRAM.

### Changed

- **The `Tinyi2cStorage` flavor is its own reduced implementation**
  (`src/I2C_microSD_Expansion_Tiny.cpp`) instead of the full protocol core with
  pieces switched off. It keeps the file core — `begin()`, `openWrite()`,
  `openRead()`, `openAppend()`, `write()`, `read()`, `sync()`, `close()`,
  `exists()`, `fileSize()`, `remove()`, the one-shot helpers, the error accessors
  and the C-style file API — and leaves out capability discovery, directory
  listing, `diagnostics()`, `version()`/`moduleClockHz()`, `setClock()`,
  `format()`, `reboot()`, the ADC/temperature queries, bit-bang and the
  non-blocking API. The wire protocol is unchanged: repeated-START reads, an
  `opDone` baseline before every command, the CLOSE_FLUSH barrier and the
  commit-byte target before `close()` returns. `examples/Tiny85_16B` drops from
  6624 to 4720 bytes of flash and from 209 to 147 bytes of static RAM, and a
  DS18B20 logger that appends each reading and shows live status on a 128×64
  SSD1306 fits in 7932 bytes (96%).
- **Tiny timeouts are fixed poll budgets instead of `millis()` scaling.** The USI
  runs at one fixed clock and TinyWireM has no `setClock()`, so
  `I2CMICROSD_TINY_OP_POLLS` (12000 STATUS polls, about 17 s at 100 kHz) and
  `I2CMICROSD_TINY_COMMIT_POLLS` (24000, about 34 s) replace the wall-clock
  scaler. The tiny build calls neither `millis()` nor `delay()`.
- **Tiny staging buffer is 16 bytes** (`I2CMICROSD_SCRATCH_BYTES`), enough for
  the 12-byte STATUS frame and one 16-byte chunk.

The flavor must be defined for the whole build (`-DTinyi2cStorage`), not only in
the sketch: a `#define` in the `.ino` does not reach the library's own
translation units, so the link resolves to the full `Wire` core and the tiny
implementation is never compiled. `examples/Tiny85_16B` built that way measures
7536 bytes of flash and 171 bytes of SRAM instead of 4720 / 147.

## [0.1.56] - 2026-12-05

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

## [0.1.55] - 2026-12-05

### Added

- **`MICROSDEXP_CAPB_NEO_LOOP` — bitmap B, bit 26.** Names the bit-bang NeoPixel
  loop profile (`0x2B`-`0x2E`, profile `0x03`). Firmware up to v18.12.80
  reported the profile on bit 22, which this header reserves for `UTF8_NAMES`;
  v18.12.81 and v19.9.2 moved it to bit 26.

### Fixed

- **`MICROSDEXP_CAPB_UTF8_NAMES` is documented as unset.** The 0.1.54 note said
  every shipping firmware clears bit 22; the frames did not (v18.12.80 set it
  without implementing the path). v18.12.81 and v19.9.2 make that statement
  true, and `supports()` stays advisory: the `0x0F` banner identifies the
  firmware, the `0x45` frame describes features, and a reserved bit may arrive
  set — never infer "unsupported" from a bit you do not recognise.

## [0.1.54] - 2026-12-05

### Added

- **`MICROSDEXP_CAPB_UTF8_NAMES` — bitmap B, bit 22.** Names the protocol bit a
  firmware sets once its FAT layer accepts non-ASCII UTF-8 paths. Every shipping
  firmware clears it as of v18.12.81 / v19.9.2 (earlier frames,
  v18.12.80 included, set the bit while refusing the path - corrected in 0.1.55),
  so a path containing a byte >= 0x80
  still fails with the port's open error (`ERR_OPEN` on the wire); test the bit
  with `supports()` instead of assuming the capability from the module model. No
  wire change.

## [0.1.53] - 2026-12-04

### Fixed

- **`listDir()` no longer reports a false empty directory right after a failed
  open.** The module latches an error and clears it by consuming the next
  operation, throwing that operation's result away, so a listing submitted
  straight after a failed `openRead()` came back with zero entries and
  `MICROSDEXP_OPEN_FAIL` although the directory was intact (measured at 400 kHz and 1 MHz). `listDir()` now reads STATUS first and, when the
  module still reports `ST_ERROR`, returns 0 with the refusal instead of
  submitting a listing whose completion accounting cannot be trusted. The
  next `listDir()` after any successful operation lists normally. A throwaway
  listing would hide the failure entirely, but on the ATmega328P it can block
  for tens of seconds waiting on an operation the module already swallowed, so
  that path reports rather than retries.

### Documentation

- The README states the 8-bit `requestFrom()` ceiling: `Wire` cannot return more
  than 32 bytes in one transfer, firmware v18.12.80's banner is exactly 32 bytes
  including its final newline so it arrives complete here, and a longer banner
  would need the chunked read the `Tinyi2cStorage` build already performs. The
  old text suggested a 96-byte buffer without mentioning the cap.

## [0.1.52] - 2026-11-23

### Added

- **Capability discovery**: `CMD_CAPABILITIES (0x45)` plus `Capabilities`,
  `capabilities()` and `supports(bit)`. The 32-byte frame is parsed field-by-field
  (no struct overlay), with CRC-16/CCITT-FALSE validation over bytes 0..29.
  `begin()` queries it opportunistically; a NACK from older firmware reports
  `MICROSDEXP_UNSUPPORTED` (new error code 10) and is **non-fatal**.
- **One-shot file helpers**: `writeText()` / `writeFile()` create or truncate,
  write, commit and close in one call; `appendText()` / `appendFile()` append
  atomically (no `close()` needed). The streaming API is unchanged.
- **`pwmWrite(pin, duty)`** — explicit PWM output: send duty `0..255` as the
  raw control byte after `setPinMode(pin, MICROSDEXP_PIN_MODE_PWM_OUTPUT)`.
  PA0 is rejected; PA7 is a threshold output. New `examples/PwmFade/`.
- **`moduleClockHz()`** — measured CPU clock from `CMD_MODULE_CLOCK` (`0x1B`,
  4 bytes LE). `firmwareClockHz()` is now a deprecated alias.
- **`readPinMode()` / `readAllPinModes()`** — read `CMD_PIN_MODE_READ` (`0x1E`),
  six bytes in PA5, PA6, PA7, PA0, PA1, PA4 order (`0..4` = mode, `0xFF` =
  pin absent). Unknown pin IDs return `false` with `0xFF`.
- **`volumeName()`** — read the NUL-terminated FAT label from `CMD_VOLUME_NAME`
  (`0x1F`, 16 bytes).
- Protocol constants for all three commands plus `MICROSDEXP_PIN_MODE_*`
  values. Minimal builds get no-op fallbacks for the new queries; Tiny builds
  cull them along with the other optional query APIs.
- **`setClock()` / `readClock()`** — checked, full-year access to the module's
  software RTC date/time (`CMD_CLOCK` / `0x0E`). The wire carries
  six bytes `[year-2000, month, day, hour, minute, second]`; the read returns
  that same layout and converts the year back. `setClock()` rejects years
  outside `2000..2255` with `MICROSDEXP_INVALID`; `readClock()` returns `false`
  with `MICROSDEXP_INVALID` on a short frame. Full builds only, guarded like
  `setClockTime()`. Added the `MICROSDEXP_CMD_CLOCK` protocol constant.
- **`SetClock` example** — sets a realistic date/time at startup, verifies it
  with `readClock()`, writes a file so FAT timestamps are correct, and prints
  `diagnostics()`.

### Changed

- **`version()` now returns the whole identification banner.** CMD `0x0F`
  answers with three NUL-terminated lines (version, product, copyright) and no
  clock; `version()` returns that text and its length instead of scanning for a
  dotted token. Buffers must hold the full banner (~72 bytes + NUL); 0 with
  `MICROSDEXP_INVALID` is returned otherwise. `firmwareBanner()` is unchanged.
- **`diagnostics(Print&)` field order/layout updated**: protocol version before
  firmware banner, plus `Volume Name`, `Module Clock` and `PIN PA5`…`PIN PA4`
  rows (`0xFF` prints as `absent`). Minimal/Tiny builds print
  `n/a (build flavor)` for the new rows. A new `Current Date/Time` row
  (`YYYY-MM-DD HH:MM:SS`) now follows `Module detected:` immediately (`n/a`
  when the read fails, `n/a (build flavor)` in minimal/Tiny builds); all other
  rows are unchanged.
- README, `docs/api.rst`, `docs/protocol.md` and the wiki protocol reference
  document the RTC read support and the new API/example.
- Web examples now use 96-byte version buffers and keep the JSON `version`
  field on the banner's first line.
- Docs/wiki/protocol tables updated for the new banner and commands.

### Documentation

- **Every example rewritten as a tutorial.** Each sketch now opens with what you
  will learn, what you need and what you should see, and explains the reasoning
  behind each block (checked returns, buffer bounds, cleanup, timeouts) instead
  of restating the code. Failure messages read as guidance rather than test
  verdicts.
- **README, docs and wiki aligned with the code.** Corrected the openFile()
  example type, removed stale pairings in the examples index, documented the
  capability-discovery and non-blocking APIs (previously missing from the API
  reference), listed the two missing error codes, and matched every example in
  the index to a real file.
- **Sphinx builds clean for Read the Docs** with warnings treated as errors;
  `docs/conf.py` now reports the real library version.
- **Memory guidance instead of a build-lab table** — the wiki page now explains
  which flavor fits which board and what it costs, with the old compile-matrix
  internals removed.
- Five examples that had no README (`AsyncWrite`, `CheckedQueries`,
  `OneShotFiles`, `PwmFade`, `TwoInstances`) now have one, and all text files
  are normalized to LF with a `.gitattributes` for consistent checkouts.

## [0.1.50] - 2026-11-20

### Added (expansion pins)

- Pin IDs `MICROSDEXP_PIN_PA0` (0), `PA1` (1), `PA4` (4) and reserved `PF7` (7)
  join PA5/PA6/PA7. `setPinMode()` / `writePin()` dispatch to the new
  `0x32`–`0x38` commands, and `adcPin(pin)` reads PA5 or PA4 (`adcPA5()` is now
  a wrapper). PA0 is digital-only; PA1 adds PWM; PA4 adds ADC (AIN24).

### Added

- **`cardPresent()`** — check whether a card is inserted before file I/O,
  with a dedicated `MICROSDEXP_NO_CARD` error. The module itself NACKs card
  commands while no card is inserted.
- **`QuickStart`** — the first example: write a short file and read it back,
  no CRC or helper functions. Listed ahead of the verification-oriented
  examples in the README and API docs.
- Four new examples: `SensorRingLogger` (500 Hz sampling into a 512-byte SRAM
  ring, drained with `writeNow()` / `committedBytes()`), `ConfigSaveLoad`
  (checked `exists()` / `fileSize()` plus a staged temp + remove + rewrite
  settings update), `DualModuleMirror` (two modules on one bus with
  `stickyError()` failover) and `ThresholdBitbangAlert` (CSV logging plus a
  module-side strobe script on PA6).

### Fixed

- **`pollOp()` no longer leaves a phantom open file.** When an async OPEN
  completed with a module error, the OPEN_WRITE/OPEN_READ side effects were
  applied before `st.error` was examined: `fileOpen()` stayed true and a
  failed OPEN_READ even primed a spurious READ. Failed opens now clear
  `_fileOpen` / `_readStarted` instead.
- **Abandoned async ops no longer wedge an instance.** `reboot()` and `begin()`
  now clear `_asyncPending` and the optimistic file state, and synchronous file
  calls made while an op is pending return `MICROSDEXP_INVALID` instead of
  silently interleaving with the module's in-flight operation.
- **Mutating housekeeping now respects the single open handle.** `mkdir()`,
  `rmdir()` and `remove()` return `MICROSDEXP_INVALID` while a file is open
  (or an async op is pending) instead of disturbing it. Read-only queries are
  unchanged; `openWrite()`/`openRead()` still auto-close as documented.
- **Zero-length `write()` / `read()` are clean no-ops.** They now return 0 with
  `lastError() == OK` instead of falsely reporting `NO_FILE`. Added boundary
  round-trip tests at 1/63/64/65/255/256 bytes with 64 B and 16 B chunks.

## [0.1.49] - 2026-11-19

### Added

- **Checked query overloads**: `exists(path, bool *out)`,
  `fileSize(path, uint32_t *out)` and `isDirectory(path, bool *out)`. Return
  value reports command success; the answer is written through `out`, so
  "not found" is distinct from an I²C/card error. Matches `cardInfo()`'s
  existing output-parameter shape.
- `lastCallOk()` shorthand. Original one-argument forms unchanged.

### Fixed

- **`format()` now honours its documented 300 s budget.** It previously went
  through the shared timeout scaler, which caps every wait at 120 s, so a large
  FAT rebuild could be cut off early. Added an unscaled wait path
  (`waitForOpComplete(..., scale=false)`) used only by `format()`, matching the
  CircuitPython and Qwiic Py ports. Clarified the timeout tables and the
  named-alias note in the README.

## [0.1.48] - 2026-11-19

### Added

- **Non-blocking submit/poll API** (`beginOpenWrite`, `beginOpenRead`,
  `beginClose`, `beginFormat`, `beginQuery`, `pollOp`, `writeNow`, `readNow`,
  `committedBytes`). Never sleeps; one STATUS read per poll. Gated by
  `I2CMICROSD_NO_ASYNC` (off by default on tiny/minimal builds).
- `examples/AsyncWrite` and prominent blocking-behavior documentation.

## [0.1.47] - 2026-11-19

### Changed

- **The active file handle and I/O I/O buffer are now per-instance.**
  Previously `gActiveFile` and `g_shared` were file-scope globals, so two
  `I2CmicroSD` objects (one per module on the bus) shared them: opening a file
  on instance B overwrote the handle returned for instance A. Each instance now
  owns `_activeFile` and `_scratch`, so multiple modules are genuinely
  independent. `openFile()` returns the handle owned by the instance passed to
  it (`activeFile()` exposes it directly).
- **`I2CMICROSD_GLOBAL_STATE=1`** restores the old single shared handle and
  I/O buffer for the smallest RAM footprint on single-instance AVR builds.
  Default is `0` (per-instance). buffer size is selected by core
  (`I2CMICROSD_SCRATCH_BYTES`: 32 B AVR/Tiny, 128 B elsewhere).

### Added

- `activeFile()` accessor and `examples/TwoInstances` sketch.

## [0.1.46] - 2026-11-19

### Added

- **`diagnostics(Print &out)`** — a one-page health report for troubleshooting.
  Writes module presence, firmware and protocol version, card/filesystem state,
  capacity and free space, bound I²C address, configured bus clock and a
  communication verdict to any `Print` stream. No `String`, no `Serial`
  dependency, no heap; safe to call before `begin()` (unreadable fields show as
  `n/a`). Free space uses the module's now-real `freeClusters` value. In
  `I2CSDMODULE_MINIMAL` / `Tinyi2cStorage` builds the version/card lines show
  `n/a (build flavor)` because those commands are compiled out.
- `examples/Diagnostics` and docs/API entries for the new method.

### Changed

- Guarded `hasVersionToken()` so minimal builds compile without an unused-function
  warning.

## [0.1.45] - 2026-11-19

### Changed

- Maintenance release establishing a clean baseline tag. Includes the 0.1.44
  example-sketch rename (`NanoMinimal.ino` replaces `MinimalNano.ino`), the
  corrected `Data Storage` category, `keywords.txt` and the web-example
  hardening, so the tagged tree matches the published repository exactly.

## [0.1.44] - 2026-11-19

### Fixed

- **Example sketch filename matches its folder.** `examples/NanoMinimal/` now
  contains `NanoMinimal.ino`, so `arduino-lint` and the IDE/CLI accept it as a
  valid sketch.
- **`library.properties` category corrected** from the invalid `Storage` to the
  spec value `Data Storage`, so the library is no longer listed as
  "Uncategorized".

### Added / polish

- Added `keywords.txt` for IDE syntax highlighting of the public API.
- Documented in the `version()` header comment that a too-small buffer returns
  `0` with `MICROSDEXP_INVALID`.
- The ESP8266 demo's `/api/temp` now returns a 503 JSON error when
  `temperatureK()` returns the `0xFFFF` sentinel instead of reporting 65262 °C.
- Earlier example hardening since 0.1.43: clamped `snprintf` buffer offsets,
  documented `listDir()` truncation semantics, and softened AbruptRecovery's
  filename-uniqueness claim.

## [0.1.43] - 2026-11-19

### Fixed

- **ESP8266 404 handler string literal.** Restored the `\n` escapes in the
  format string so the example compiles again.
- **README code fences.** Moved the sticky-error explanation out of the `cpp`
  fence in the error-handling section so it renders as prose; the same correction
  was applied to the staged Python-port READMEs.
- **Duplicated changelog entry.** Removed the global-`File`-typedef bullet from
  the already-released 0.1.31 section; it remains recorded once under 0.1.32.
- **Version banner in the ESP8266 root page.** The module-controlled `version()`
  string is now passed through `H1()` like every other dynamic interpolation.

### Also in this release

- Fixed the garbled Library Manager `paragraph` in `library.properties`.
- Refreshed stale numeric comments (NeoPixel frame size, WebSDModule clock,
  `CIRUIT` typo) and corrected the `fatType` comment to the filesystem type values
  12 / 16 / 32 / 64.
- Replaced the false RAII-guard comment in the async web example with the
  idle-flush self-healing behaviour that actually happens.
- Serialised concurrent uploads in the async example (409 for a second client
  plus a stale-handle reclaim after 30 s idle).
- Added `htmlEscape()` / `urlEncode()` / `jsonEscape()` to all three Wi-Fi
  examples and applied them to every dynamic interpolation; added trusted-LAN
  notes to their READMEs.

## [0.1.42] - 2026-11-19

### Added

- **Sticky error API.** `stickyError()` reports the first failure since
  `clearError()`; `lastError()` keeps its per-call semantics for compatibility.
  Internal calls (such as a `listDir()` drain) can no longer hide a real fault
  from a caller that checks the sticky value.
- **Version truncation signal.** `version()` now returns `0` with
  `MICROSDEXP_INVALID` when the caller's buffer is too small to reach a dotted
  version token, instead of returning the first line of the banner (the clock).

## [0.1.41] - 2026-11-18

### Fixed

- **Corrected a false EEPROM claim in two examples.** Firmware confirms that
  `SET_MODE` applies the mode immediately in RAM and only marks an EEPROM slot
  dirty; the NVM write happens solely on the explicit `SAVEEEPROM` command.
  `NeoPixelBlit` and `BitBangScript` no longer claim that a mode change queues an
  EEPROM write, and their unjustified `delay(150)` calls were removed. The
  README/wiki contract (RAM-only applies, explicit save) was correct.

## [0.1.40] - 2026-11-18

### Fixed

- **Tiny85 example build instructions are self-contained.** Replaced the dangling
  "see platformio.ini tiny envs / docs" reference with the exact
  `-DTinyi2cStorage` build flag and the `#define` alternative. The published
  repository intentionally ships no PlatformIO configuration.
- **Documented the 8-second wait in `NanoMinimal`.** It gives the module time to
  finish mounting the card after power-up before the first write.

## [0.1.39] - 2026-11-18

### Fixed

- **`read()` no longer stores its byte count in `_written`.** That member tracks
  bytes written for the open file and is used by `sync()` to compute its commit
  target. The read path was overwriting it with bytes read; the assignment is
  removed because `read()` already returns the length. This also prevents a
  corrupt commit target if `read()` is called on a write handle.

## [0.1.38] - 2026-11-18

### Fixed

- **Consistent sensor error sentinel.** `temperatureK()` now returns `0xFFFF` on
  any failure instead of `0`, and `adcPA5()` uses `0xFFFF` for bus errors and
  short reads as well as for an unavailable channel. `0` is a valid ADC reading
  and could previously be confused with an error. Both functions now share one
  documented sentinel, matching their Python ports.

## [0.1.37] - 2026-11-18

### Fixed

- **Failed STATUS pre-reads no longer alias stale completions.** Every wait loop
  captures `opDone` before submitting its command. If that pre-read fails, the
  library now retries a bounded number of times and fails with
  `MICROSDEXP_NO_MODULE` instead of falling back to `0` — a nonzero `opDone`
  from an unrelated earlier operation would otherwise satisfy the
  `opDone != baseline` test instantly and return a false success. Applies to
  `legacyOp()`, `barrierCloseFlush()`, `format()`, `listDir()`, `appendChunk()`,
  the `openWrite()` / `openRead()` retry loops, and `close()`.

## [0.1.36] - 2026-11-18

### Added

- **`address()` accessor.** Returns the I²C address actually bound by `begin()`,
  including a validated fallback, so a sketch can detect a re-addressed module.

### Documentation

- Stated in the header and README that the library is **not reentrant or
  interrupt-safe**: one instance, one call site. The single file handle and
  shared staging buffer are not protected against nested calls.

## [0.1.35] - 2026-11-18

### Fixed

- **`begin()` no longer adopts arbitrary devices from the fallback address
  scan.** Previously any address in `0x6A`–`0x6F` that returned 12 bytes to
  STATUS was bound as the module. A fallback address must now present a rev-2
  STATUS frame with bounded state/error, and (in builds with the version API)
  a dotted version token from CMD `0x0F`, before it is adopted. The configured
  address is still probed first and unchanged.

## [0.1.34] - 2026-11-18

### Changed

- **`begin()` no longer broadcasts general-call writes.** The nine dummy
  transactions to I²C address `0x00` moved to an explicit `recoverBus()` method,
  documented as best-effort and never called by `begin()`. On a shared bus this
  stops other general-call-capable slaves from being triggered, and avoids nine
  error paths on cores that reject `0x00`. `begin()` is now a read-only STATUS
  and address probe.

## [0.1.33] - 2026-11-18

### Fixed

- **`bitbangBuffer()` workspace bounds.** The old guard rejected only
  `offset + len > 0xFFFF`, so writes between 256 and 65535 were sent to the
  module and silently dropped or NACKed instead of failing at the host. It now
  rejects any range past the 256-byte workspace (`I2CMICROSD_BITBANG_WORKSPACE`)
  locally with `MICROSDEXP_INVALID`, matching the documented 255-byte frame
  limit (85 GRB pixels).
- **`showNeoPixels()` frame-size check.** The early rejection used 255 × 3
  bytes (765) instead of 255 bytes; oversized frames now fail up front with
  `MICROSDEXP_INVALID` instead of partially filling the workspace.

## [0.1.32] - 2026-11-18

### Fixed

- **`setPinMode()` dedup cache could stick after a failed send.** The cache was
  written *before* `sendCmd()`, so a NACK (bit-bang engine busy, bus glitch, or
  module rebooting) left it claiming the mode had been applied; every later call
  with the same mode was then silently skipped and the pin could stay
  misconfigured indefinitely. The cache is now updated only after a confirmed
  ACK, and `begin()` clears all eight entries so a re-begin after a module power
  cycle re-applies modes from the beginning.
- **Global `File` typedef collided with `SD.h` / `FS.h`.** `openFile()` now
  returns `MicroSDExpFile *` and the C-style helpers (`fileWrite`, `fileRead`,
  `fileSync`, `fileClose`) take `MicroSDExpFile *` directly; no global `File`
  alias is declared. All shipped examples and tests were updated.
- **Pull-up guidance contradiction.** The WebSDModule example claimed no
  pull-ups were fitted and to use host internal ones, contradicting the README
  and wiring guide. Docs and examples now give one rule: 3.3 kΩ pull-ups are
  fitted on the module; cut the underside trace only if the host also supplies
  pull-ups.

## [0.1.31] - 2026-11-18

### Fixed
- **`version()` against the multi-line banner.** CMD `0x0F` answers with a 112-byte
  banner whose first line is the measured clock; the old 16-byte read returned
  `"20000000"` instead of the version. `version()` now scans the full banner for
  a dotted version token, while `firmwareBanner()` and
  `firmwareClockHz()` expose the full text and the measured clock. The
  bare version strings are still accepted.
- **`format()` timing.** A real FAT rebuild takes tens of seconds; it now waits
  on its own 300 s budget instead of the 15 s operation timeout.

## [0.1.30] - 2026-11-18

### Changed

- Standardized identifiers across the three host ports (`MICROSDEXP_*`,
  `MicroSDExpError`, `MicroSDExpFile`, `microSDexp`) and documented the unified
  identity in the README, examples, and wiki.
- Added `BitBangScript` and `NeoPixelBlit` examples and refreshed the wiring and
  protocol documentation.

## [0.1.29] - 2026-11-16

### Added

- Expansion-pin API (`setPinMode`, `writePin`, `savePINMode`), the bit-bang
  engine wrappers, and `showNeoPixels()`.
- Streaming file API with explicit `sync()` / `close()` commit semantics.

## [0.1.28] - 2026-11-08

### Added

- Banner-aware `version()` groundwork and `CardInfo.sckHz` reporting so hosts can
  see the negotiated card SPI clock.

## [0.1.0] - 2026-01-01

- Initial public release: file, directory, and query API over I²C.
