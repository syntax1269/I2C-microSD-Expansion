# Protocol Overview

This page summarizes what the library sends over the wire. For the full
command/frame reference, raw transaction recipes, and direct-I²C tutorials, see
the `wiki/Protocol-Reference.md`, `wiki/Direct-I2C-Guide.md` and
`wiki/Status-and-Polling.md` pages in this component's source tree.

## STATUS / opDone / result

- `STATUS (0x20)` returns a fixed **12-byte frame** from RAM:
  `rev | state | opDone | error | rxFree(2 LE) | txAvail(2 LE) | result(4 LE)`.
- **ACK ≠ committed.** A WRITE ACK means "copied to RAM". Track operations by
  capturing `opDone` before submitting and polling until it advances. Write
  progress is `STATUS.result` (cumulative committed bytes); the library waits
  for it to reach `baseline + bytes_written` before `close()`/`sync()` succeed.
- Legacy queries (`FILE_SIZE`, `FILE_EXISTS`, `IS_DIRECTORY`) read the sticky
  `STATUS.result` latch after completion. `READ_FILE` reads the size first, then
  drains exactly that many bytes.
- After **5 s** of total bus silence the module flushes, closes the open file,
  and advances `opDone` on its own. The library gates its close barrier on a
  **>4 s** activity gap, so recovery after a host reset does not mis-track the
  counter. See `examples/AbruptRecovery`.

## Directory listing stream

`LIST_DIR (0x08)` streams entries through the TX buffers, using the same drain as
`READ_FILE`. Each entry is `'F'`/`'D'` + NUL-terminated basename + 4-byte size
(LE), terminated by `0xFF`. An empty directory is a single `0xFF`; a missing path
or a file-as-directory returns `ERROR` with no stream.

## Expansion pins (0x10–0x1C)

| Cmd | Name | Payload | Behavior |
|---|---|---|---|
| `0x10` / `0x12` / `0x14` | `PA5/PA6/PA7_SET_MODE` | 1 B mode | Sets logical ID 5 / 2 / 3. Mode `0` = digital output; valid modes come from `CAPABILITIES`. RAM only; never writes EEPROM. |
| `0x1A` | `SAVEEEPROM` | — | Persist pin modes + I²C address (explicit only; STOP only) |
| `0x11` / `0x13` / `0x15` | `PA5/PA6/PA7_CONTROL` | 1 B value | Drive the pin; NACKed if not an output |
| `0x16` | `I2C_SET_ADDR` | 1 B address | Live address change (`0x6A`–`0x6F`) |
| `0x18` | `ADC_READ_PA5` | — | 12-bit ADC, 1.024 V VREF (~1 mV/LSB) |
| `0x19` | `ADC_READ_PA7` | — | Always `0xFF` (no ADC read command for ID 3) |
| `0x1C` | `PIN_STATE_READ` | — | Mask: PA5 = bit 0, ID 2 = bit 1, ID 3 = bit 2, PA4 = bit 3, PA0 = bit 4, PA1 = bit 5 |

`PA6_SET_MODE` and `PA7_SET_MODE` are the command names for logical IDs 2 and 3
(PA6 and PA7). The names and valid modes come from the `CAPABILITIES` frame
bytes 23–29 (`pin_name_scheme`, always 1, and `pin_valid_modes[]`). Any non-zero
mask block is authoritative; when all six masks are zero, count 6 uses
`1F 1D 1D 0D 0F 1F` and any other count reports scheme 1 with all masks `0x00`.
Without a valid frame, scheme 1 with mask `1F` on every slot allows modes 0..4
locally. See `wiki/Protocol-Reference.md` §7 and `wiki/Expansion-Pins.md`.

## Identification and info queries

| Cmd | Name | Response |
|---|---|---|
| `0x0E` | `CLOCK` | W: 6 B `[year-2000, month, day, hour, minute, second]` (STOP applies). R: the same 6 bytes. See below. |
| `0x0F` | `VERSION` | NUL-terminated 3-line banner: `v<version>`, `I2C microSD Expansion`, `Copyright (C) 2026 syntax1269@gmail.com`. No clock. |
| `0x1B` | `MODULE_CLOCK` | 4 bytes LE — measured CPU frequency in Hz |
| `0x1E` | `PIN_MODE_READ` | 6 bytes in wire-slot order PA5, ID 2, ID 3, PA0, PA1, PA4; `0..4` = mode, `0xFF` = absent |
| `0x1F` | `VOLUME_NAME` | 16 bytes, NUL-terminated FAT volume label (11 chars max) |

The ESP-IDF component maps these to `setClock()` / `readClock()` (`0x0E`),
`version()` / `firmwareBanner()`, `moduleClockHz()`, `readPinMode()` /
`readAllPinModes()` and `volumeName()`.
`firmwareClockHz()` is a deprecated alias of `moduleClockHz()`, kept for code
that used to parse the clock out of the identification banner.

## Formatting

| `FORMAT` mode | Meaning |
|---|---|
| `0` | Auto: FAT16/FAT32 on cards up to 32 GiB, exFAT above 32 GiB |
| `1` | Force FAT |
| `2` | Force exFAT |

All modes destroy the card contents. Mode `2` needs firmware with the exFAT
capability bit (bitmap B bit 8) and a card of at least 512 MiB; older firmware
NACKs the mode byte. The component rejects modes above `2` with
`MICROSDEXP_INVALID` before any bus traffic and sends the accepted mode
unchanged.

## Capability frame

`CAPABILITIES (0x45)` returns 32 bytes. Bytes 23–29 describe the expansion
pins: byte 23 is `pin_name_scheme` (always `1`; logical IDs 0=PA0, 1=PA1,
2=PA6, 3=PA7, 4=PA4, 5=PA5; any other value is normalized to `1`), and bytes
24–29 are `pin_valid_modes[]` in `PIN_MODE_READ` wire order (PA5, PA6, PA7,
PA0, PA1, PA4). Each mode byte has bit `m` set when mode `m` is valid;
`0x00` means absent. Any non-zero mask block is authoritative for all six
slots. A pre-extension frame with all six masks zero uses the six-pin fallback
for count 6 (masks `1F 1D 1D 0D 0F 1F`) and reports scheme `1` with all masks
`0x00` for any other count. A missing or invalid capability frame uses scheme
`1` with mask `1F` on every slot. The component exposes the parsed fields in
`Capabilities` and the resolved names and masks through `pinSlotName()`,
`pinName()`, `pinModeMask()` and `pinSupportsMode()`.

## Date/time (FAT file timestamps)

`CLOCK (0x0E)` is a software RTC used for FAT file timestamps; it keeps advancing
once set. On boot it defaults to `2026-11-01 00:00:00`.

| Transaction | Bytes | Meaning |
|---|---|---|
| `W addr [0x0E, y, mo, d, h, mi, s]` | 7 (cmd + 6) | Set the date/time on STOP; `y` is `year-2000`. |
| `R addr [0x0E] -> 6 bytes` | 6 | Read back `[year-2000, month, day, hour, minute, second]`. |

Because the year is one byte, the host accepts `2000..2255`. The component's
wrappers are `setClock(year, month, day, hour, minute, second)` and
`readClock(&year, &month, &day, &hour, &minute, &second)`; a short reply makes
`readClock()` return `false` with `MICROSDEXP_INVALID`. `diagnostics()` prints
the value as a `Current Date/Time: YYYY-MM-DD HH:MM:SS` row. See
`examples/SetClock`.

Note that `MODULE_CLOCK (0x1B)` is a different thing: the measured CPU frequency,
not the calendar clock.

## Bit-bang engine (0x2B–0x2E)

| Cmd | Name | Payload | Behavior |
|---|---|---|---|
| `0x2B` | `BITBANG_SET_MODE` | 1 B pin ID | Select data pin (`PA5=5`, ID 2 = `2`, ID 3 = `3`); does not set direction |
| `0x2C` | `BITBANG_BUFFER` | `[offL, offH, len, …data]` | Copy bytes into the 256 B workspace; bytes past the end are dropped |
| `0x2D` | `BITBANG_EXECUTE` | 1 B profile | `1` = NeoPixel, `2` = script |
| `0x2E` | `BITBANG_CLEAR` | — | Zero workspace and reset the buffered-length mark |

- **One command, one transaction.** The `0x2C` header and payload travel
  together; the library splits long frames into workspace writes sized by
  `I2CMICROSD_BITBANG_MAX` (120 bytes per workspace write by default).
- **Shared storage.** `0x2C` may be NACKed while a format is in progress; retry
  later.
- **Only buffered bytes are sent.** A high-water mark limits the NeoPixel frame
  to exactly the bytes written, so a short frame cannot push stale pixels —
  clear the workspace before a shorter frame.
- **Frame limit:** 256 B workspace ⇒ at most 255 bytes = **85 pixels**.
- **Timing:** keep scripts well inside ~8.2 s; expect I²C NACKs until the frame
  or script finishes.

### Script tokens (profile 0x02)

| Byte | Token | Payload |
|---|---|---|
| `0x01` | `SET_HIGH` | — |
| `0x02` | `SET_LOW` | — |
| `0x03` | `DELAY_US` | `usL, usH` (1–65535) |
| `0x04` | `DELAY_MS` | `ms` (1–255) |
| `0x05` | `LOOP_GOTO` | `target, count` — jump to byte offset, `count` total passes |
| `0x00` | end | — |

`DELAY_US` is accurate across supported module variants. Execution stops at
`0x00`, at an unknown
byte, or at the workspace end.

## Timeouts and clock

`timeout = base × 100000 / scl_hz`, never below `base` (module time does not
track the bus clock), doubled below 50 kHz, capped at 120 s. `FORMAT` uses its own
300 s budget. Per NXP UM10204, Standard-mode starts at 0 Hz and I²C uses static
logic, so arbitrarily low clocks are valid; specifications call ≤100 kHz "Sm",
never "Low-Speed".

## Paths

Paths follow the module's filesystem rules: `/` separator with an optional
leading `/`, a trailing `/` for a directory, and up to 259 characters. 8.3 names
compare case-insensitively; long names are matched as stored, so reuse the exact
spelling that created them. The component only length-checks — it rejects an
overlong path before any I²C traffic and never folds case or generates short
names.
