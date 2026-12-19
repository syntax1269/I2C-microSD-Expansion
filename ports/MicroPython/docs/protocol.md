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
count, card-detect flag, maximum open files, active storage mode,
`pin_name_scheme` (byte 23), six `pin_valid_modes[]` masks (bytes 24..29,
`PIN_MODE_READ` wire order) and a CRC-16/CCITT-FALSE over bytes 0..29. Hosts
parse bytes 0..29; 30..31 are the checksum.

Each mask uses bit `m` for mode `m` (0 digital output, 1 PWM, 2 digital input,
3 input pull-up, 4 analog input); bits 5..7 are ignored and `0x00` means absent.
Scheme 0 names the slots PA5, PB2, PB3, PA0, PA1, PA4; scheme 1 names them PA5,
PA6, PA7, PA0, PA1, PA4. If all six masks are zero (pre-extension firmware),
hosts use the fallback by `expansion_pin_count`: 6 -> scheme 1 with masks
`1F 1D 1D 0D 0F 1F`; 3 -> scheme 0 with masks `1F 0F 0F 00 00 00`; any other
count -> scheme 0 and all masks `00` (every slot absent).

A NACK on `0x45` or an invalid frame means no usable capability frame.
`capabilities()` returns `None` (`last_error == MICROSDEXP_UNSUPPORTED` on a
NACK); `begin()` still succeeds, and pin calls use scheme 0 with mask `1F` for
every slot, so every pin ID accepts modes 0..4 locally.

## Raw block mode (0x50, 0x51, 0x53)

Byte 21 of `CAPABILITIES` reports the active storage mode: `0` = file mode,
`1` = raw block mode. The driver caches the frame; `begin()`, `reboot()` and
`set_block_mode()` refresh it. `BLOCK_MODE (0x53)` takes one byte (`0` or `1`),
flushes and closes any open file, persists the target in EEPROM, rebuilds the
capability frame and reboots; the driver waits for the module, refreshes the
cache and checks byte 21. The setting persists across power cycles.

`RAW_READ_SECTOR (0x50)` takes a 4-byte little-endian LBA and stages 512 bytes
for the existing `READ (0x23)` drain. `RAW_WRITE_SECTOR (0x51)` takes one
516-byte transaction: 4-byte little-endian LBA followed by 512 data bytes.
Both require the raw capability bits (A20, A21, A23 and B4) and are refused in
file mode; file commands are refused in raw mode. While raw mode is active the
module file API is disabled (file calls fail with `WRONG_MODE`) and the host
owns the card; only one side owns the filesystem at a time. Never use the
module file API and a host-mounted filesystem concurrently. Raw mode persists
in EEPROM; switch back to file mode only after unmounting and syncing any host
filesystem, or when none was mounted. The driver maps a cached mode mismatch to
`WRONG_MODE` (11) before any bus traffic and exposes the sectors through
`I2CSDBlockDev`. See the authoritative protocol reference and
`examples/ex14_three_ways.py`.

## FORMAT modes (0x28)

`FORMAT` takes one payload byte: `0` automatic (FAT16/FAT32 up to 32 GiB,
exFAT above 32 GiB), `1` force FAT, `2` force exFAT. All modes are
destructive. Mode `2` needs firmware with exFAT support and a card of at least
512 MiB. `format()` and `begin_format()` accept only 0, 1 and 2 and reject any
other value locally with `INVALID`.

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
