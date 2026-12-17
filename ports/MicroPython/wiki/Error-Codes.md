# Error Codes and Troubleshooting

## Host error enum

`MicroSDExpError` is shared by all host ports. Numeric values are identical.

| Value | Name | Meaning |
|---|---|---|
| 0 | `OK` | No error |
| 1 | `NO_MODULE` | Module not responding |
| 2 | `NO_FILE` | No file open |
| 3 | `OPEN_FAIL` | Open rejected (bad path) |
| 4 | `CARD_ERR` | Card / filesystem error |
| 5 | `QUEUE_FULL` | Module request queue full |
| 6 | `INVALID` | Bad argument or malformed response |
| 7 | `OVERFLOW` | Module RX buffers full |
| 8 | `TIMEOUT` | Operation timed out |
| 9 | `NO_CARD` | No card inserted |
| 10 | `UNSUPPORTED` | Module does not implement the command |
| 11 | `WRONG_MODE` | Module storage mode does not permit this call |

`last_error` reports the most recent call. `UNSUPPORTED` is expected on older
firmware that NACKs `CAPABILITIES (0x45)`; it is deliberately distinct from
`INVALID`, which means a frame failed CRC or arrived short. `begin()` does not
fail because of an unsupported capability query.

## Module STATUS.error values

| Value | Module name | Maps to |
|---|---|---|
| 0 | `NONE` | `OK` |
| 1 | `NO_FILE` | `NO_FILE` |
| 2 | `OPEN` | `OPEN_FAIL` |
| 3 | `CARD` | `CARD_ERR` |
| 4 | `QUEUE` | `QUEUE_FULL` |
| 5 | `INVALID` | `INVALID` |
| 6 | `OVERFLOW` | `OVERFLOW` |

`STATUS.state == 6` (ERROR) means the operation finished with a failure; read
the error byte for the cause. `OVERFLOW` during a write is backpressure — the
accepted bytes are preserved and the host retries the same block.

## MicroPython bus exceptions

The driver catches `OSError` from `writeto` / `readfrom` / `readfrom_mem` and
maps it to `NO_MODULE`. Common causes:

- no device at the configured address (check `i2c.scan()` — expect `0x6E`),
- SDA/SCL swapped,
- missing common ground,
- a bus that does not support the required repeated START (see
  [Direct I²C Guide](Direct-I2C-Guide.md)).

## Troubleshooting table

| Symptom | Likely cause | Fix |
|---|---|---|
| `begin()` false, `NO_MODULE` | Wrong pins / address / no power | Check wiring and `i2c.scan()` |
| Reads all zeros | Command discarded on STOP | Use the driver (auto repeated-START) or `readfrom_mem` |
| `capabilities()` None, `UNSUPPORTED` | Older firmware | Upgrade module firmware; other queries still work |
| `capabilities()` None, `INVALID` | Bad CRC / short frame | Check bus speed, wiring, noise |
| `OPEN_FAIL` | Bad path or no card | Check path syntax and `card_present()` |
| `CARD_ERR` on write | Card full / removed / write fault | Check free space and card seating |
| `TIMEOUT` on `sync()` | Host paused > 5 s; module auto-closed | Re-open and re-write the chunk |
| Card not mounted / exFAT not accepted | Unformatted card or firmware without exFAT support | Call `format(0)`, or `format(2)` with exFAT firmware and a card of at least 512 MiB |
| `INVALID` on `set_pin_mode()` / `pwm_write()` / `adc_pin()` | Pin is absent or does not advertise that mode | Check `pin_supports_mode(pin, mode)`; PA6/PA7 have no PWM, PA0 is digital-only, PA1 has no analog input |
