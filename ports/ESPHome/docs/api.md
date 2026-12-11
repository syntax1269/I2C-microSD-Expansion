# Lambda API

Every call below is a member of the hub, so from YAML it is
`id(microsd).<call>(...)`. The component never allocates, so the buffers are
yours.

## Files

| Call | Returns | Notes |
|---|---|---|
| `write_file(path, data, len)` | `bool` | Create or truncate, write in blocks sized by the module's reported limit, flush and close |
| `append_file(path, data, len)` | `bool` | Append in blocks; each block is one append-and-close on the module |
| `read_file(path, buffer, capacity, &read_len)` | `bool` | Open, stream until end of file, close; `read_len` is the byte count written into `buffer`. A smaller `capacity` stops the read early and still closes the file |
| `file_exists(path, &exists)` | `bool` | `false` means the query failed, not "the file is missing" |
| `file_size(path, &size)` | `bool` | Byte size in `size` |
| `remove_file(path)` | `bool` | Delete a file |
| `make_dir(path)` | `bool` | Create one directory level |
| `remove_dir(path)` | `bool` | Remove an empty directory |

A path is a NUL-terminated ASCII string. The component rejects an empty path and
one longer than the module's reported `max_path` (259 bytes on current
firmware) before any bus traffic. The module matches 8.3 names
case-insensitively and long names as stored, so reuse the spelling that created
the entry.

## Housekeeping

| Call | Returns | Notes |
|---|---|---|
| `set_clock(year, month, day, hour, minute, second)` | `bool` | FAT timestamps for new files; months `1`–`12`, year `2000`–`2255` |
| `read_clock(&year, &month, &day, &hour, &minute, &second)` | `bool` | Any pointer may be `nullptr` |
| `sync_clock_from_time()` | `bool` | Sets the module clock from the configured `time` source |
| `reboot()` | `bool` | Restarts the module; it stops answering for a moment |
| `save_config()` | `bool` | Persists pin modes and the I²C address to EEPROM |
| `change_address(new_address)` | `bool` | Moves the module to `0x6A`–`0x6F`, follows it there and saves the address. Discovery finds it at the new address on the next boot |
| `format_card(mode)` | `bool` | **Destructive.** `0` = automatic, `1` = force FAT. Up to 300 s |

## Expansion pins

| Call | Returns | Notes |
|---|---|---|
| `set_pin_mode(pin, mode)` | `bool` | Modes: `0` digital output, `1` PWM, `2` digital input, `3` input with pull-up, `4` analog input |
| `write_pin(pin, level)` | `bool` | Digital level on a pin configured as output |
| `pwm_write(pin, duty)` | `bool` | Duty `0`–`255`; PA5, PB2, PA1 and PA4 only |

Pin numbers are the module's own: `0` = PA0, `1` = PA1, `2` = PB2, `3` = PB3,
`4` = PA4, `5` = PA5. PA0 is digital only.

These calls report the bus answer: `true` means the module took the command.
A pin that the board does not break out reads as absent (`0xFF` in
`PIN_MODE_READ`) and its command is refused with `false` and `ERR_INVALID` (5).
A module with PA5, PB2 and PB3 only is common, so check which pins answer before
you rely on one.

Pin modes take effect in module RAM immediately. Nothing is written to EEPROM
until you press `save_config` or call it.

## Information

| Call | Returns | Notes |
|---|---|---|
| `card_present(&present)` | `bool` | A card is inserted |
| `card_info(&info)` | `bool` | `mounted`, `fat_type`, `card_type`, `sector_count`, `free_clusters`, `cluster_count`, `sck_hz`, `err_code`, `err_data` |
| `firmware_banner(buffer, capacity)` | `bool` | The full identification banner, truncated to the buffer |
| `read_temperature_k(&kelvin)` | `bool` | Whole kelvin |
| `module_clock_hz(&hz)` | `bool` | Measured module CPU frequency |
| `volume_name(buffer, capacity)` | `bool` | FAT volume label |
| `module_present()` | `bool` | A module has answered and been configured |
| `module_address()` | `uint8_t` | The address discovery settled on, `0` before that |
| `capabilities()` | `const Capabilities &` | `valid`, firmware triplet, both feature bitmaps, `max_path`, `max_rx_block`, `max_tx_block`, `max_open_files`, `storage_mode`, `max_name_bytes` |
| `last_error()` | `uint8_t` | Protocol error of the last failed call: `0` none, `1` no file, `2` open failed, `3` card, `4` queue full, `5` invalid, `6` overflow |

## Example

```yaml
interval:
  - interval: 60s
    then:
      - lambda: |-
          char row[64];
          snprintf(row, sizeof(row), "%.1f,%u\n",
                   id(room_temperature).state, (unsigned) millis() / 1000);
          if (!id(microsd).append_file("log.csv",
                                       reinterpret_cast<const uint8_t *>(row),
                                       strlen(row))) {
            ESP_LOGW("logger", "append failed, error %u", id(microsd).last_error());
          }
```

## Completion and errors

Every call follows the protocol's completion algorithm: read `STATUS.op_done`
before submitting, then wait for it to advance. A call that cannot read STATUS
before submitting returns `false` instead of assuming a baseline, because a
recovered module would otherwise report the next operation's completion as this
one's.

`last_error()` reports the protocol error code of the last failure. It is
overwritten by later traffic, so check it immediately after the call that
failed.
