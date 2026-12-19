# Examples

Every example is a standalone program. Read the top of the file first: each one
opens with what it shows, why it matters, what hardware it needs and what you
should see on the console.

Start with `ex0_quickstart.py`. Once that prints your message, the wiring,
power and card are known good and everything else will run.

| Example | What it teaches |
|---|---|
| `ex0_quickstart.py` | Write a file and read it back — the shortest working program |
| `ex1_file_write_read.py` | Qwiic discovery plus a fully checked open/write/close/read |
| `ex2_directory_and_card.py` | Card snapshot, `mkdir`/`exists`/`rmdir`, directory listing |
| `ex3_pins_and_neopixel.py` | Digital output, EEPROM save, a WS2812B frame via the bit-bang engine |
| `ex4_diagnostics.py` | One-page health report for support and first-run checks |
| `ex5_nonblocking_write.py` | Submit/poll write that never blocks the main loop |
| `ex6_sensor_ring_logger.py` | 500 Hz sampling into a ring buffer, drained without stalls |
| `ex7_config_save_load.py` | Checked queries and a checksummed, staged settings update |
| `ex8_dual_module_mirror.py` | Two modules on one bus with `sticky_error` failover |
| `ex9_threshold_bitbang_alert.py` | CSV logging plus a module-side strobe pattern |
| `ex10_pwm_fade.py` | PWM dimming generated on the module |
| `ex11_one_shot_files.py` | One-shot write/append helpers, no manual close |
| `ex12_three_ways.py` | Direct file API, `I2CmicroSDVfs` facade, and raw sectors via `I2CSDBlockDev` |
| `ex13_seek_tell.py` | `open_read_write()`, `seek()`, `tell()`, `position()`, `file_size64_checked()` and the storage-mode check |
| `Webi2cmicroSD.py` | Wi-Fi file explorer: HTML table, upload, download, delete, JSON API |
| `set_clock.py` | Set the software RTC so new files get a real timestamp |

## Running

From the repository root, with this driver importable in the same environment:

```sh
python examples/ex0_quickstart.py
```

If your module was re-addressed, pass the address in the example's constructor
call or edit it near the top of the file:

```python
microSDexp = qwiic_sd_expansion_py.QwiicSDExpansion(address=0x6C)
```

`Webi2cmicroSD.py` is the exception to the "run it and watch the console" rule:
it is a web server, so it needs a network. It is still one file - the style
sheet that gives the page its look is part of the program - and it runs on both
runtimes this library supports: a Blinka/CPython host (`pip install .`, then
`python examples/Webi2cmicroSD.py`, and the address it prints is
`http://<HOST IP>/`) or a CircuitPython board with the driver in `/lib`,
where it also joins Wi-Fi using the SSID and password at the top of the file.

Routes, for curl or a browser: `GET /` and `GET /listSDCard?DIR=`, `GET
/download?file=`, `POST /upload` (multipart, with a `dest` field), `POST
/deleteFile`, `POST /action/mkdir`, `POST /action/rmdir`, and the JSON answers
`GET /api/version`, `/api/info`, `/api/list?DIR=`. Pages are streamed a line at
a time and a download carries its real `Content-Length`, so neither costs
memory in proportion to the folder or the file.

This is a demonstration, not a product: it has no authentication, so anyone on
the network can read, upload and delete card files. Run it only on a network you
control, and do not ship it as-is.

Examples that need extra hardware say so in their header:

| Example | Extra hardware |
|---|---|
| `ex3_pins_and_neopixel.py` | LED + resistor, or a WS2812B strip on logical ID 2 (PA6 or PA6) |
| `ex9_threshold_bitbang_alert.py` | LED/scope on logical ID 2 (PA6 or PA6); a sensor on PA5 makes the threshold meaningful |
| `ex10_pwm_fade.py` | LED + resistor on PA5 |
| `ex8_dual_module_mirror.py` | A second module, re-addressed once as described in the file |

Everything else needs only the module, a FAT16/FAT32/exFAT card and four wires (SDA, SCL,
GND, and 3.3 V **or** 5 V — never both).

`ex12_three_ways.py` covers all three file-access layers. It reads capability
byte 21 (`current_storage_mode`) before choosing an API. While raw mode is
active the module file API is disabled (`WRONG_MODE`) and the host owns the
card; only one side owns the filesystem at a time. Raw mode persists in module
EEPROM across power cycles. The example mounts no host filesystem, so it
restores file mode in a `finally` block; if you mount a host filesystem on
`I2CSDBlockDev`, unmount and sync it before calling `set_block_mode(0)`. Its raw
write test stays disabled (`ALLOW_RAW_WRITE = False`) unless you enable it on a
scratch card.

## Writing your own program

The examples follow a few rules worth copying:

- Check `begin()` and every open. Both are where a wiring or card problem
  shows up first.
- Prefer the `with` form of `open()` so the file is closed on error paths too.
- Compare against the documented sentinels (`0xFFFF`, `""`, `None`) instead of
  assuming a read succeeded.
- Put a deadline on any wait. `poll_op()` returns `ASYNC_BUSY` forever if the
  module disappears, so a loop needs a timeout as well as a poll.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
