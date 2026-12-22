# I²C microSD Expansion — Qwiic Python Driver

**Add FAT16, FAT32 and exFAT file storage to any Python host with just two wires — as a Qwiic driver.**

The [I²C microSD Expansion](https://github.com/syntax1269/I2C-microSD-Expansion) module owns
the SD card and the FAT16/FAT32/exFAT filesystem. Your host speaks plain I²C: open files, append,
list directories, stream data — with no FAT/exFAT stack or SD driver in your code. The module also exposes up to six expansion pins and a bit-bang engine that
drives WS2812B strips or plays timed pin scripts on its own.

`qwiic_sd_expansion_py` is an independent **Qwiic Python (Qwiic_Py)** driver for
that module — not a SparkFun product. It follows the Qwiic driver contract: a
single importable module named after the device, `device_name` and
`available_addresses` class attributes, and `is_connected()` / `connected` /
`begin()` — so the `qwiic` package can discover and construct it like any other
Qwiic board.

The same API and the same `microSDexp` instance name are available in the
[Arduino](https://github.com/syntax1269/I2C-microSD-Expansion_Arduino)
and [CircuitPython](https://github.com/syntax1269/I2C_microSD_Expansion_CircuitPython)
ports. The [MicroPython](https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython),
[ESP-IDF](https://github.com/syntax1269/I2C_microSD_Expansion_ESP-IDF) and
[Zephyr](https://github.com/syntax1269/I2C_microSD_Expansion_Zephyr) and
[ESPHome](https://github.com/syntax1269/I2C-microSD-Expansion_ESPHome) ports
expose the same wire protocol.

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.

---

## Why use this module?

| Task | Without the module | With the module |
|---|---|---|
| Write a log | FAT/exFAT library + SPI + shifter | `open("log.csv", "w")` → `write()` → `close()` |
| Read a file | Same, plus RAM buffers | `open("data.bin", "r")` → `read()` |
| List a directory | FAT/exFAT directory parsing | `list_dir("/")` |
| Check card health | Mount volume, parse CSD | `card_info()` |
| Long filenames | LFN code size | Up to 259-char paths |
| WS2812B strip | LED library + PWM/SPI | `show_neopixels(pin, grb, count)` |

One file can be open at a time. `close()` returns only after the bytes are
committed to the card.

---

## Install

With the Qwiic package (a Raspberry Pi, or any CPython host running Blinka):

```sh
pip install qwiic_sd_expansion_py
```

That pulls in the `sparkfun_qwiic_i2c` transport. To work from a checkout
instead, run `pip install .` from the repository root.

For `qwiic.list_devices()` to discover the driver, the module must be importable
in the same environment as `qwiic` — either install it as above, or place
`qwiic_sd_expansion_py.py` alongside the `qwiic` package (in a checkout, its
`qwiic/drivers/` directory holds driver submodules).

The driver also works **standalone**, without the `qwiic` package:

```python
import qwiic_sd_expansion_py
microSDexp = qwiic_sd_expansion_py.QwiicSDExpansion()
```

---

## Wiring

| Host | Module |
|---|---|
| SDA | SDA |
| SCL | SCL |
| GND | GND |
| 3.3 V **or** 5 V | Power (one only, never both) |

- No external level shifter on the I²C bus — SDA/SCL are translated for
  3.3 V / 5 V bus logic.
- 3.3 kΩ pull-ups are fitted on the module; remove via the underside trace cut if
  your host supplies its own.
- Expansion pins (PA0, PA1, PA4, PA5, PA6, PA7) are direct 3.3 V MCU pins, are
  **not 5 V tolerant**, and have an absolute maximum of VDD + 0.3 V (3.6 V with
  the 3.3 V rail). A 5 V WS2812B strip needs a level shifter on DIN.

See [docs/wiring.md](https://github.com/syntax1269/I2C_microSD_Expansion_Qwiic_Py/blob/main/docs/wiring.md) for board notes.

---

## Qwiic discovery

Because the driver follows the Qwiic contract, the `qwiic` package finds it at
runtime — no hard-coded address and no manual wiring of driver objects:

```python
import qwiic

for address, name, driver in qwiic.list_devices():
    print(address, name, driver)
# 110 I2C microSD Expansion QwiicSDExpansion

microSDexp = qwiic.create_device("I2C microSD Expansion")
microSDexp.begin()

with microSDexp.open("HELLO.TXT", "w") as f:
    f.write(b"HELLO-WORLD")
```

`qwiic.list_available_drivers()` reports it without a scan:

```python
>>> qwiic.list_available_drivers([0x6E])
[(110, 'I2C microSD Expansion', 'QwiicSDExpansion')]
```

The class is also reachable as `qwiic.QwiicSdExpansionPy` after the package
loader runs (Qwiic_Py derives that name from the module name).

### What makes it discoverable

| Qwiic requirement | This driver |
|---|---|
| Module `qwiic_<device>.py` | `qwiic_sd_expansion_py.py` |
| Class `Qwiic<Device>` | `QwiicSDExpansion` (alias `QwiicSdExpansionPy`) |
| `device_name` | `"I2C microSD Expansion"` |
| `available_addresses` | `[0x6E, 0x6A, 0x6B, 0x6C, 0x6D, 0x6F]` |
| `__init__(address=None, i2c_driver=None)` | yes |
| `is_connected()` / `connected` / `begin()` | yes |
| Built on `qwiic_i2c` | `qwiic_i2c.getI2CDriver()` |

Discovery is address-based: the module answers at `0x6E` by default and can be
re-addressed to `0x6A`–`0x6F`; all six addresses are advertised.

---

## Quick start (standalone)

```python
import qwiic_sd_expansion_py

microSDexp = qwiic_sd_expansion_py.QwiicSDExpansion()
if not microSDexp.begin():
    raise SystemExit("microSD expansion not found")

print(microSDexp.version())                 # full 3-line firmware banner

f = microSDexp.open("HELLO.TXT", "w")
f.write(b"HELLO-WORLD")
f.close()                                   # returns once it is on the card

r = microSDexp.open("HELLO.TXT", "r")
print(r.read(32))                           # b'HELLO-WORLD'
r.close()
```

Use `QwiicSDExpansion(address=0x6C)` for a re-addressed module, or
`QwiicSDExpansion(i2c_driver=bus)` to reuse a bus driver you already created.

`version()` returns the whole 3-line firmware banner (version, product name and
copyright line). The measured CPU clock is reported by a separate command: use
`module_clock_hz()`; `firmware_clock_hz()` remains as a deprecated alias.

---

## Using the driver

### Files

For a single string or buffer, use the one-shot helpers — they open the file,
write it, wait for commit and close it for you:

```python
microSDexp.write_text("data.log", "sensor reading\n")  # create/truncate
microSDexp.append_text("log.csv", "1,2,3\n")           # per-chunk commit
microSDexp.append_file("raw.bin", bytes([1, 2, 3]))    # binary payload
```

Append durability is per chunk, not per call. Each chunk (32 B on the portable
SMBus path, larger where the backend allows) is sent as its own APPEND
operation and is committed before the next starts, so append mode needs no
`close()`. A call that spans several chunks is **not transactional**: if the
bus, card or power fails part-way, `append_file()` returns `False` and the
chunks already committed stay in the file. Treat the result as a committed prefix,
not an all-or-nothing write. Keep one record within one chunk, or add a
length/checksum and validate on read (see `ex7_config_save_load.py`).

`close()` and `sync()` are committed-data barriers: they return after the
module reports the bytes written, so a clean restart sees them. They are **not**
a power-failure transaction guarantee — the card may still be finishing internal
flash work, and a cut during a directory or FAT metadata update can damage the
filesystem and may require filesystem repair or a reformat. Stage and checksum
settings that must survive an unclean cut.

For streaming, use the file object or the explicit API:

```python
with microSDexp.open("data.log", "w") as f:    # create/truncate
    f.write(b"sensor reading\n")

with microSDexp.open("log.csv", "a") as f:     # append
    f.write(b"1,2,3\n")

with microSDexp.open("data.log", "r") as f:
    data = f.read(128)                         # short at EOF

microSDexp.open_write("x.bin")
microSDexp.open_read("x.bin")
microSDexp.open_append("log.csv")
```

An append handle needs no `close()` — each chunk is committed and closed on
the module as it is sent.

### Three ways to use the card

**1. Direct file API** — the calls above and `ex0_quickstart.py`.

**2. VFS facade** — `I2CmicroSDVfs` wraps the same driver in VFS-style methods
and standard file handles. Qwiic Python (CPython) has no pluggable `vfs.mount()`
API, so call the methods directly:

```python
import qwiic_sd_expansion_py

vfs = qwiic_sd_expansion_py.I2CmicroSDVfs(microSDexp)
vfs.mount()
with vfs.open("/DATA.TXT", "w") as f:
    f.write("hello\n")
print(vfs.listdir("/"), vfs.stat("/DATA.TXT")[6])
vfs.umount()
```

It provides `mount()`, `umount()`, `open()`, `ilistdir()`, `listdir()`,
`stat()`, `statvfs()`, `mkdir()`, `remove()`, `rmdir()`, `sync()` and
`ioctl()`. It keeps the single-open-file rule, raises `OSError` on failure and
rejects calls while the module reports raw storage mode. `mkfs` and `rename`
raise `ENOTSUP`.

**3. Raw block mode** — see the [raw block mode guide](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/docs/raw-block-mode.md) for commands, persistence, recovery and warnings. Firmware with `RAW_READ_SECTOR (0x50)`,
`RAW_WRITE_SECTOR (0x51)` and `BLOCK_MODE (0x53)` can expose the card as
512-byte sectors instead of a filesystem. Read capability byte 21 first:
`0` is file mode, `1` is raw block mode. While raw mode is active, the
module's own file API is disabled (file calls fail with `WRONG_MODE`) and the
host owns the card: it may mount its own filesystem on `I2CSDBlockDev`. Only
one side owns the filesystem at a time; never use the module file API and a
host-mounted filesystem concurrently. `set_block_mode()` persists the choice
in module EEPROM, reboots the module and refreshes the capability cache. Switch
back to file mode only after the host filesystem is unmounted and synced, or
when no host filesystem was mounted. This snippet mounts no host filesystem,
so it restores file mode in a `finally` block:

```python
caps = microSDexp.capabilities()
print(caps.current_storage_mode)        # 0 = file, 1 = raw block
if microSDexp.set_block_mode(1):
    try:
        blocks = qwiic_sd_expansion_py.I2CSDBlockDev(microSDexp)
        buf = bytearray(512)
        blocks.readblocks(0, buf)
    finally:
        microSDexp.set_block_mode(0)    # no host filesystem mounted here
```

`I2CSDBlockDev` also provides `writeblocks()`, `ioctl()` (block count `4`,
block size `5`) and `sync()`. If you mount a host filesystem on `I2CSDBlockDev`,
unmount and sync it before `set_block_mode(0)`; never switch to file mode while
it is mounted. A program that keeps a host filesystem mounted should stay in
raw mode. Raw mode bypasses the module's filesystem; file calls are refused
with `WRONG_MODE` (11) until the module is back in file mode. Set
`ALLOW_RAW_WRITE = False` in `examples/ex12_three_ways.py` unless the card is
scratch.

### Directories and queries

```python
microSDexp.mkdir("logs")
microSDexp.remove("temp.tmp")
microSDexp.rmdir("empty")

if microSDexp.exists("data.bin"):
    size = microSDexp.file_size("data.bin")
    microSDexp.is_directory("data.bin")

for e in microSDexp.list_dir("/", max_entries=32):
    print("D" if e.is_dir else "F", e.name, e.size)
```

Paths follow the module's FAT semantics: case-insensitive 8.3 comparison, `/`
separator, `DIR/FILE` and `/DIR/FILE` equivalent, trailing `/` ⇒ directory, LFN
up to 259 characters. `valid_path()` length-gates a path without bus traffic.

### Card, version, and diagnostics

```python
from qwiic_sd_expansion_py import MICROSDEXP_PIN_PA5

print(microSDexp.version())             # full 3-line banner, newlines kept
print(microSDexp.firmware_banner())     # the same CMD 0x0F answer
print(microSDexp.module_clock_hz())     # measured CPU Hz (CMD 0x1B)
print(microSDexp.firmware_clock_hz())   # deprecated alias of the above
print(microSDexp.read_clock())          # (year, month, day, hour, minute, second) or None
print(microSDexp.volume_name())         # FAT volume label, "" if none (CMD 0x1F)
print(microSDexp.pin_mode(MICROSDEXP_PIN_PA5))  # 0..4, 0xFF if pin absent
print(microSDexp.pin_modes())           # resolved names -> mode or None
print(microSDexp.temperature_k())       # whole kelvin; 0xFFFF on error
print(microSDexp.adc_pa5())              # 0xFFFF on error/unavailable
info = microSDexp.card_info()
print(info.mounted, info.fat_type, info.sck_hz)
st = microSDexp.read_status()            # raw 12-byte StatusFrame
```

`pin_mode(pin_id)` takes a logical pin ID (`PA5 = 5`, ID 2 = 2, ID 3 = 3,
`PA0 = 0`, `PA1 = 1`, `PA4 = 4`) and returns mode `0` DIGITAL_OUTPUT,
`1` PWM_OUTPUT, `2` DIGITAL_INPUT, `3` INPUT_PULLUP or `4` ANALOG_INPUT;
`0xFF` means the pin is not present on the board. `pin_modes()` reads all six
in one transaction using the fixed six-pin names: PA5, PA6, PA7, PA0, PA1,
PA4. Absent pins are `None`.

`capabilities()` returns the parsed frame. Its `pin_name_scheme` and
`pin_valid_modes` fields, plus `pin_names()`, `pin_name()` and
`pin_supports_mode()`, let a program configure pins without a hard-coded board
table. The driver uses the same data to reject an invalid pin mode locally.

For PWM, select mode `1` on a PWM-capable pin and send a duty of `0..255`:

```python
from qwiic_sd_expansion_py import (
    MICROSDEXP_PIN_PA1, MICROSDEXP_PIN_MODE_PWM_OUTPUT,
)
microSDexp.set_pin_mode(MICROSDEXP_PIN_PA1, MICROSDEXP_PIN_MODE_PWM_OUTPUT)
microSDexp.pwm_write(MICROSDEXP_PIN_PA1, 128)   # ~50% duty
```

PA5, PA1 and PA4 have PWM; PA6 and PA7 (logical IDs 2 and 3) and PA0 do not.
The `CAPABILITIES` frame reports each pin's valid modes, and `set_pin_mode()` /
`pwm_write()` reject a mode the pin does not advertise before any bus traffic.
`pin_name_scheme` is always `1` for the six-pin names. Without a valid
capability frame, scheme `1` and mask `1F` for every slot allow modes 0..4
locally, and the module remains the authority. A zero-mask pre-extension frame
with a pin count other than 6 reports every pin absent.

`read_clock()` returns the module's software RTC date/time as
`(year, month, day, hour, minute, second)`, or `None` on a failed read. It is the
same six bytes `set_clock()` writes (see "Housekeeping and errors" below).

`card_present()` returns `True` while a card is inserted — use it as a guard
before writing, or to drive your own logic. The module also NACKs card commands
while no card is inserted.

`card_info().fat_type` uses filesystem type values: `0` unmounted, `12`/`16`/`32`/`64`.
`temperature_k()` returns whole kelvin (2-byte LE, rounded to integer K), not an ADC
count; subtract 273.15 for °C. Both `temperature_k()` and `adc_pa5()` return
`0xFFFF` on any failure (bus error, short read, or unavailable ADC channel).

### Expansion pins and NeoPixel

```python
from qwiic_sd_expansion_py import MICROSDEXP_PIN_PA5, MICROSDEXP_PIN_PA6

microSDexp.set_pin_mode(MICROSDEXP_PIN_PA6, 0)   # logical ID 2: PA6 or PA6
microSDexp.write_pin(MICROSDEXP_PIN_PA6, 1)      # level 1 = high
microSDexp.save_pin_mode()               # persist modes + address once, when final

# PA0 (0), PA1 (1) and PA4 (4) are present on the six-pin layout:
from qwiic_sd_expansion_py import MICROSDEXP_PIN_PA4
microSDexp.set_pin_mode(MICROSDEXP_PIN_PA4, 4)   # analog input (AIN24)
adc4 = microSDexp.adc_pin(MICROSDEXP_PIN_PA4)   # adc_pa5() still works

frame = bytearray(8 * 3)                 # GRB, three bytes per pixel
frame[1] = 40
microSDexp.set_pin_mode(MICROSDEXP_PIN_PA5, 0)   # mode 0 = digital output
microSDexp.bitbang_clear()
microSDexp.show_neopixels(MICROSDEXP_PIN_PA5, frame, 8)
```

Mode/level literals are module protocol values (no named aliases): `0` in
`set_pin_mode` = digital output; `write_pin(..., 0)` = low, `write_pin(..., 1)` = high;
`format(0)` = automatic, `format(1)` = force FAT, `format(2)` = force exFAT.

The workspace is 256 bytes ⇒ at most 85 pixels. For custom timing use
`bitbang_buffer()` + `bitbang_execute(MICROSDEXP_BITBANG_PROFILE_SCRIPT)`; see the
[Bit-Bang Engine wiki](https://github.com/syntax1269/I2C_microSD_Expansion_Qwiic_Py/blob/main/wiki/Bit-Bang-Engine.md).

### Housekeeping and errors

```python
microSDexp.set_clock(2026, 11, 22, 14, 30, 0)  # software RTC for FAT file timestamps; keeps advancing once set
print(microSDexp.read_clock())                 # (2026, 11, 22, 14, 30, 0)
microSDexp.set_clock_time(26, 11, 18, 12, 0, 0)  # legacy raw-byte writer
microSDexp.change_address(0x6C)          # re-address the module (persist with save_pin_mode)
microSDexp.reboot()
microSDexp.format(0)                     # DESTRUCTIVE; 0 auto, 1 FAT, 2 exFAT

if microSDexp.last_error != 0: ...
if microSDexp.file_open: microSDexp.close()
if microSDexp.sticky_error != 0: ...   # fault since clear_error()
microSDexp.clear_error()              # start a fresh error window
```

`set_clock(year, month, day, hour, minute, second)` takes a full year (2000–2255)
and converts it to the one-byte `year - 2000` offset on the wire; invalid fields
are rejected with `last_error = INVALID` and no I²C traffic. `read_clock()` reads
the same six bytes back and restores the full year. The clock is a software RTC
used for FAT file timestamps; it keeps advancing once set, so set it at startup
from your own time source. On boot the module defaults to
`2026-11-01 00:00:00`. `set_clock_time()` is the older raw-byte writer (it sends
its arguments verbatim); prefer `set_clock()`.

`last_error` is the result of the *most recent* call and may be overwritten by
internal calls (for example, a `list_dir()` drain). Use `sticky_error` for the
first failure since `clear_error()` when you need an error that internal traffic
cannot hide. `version()` returns `""` when the module does not answer;
`pin_mode()` returns `0xFF` and `pin_modes()` returns `{}` on a failed read.

| Value | Meaning |
|---|---|
| 0 `OK` | No error |
| 1 `NO_MODULE` | Module not responding |
| 2 `NO_FILE` | No file open |
| 3 `OPEN_FAIL` | Open rejected |
| 4 `CARD_ERR` | Card / filesystem error |
| 5 `QUEUE_FULL` | Module queue full |
| 6 `INVALID` | Bad argument |
| 7 `OVERFLOW` | Module buffers full |
| 8 `TIMEOUT` | Operation timed out |
| 9 `NO_CARD` | No card inserted |
| 10 `UNSUPPORTED` | Module does not implement the command |
| 11 `WRONG_MODE` | Module storage mode does not permit this call |

---

## Transport notes and tuning

The module protocol is one command per transaction, mirrored here onto the
`qwiic_i2c` register-style API: `writeCommand()` / `writeBlock()` send the command
plus data with a STOP, and `writeReadBlock()` sends the command and reads back
with a repeated START.

- **Write chunk:** 32 bytes by default on the portable SMBus path (Linux SMBus
  block writes carry at most 32 payload bytes) and up to 512 bytes on the raw
  CircuitPython backend, clamped to the advertised RX block size. Override with
  `set_write_chunk_bytes(n)`.
- **Read chunk:** 256 bytes by default, auto-sized up to 1024 bytes from the
  advertised TX block size on the raw backend — the module stages that much
  across its two TX buffers. A port that caps a transfer lower falls back
  automatically.
- **ACK-paced writes:** push until the module NACKs, then read STATUS to tell
  "buffers busy" from a card error and wait `flow_poll_ms` before retrying.
  Tune with `set_poll_interval(ms)` and `set_flow_poll_ms(ms)`.
- **Fast path:** on CircuitPython, the driver detects `qwiic_i2c`'s underlying
  `_i2cbus` (`busio.I2C`) and streams through reusable buffers instead of
  rebuilding boxed Python lists per call, falling back to portable calls on
  every other backend.

At a 1 MHz bus a healthy setup sustains roughly **40 KiB/s write and 35 KiB/s
read** across files from 128 KiB to 3 MiB. The portable 32-byte fallback settles
around 20 KiB/s. The first file after a module reset can be slower while the
card re-trains. If throughput collapses in both directions, `reboot()` restores
full speed.

---

## Examples

| Example | Shows |
|---|---|
| `ex0_quickstart.py` | Write a file and read it back — start here |
| `ex1_file_write_read.py` | Qwiic discovery, write, close, read back |
| `ex2_directory_and_card.py` | Directory listing, card info, version |
| `ex3_pins_and_neopixel.py` | Pins, EEPROM save, NeoPixel frame |
| `ex4_diagnostics.py` | One-page health report |
| `ex5_nonblocking_write.py` | Non-blocking submit/poll write |
| `ex6_sensor_ring_logger.py` | 500 Hz sampling with an SRAM ring buffer |
| `ex7_config_save_load.py` | Checked queries and staged settings updates |
| `ex8_dual_module_mirror.py` | Two modules, one bus, `sticky_error` failover |
| `ex9_threshold_bitbang_alert.py` | CSV logging + module-side strobe alert |
| `ex10_pwm_fade.py` | Fade an LED from an expansion pin with module-side PWM |
| `ex11_one_shot_files.py` | One-shot write/append helpers, no manual close |
| `ex12_three_ways.py` | Direct file API, `I2CmicroSDVfs` facade, raw sectors via `I2CSDBlockDev` |
| `set_clock.py` | Set the software RTC date/time, then read it back and report |

---

## Tests

The suite runs on a desktop — no hardware and no `qwiic_i2c` install needed
(a stand-in driver and an in-memory module are registered by the tests):

```sh
python -m unittest discover -s tests -v
```

It covers Qwiic metadata, discovery, address scanning, write/read round trips,
chunk limits, append, directories and queries, card info and the version banner,
module clock, software RTC date/time reads and writes (including range checks and
short frames), pin-mode reads, volume name, diagnostics layout, pin-mode
de-duplication, EEPROM save, the 85-pixel frame limit, bit-bang workspace writes,
the raw-`busio.I2C` fast path, and the no-module path.

---

## Troubleshooting

| Symptom | Likely cause | Fix |
|---|---|---|
| Driver not discovered | Not importable in the `qwiic` environment | Install with `pip install qwiic_sd_expansion_py` (or `pip install .`) |
| `begin()` returns False | Wrong address / no common GND | Scan `0x6E`–`0x6F`; common GND |
| Card not mounted | exFAT or unformatted card | Call `format(0)` for auto, or `format(2)` to force exFAT; no PC needed |
| `NO_CARD` | No card inserted | Insert a card; `card_present()` reports the state |
| Short or stale reads | Didn't wait for completion | Use the file object; the driver polls STATUS for you |
| Short reads / NACKs on a Raspberry Pi (Pi 4 or earlier) | Broadcom BSC silicon bug with clock stretching | Add `dtoverlay=i2c-gpio` to `/boot/config.txt`, or use a Pi 5 |
| `OVERFLOW` | Writing faster than the module commits | Slow down / raise the flow poll interval |
| Strip stays dark | Pin not an output | `set_pin_mode(pin, 0)` first |
| Tail pixels lit | Stale workspace | `bitbang_clear()` before a shorter frame |
| Stuck in `ERROR` / `BUSY_SD` after a host bug | Malformed or out-of-order traffic latched the module state — it did not crash | **Last resort:** `reboot()` (a `0x2F` write; the module self-resets). Retrying alone will not clear it |

Deep protocol detail is in the [wiki](https://github.com/syntax1269/I2C_microSD_Expansion_Qwiic_Py/blob/main/wiki/Home.md). For the Broadcom host bug
and its workaround, see
[Clock stretching and Raspberry Pi hosts](https://github.com/syntax1269/I2C_microSD_Expansion_Qwiic_Py/blob/main/wiki/Protocol-Reference.md#clock-stretching-and-raspberry-pi-hosts).

---

## Blocking behavior (important)

Most high-level methods are **synchronous**: they poll the module's STATUS
frame in a short sleep loop until the operation completes or a timeout expires.
The bus stays responsive at the protocol level, but your application **is
blocked** for the duration. Plan for this in real-time loops, cooperative
schedulers and threaded applications.

Timeouts scale up on slow buses (`base × 100000 / I2C_Hz`, floor `base`, 2× below
50 kHz) and are **capped at 120 s** by the host. `format()` is the exception: it
uses an unscaled 300 s budget. The module's diagnostics report shows the
configured bus clock.

| Method | Typical wait | Worst case |
|---|---|---|
| `begin()` | ~1.5 s | 10 mount attempts × 150 ms + STATUS probes |
| `read_status()` | one I²C transaction | no loop |
| `wait_for_op_complete()` | 15 s | 120 s cap |
| `wait_for_committed()` | 30 s | 120 s cap |
| `open_write()` / `open_read()` | one op wait | up to 6 × (close-flush barrier + op wait + 200 ms) — potentially minutes |
| `open_append()` | none | local state only |
| `write()` | ~0.8 s per 64 B block (flow poll) | 400 attempts × 2 ms per block; append adds one op wait per chunk |
| `read()` | until bytes arrive | 30 s, up to 120 s cap |
| `sync()` | until bytes commit | 30 s, up to 120 s cap |
| `close()` | sync + one op wait | ~45 s typical, up to two capped waits |
| `format()` | destructive, long | 300 s (unscaled; not subject to the 120 s cap) |
| `mkdir/rmdir/remove/exists/is_directory/file_size/version/firmware_banner/module_clock_hz/pin_mode(s)/volume_name/card_info/list_dir` | one op wait | 15 s, up to 120 s cap |
| `set_clock()` / `read_clock()` | one I²C transaction | no wait loops |
| `bitbang_*()` / `show_neopixels()` / `save_pin_mode()` | one I²C transaction | module-side execution is not awaited |
| `diagnostics()` | a few STATUS reads | no wait loops |

If your host runs a supervision timer, service it around `format()` and the
open/write/sync/close group. If you cannot afford to block, use the non-blocking
API below (no feature flag needed).

## Checked queries (return semantics)

`exists()` / `file_size()` / `is_directory()` return a value even when the I²C
command fails, so `False` / `0` can mean either "no such file" or "communication
error". Use the checked variants when that distinction matters — they return
`(ok, value)`:

```python
ok, present = microSDexp.exists_checked("A.TXT")
ok, size = microSDexp.file_size_checked("A.TXT")
ok, isdir = microSDexp.is_directory_checked("DIR")
```

`ok` is `False` on I²C/card/path error; inspect `last_error` then. `last_ok` is
a shorthand for `last_error == MicroSDExpError.OK`. The original methods are
unchanged and remain convenient when a failed query can simply mean "no".

## Diagnostics

`diagnostics()` returns a one-page report for troubleshooting:

```python
microSDexp.begin()
print(microSDexp.diagnostics())
```

The pin rows below are from a module with PA0, PA1 and PA4 absent (mode read
returns `0xFF`); a module with those pins configured prints their modes.

```text
I2C microSD Expansion
---------------------
Module detected:   yes
Current Date/Time: 2026-11-01 00:00:00
Protocol version:  2
Firmware version:  v<version>
I2C microSD Expansion
Copyright (C) 2026 syntax1269@gmail.com
SD card detected:  yes
Filesystem:        FAT32
Volume Name:       SDCARD
Capacity:          3810.0 MiB / 3.72 GiB
Free space:        3801.9 MiB / 3.71 GiB
I2C address:       0x6E
I2C speed:         n/a (host bus)
Module Clock:      20000000 Hz
PIN PA5:           DIGITAL_OUTPUT
PIN PA6:           DIGITAL_OUTPUT
PIN PA7:           DIGITAL_OUTPUT
PIN PA0:           absent
PIN PA1:           absent
PIN PA4:           absent
Communication:     OK
```

The banner's second and third lines are printed on their own rows with no
`Firmware version:` prefix. It is safe to call before `begin()`; unreadable
fields show as `n/a`. The call does not change `last_error`. Bus speed is owned
by the Qwiic host driver, so it is reported as `n/a (host bus)`.

## Non-blocking API

If your application cannot block, the submit/poll API performs no sleeps:

```python
import qwiic_sd_expansion_py
from qwiic_sd_expansion_py import AsyncOp, ASYNC_BUSY, ASYNC_OK

microSDexp = qwiic_sd_expansion_py.QwiicSDExpansion()
microSDexp.begin()

op = AsyncOp()
microSDexp.begin_open_write("ASYNC.TXT", op)
while microSDexp.poll_op(op) == ASYNC_BUSY:
    pass                      # do other work here

sent = 0
while sent < len(data):
    sent += microSDexp.write_now(data[sent:])  # 0 = try again next pass

target = microSDexp.committed_bytes()
while microSDexp.committed_bytes() < target:
    pass

op = AsyncOp()
microSDexp.begin_close(op)
while microSDexp.poll_op(op) == ASYNC_BUSY:
    pass
```

`begin_open_write`, `begin_open_read`, `begin_close`, `begin_format` and
`begin_query` submit a command and return immediately. `poll_op()` performs one
STATUS read (`ASYNC_BUSY`, `ASYNC_OK`, or a module error code). A token is
single-consumer: the frame that finishes the operation is latched on it, so a
second `poll_op()` on the same `AsyncOp` returns the same code and reads no
further frame. A failed STATUS read answers `ASYNC_IOERR` and leaves the
operation pending. `write_now()` and `read_now()` move only what fits right
now — zero/empty means "try again", not failure. `committed_bytes()` reports
the commit counter. Only one async operation may be pending at a time. While
an async operation is pending, synchronous queries and `list_dir()` are refused
locally with `INVALID` and send no bus traffic.

No compile-time flag is needed (unlike the Arduino port); the blocking methods
remain available and unchanged. See `ex5_nonblocking_write.py`.

## Documentation

Full API documentation is published at https://i2c-microsd-expansion-qwiic-py.readthedocs.io/ and can be built locally with [Sphinx](https://www.sphinx-doc.org/) from `docs/`.

---

## Ownership

This port is owned and maintained solely by [syntax1269](https://github.com/syntax1269).

## License

MIT. See [LICENSE](https://github.com/syntax1269/I2C_microSD_Expansion_Qwiic_Py/blob/main/LICENSE). Not affiliated with the SD Association.


## Ownership and concurrency

Multiple modules at different addresses on one bus are supported with separate `QwiicSDExpansion` instances. One active host controller owns each module/address; one active file session and one async operation are allowed per module. The library supplies no shared-bus lock across instances: CPython threads must serialize shared-bus access with an application lock, never call from an ISR, and do not make concurrent or reentrant calls on the same instance. See the [central contract](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/docs/concurrency-and-ownership.md) for the per-port matrix.
