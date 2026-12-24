# I²C microSD Expansion — MicroPython driver

**Add a real FAT16/FAT32/exFAT filesystem to any MicroPython board with two wires.**

The [I²C microSD Expansion](https://github.com/syntax1269/I2C-microSD-Expansion)
module owns the SD card, the FAT16/FAT32/exFAT filesystem and the SPI bus. Your MicroPython
code just says "open this file and write these bytes" over I²C — no SD driver,
no SPI pins, no level shifter, no FAT/exFAT stack in your program.

`i2c_microsd.py` is the MicroPython host driver. Copy one file to your board and
you have file storage, expansion pins, an ADC, a die thermometer and a
module-side LED-strip engine.

The same module speaks the same wire protocol with every host library, so the
code you write here maps directly to the
[Arduino](https://github.com/syntax1269/I2C-microSD-Expansion_Arduino),
[CircuitPython](https://github.com/syntax1269/I2C_microSD_Expansion_CircuitPython)
and [Qwiic Python](https://github.com/syntax1269/I2C_microSD_Expansion_Qwiic_Py)
ports. The [ESP-IDF](https://github.com/syntax1269/I2C_microSD_Expansion_ESP-IDF)
and [Zephyr](https://github.com/syntax1269/I2C_microSD_Expansion_Zephyr) and
[ESPHome](https://github.com/syntax1269/I2C-microSD-Expansion_ESPHome) ports
use the same protocol.

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.

---

## Why use this module?

| Job | Without the module | With the module |
|---|---|---|
| Write a log line | FAT/exFAT library + SPI wiring + level shifting | `append_text("log.csv", row)` |
| Read a config file | Mount a volume, parse FAT/exFAT, manage buffers | `open_read()` → `read()` |
| List a directory | Write your own directory parser | `list_dir("/")` returns entries |
| Check free space | Read the FAT tables yourself | `card_info().free_clusters` |
| Blink an LED | Another GPIO and a timer | `set_pin_mode()` / `pwm_write()` |
| Drive a WS2812B strip | An LED library plus a real-time pin | `show_neopixels(pin, grb)` |

- **Two wires.** SDA and SCL, plus power and ground. The module handles 3.3 V
  and 5 V bus logic.
- **One file open per module, by design.** `sync()` and `close()` are a
  committed-data barrier: they return after the module reports the bytes
  written, so a clean restart sees them. `sync()` waits without closing; with a
  writable streaming handle and zero bytes written in the session it returns
  `True` without polling and keeps a latched error, and while an async
  operation is pending it refuses with `INVALID`. In revision 2, metadata
  queries (`exists`, `is_directory`, `file_size`, `file_size64`) refuse locally
  with `INVALID` while a writable streaming handle is open so they cannot
  replace the commit counter; read-only and append handles may query. That is
  not a power-failure transaction guarantee — the card can still be finishing
  internal flash work, and a cut during a directory/FAT metadata update can
  damage the filesystem and may require filesystem repair or a reformat.
  Use the staged, checksummed pattern in `examples/ex6_config_save_load.py` for
  settings that must survive an unclean cut.
- **No heap, no `String`, no dependencies.** Just MicroPython's `machine` and
  `time` modules.
- **Works on hardware and software I²C.** The driver selects the right read
  mechanism for the bus you give it.

---

## Requirements

- A MicroPython board with `machine.I2C` or `machine.SoftI2C`.
- An I²C microSD Expansion module with a FAT16, FAT32 or exFAT microSD card.
  Firmware with exFAT support can mount it and format it in mode `2`; mode `0`
  chooses FAT16/FAT32 up to 32 GiB and exFAT above 32 GiB.
- Four connections: SDA, SCL, GND, and **one** supply — 3.3 V or 5 V.
  SDA/SCL are translated for 3.3 V or 5 V bus logic; expansion pins are 3.3 V
  logic and not 5 V tolerant (absolute maximum VDD + 0.3 V, 3.6 V at 3.3 V).

---

## Wiring

| Host | Module | Notes |
|---|---|---|
| SDA | SDA | Any free I²C-capable pin |
| SCL | SCL | Any free I²C-capable pin |
| GND | GND | Common ground is required |
| 3.3 V **or** 5 V | VCC | Pick one. Never connect both |

- The module has 3.3 kΩ pull-ups fitted. If your board already has them, cut
  the module's underside traces instead of stacking resistors.
- SDA/SCL accept 3.3 V or 5 V bus logic through the on-board translator.
- Expansion pins (PA0, PA1, PA4, PA5, PA6, PA7) are direct 3.3 V MCU pins, are
  **not 5 V tolerant**, and have an absolute maximum of VDD + 0.3 V (3.6 V at
  3.3 V). A 5 V WS2812B strip needs a level shifter on its data input.
- The default address is `0x6E`; modules can be re-addressed to `0x6A`–`0x6F`.
- The bus clock belongs to your `machine.I2C(..., freq=...)` object: the driver
  never changes it, so several modules on that bus share one rate.

Full pinout and board notes: [docs/wiring.md](https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython/blob/main/docs/wiring.md).

---

## Install

`ports.json` in the umbrella repository is the authoritative release manifest.
`setup.py`, `i2c_microsd.py` (`__version__`), `docs/conf.py` and `CHANGELOG.md`
mirror it and are checked by `scripts/validate_versions.py`.

The primary install path for a MicroPython board is the single driver file.
Copy only `i2c_microsd.py` to the board's filesystem:

```sh
mpremote connect <PORT> fs cp i2c_microsd.py :i2c_microsd.py
```

It has no dependency on any other file in this repository. For a host-side
Python environment or to build the docs, install the package from the port
directory:

```sh
pip install .
```

Optionally add the repository to your `mip`/`manifest.py` dependencies.

Verify it landed:

```python
import i2c_microsd
print(i2c_microsd.__version__)
```

---

## Quick start

```python
from machine import I2C, Pin
from i2c_microsd import I2CmicroSD

i2c = I2C(0, scl=Pin(22), sda=Pin(21), freq=100000)
microSDexp = I2CmicroSD(i2c)

if not microSDexp.begin():
    raise SystemExit("module not found")

microSDexp.open_write("/HELLO.TXT")
microSDexp.write(b"Hello from I2C microSD Expansion!")
microSDexp.sync()          # bytes are on the card now
microSDexp.close()

microSDexp.open_read("/HELLO.TXT")
print(microSDexp.read(64)) # b'Hello from I2C microSD Expansion!'
microSDexp.close()
```

`begin()` returns `False` when nothing answers at the address — a wiring or
power problem, not a card problem. Print `microSDexp.last_error` and run
`i2c.scan()`; the module should appear as `0x6E`.

---

## The five ideas that explain the whole driver

1. **One file at a time.** `open_write()` / `open_read()` take the single
   handle; `close()` releases it. `write_text()` and `append_text()` manage the
   handle for you.
2. **An ACK is not a commit.** `write()` returns as soon as the module has the
   bytes in RAM. `sync()` waits until they reach the card; `close()` does both.
3. **Ask, don't guess.** `capabilities()` returns the module's feature frame;
   `supports_a(bit)` and `supports_b(bit)` test wire-numbered feature bits in
   bitmap A and bitmap B (`supports(bit)` is the legacy helper), and
   `pin_names()` / `pin_supports_mode()` read the per-pin names and valid modes.
   A module without the command returns
   `None` with `last_error == UNSUPPORTED`, and everything else still works.
4. **Errors are values.** `last_error` is the result of the most recent call;
   `sticky_error` is the first real fault since `clear_error()`. Neither raises.
5. **The module tidies up after you.** After five seconds of bus silence it
   flushes and closes the open file. Data is safe; the host handle is stale, so
   re-open before writing again.

---

## Using the driver

### Files

```python
# One-shot helpers: open, write, commit, close.
microSDexp.write_text("notes.txt", "first line\n")
microSDexp.append_text("log.csv", "1,2,3\n")
microSDexp.append_file("raw.bin", bytes([1, 2, 3]))

# Streaming, for large files or incremental writes.
microSDexp.open_write("data.bin")
n = microSDexp.write(chunk)      # bytes accepted; retry the remainder
microSDexp.sync()                # durability barrier
microSDexp.close()

microSDexp.open_read("data.bin")
while True:
    block = microSDexp.read(128)
    if not block:
        break
    process(block)
microSDexp.close()
```

Append durability is per chunk, not per call. Each chunk is sent as its own
APPEND operation and is committed before the next starts, so append mode needs
no `sync()` or `close()`. A call that spans several chunks is **not
transactional**: if the bus, card or power fails part-way, `append_file()`
returns `False` and the chunks already committed stay in the file. Treat the
result as a committed prefix, not an all-or-nothing write. Keep one record within
one chunk, or add a length/checksum and validate on read.

`write()` may accept fewer bytes than you offered. That is flow control, not an
error — retry the remainder. A return of `0` means the module's buffers are
full; check `sticky_error` before retrying forever.

### Three ways to use the card

**1. Direct file API** — the calls above and `ex0_quickstart.py`.

**2. VFS facade** — `I2CmicroSDVfs` wraps the same driver in VFS-style methods
and standard file handles. On MicroPython it can be mounted with `vfs.mount()`
so ordinary `open()` / `os` paths work under `/sd`, or called directly:

```python
from i2c_microsd import I2CmicroSDVfs

vfs = I2CmicroSDVfs(microSDexp)
vfs.mount()
with vfs.open("/DATA.TXT", "w") as f:
    f.write(b"hello\n")
print(vfs.listdir("/"), vfs.stat("/DATA.TXT")[6])
vfs.umount()
```

It keeps the single-open-file rule, raises `OSError` on failure and rejects
calls while the module reports raw storage mode. `mkfs` and `rename` raise
`ENOTSUP`.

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
from i2c_microsd import I2CSDBlockDev

caps = microSDexp.capabilities()
print(caps.current_storage_mode)        # 0 = file, 1 = raw block
if microSDexp.set_block_mode(1):
    try:
        blocks = I2CSDBlockDev(microSDexp)
        buf = bytearray(512)
        blocks.readblocks(0, buf)
    finally:
        microSDexp.set_block_mode(0)    # no host filesystem mounted here
```

`I2CSDBlockDev` also provides `writeblocks()`, `ioctl()` (block count `4`,
block size `5`) and `sync()`, and can be passed to `VfsFat`/`VfsLfs2` with an
optional `start_block`/`block_count` window. If you mount a host filesystem on
`I2CSDBlockDev`, unmount and sync it before `set_block_mode(0)`; never switch
to file mode while it is mounted. A program that keeps a host filesystem
mounted should stay in raw mode. Raw mode bypasses the module's filesystem;
file calls are refused with `WRONG_MODE` (11) until the module is back in file
mode. See `examples/ex14_three_ways.py`.

A bus `OSError` on `RAW_READ_SECTOR`, `RAW_WRITE_SECTOR` or `BLOCK_MODE` leaves
`last_error == NO_MODULE`; invalid arguments and an unsupported or non-raw mode
refuse locally with `INVALID`, `UNSUPPORTED` or `WRONG_MODE` and send no traffic.

### Directories and queries

```python
microSDexp.mkdir("logs")
microSDexp.remove("old.tmp")
microSDexp.rmdir("empty")

ok, present = microSDexp.exists_checked("data.bin")
ok, size = microSDexp.file_size_checked("data.bin")
ok, is_dir = microSDexp.is_directory_checked("data.bin")

for entry in microSDexp.list_dir("/"):
    print("D" if entry.is_dir else "F", entry.name, entry.size)
```

The `*_checked()` forms return `(ok, value)`, so a failed bus transaction is
distinguishable from "the answer is no". The short forms (`exists()`,
`file_size()`, `is_directory()`) return a sentinel and leave the verdict in
`last_ok()`.

### Card, clock and health

```python
info = microSDexp.card_info()
print(info.mounted, info.fat_type, info.sector_count, info.free_clusters)

print(microSDexp.volume_name())      # FAT volume label
print(microSDexp.module_clock_hz())  # measured module clock, Hz
print(microSDexp.temperature_k())    # whole kelvin; 0xFFFF on error

microSDexp.set_clock(2026, 11, 22, 9, 30, 0)  # FAT timestamps
print(microSDexp.read_clock())

print(microSDexp.diagnostics())      # one-page health report
```

`set_clock()` keeps a software RTC for the timestamps of newly created files;
it keeps advancing once set. It is not a battery-backed clock.

### Formatting the card

`format(mode=0)` rebuilds the filesystem and destroys every file on the card.

| Mode | Result |
|---|---|
| `0` | Automatic: FAT16/FAT32 on cards up to 32 GiB, exFAT above 32 GiB |
| `1` | Force FAT (FAT16/FAT32) |
| `2` | Force exFAT (requires exFAT support and a card of at least 512 MiB) |

`format()` uses a dedicated 300 s budget; `begin_format(mode, op)` submits the
same command without waiting. Check `card_info().fat_type` afterwards (`64`
means exFAT). Any other mode value is refused locally with `INVALID`.

### Expansion pins, PWM and ADC

```python
from i2c_microsd import PIN_PA5, PIN_MODE_PWM_OUTPUT

microSDexp.set_pin_mode(PIN_PA5, 0)       # 0 = digital output
microSDexp.write_pin(PIN_PA5, 1)

microSDexp.set_pin_mode(PIN_PA5, PIN_MODE_PWM_OUTPUT)
microSDexp.pwm_write(PIN_PA5, 128)        # ~50% duty
microSDexp.write_pin(PIN_PA5, 200)        # same byte, passed through

print(microSDexp.adc_pa5())               # raw 12-bit word, 0xFFFF on error
# PA4 also has an ADC read command on the six-pin layout:
# print(microSDexp.adc_pin(PIN_PA4))
print(microSDexp.pin_modes())             # names follow the board layout
microSDexp.save_pin_mode()                # persist once, when final
```

Modes apply immediately in RAM; the module never writes EEPROM on a mode
change. `save_pin_mode()` persists the modes and the I²C address when your
configuration is final.

The six-pin layout is the only supported layout. Read the valid modes from
the capability frame rather than assuming them from a logical ID:

| Pin | Logical ID | Valid modes |
|---|---|---|
| PA5 | `5` | all five modes and ADC read |
| PA6 | `2` | digital + analog input, no PWM |
| PA7 | `3` | digital + analog input, no PWM |
| PA0 | `0` | digital only |
| PA1 | `1` | digital + PWM |
| PA4 | `4` | all five modes and ADC read |

IDs 2 and 3 are physical pins PA6 and PA7. ADC read commands exist for PA5 and
PA4 only — PA6/PA7 analog input has no read command in this protocol.
`Capabilities` exposes `pin_names()`, `pin_name(pin_id)`, `pin_valid_modes`
and `pin_supports_mode(pin_id, mode)`; the driver's `pin_names()`,
`pin_name()`, `pin_mode_mask()` and `pin_supports_mode()` use the same table.
`set_pin_mode()`, `pwm_write()` and `adc_pin()` reject a mode the pin does not
advertise before any bus traffic. `pin_name_scheme` is always `1`. Firmware
that leaves bytes 23–29 zero uses the protocol fallback by
`expansion_pin_count`: 6 uses the six-pin masks and any other count reports
every pin absent. Without a valid capability frame, scheme `1` and mask `1F`
for every slot allow modes 0..4 locally, and the module remains the authority.

### WS2812B strips

```python
strip = bytes([0, 40, 0] * 8)             # GRB, green first
microSDexp.set_pin_mode(PIN_PA5, 0)       # the pin must be an output
microSDexp.bitbang_clear()
microSDexp.show_neopixels(PIN_PA5, strip)
```

The bit-bang workspace is 256 bytes, so one frame is at most 255 bytes —
85 pixels. Clear the workspace before a shorter frame, and keep the bus quiet
while the module clocks the strip (about 30 µs per pixel).

### Non-blocking writes

```python
from i2c_microsd import AsyncOp, ASYNC_BUSY

op = AsyncOp()
microSDexp.begin_open_write("x.bin", op)
while microSDexp.poll_op(op) == ASYNC_BUSY:
    do_other_work()
```

`begin_*()` submits one command; `poll_op()` performs a single STATUS read. A
token is single-consumer: the frame that finishes the operation is latched on
it, so a second `poll_op()` on the same `AsyncOp` returns the same code and
reads no further frame, and a failed STATUS read answers `ASYNC_IOERR` with the
operation still pending. `write_now()` / `read_now()` move only what fits right
now, and `committed_bytes()` reports progress. `committed_bytes()` returns `0`
when the STATUS read fails; `committed_bytes_checked()` returns `(ok, count)`
and sets `last_error == NO_MODULE` on failure, so use it when zero and an error
must be told apart. One async operation may be
pending at a time. While an async operation is pending, synchronous queries and
`list_dir()` are refused locally with `INVALID` and send no bus traffic.
`begin_open_read()` completes without sending `READ`; the first `read()` or
`read_now()` primes the stream, so `seek()` may run after `poll_op()` returns
`ASYNC_OK`. A NACKed prime releases the handle with `NO_FILE`.

---

## Performance guidance

- **Start at 100 kHz.** Raise to 400 kHz, then 1 MHz, once the basic examples
  pass. Throughput scales with the bus.
- **Check the card, not just the bus.** `card_info().sck_hz` reports the
  negotiated card clock; a card that trains to a slow SPI clock caps your
  throughput no matter how fast the I²C side is.
- **Write in blocks.** Each command has fixed overhead, so larger writes are
  more efficient than many small ones.
- **Reuse `poll_ms`.** The constructor's `poll_ms` sets how long the driver
  pauses between STATUS reads; a shorter pause lowers latency on a fast bus.
- **Expect a first-write delay** after the module mounts a card: the card is
  still training when the first file is created.

---

## Examples

All examples are standalone programs in [`examples/`](https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython/tree/main/examples). Each one has a
header explaining what it teaches, what you need, and what you should see.

| Example | Shows |
|---|---|
| `ex0_quickstart.py` | Probe the module and round-trip one file |
| `ex1_file_write_read.py` | Write a pattern file, commit it, read it back and compare |
| `ex2_capabilities.py` | Read the capability frame and test feature bits |
| `ex3_bus_selection.py` | Run the same driver on hardware I²C and SoftI2C |
| `ex4_status_polling.py` | Decode STATUS and watch an operation finish |
| `ex5_large_file_stream.py` | Stream 16 KiB in blocks with commit progress |
| `ex6_config_save_load.py` | Stage, verify and promote a configuration file |
| `ex7_dual_module.py` | Two modules on one bus, one instance each |
| `ex8_error_handling.py` | Normalised errors, UNSUPPORTED vs INVALID, bus exceptions |
| `ex9_idle_recovery.py` | The five-second idle auto-close and safe re-open |
| `ex10_raw_i2c.py` | Talk to the module without the driver |
| `ex11_reboot.py` | Reboot the module and rebuild the handle |
| `ex12_pwm_fade.py` | Fade an LED from an expansion pin |
| `ex13_one_shot_files.py` | `write_text` / `append_text` / `append_file` |
| `ex14_three_ways.py` | Direct file API, `I2CmicroSDVfs` facade, raw sectors via `I2CSDBlockDev` |

Run one without installing it:

```sh
mpremote connect <PORT> run examples/ex0_quickstart.py
```

---

## Tests

The driver's pure-Python logic is covered by host-side tests that need no
hardware. From `ports/MicroPython` run:

```sh
PYTHONPATH=. python tests/test_driver.py
PYTHONPATH=. python -m unittest tests/test_single_file_install.py -v
```

The driver suite stubs `machine` and `time`, so it runs on desktop CPython.
It covers capability fallback and raw-mode guards, timeout scaling and retry,
status and recovery paths, file positioning, append and one-shot helpers, the
VFS facade, raw block-device access, pins and bit-bang commands. The
single-file test copies only `i2c_microsd.py` into a clean temporary directory,
imports it in a subprocess with a minimal `machine` stub and checks the
version and public entry points. The shared scenario names are mapped by
`tests/conformance/run.py`; see `protocol/conformance.md`.

Physical power-cut and SD-card removal results for 1.0.24 are indexed in the
[umbrella validation evidence](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/docs/validation-evidence.md#micropython)
and the [bench summary](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/docs/bench.md#manual-power-cut-and-card-removal-bench--23-december-2026).

---

## Troubleshooting

| Symptom | Likely cause | Fix |
|---|---|---|
| `begin()` false, `NO_MODULE` | Wrong pins, address, or no common ground | Check wiring; `i2c.scan()` should show `0x6E` |
| Reads return zeros | The command byte was discarded on STOP | Use the driver, or `readfrom_mem()` on hardware I²C |
| `capabilities()` is `None`, `UNSUPPORTED` | Module predates the capability command | Upgrade the module; other calls still work |
| `capabilities()` is `None`, `INVALID` | Short frame or CRC failure | Check bus speed, wiring and noise |
| `OPEN_FAIL` | Bad path or no card | Check the path and `card_info().mounted` |
| `CARD_ERR` on write | Card full, removed, or write fault | Check free space and card seating |
| `TIMEOUT` on `sync()` | Host paused longer than five seconds | Re-open and rewrite the chunk |
| Card not mounted, or exFAT card not accepted | Unformatted card or firmware without exFAT support | Call `format(0)`; use `format(2)` for exFAT on a card of at least 512 MiB with firmware that advertises exFAT |
| Second bus fails after the first | Both buses active on the same pins | `deinit()` the first bus |

More detail: [wiki/Error-Codes.md](https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython/blob/main/wiki/Error-Codes.md) and
[wiki/Status-and-Polling.md](https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython/blob/main/wiki/Status-and-Polling.md).

---

## Limitations

- One open file at a time, as on every host port.
- Not reentrant or interrupt-safe: use one instance from one call site.
- Timeouts scale with the bus clock and are not individually configurable;
  `poll_ms` is the tuning knob.
- The driver wraps the streaming file API, the VFS facade, raw block mode and
  the pin/bit-bang commands. Commands documented in the wiki but not wrapped
  here remain reachable over raw I²C.
- Raw mode bypasses the module's filesystem and gives the card to the host.
  While raw mode is active the module file API is disabled (`WRONG_MODE`); only
  one side owns the filesystem at a time. The mode is persistent in module
  EEPROM, so restore file mode (`set_block_mode(0)`) only after unmounting and
  syncing any host filesystem, or when no host filesystem was mounted.

---

## Documentation

- API reference and guides: build [docs/](https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython/tree/main/docs) with Sphinx, or read the
  published docs at <https://i2c-microsd-expansion-micropython.readthedocs.io/>.
- Deep technical notes: [wiki/Home.md](https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython/blob/main/wiki/Home.md) — including
  [Capability Discovery](https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython/blob/main/wiki/Capability-Discovery.md),
  [File Operations](https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython/blob/main/wiki/File-Operations.md),
  [Status and Polling](https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython/blob/main/wiki/Status-and-Polling.md),
  [Expansion Pins](https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython/blob/main/wiki/Expansion-Pins.md),
  [Bit-Bang Engine](https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython/blob/main/wiki/Bit-Bang-Engine.md),
  [Error Codes](https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython/blob/main/wiki/Error-Codes.md),
  [Direct I²C Guide](https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython/blob/main/wiki/Direct-I2C-Guide.md) and the
  [Protocol Reference](https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython/blob/main/wiki/Protocol-Reference.md).

---

## Ownership

This port is owned and maintained solely by [syntax1269](https://github.com/syntax1269).

## License

MIT — see [LICENSE](https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython/blob/main/LICENSE). Not affiliated with the SD Association.


## Ownership and concurrency

Multiple modules at different addresses on one bus are supported with separate `I2CmicroSD` instances. One active host controller owns each module/address; one active file session and one async operation are allowed per module. The library supplies no shared-bus lock across instances: serialize bus access across tasks/threads and IRQ handlers, never call from an ISR, and do not make concurrent or reentrant calls on the same instance. See the [central contract](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/docs/concurrency-and-ownership.md) for the per-port matrix.
