# Capability Discovery

`CAPABILITIES (0x45)` is a read-only command returning a fixed 32-byte frame.
It is the authoritative way to learn what a module supports; no version-string
parsing is needed. The driver exposes it through `capabilities()` and the
`supports(bit)`, `supports_a(bit)` and `supports_b(bit)` helpers.

## Frame layout

| Offset | Field | Description |
|---|---|---|
| 0 | `rev` | Protocol revision (2) |
| 1–3 | firmware | major, minor, patch |
| 4–7 | `features_a` | Feature bitmap A (LE) — commands |
| 8–11 | `features_b` | Feature bitmap B (LE) — algorithms / modes |
| 12–13 | `max_path` | Maximum full-path length (259) |
| 14–15 | `rx_block_bytes` | Module RX block size (informational) |
| 16–17 | `tx_block_bytes` | Module TX block size (informational) |
| 18 | `expansion_pin_count` | Number of expansion pins |
| 19 | `card_detect_present` | 1 if the board has card detect |
| 20 | `max_open_files` | 1 when two-open-file support is absent, 2 when present |
| 21 | `current_storage_mode` | 0 = file, 1 = raw block (raw block mode) |
| 22 | `max_file_name` | Per-component limit for VFS `f_namemax` |
| 23 | `pin_name_scheme` | 0 = PA5/PB2/PB3/PA0/PA1/PA4; 1 = PA5/PA6/PA7/PA0/PA1/PA4 |
| 24–29 | `pin_valid_modes[]` | Six valid-mode masks in `PIN_MODE_READ` wire order |
| 30–31 | `frameCrc16` | CRC-16/CCITT-FALSE over bytes 0–29 |

Hosts parse bytes 0–29. The checksum bytes are validated, not stored in the
`Capabilities` object.

## Pin names and valid modes

Bytes 23–29 let a host learn the board layout and validate pin modes before
sending traffic. `pin_name_scheme` selects the labels for the six wire slots
(0..5): scheme 0 is PA5, PB2, PB3, PA0, PA1, PA4; scheme 1 is PA5, PA6, PA7,
PA0, PA1, PA4. Each `pin_valid_modes[i]` byte is a bitmask: bit 0 digital
output, bit 1 PWM, bit 2 digital input, bit 3 input pull-up, bit 4 analog
input. Bits 5–7 are reserved and ignored; `0x00` means absent.

| Board layout | Scheme | Masks (slots 0..5) | Valid modes |
|---|---|---|---|
| Three-pin | 0 | `1F 0F 0F 00 00 00` | PA5 all modes + ADC read; PB2 digital + PWM; PB3 digital + threshold PWM |
| Six-pin | 1 | `1F 1D 1D 0D 0F 1F` | PA5 and PA4 all modes + ADC read; PA6/PA7 digital + analog input, no PWM; PA0 digital only; PA1 digital + PWM |

Firmware that does not yet fill bytes 23–29 reports them as zero. When all six
masks are zero, the driver applies the protocol fallback by
`expansion_pin_count`: 6 -> scheme 1 and the six-pin masks; 3 -> scheme 0 and
the three-pin masks. When a non-zero mask is advertised, the frame is
authoritative for every slot. A module without `CAPABILITIES` keeps a usable
baseline table.

The parsed object exposes `pin_names()`, `pin_name(pin_id)`,
`pin_mode_mask(pin_id)` and `pin_supports_mode(pin_id, mode)`. The driver
exposes the same helpers, uses the resolved names in `pin_modes()` and
`diagnostics()`, and checks `set_pin_mode()`, `pwm_write()` and `adc_pin()`
against the masks before any bus traffic.

## Using it from the driver

```python
caps = microSDexp.capabilities()
if caps is None:
    print("unsupported:", microSDexp.last_error)
else:
    print(caps.fw_major, caps.fw_minor, caps.fw_patch)
    print("features:", hex(caps.features_a), hex(caps.features_b))
    print("pins:", caps.pin_names(), caps.pin_valid_modes)
    print(caps.pin_name(2), "PWM?", caps.pin_supports_mode(2, 1))

microSDexp.supports(1 << 11)    # bitmap A bit 11: CAPABILITIES
microSDexp.supports(1 << 24)    # bitmap B bit 8:  exFAT
```

`supports(bit)` matches the other Python ports: values below `1 << 16` are
tested against bitmap A; larger values are bitmap B with the bit index shifted
down by 16. **That means bitmap A bits 16 and above are not reachable through
the one-argument form.** `1 << 24`, for example, selects B8 (exFAT), not A24
(`CARD_PRESENT`). Use `supports_a(bit)` for a bitmap A high bit and
`supports_b(bit)` for bitmap B without the offset:

```python
microSDexp.supports_a(1 << 24)  # bitmap A bit 24: CARD_PRESENT
microSDexp.supports_b(1 << 8)   # bitmap B bit 8:  exFAT
```

The older workaround, still valid, is to inspect the frame directly:

```python
caps = microSDexp.capabilities()
if caps is not None and caps.features_a & (1 << 24):
    print("CARD_PRESENT is advertised")
```

`caps.features_a` and `caps.features_b` are raw integers, so any bit can be
tested without ambiguity.

## Storage mode (byte 21)

`Capabilities.current_storage_mode` reports the active storage mode from
capability byte 21: `0` = file mode, `1` = raw block mode. The driver caches
the frame; `begin()`, `reboot()` and `set_block_mode()` refresh it. Raw mode is
selected with `set_block_mode(1)` (alias `set_storage_mode(1)`), which sends
`BLOCK_MODE (0x53)`, persists the choice in module EEPROM, reboots the module
and refreshes the capability cache. The setting survives power cycles until
`set_block_mode(0)` changes it back.

`I2CmicroSDVfs` and the file API are file-mode only; file calls fail with
`WRONG_MODE` (11) while the cached mode is raw. Raw calls (`raw_read_sector()`,
`raw_write_sector()`, and `I2CSDBlockDev`) require byte 21 to report raw mode
and the matching raw feature bits; otherwise they fail with `WRONG_MODE` or
`UNSUPPORTED` before any bus traffic. While raw mode is active the module file
API is disabled and the host owns the card; only one side owns the filesystem
at a time. Never use the module file API and a host-mounted filesystem
concurrently. Read capability byte 21 before choosing an API and re-check it
after a mode switch. Switch back to file mode only after unmounting and syncing
any host filesystem, or when none was mounted:

```python
caps = microSDexp.capabilities()
print(caps.current_storage_mode)        # 0 = file, 1 = raw block
if microSDexp.set_block_mode(1):
    try:
        pass                            # raw sector or block-device work
    finally:
        # No host filesystem is mounted in this snippet. If you mount one on
        # I2CSDBlockDev, unmount and sync it before set_block_mode(0).
        microSDexp.set_block_mode(0)
```

See `examples/ex14_three_ways.py` for all three file-access layers.

## Bitmap A — commands

The bit number is the same as the bit position in `caps.features_a`. The last
column marks what this MicroPython port can actually call.

| Bit | Name | Command | In this port |
|---|---|---|---|
| 0 | `RENAME` | `0x3A` | no |
| 1 | `ATOMIC_REPLACE` | `0x3B` | no |
| 2 | `SEEK` | `0x3C` | **yes** — `seek()`; also gates `OPEN_RDWR` (`0x3E`, `open_read_write()`) and `FILE_SIZE64` (`0x3F`, `file_size64()`) |
| 3 | `TELL` | `0x3D` | **yes** — `tell()` |
| 4 | `PKT_CRC_MODE` | `0x57` (provisional) | no |
| 5 | `PKT_CRC_RESULT` | `0x58` (provisional) | no |
| 6 | `TRUNCATE` | `0x40` | no |
| 7 | `STAT` | `0x41` | no |
| 8 | `COPY` | `0x42` | bit query only |
| 9 | `LIST_DIR_PAGE` | `0x43` | no |
| 10 | `FORMAT_PROGRESS` | `0x44` | no |
| 11 | `CAPABILITIES` | `0x45` | **yes** — `capabilities()` / `supports()` |
| 12 | `EVENT_CONFIG` | `0x46` | no |
| 13 | `CARD_EVENT` | `0x47` | no |
| 14 | `SET_VERIFY` | `0x48` | no |
| 15 | `LOG_LINE` | `0x49` | no |
| 16 | `ROTATE_CONFIG` | `0x4A` | no |
| 17 | `ERROR_JOURNAL` | `0x4B` | no |
| 18 | `BIST` | `0x4C` | no |
| 19 | `BATCH_BEGIN` / `COMMIT` / `ABORT` | `0x4D`–`0x4F` | no |
| 20 | `RAW_READ_SECTOR` | `0x50` | **yes** — `raw_read_sector()` / `I2CSDBlockDev` |
| 21 | `RAW_WRITE_SECTOR` | `0x51` | **yes** — `raw_write_sector()` / `I2CSDBlockDev` |
| 22 | `CARD_IDENTITY` | `0x52` | no |
| 23 | `BLOCK_MODE` | `0x53` | **yes** — `set_block_mode()` / `set_storage_mode()` |
| 24 | `CARD_PRESENT` | `0x39` | **yes** — `card_present()` |
| 25 | `FILE_CRC32_BEGIN` | `0x54` | no |
| 26 | `FILE_CRC32_RESULT` | `0x55` | no |
| 27 | `COPY_PROGRESS` | `0x56` | no (progress read from `STATUS.result`) |
| 28–31 | reserved | — | always 0; ignore |

## Bitmap B — algorithms and modes

Bit numbers are wire bit numbers: bit N is `1 << N` in `features_b`. The
legacy `supports()` helper reaches them with `1 << (16 + N)`; `supports_b()`
takes the wire mask directly.

| Bit | Name | Meaning | In this port |
|---|---|---|---|
| 0 | `PKT_CRC16` | In-flight packet CRC-16/CCITT-FALSE | no |
| 1 | `FILE_CRC32` | Whole-file CRC-32/ISO-HDLC | no |
| 2 | `VERIFY_CRC16` | Verified-commit mode 1 | no |
| 3 | `VERIFY_BYTE_COMPARE` | Verified-commit mode 2 | no |
| 4 | `BLOCK_MODE_PERSIST` | EEPROM persistence for raw block mode | **yes** — required by `set_block_mode()` |
| 5 | `BLOCK_ERASE_IOCTL` | Block erase ioctl | no |
| 6 | `UTF8_NAMES` | Non-ASCII UTF-8 paths accepted | no firmware sets it |
| 7 | `TWO_OPEN_FILES` | Two simultaneous file handles | no (one handle here) |
| 8 | `EXFAT` | exFAT filesystem support | transparent — module mounts the card |
| 10 | `NEO_LOOP` | Bit-bang NeoPixel loop profile | no |
| others | reserved | — | always 0; ignore, and never infer "unsupported" from one |

## Capabilities this port uses

| Capability | How the driver uses it | If absent |
|---|---|---|
| A11 `CAPABILITIES` | `capabilities()` / `supports()` | `None` + `UNSUPPORTED`; `begin()` still succeeds |
| A24 `CARD_PRESENT` | `card_present()` | Command NACKs; check `card_detect_present` first |
| B8 `EXFAT` | Module mounts exFAT cards and accepts `format(2)`; no host-side API change | FAT16/FAT32 cards only; `format(2)` is NACKed |
| `pin_name_scheme`, `pin_valid_modes[]` | Pin names, `pin_modes()` keys, and local pin mode checks | Fallback by `expansion_pin_count` when masks are zero |
| `max_path`, `max_file_name` | Local path-length gate | Overlong paths rejected before I²C traffic |
| A20 `RAW_READ_SECTOR` | `raw_read_sector()` / `I2CSDBlockDev` read path | Returns `UNSUPPORTED` (or `-22` from the block device) |
| A21 `RAW_WRITE_SECTOR` | `raw_write_sector()` / `I2CSDBlockDev` write path | Returns `UNSUPPORTED` (or `-22` from the block device) |
| A23 `BLOCK_MODE` + B4 `BLOCK_MODE_PERSIST` | `set_block_mode()` / `set_storage_mode()` | Returns `UNSUPPORTED`; mode cannot be switched |
| `max_open_files` | Host-side handle model | Always 1 in this port regardless of the field |
| `current_storage_mode` | Gates file calls, VFS facade and raw block calls | File calls fail with `WRONG_MODE` when raw; raw calls fail with `WRONG_MODE` when file mode |

A set bit never means the MicroPython library implements that feature — it
means the **module** does. See the "In this port" columns above and the
[Limitations](../README.md#limitations) section of the README.

## Honesty rule

A bit is set only when the command or feature is actually compiled into the
shipping firmware, and the non-bitmap fields report the implemented values
(for example, `max_open_files` agrees with B7). Reserved bits read zero so
future firmware can add features without breaking old hosts. Do not use a
capability bit to infer an unimplemented host API.

## Older firmware

A NACK on `0x45` means the module predates capability discovery. The driver returns `None` with
`last_error == MICROSDEXP_UNSUPPORTED`; `begin()` still succeeds via the
STATUS/version fallback, and pin operations use a baseline table. See
`examples/ex8_error_handling.py`. A frame that is present but leaves bytes
23–29 zero uses the fallback by `expansion_pin_count`, so v19.9.50 pin data
still resolves to the six-pin table.
