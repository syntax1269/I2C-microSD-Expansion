# Protocol overview

This port implements protocol revision 2 of the I²C microSD Expansion wire
format. The full command/frame reference is shared by all host ports; see the
main repository's `wiki/Protocol-Reference.md`.

## STATUS (0x20)

A fixed 12-byte frame: `rev | state | opDone | error | rxFree(2 LE) |
txAvail(2 LE) | result(4 LE)`. An ACK means "accepted into RAM", not committed;
`sync()` waits for `result` to reach the expected byte count.

## Capability discovery (0x45)

Fixed 32-byte RAM frame: protocol revision, numeric firmware version, two
32-bit feature bitmaps, path/filename limits, RX/TX block sizes, expansion pin
count, card-detect flag, maximum open files, active storage mode and a
CRC-16/CCITT-FALSE over bytes 0..29. Hosts parse bytes 0..29; 30..31 are the
checksum.

A NACK on `0x45` means older firmware. `capabilities()` returns `None` and
`last_error == MICROSDEXP_UNSUPPORTED`; `begin()` still succeeds.

## Repeated START requirement

The module discards a command byte on STOP. Reads must therefore be sent as a
single write-then-read transaction (repeated START). This driver uses two
mechanisms:

- `readfrom_mem()` when available — hardware I²C on MicroPython ESP32 needs
  this, because a separate `writeto(stop=False)` + `readfrom()` pair does not
  produce a usable repeated START there.
- Explicit repeated START (`writeto(..., stop=False)` + `readfrom()`) for
  `SoftI2C`, where `readfrom_mem()` is not supported.

The choice is made once on the first read and cached per instance.

## Paths

`/` separator with an optional leading `/`, a trailing `/` for a directory, and
up to 259 characters. 8.3 names compare case-insensitively; long names are
matched as stored, so reuse the exact spelling that created them. The driver
rejects overlong paths locally before any I²C traffic and never folds case or
generates short names.
