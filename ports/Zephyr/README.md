# I²C microSD Expansion — Zephyr driver

**Add FAT16, FAT32 and exFAT file storage to any Zephyr board with two I²C wires.**

The I²C microSD Expansion module owns the SD card and the FAT16/FAT32/exFAT
filesystem. Your application opens files, streams bytes, lists directories and
queries card health over an ordinary I²C bus — with no SD driver, SPI bus, level
shifter or FAT/exFAT stack in your firmware. The same module also exposes up to six spare
expansion pins and a bit-bang engine that can drive a WS2812B strip or play a
timed pin script on its own.

This repository is the **native Zephyr driver** for the
[I²C microSD Expansion](https://github.com/syntax1269/I2C-microSD-Expansion)
module: plain C, devicetree-configured,
no C++ requirement (`CONFIG_CPP` can stay off), no heap and no global state.
The same command protocol is used by the
[Arduino](https://github.com/syntax1269/I2C-microSD-Expansion_Arduino),
[CircuitPython](https://github.com/syntax1269/I2C_microSD_Expansion_CircuitPython),
[Qwiic Python](https://github.com/syntax1269/I2C_microSD_Expansion_Qwiic_Py),
[MicroPython](https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython) and
[ESP-IDF](https://github.com/syntax1269/I2C_microSD_Expansion_ESP-IDF) and
[ESPHome](https://github.com/syntax1269/I2C-microSD-Expansion_ESPHome) ports, so
behaviour and examples carry across.
Source and issue tracker: [I2C_microSD_Expansion_Zephyr](https://github.com/syntax1269/I2C_microSD_Expansion_Zephyr).


**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.

---

## Why use this module?

| Task | Without the module | With the module |
|---|---|---|
| Write a log file | SD library + SPI + 4+ pins + level shifting | `microsdexp_write_text(&sd, "/log.csv", row)` |
| Read a config file | Same, plus FAT/exFAT parsing and RAM buffers | `microsdexp_open_read()` → `microsdexp_read()` |
| List a directory | A FAT/exFAT directory parser of your own | `microsdexp_list_dir()` returns ready-to-use entries |
| Check card health | Mount the volume and parse CSD | `microsdexp_card_info()` gives capacity, FAT type, SPI clock |
| Long file names | LFN support costs code size | Built in (paths up to 259 characters) |
| Drive a WS2812B strip | An LED library plus RMT/SPI and extra pins | `microsdexp_show_neopixels()` |
| Pulse a spare pin | Another GPIO and a timer | `microsdexp_set_pin_mode()` / `microsdexp_pwm_write()` |

One file is open per module at a time, by design. `microsdexp_close()` and
`microsdexp_sync()` are a committed-data barrier: they return after the module
reports the bytes written to the card, so a clean restart sees them.
`microsdexp_sync()` waits without closing; with a writable streaming handle and
zero bytes written in the session it returns `true` without polling and keeps a
latched error, and while an async operation is pending it refuses locally with
`MICROSDEXP_INVALID`. In revision 2, `microsdexp_exists()`,
`microsdexp_is_directory()`, `microsdexp_file_size()` and
`microsdexp_file_size64()` refuse locally with `MICROSDEXP_INVALID` and no bus
traffic while a writable streaming handle is open so they cannot replace the
commit counter in `STATUS.result`; read-only and append handles may query, and
queries leave the cursor and read stream intact. They are **not** a
power-failure transaction guarantee — the card may still be finishing internal
flash work, and a cut during a directory or FAT metadata update can damage the
filesystem and may require filesystem repair or a reformat. Stage and checksum
settings that must survive an unclean cut.

---

## Requirements

- **Zephyr 3.7 LTS or newer**, with the matching Zephyr SDK. `samples/quickstart`
  is build-checked for `nucleo_f103rb` and `esp32s3_devkitc/esp32s3/procpu`.
- A board with an I²C controller (`CONFIG_I2C=y`).
- An I²C microSD Expansion module with a microSD card. FAT16, FAT32 and exFAT
  are supported, and an unformatted or unknown card can be formatted in place
  — no PC needed.
- `CONFIG_I2C=y`, `CONFIG_LOG=y` and `CONFIG_MICROSDEXP=y`.

## Wiring

Four wires connect the board to the module:

| Host | Module |
|---|---|
| SDA | SDA |
| SCL | SCL |
| GND | GND |
| 3.3 V **or** 5 V | Power (one only, never both) |

- SDA/SCL pass through an on-module level translator: the external side is
  referenced to VIN (3.3 V or 5 V) and the MCU side is 3.3 V, so 3.3 V and 5 V
  host logic is accepted; **no external level shifter is needed** on the I²C
  lines.
- 3.3 kΩ pull-ups are fitted on the module. If your board already provides
  pull-ups, remove the module's via the underside trace cut.
- Power the module from **one** supply only — never tie 3.3 V and 5 V together.
- Expansion pins are direct 3.3 V MCU pins and are **not 5 V tolerant**; the
  absolute maximum is VDD + 0.3 V (3.6 V at VDD = 3.3 V). A 5 V WS2812B strip
  needs a level shifter on its data input.

The module answers at address `0x6E` by default.

---

## Add the driver to a Zephyr application

Add this repository to your west manifest, or point the build at it:

```sh
west build -b <board> -p always samples/quickstart \
  -- -DZEPHYR_EXTRA_MODULES=<path-to-this-directory>
```

Then enable the driver in `prj.conf`:

```conf
CONFIG_I2C=y
CONFIG_LOG=y
CONFIG_MICROSDEXP=y
```

Your application's `CMakeLists.txt` needs the module include directory and
library target:

```cmake
target_include_directories(app PRIVATE ${MICROSDEXP_INCLUDE_DIR})
target_link_libraries(app PRIVATE microsdexp)
```

### Describe the module in devicetree

Add an I²C child node in a board overlay (the same overlay works for every
sample — copy the one in `samples/quickstart/boards/`):

```dts
&i2c0 {
	status = "okay";
	clock-frequency = <400000>;

	microsdexp: microsd-expansion@6e {
		compatible = "syntax1269,i2c-microsd-expansion";
		reg = <0x6E>;
	};
};
```

`reg` is the module address, and the bus `clock-frequency` sets both the bus
speed and the timeout scaling. The clock belongs to the controller, not to a
module, so every module on that bus scales from the same value.
``microsdexp_init_with_speed()`` only overrides the timeout scaling; it does
not change the bus clock. See [`docs/devicetree.rst`](docs/devicetree.rst) for
multiple modules and for the driver's own binding.

---

## Quick start

```c
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <I2C_microSD_Expansion.h>

LOG_MODULE_REGISTER(hello_sd, LOG_LEVEL_INF);

static struct microsdexp_dev sd;   /* caller-owned: no heap, no globals */

int main(void)
{
	if (microsdexp_init_from_dt(&sd, DT_NODELABEL(microsdexp)) != 0 ||
	    !microsdexp_is_ready(&sd)) {
		LOG_ERR("module not found on the bus");
		return 0;
	}

	/* One-shot write: opens, commits and closes the file for you. */
	if (!microsdexp_write_text(&sd, "/hello.txt", "Hello from Zephyr\n")) {
		LOG_ERR("write failed: %d", microsdexp_last_error(&sd));
		return 0;
	}

	/* Read it back. Reads return 0 at end of file. */
	if (microsdexp_open_read(&sd, "/hello.txt")) {
		char buf[64];
		size_t n = microsdexp_read(&sd, (uint8_t *)buf, sizeof(buf) - 1);
		buf[n] = '\0';
		LOG_INF("content: %s", buf);
		(void)microsdexp_close(&sd);
	}

	return 0;
}
```

Build and flash it:

```sh
west build -p always -b <board> samples/quickstart \
  -- -DZEPHYR_EXTRA_MODULES=<path-to-this-directory>
west flash
```

---

## Using the driver

### Files

```c
/* One-shot helpers: open, write, commit and close in a single call. */
microsdexp_write_text(&sd, "/data.log", "a,b,c\n");   /* create or truncate */
microsdexp_append_text(&sd, "/log.csv", "1,2,3\n");   /* per-chunk commit */
microsdexp_append_file(&sd, "/raw.bin", buf, len);

/* Streaming: keep the file open for large or incremental writes. */
if (microsdexp_open_write(&sd, "/data.log")) {
	size_t wrote = microsdexp_write(&sd, payload, payload_len);
	(void)microsdexp_sync(&sd);    /* optional: commit without closing */
	(void)microsdexp_close(&sd);   /* returns after the bytes are on the card */
}

/* Reading: read() returns the bytes moved this call, 0 at EOF. */
if (microsdexp_open_read(&sd, "/data.log")) {
	size_t n = microsdexp_read(&sd, buf, sizeof(buf));
	(void)microsdexp_close(&sd);
}
```

`microsdexp_write()` flow-paces automatically: when the module's buffers fill,
it waits and retries instead of dropping bytes. Append durability is per
chunk, not per call: each chunk is committed as it arrives, so an append
handle needs no `close()`. A call that spans several chunks is **not
transactional** — if the bus, card or power fails part-way,
`microsdexp_append_file()` returns `false` and the earlier chunks stay in the
file. Treat the result as a committed prefix, not an all-or-nothing write. Keep one
record within one chunk, or add a length/checksum and validate on read.

A `struct microsdexp_file *` handle is also available from
`microsdexp_open_file(&sd, path, "r" | "w" | "a")`, with
`microsdexp_file_write()`, `microsdexp_file_read()`, `microsdexp_file_sync()`
and `microsdexp_file_close()`.

### Directories and queries

```c
microsdexp_mkdir(&sd, "/logs");
microsdexp_remove(&sd, "/old.tmp");
microsdexp_rmdir(&sd, "/empty");

bool present = false;
if (microsdexp_exists(&sd, "/data.bin", &present)) {
	/* present is meaningful; false here means "command failed" */
}

uint32_t size = 0;
if (microsdexp_file_size(&sd, "/data.bin", &size)) {
	LOG_INF("size: %u bytes", (unsigned)size);
}

struct microsdexp_dir_entry entries[16];
uint8_t n = microsdexp_list_dir(&sd, "/", entries, ARRAY_SIZE(entries));
for (uint8_t i = 0; i < n; i++) {
	LOG_INF("%c %s (%u bytes)", entries[i].is_dir ? 'D' : 'F',
		entries[i].name, (unsigned)entries[i].size);
}
```

Passing an output pointer to `exists()`, `is_directory()` and `file_size()`
distinguishes "not found" from a bus or card error. For `list_dir()`, a return
value equal to `out_cap` means **possibly truncated**, not an exact fit.

### Card and module information

```c
struct microsdexp_card_info ci;
if (microsdexp_card_info(&sd, &ci)) {
	LOG_INF("mounted=%u fat=%u sectors=%u sck=%u Hz",
		ci.mounted, ci.fat_type, (unsigned)ci.sector_count,
		(unsigned)ci.sck_hz);
}

char banner[96];
if (microsdexp_version(&sd, banner, sizeof(banner)) > 0) {
	LOG_INF("identification:\n%s", banner);
}

char label[16];
if (microsdexp_volume_name(&sd, label, sizeof(label))) {
	LOG_INF("volume label: %s", label);
}

uint32_t hz = microsdexp_module_clock_hz(&sd);  /* measured CPU clock */
uint16_t kelvin = microsdexp_temperature_k(&sd); /* 0xFFFF on error */
```

`microsdexp_card_present()` reports whether a card is inserted; the module also
rejects card commands itself while none is present, so a stray write cannot
start a doomed operation.

`microsdexp_version()` returns the full three-line identification banner and
needs a buffer of about 96 bytes. `microsdexp_firmware_banner()` is the
truncating variant.

### Capability discovery

```c
struct microsdexp_caps caps;
if (microsdexp_capabilities(&sd, &caps)) {
	LOG_INF("max path %u, max open files %u",
		caps.max_path, caps.max_open_files);
	LOG_INF("pin scheme %u, %u pins", caps.pin_name_scheme,
		caps.expansion_pin_count);
}
if (microsdexp_supports_b(&sd, 1UL << 8)) {
	LOG_INF("exFAT cards supported");
}
```

Older modules may not implement the capability frame; the query then reports
`MICROSDEXP_UNSUPPORTED` and the rest of the API keeps working. Bytes 23–29 of
the frame report `pin_name_scheme` (always 1, any other value normalized to 1)
and one valid-mode mask per pin in wire order PA5, PA6, PA7, PA0, PA1, PA4.
Any non-zero mask block is authoritative. Frames that leave those six bytes
zero (pre-extension firmware) fall back for six pins to `1F 1D 1D 0D 0F 1F`;
any other count reports scheme 1 with all masks `0x00`. Without a valid
capability frame, scheme 1 and mask `1F` for every slot allow modes 0..4
locally, and the module remains the authority.

### Expansion pins and PWM

```c
/* Mode 0 = digital output; the change applies in RAM immediately. */
microsdexp_set_pin_mode(&sd, MICROSDEXP_PIN_PA5,
			MICROSDEXP_PIN_MODE_DIGITAL_OUTPUT);
microsdexp_write_pin(&sd, MICROSDEXP_PIN_PA5, 1);

/* PWM: select mode 1 first, then send a duty of 0..255. */
microsdexp_set_pin_mode(&sd, MICROSDEXP_PIN_PA1,
			MICROSDEXP_PIN_MODE_PWM_OUTPUT);
microsdexp_pwm_write(&sd, MICROSDEXP_PIN_PA1, 128);   /* ~50 % */

uint16_t adc = microsdexp_adc_pin(&sd, MICROSDEXP_PIN_PA4); /* 0xFFFF on error */

/* Board names and valid modes come from the capability frame. */
const char *name = microsdexp_pin_name(&sd, MICROSDEXP_PIN_PA6); /* PA6 or PA6 */
uint8_t mask = microsdexp_pin_valid_modes(&sd, MICROSDEXP_PIN_PA1);
```

The board has one of two expansion-pin layouts:

| Layout | Pins (wire slots 0..5) | Valid modes |
|---|---|---|
| Six-pin | PA5, PA6, PA7, PA0, PA1, PA4 | PA5: all five modes and ADC read; PA6/PA7: digital + analog input, no PWM and no ADC read command; PA0: digital only; PA1: digital + PWM; PA4: all five modes and ADC read. |

Pin IDs are `MICROSDEXP_PIN_PA5`, `_PA6`, `_PA7`, `_PA0`, `_PA1` and `_PA4`.
The constants for IDs 2 and 3 are named `PA6` and `PA7`; on the six-pin layout
those IDs are PA6 and PA7. `microsdexp_pin_name()` resolves the board name,
`microsdexp_pin_valid_modes()` returns the pin's mask, and
`microsdexp_pin_mode_supported()` validates a mode before any bus traffic.

Modes take effect in RAM only. Persist the final configuration once with
`microsdexp_save_pin_modes()`; the driver never writes the module's EEPROM on
its own.

### WS2812B (NeoPixel) strips

```c
/* Raw GRB bytes, three per pixel. Workspace is 256 B, so 85 pixels max. */
static const uint8_t strip[9] = {
	0x40, 0x00, 0x00,   /* pixel 0: green 0x40 */
	0x00, 0x40, 0x00,   /* pixel 1: red   0x40 */
	0x00, 0x00, 0x40,   /* pixel 2: blue  0x40 */
};

microsdexp_show_neopixels(&sd, MICROSDEXP_PIN_PA5, strip, 3);
```

Pass raw GRB triplets. The module clocks the frame out itself, so leave the bus
quiet until the frame has latched (about 30 µs per pixel plus the reset gap).
Clear the workspace with `microsdexp_bitbang_clear()` before a shorter frame.

### Timed pin scripts

```c
static const uint8_t blink[] = {
	0x01, 0x04, 200,   /* SET_HIGH, DELAY_MS 200 */
	0x02, 0x04, 200,   /* SET_LOW,  DELAY_MS 200 */
	0x05, 0x00, 5,     /* LOOP_GOTO offset 0, 5 passes */
};

microsdexp_bitbang_set_mode(&sd, MICROSDEXP_PIN_PA5);
microsdexp_bitbang_buffer(&sd, 0, blink, sizeof(blink));
microsdexp_bitbang_execute(&sd, MICROSDEXP_BITBANG_PROFILE_SCRIPT);
k_msleep(2100);   /* the module is playing it: keep the bus quiet */
```

The module executes the script, so your application is free to do other work
while it runs.

### Date and time (FAT timestamps)

```c
/* A software RTC used for FAT timestamps; set it at boot. */
if (!microsdexp_set_clock(&sd, 2026, 12, 1, 12, 0, 0)) {
	LOG_ERR("bad date/time: %d", microsdexp_last_error(&sd));
}

uint16_t year;
uint8_t month, day, hour, minute, second;
if (microsdexp_read_clock(&sd, &year, &month, &day, &hour, &minute, &second)) {
	LOG_INF("module clock: %04u-%02u-%02u %02u:%02u:%02u",
		year, month, day, hour, minute, second);
}
```

`microsdexp_set_clock()` rejects years outside 2000..2255 with
`MICROSDEXP_INVALID`.

### Errors and diagnostics

```c
if (microsdexp_last_error(&sd) != MICROSDEXP_OK) {
	LOG_ERR("last error: %d", microsdexp_last_error(&sd));
}
if (microsdexp_sticky_error(&sd) != MICROSDEXP_OK) {
	/* first real fault since microsdexp_clear_error() */
}

char report[1024];
microsdexp_diagnostics(&sd, report, sizeof(report));
LOG_INF("%s", report);
```

`microsdexp_last_error()` reports the most recent call and may be overwritten by
internal traffic. `microsdexp_sticky_error()` keeps the first failure since
`microsdexp_clear_error()`, so a fault cannot be hidden.

### Non-blocking API

With `CONFIG_MICROSDEXP_ASYNC=y` (the default), submit/poll calls never sleep:

```c
struct microsdexp_op op;

microsdexp_begin_open_write(&sd, "/async.txt", &op);
while (microsdexp_poll_op(&sd, &op) == MICROSDEXP_ASYNC_BUSY) {
	k_msleep(5);   /* STATUS read while busy; latched once complete */
}
```

A finished token is latched: polling it again returns the same result without a
STATUS read, so a later operation's frame cannot answer an earlier token. A
failed STATUS read returns `MICROSDEXP_ASYNC_IOERR` and leaves the operation
pending. `microsdexp_write_now()` and `microsdexp_read_now()` move only the
bytes that fit right now — zero means "try again later", not failure. Only one
async operation may be pending at a time. While an async operation is pending,
synchronous queries and `microsdexp_list_dir()` are refused locally with
`MICROSDEXP_INVALID` and send no bus traffic.

---

## Performance guidance

Throughput is set mostly by the I²C bus and the card's negotiated SPI clock
(`microsdexp_card_info().sck_hz`), not by the card's capacity or FAT type.

| Bus | Typical sustained write | Typical sustained read |
|---|---|---|
| 100 kHz (Sm) | ~8 KiB/s | ~9 KiB/s |
| 400 kHz (Fm) | ~28 KiB/s | ~28 KiB/s |
| 1 MHz (Fm+) | ~45–49 KiB/s | ~45–46 KiB/s |

These are typical figures from common boards and wiring; your card, pull-ups
and bus length will move them. Use them to choose a bus speed, not as a
guarantee.

- Start at 400 kHz. Move to 1 MHz only if your wiring, pull-ups and cable
  support it, and verify with the byte-identical check in `samples/throughput`.
- Keep `CONFIG_MICROSDEXP_WRITE_CHUNK` at 128 (the module's write block). Larger
  values cannot be accepted by the module; smaller values add round trips.
- Keep `CONFIG_MICROSDEXP_READ_CHUNK` at 128. 256 is allowed by the API but not
  reliable on every host.
- Small transfers are latency-bound: batch your data rather than writing a few
  bytes per call.
- The first file written after a module reset is slower while the card
  re-trains.

## Blocking behaviour

Most calls are synchronous: they poll the module's STATUS frame until the
operation completes or a timeout expires. The bus stays protocol-responsive but
your thread is blocked for the duration, so give long operations their own
thread or use the non-blocking API.

| Call | Typical wait |
|---|---|
| `microsdexp_init_from_dt()` | a few STATUS probes |
| `microsdexp_open_write()` / `open_read()` / `close()` | one operation wait |
| `microsdexp_write()` | flow-paced, per block |
| `microsdexp_sync()` | until the bytes commit |
| `microsdexp_format()` | destructive and long (dedicated budget) |
| Queries and one-shot helpers | one operation wait |

Timeouts scale with the configured bus clock. `microsdexp_format()` is the
exception: it uses its own long, unscaled budget.

---

## Samples

| Sample | What it shows |
|---|---|
| `quickstart` | Probe, banner, write/append/read, size and diagnostics — start here |
| `basic` | STATUS frame, capabilities and a full diagnostics report |
| `files` | One-shot and streaming I/O, size query, directory listing |
| `position` | Seek, tell, resume-open, 64-bit size and the storage-mode check |
| `async` | Submit/poll open, write, close and read |
| `capabilities` | Capability frame, feature bits, card info, pin modes, temperature |
| `clock` | Set and read the module RTC, read the measured clock |
| `pins` | Digital output, PWM sweep, ADC and a three-pixel WS2812B frame |
| `bitbang` | Workspace frame plus a timed script profile |
| `throughput` | Transfer-rate measurement with a byte-identical check |

`samples/quickstart` is build-checked for `nucleo_f103rb` and
`esp32s3_devkitc/esp32s3/procpu`; the other sample overlays are adaptation
examples. Samples ship overlays for `nucleo_f103rb` and `esp32_devkitc_wroom`;
copy one to `boards/<your-board>.overlay` and adapt the bus label. `quickstart`
also ships `esp32s3_devkitc_procpu` (SDA=IO2, SCL=IO1, console on the S3's
USB-Serial-JTAG), which is the reference for moving I2C0 pins with `pinctrl-0`
and for boards whose UART is not wired.

## Kconfig

| Option | Default | Meaning |
|---|---|---|
| `CONFIG_MICROSDEXP` | `n` | Enable the driver |
| `CONFIG_MICROSDEXP_THREAD_SAFE` | `y` | Per-instance mutex |
| `CONFIG_MICROSDEXP_ASYNC` | `y` | Submit/poll API |
| `CONFIG_MICROSDEXP_LOG_LEVEL` | `3` | Zephyr log level |
| `CONFIG_MICROSDEXP_I2C_FREQUENCY` | `400000` | Fallback bus speed for timeout scaling |
| `CONFIG_MICROSDEXP_PATH_MAX` | `260` | Maximum path length, including the terminator |
| `CONFIG_MICROSDEXP_SCRATCH_BYTES` | `128` | Fixed scratch buffer |
| `CONFIG_MICROSDEXP_WRITE_CHUNK` | `128` | Bytes per write transaction |
| `CONFIG_MICROSDEXP_READ_CHUNK` | `128` | Default bytes per read drain |
| `CONFIG_MICROSDEXP_BITBANG_MAX` | `120` | Bytes per bit-bang workspace write |

PWM and bit-bang support are compiled in unconditionally.

## Troubleshooting

| Symptom | Likely cause | Fix |
|---|---|---|
| `microsdexp_init_from_dt()` returns `-ENODEV` | Wrong address, no common ground, or bus not enabled | Scan the bus; check `status = "okay"` on the I²C node |
| `MICROSDEXP_NO_MODULE` | Module not answering | Check SDA/SCL, power and pull-ups |
| Small file OK, large file truncates | Brown-out under SD write load | One power source only; short, decoupled wiring |
| `MICROSDEXP_TIMEOUT` | Bus too slow for the operation | Lower the bus speed; timeouts scale with the clock |
| `MICROSDEXP_OVERFLOW` | Writing faster than the module commits | Write in larger blocks; the driver already flow-paces |
| Card not mounted | exFAT or unformatted card | Call `microsdexp_format(&sd, 0)` once; use mode `1` for FAT or mode `2` for exFAT |
| `MICROSDEXP_NO_CARD` | No card inserted | Insert a card; `microsdexp_card_present()` reports it |
| Strip stays dark | Wrong data pin or pin mode | Use PA5 after `microsdexp_set_pin_mode(PA5, DIGITAL_OUTPUT)`; check the strip's DIN |
| Last pixels show an old colour | I²C traffic during a frame | Wait a frame time after `microsdexp_show_neopixels()` |

## Raw block mode

This port has no raw-sector API. When the cached capability frame reports raw block mode (`storage_mode == 1`), file, directory, query, format and positioning calls are refused locally with `ERR_WRONG_MODE` (`11`) before bus traffic. See the [raw block mode guide](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/docs/raw-block-mode.md) for the mode contract and warnings.

## Version and verification

`ports.json` at the repository root is the authoritative release version for
this port. `zephyr/module.yml` identifies the module but has no version field;
`docs/conf.py` and `CHANGELOG.md` mirror the `ports.json` number.

The driver is C11 standard plain C with no C++ dependency and no writable global state:
all state lives in the caller-owned `struct microsdexp_dev`. Host-side error
tests (`tests/host/test_microsdexp_errors.c`, 38 tests, including all 22 shared
conformance scenarios) compile the real driver
as C against stub Zephyr headers; see [tests/host/README.md](tests/host/README.md)
for the command and what they prove. They do not replace a `west build` or a
bench run with a module.

## Documentation

- API reference and guides: [`docs/`](docs/index.rst), built with Sphinx.
- Host tests: [tests/host/README.md](tests/host/README.md)
- Deeper notes: [`wiki/Home.md`](wiki/Home.md) — getting started, devicetree,
  file operations, pins, bit-bang, capability discovery, status, errors and
  performance.
- Design rationale: [`OVERVIEW.md`](OVERVIEW.md).

Build the docs locally:

```sh
pip install -r docs/requirements.txt
python -m sphinx -b html -W docs docs/_build/html
```

## Ownership

This port is owned and maintained solely by [syntax1269](https://github.com/syntax1269).

## License

MIT — see [LICENSE](LICENSE). Not affiliated with the SD Association.


## Ownership and concurrency

Multiple modules at different addresses on one bus are supported with separate `struct microsdexp_dev` instances. One active host controller owns each module/address; one active file session and one async operation are allowed per module. `CONFIG_MICROSDEXP_THREAD_SAFE=y` (default) locks each public call per instance for the whole call, costs one `k_mutex` per instance, and is not an ISR lock; it does not lock another instance's bus transactions. `=n` removes the mutex for single-threaded use. Serialize shared-bus access across instances, never call from an ISR, and do not make concurrent calls on the same instance. See the [central contract](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/docs/concurrency-and-ownership.md) for the per-port matrix.
