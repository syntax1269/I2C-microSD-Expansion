# Examples

Sixteen standalone MicroPython programs for the I²C microSD Expansion module.
Each file starts with a header that lists what it teaches, what you need, how to
wire it and what you should see, and the code itself is commented line by line.

## Before you run one

1. Copy the driver to the board:
   `mpremote connect <PORT> fs cp i2c_microsd.py :i2c_microsd.py`
2. Set `SCL_PIN` and `SDA_PIN` at the top of the example for your board.
   The module end of the wiring never changes: SDA, SCL, GND, and one supply.
3. Run it without installing:
   `mpremote connect <PORT> run examples/ex0_quickstart.py`

## Suggested order

Start with `ex0`, then follow the numbers if you are learning the API. All
examples share the same wiring and the same default address (`0x6E`).

| Example | Shows |
|---|---|
| `ex0_quickstart.py` | Probe the module, print its capability summary, round-trip one file |
| `ex1_file_write_read.py` | Write a pattern file, commit, re-open, read back and compare |
| `ex2_capabilities.py` | Read the capability frame and test individual feature bits |
| `ex3_bus_selection.py` | Run the same driver on hardware I²C and on SoftI2C |
| `ex4_status_polling.py` | Decode STATUS and watch a real operation finish |
| `ex5_large_file_stream.py` | Stream 16 KiB in 64-byte blocks with commit progress |
| `ex6_config_save_load.py` | Stage, verify and promote a configuration file safely |
| `ex7_dual_module.py` | Two modules on one bus, one driver instance each |
| `ex8_error_handling.py` | Normalised errors, `UNSUPPORTED` vs `INVALID`, bus exceptions |
| `ex9_idle_recovery.py` | The five-second idle auto-close and how to re-open safely |
| `ex10_raw_i2c.py` | Talk to the module without the driver, with both repeated-START forms |
| `ex11_reboot.py` | Reboot the module and rebuild the host handle |
| `ex12_pwm_fade.py` | Fade an LED from an expansion pin with the module's PWM |
| `ex13_one_shot_files.py` | `write_text` / `append_text` / `append_file` in one call each |
| `ex14_three_ways.py` | Direct file API, `I2CmicroSDVfs` facade, and raw sectors through `I2CSDBlockDev` |
| `ex15_seek_tell.py` | `open_read_write()`, `seek()`, `tell()`, `position()`, `file_size64_checked()` and the storage-mode check |

## Raw mode in `ex14_three_ways.py`

`ex14_three_ways.py` reads capability byte 21 (`current_storage_mode`) before
choosing an API. While raw mode is active the module file API is disabled
(`WRONG_MODE`) and the host owns the card; only one side owns the filesystem at
a time. Raw mode persists in module EEPROM across power cycles. The example
mounts no host filesystem, so it switches back to file mode in a `finally`
block and warns if the module does not confirm file mode. If you mount a host
filesystem on `I2CSDBlockDev`, unmount and sync it before calling
`set_block_mode(0)`; never switch while it is mounted. Its raw write test is
disabled by default (`ALLOW_RAW_WRITE = False`); enable it only on a scratch
card.

## What each example leaves behind

Most examples write a small file and leave it in place so you can inspect it:

- `/HELLO.TXT`, `/PATTERN.BIN`, `/STATUS.DEMO`, `/STREAM.BIN`
- `/CONFIG.BIN` and `/CONFIG.NEW`, `/MODULEA.TXT`, `/MODULEB.TXT`
- `/EMPTY.BIN`, `/IDLE.LOG`, `/REBOOT.TXT`, `/ONESHOT.TXT`
- `/THREEWAYS_DIRECT.TXT`, `/THREEWAYS_VFS.TXT`, `/THREEWAYS_AFTER.TXT`

Remove them with `microSDexp.remove(path)` or by formatting the card. The
examples never format the card themselves.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
