# API Reference

Everything below lives in the single module `qwiic_sd_expansion_py`.

## `QwiicSDExpansion(address=0x6E, i2c_driver=None, scl_hz=400000, poll_ms=10, flow_poll_ms=2)`

Create a module instance. An address outside the module's range falls back to
`0x6E`. `i2c_driver` is a `qwiic_i2c` driver; when omitted,
`qwiic_i2c.getI2CDriver()` is used. The alias `QwiicSdExpansionPy` is provided
for the Qwiic loader's derived class name.

The I²C clock is a property of the controller, not of a module: the library
never changes it. `scl_hz` only feeds timeout scaling, so keep it equal to the
rate your driver is configured for. Several modules on one driver share that
rate; there is no per-module bus speed.

### Qwiic contract

| Member | Description |
|---|---|
| `device_name` | `"I2C microSD Expansion"` |
| `available_addresses` | `[0x6E, 0x6A, 0x6B, 0x6C, 0x6D, 0x6F]` |
| `is_connected()` / `connected` | ACK probe at the bound address |
| `begin()` | Probe STATUS; scan `0x6A`–`0x6F` once if silent |
| `set_address(addr)` | Rebind this object to another address (no bus traffic) |
| `change_address(addr)` | Re-address the module itself (CMD `0x16`) |

### Configuration / diagnostics

| Member | Description |
|---|---|
| `set_poll_interval(ms)` | STATUS poll pause (default 10 ms) |
| `set_flow_poll_ms(ms)` / `flow_poll_ms()` | Pause after a write NACK (default 1 ms) |
| `set_read_chunk_bytes(n)` / `read_chunk_bytes()` | Bytes per READ drain (default 256; auto-sizes up to `READ_CHUNK_MAX` = 1024 from the advertised TX block size on the raw backend unless set explicitly; clamped to 1..1024) |
| `set_write_chunk_bytes(n)` / `write_chunk_bytes()` | Payload bytes per WRITE (default 32 on the portable SMBus path, 512 on the raw CircuitPython backend; auto-clamps to the advertised RX block size; clamped to 1..512) |
| `last_error` / `sticky_error` / `clear_error()` | Last result / first failure since clear / reset both |
| `file_open` | `True` while a file is open |
| `read_status()` | Raw 12-byte `StatusFrame` |
| `set_block_mode(mode)` | Switch storage mode: `0` = file, `1` = raw block; persists in EEPROM, reboots, refreshes capabilities; `True` when capability byte 21 matches; when already in that mode, the call is a no-op and leaves an open file open |
| `raw_read_sector(lba)` / `raw_write_sector(lba, data)` | Read (returns 512-byte `bytes` or `None`) or write (`True`/`False`) one raw sector; raw mode only |
| `capabilities()` | Parsed capability frame (CRC-checked), including `pin_name_scheme`, `pin_valid_modes` and `current_storage_mode`, or `None` if unsupported/unreadable |
| `supports(bit)` | `True` if the module advertises that feature bit: below `1 << 16` tests bitmap A, at or above it tests bitmap B shifted down by 16 |
| `supports_a(bit)` / `supports_b(bit)` | `True` if the wire-numbered bit in bitmap A / bitmap B is set (`supports_b(1 << 8)` is exFAT; masks at or above `1 << 16` return `False`) |
| `version()` | Whole 3-line firmware banner (NUL padding stripped, internal newlines kept) |
| `firmware_banner()` | Full CMD `0x0F` answer |
| `module_clock_hz()` | Measured CPU Hz (CMD `0x1B`, 4 B LE) |
| `firmware_clock_hz()` | Deprecated alias of `module_clock_hz()` |
| `set_clock(y, mo, d, h, mi, s)` | Set the software RTC date/time (CMD `0x0E`, 6 B; full year converted to `year - 2000`), `True`/`False` |
| `read_clock()` | Read the same 6 B back as `(year, month, day, hour, minute, second)`, or `None` on a short frame |
| `volume_name()` | FAT volume label, `""` if none (CMD `0x1F`, 16 B) |
| `diagnostics()` | One-page health report (includes `Current Date/Time`); leaves `last_error` unchanged |
| `temperature_k()` / `adc_pa5()` | Whole-kelvin die temperature / raw 12-bit ADC word; both `0xFFFF` on error |
| `card_present()` | `True` while a card is inserted |
| `card_info()` | `CardInfo` (mounted, FAT type, sectors, SCK Hz) |

### Files

`open(path, mode)` → `MicroSDExpFile` (context manager) or `None`, with `"r"`
/ `"w"` / `"a"`; `open_read` / `open_write` / `open_read_write` /
`open_append`; `write(data)`, `read(n)`, `sync()`, `close()`. `open_read()` and
`open_read_write()` prime the read stream lazily on the first `read()` or
`read_now()`, so `seek()` can be called before reading.

`sync()` waits for committed bytes without closing. With a writable streaming
handle and zero bytes written in the session, it returns `True` without polling
and keeps a latched error. While an async operation is pending, `sync()`
returns `False` with `INVALID` and sends no transaction. In revision 2,
`exists`, `is_directory`, `file_size` and `file_size64` refuse locally with
`INVALID` and no I²C traffic while a writable streaming handle is open
(including a read/write handle after a read starts) so they cannot replace the
commit counter in `STATUS.result`. Read-only handles, append handles, and a
read/write handle with zero bytes written may query; queries leave the file
cursor and read stream intact.

### File positioning and 64-bit sizes (firmware v19.12+)

| Method | Behaviour |
|---|---|
| `seek(offset, origin=0)` | Move the open file's cursor; origin `0` (start) only. Read handles may seek past EOF; write and read/write handles refuse a seek past EOF; append handles and active read streams are refused with `INVALID` |
| `tell()` | Query the module's 64-bit cursor (`TELL`, `0x3D`); returns an integer or `None` |
| `position()` | Cached cursor; refreshed with `TELL` when invalid or older than 5 s |
| `open_read_write(path)` | Open or create without truncating (`OPEN_RDWR`, `0x3E`); the same path resumes the preserved cursor clamped to the file size, a different path starts at 0 |
| `file_size64_checked(path)` / `file_size64(path)` | 64-bit size through `FILE_SIZE64` (`0x3F`); a missing file returns `0` with `ok=True`. `file_size_checked()` / `file_size()` remain the deprecated 32-bit query |

### Directories and paths

`list_dir(path, max_entries=64)`, `mkdir`, `rmdir`, `remove`, `exists`,
`file_size`, `is_directory`, `valid_path`.

### One-shot file helpers

`write_text(path, text)` / `write_file(path, data)` create or truncate, write,
wait for commit and close in one call. `append_text(path, text)` /
`append_file(path, data)` append in chunks (32 B on the portable SMBus path,
larger where the backend allows); each chunk is committed and closed on the
module before the next starts, so no `close()` is needed. That is **not** a
transaction for the whole call: a multi-chunk append that fails leaves the
earlier chunks in the file and returns `False`. Keep one record within a chunk,
or add a length/checksum and validate on read. The text forms take a string and
need no length argument. Use the streaming API for large files.

### Pins and bit-bang

`set_pin_mode(pin, mode)`, `write_pin(pin, value)`, `pwm_write(pin, duty)`,
`save_pin_mode()`, `pin_mode(pin_id)` (mode `0..4`, `0xFF` if absent) and
`pin_modes()` (resolved names -> mode or `None` for absent) — both from one CMD
`0x1E` read. Modes are `DIGITAL_OUTPUT`, `PWM_OUTPUT`, `DIGITAL_INPUT`,
`INPUT_PULLUP`, `ANALOG_INPUT`. Pin IDs: `PA5=5`, `PA6=2`, `PA7=3`, `PA0=0`,
`PA1=1`, `PA4=4`. The names are fixed to the six-pin layout.

`pin_names()`, `pin_name(pin)` and `pin_supports_mode(pin, mode)` expose the
resolved layout. `set_pin_mode()`, `pwm_write()` and `adc_pin()` validate
against the advertised mask before sending anything; an absent pin or an
unsupported mode sets `INVALID` with no bus traffic.

For PWM, call `set_pin_mode(pin, MICROSDEXP_PIN_MODE_PWM_OUTPUT)` first, then
`pwm_write(pin, duty)` with `0..255`. PA5, PA1 and PA4 have PWM; PA6, PA7 and
PA0 do not.
`bitbang_set_mode(pin)`, `bitbang_buffer(offset, data, length=None)`,
`bitbang_execute(profile)`, `bitbang_clear()`, `show_neopixels(pin, grb,
pixel_count=None)`.

### Housekeeping

`set_clock(y, mo, d, h, mi, s)` and `read_clock()` are the preferred pair for the
software RTC date/time: the full year is converted to the one-byte `year - 2000`
offset on the wire (2000–2255), other fields are range-checked locally and
invalid input sets `last_error = INVALID` without bus traffic. `read_clock()`
restores the full year and returns `None` with `INVALID` on a short frame. It is
a software RTC used for FAT file timestamps; it keeps advancing once set. The
module boots at `2026-11-01 00:00:00`. See `examples/set_clock.py`.

`set_clock_time(y, mo, d, h, mi, s)` is the older raw-byte writer (no conversion
or validation). Also `reboot()` and `format(mode=0)` (destructive, up to 300 s).
`format()` and `begin_format()` accept mode `0` (auto), `1` (force FAT) or `2`
(force exFAT); mode `2` needs firmware with the exFAT capability bit and a card
of at least 512 MiB.

### VFS facade and raw block mode

#### VFS support table

| Operation | Contract |
|---|---|
| `mount(readonly=False, mkfs=False)` | `mkfs=True` raises `ENOTSUP`; open file raises `EMFILE`; raw mode raises `EINVAL`. |
| `umount()` | Closes an open facade handle and releases the guard. |
| `open(path, mode)` | Modes `r/rb/w/wb/a/ab`; other modes `EINVAL`; read-only write `EROFS`; second open `EMFILE`; raw mode `EINVAL`. |
| `ilistdir`, `listdir`, `stat`, `statvfs` | Supported; raw mode raises `EINVAL`; missing path raises `ENOENT`; unmounted card `EIO`. |
| `mkdir`, `remove`, `rmdir` | Supported; raw mode raises `EINVAL`. |
| `rename` | Raises `ENOTSUP`. |
| `sync` | Supported; failed driver sync raises `EIO`; raw mode `EINVAL`. |
| `ioctl(1/2/3)` | Mode check/unmount/sync; all other ops raise `ENOTSUP`. |
| File handle | `read`, `readinto`, `write`, `flush`, `close`, context manager; one open file at a time. |

While a writable streaming handle is open (including a read/write handle after
a read starts), `stat()` on a path other than `/` raises `EIO` without bus
traffic; `ilistdir()` and `listdir()` remain available.

Exception mapping: `ENOENT` missing file/no card, `EROFS` read-only mount,
`EMFILE` second open/busy, `ENOTSUP` rename/mkfs/ioctl, `EIO` driver/bus/query/
sync/flush/close failure, `EINVAL` raw mode/invalid mode or path. A failed `flush` or
`close` raises `EIO`, marks the handle closed and releases the host guard; data
beyond the committed prefix is not guaranteed, so reopen and verify before
retrying. See the [shared VFS facade contract](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/docs/vfs-facade.md).

See the [raw block mode guide](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/docs/raw-block-mode.md) for the mode-switch contract, destructive-write warnings and recovery.

`I2CmicroSDVfs(microSDexp)` exposes `mount()`, `umount()`, `open()`, `ilistdir()`,
`listdir()`, `stat()`, `statvfs()`, `mkdir()`, `remove()`, `rmdir()`, `sync()`
and `ioctl()` over the same driver. Its file handles are context managers. One
file may be open at a time, driver errors map to `OSError`, and calls fail with
`OSError(EINVAL)` when capability byte 21 reports raw mode. `rename()` and
`mount(mkfs=True)` raise `OSError(ENOTSUP)`. Qwiic Python (CPython) has no
pluggable `vfs.mount()` API; call the facade methods directly (see
`examples/ex12_three_ways.py`).

Raw mode uses `set_block_mode(1)` and `I2CSDBlockDev(microSDexp, start_block=0,
block_count=None)`. The block device provides `readblocks(block_num, buf,
offset=0)`, `writeblocks(block_num, buf, offset=None)`, `ioctl()` and `sync()`.
It uses 512-byte sectors and returns `None` on success or a negative error code
(`-22` invalid/wrong mode, `-5` card/bus failure). `ioctl()` supports
init/deinit (`1`/`2`), sync (`3`), block count (`4`), block size (`5`) and
erase (`6`). These calls require the raw capability bits and a cached
`current_storage_mode == 1`; otherwise they fail with `WRONG_MODE` (11) or
`UNSUPPORTED` (10) before bus traffic. While raw mode is active the module file
API is disabled (file calls fail with `WRONG_MODE`) and the host owns the card;
only one side owns the filesystem at a time. Never use the module file API and
a host-mounted filesystem concurrently. Raw mode persists in EEPROM; return to
file mode with `set_block_mode(0)` only after unmounting and syncing any host
filesystem, or when none was mounted. Do not switch while a host filesystem is
mounted.

## Classes

- `MicroSDExpError` — `OK(0)`, `NO_MODULE(1)`, `NO_FILE(2)`, `OPEN_FAIL(3)`,
  `CARD_ERR(4)`, `QUEUE_FULL(5)`, `INVALID(6)`, `OVERFLOW(7)`, `TIMEOUT(8)`,
  `NO_CARD(9)`, `UNSUPPORTED(10)`, `WRONG_MODE(11)`.
- `Capabilities` — `rev`, `fw_major`, `fw_minor`, `fw_patch`, `features_a`,
  `features_b`, `max_path`, `rx_block_bytes`, `tx_block_bytes`,
  `expansion_pin_count`, `card_detect_present`, `max_open_files`,
  `current_storage_mode`, `max_file_name`, `pin_name_scheme`,
  `pin_valid_modes`; helpers `pin_names()`, `pin_name(pin)`,
  `valid_mode_mask(pin)` and `pin_supports_mode(pin, mode)`.
  `current_storage_mode` is capability byte 21: `0` = file mode, `1` = raw
  block mode.
- `StatusFrame` — `rev`, `state`, `op_done`, `error`, `rx_free`, `tx_avail`,
  `result`.
- `CardInfo` — `mounted`, `fat_type`, `card_type`, `sector_count`,
  `free_clusters`, `cluster_count`, `sck_hz`, `free_bytes`.
- `DirEntry` — `is_dir`, `name`, `size`.
- `MicroSDExpFile` — `write`, `read`, `sync`, `close`, `microSDexp`, `is_open`,
  context-manager support.

## Constants

All `MICROSDEXP_*` wire constants are module-level: commands
(`MICROSDEXP_CMD_*`, including `CLOCK=0x0E` (alias `CLOCK_SET`),
`MODULE_CLOCK=0x1B`, `PIN_MODE_READ=0x1E`, `VOLUME_NAME=0x1F`,
`RAW_READ_SECTOR=0x50`, `RAW_WRITE_SECTOR=0x51` and `BLOCK_MODE=0x53`), raw
constants (`MICROSDEXP_RAW_SECTOR_SIZE=512`,
`MICROSDEXP_CAP_RAW_READ`/`MICROSDEXP_CAP_RAW_WRITE`/`MICROSDEXP_CAP_BLOCK_MODE`
and `MICROSDEXP_CAPB_BLOCK_MODE_PERSIST`), pin IDs (`MICROSDEXP_PIN_PA5=5`, `_PA6=2`, `_PA7=3`,
`_PA0=0`, `_PA1=1`, `_PA4=4`), bit-bang profiles
(`MICROSDEXP_BITBANG_PROFILE_NEOPIXEL=1`, `_SCRIPT=2`), FAT types, STATUS
states/errors, and `__version__`. They are the same numbers on every host
port; see the [Protocol Reference](../wiki/Protocol-Reference.md).


## Ownership and concurrency

Multiple modules at different addresses on one bus are supported with separate `QwiicSDExpansion` instances. One active host controller owns each module/address; one active file session and one async operation are allowed per module. The library supplies no shared-bus lock across instances: CPython threads must serialize shared-bus access with an application lock, never call from an ISR, and do not make concurrent or reentrant calls on the same instance. See the [central contract](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/docs/concurrency-and-ownership.md).
