# I²C microSD Expansion

### Dedicated microSD storage and peripheral expansion over a plain I²C bus.

The I²C microSD Expansion is a storage and I/O module for microcontrollers and
single-board computers. It gives the host FAT16, FAT32 and exFAT file storage, up to six extra pins
and a module-side bit-bang engine through two signal wires — no SD card wiring, no SPI
bus, no filesystem stack in the host firmware at all.

**One hardware platform. One I²C protocol. Seven software implementations.**

Arduino, CircuitPython, Qwiic Python, MicroPython, ESP-IDF, Zephyr and ESPHome
each get a library written for that ecosystem's conventions, talking to the same
module and the same wire protocol.

**[Documentation](https://i2c-microsd-expansion.readthedocs.io/)** — the pages
below, built with Sphinx and published on Read the Docs.

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.

## Why it exists

Adding an SD card to a small MCU normally means a second bus, four to six extra
pins, a level shifter, a card-detect line and a FAT implementation that has to
share RAM and flash with the actual application. On an ATtiny, an ESP8266 or a
board with every pin spoken for, that is often the largest single component of
the firmware.

This module moves all of it off the host. The host sends a protocol request and
receives bytes or a completion status from the module. Simple calls wait for
completion; non-blocking submit/poll APIs submit one request and require polling a token or state
until the module reports success or an error. The module owns the card, the
filesystem, the SPI timing, the expansion pins and the LED-strip bit-banging.
See the [protocol reference §3](protocol/Protocol-Reference.md#3-status-frame-the-heartbeat-of-every-operation),
the [durability rules](protocol/Protocol-Reference.md#durability-and-interrupted-operations),
the [call-semantics table](#how-calls-complete) and [protocol conformance](protocol/conformance.md).

## Core capabilities

### microSD storage

- Create, open, read, write, append and close files, with one-shot helpers for
  the common "write this whole string" and "append this log line" cases.
- Create, remove and traverse directories; query file size, existence and type.
- List directories and read card metadata, including free space and the card's
  negotiated SPI clock.
- FAT16, FAT32 and exFAT, with module-side formatting: an unformatted or
  unknown card can be rebuilt in place with no PC involved. `FORMAT` mode `0`
  chooses FAT16/FAT32 on cards up to 32 GiB and exFAT above 32 GiB; mode `1`
  forces FAT; mode `2` forces exFAT.
- Buffered transfers with flow control, so a large write is chunked and
  acknowledged rather than guessed at.
- File positioning: seek and tell within an open file, reopen an existing file
  read/write without truncating it (`OPEN_RDWR`), and read 64-bit file sizes
  (`FILE_SIZE64`). Capability bits A2 (`SEEK`) and A3 (`TELL`) report support;
  calls return `UNSUPPORTED` when the bits are clear, so an application can
  fall back to close and reopen.
- Three host-side access layers in the MicroPython, CircuitPython and Qwiic
  Python libraries: the direct file API, a VFS-style facade (`I2CmicroSDVfs`),
  and raw 512-byte sector access (`I2CSDBlockDev`) when the module advertises
  raw block mode. Capability byte 21 reports whether the module is in file mode
  (`0`) or raw block mode (`1`). See the
  [raw block mode guide](docs/raw-block-mode.md) for commands, safety and
  examples. In raw block mode the module file API is
  disabled (`WRONG_MODE`) and the host owns the card; only one side owns the
  filesystem at a time. Raw mode persists in EEPROM, so switch back to file
  mode only after unmounting and syncing any host filesystem, or when none was
  mounted.

### Expansion I/O

The six-pin layout is the only supported layout. Logical IDs are fixed:

| Pin | Logical ID | Wire slot | Valid modes |
|---|---|---|---|
| PA5 | 5 | 0 | all modes; PWM; ADC read |
| PA6 | 2 | 1 | digital I/O, pull-up, analog input; no PWM |
| PA7 | 3 | 2 | digital I/O, pull-up, analog input; no PWM |
| PA0 | 0 | 3 | digital I/O, pull-up only |
| PA1 | 1 | 4 | digital I/O, pull-up, PWM |
| PA4 | 4 | 5 | all modes; PWM; ADC read |

| Function | Pins |
|---|---|
| Digital output / input | PA5, PA6, PA7, PA0, PA1, PA4 |
| PWM | PA5, PA1 and PA4. PA6 and PA7 have no PWM. |
| Analog input mode | PA5, PA6, PA7 and PA4. ADC read commands exist for PA5 and PA4. |
| WS2812B / NeoPixel data | PA5 by default; logical IDs 2 and 3 (PA6 and PA7) also work |

- The `CAPABILITIES` frame reports `pin_name_scheme = 1` and the valid mode
  mask for every pin. Host libraries validate a pin mode against that mask
  before sending a command.
- Drive WS2812B strips from the module: push a frame of raw GRB bytes, the
  module clocks it out with its own timing.
- Play timed pin scripts (edges, delays, loops) that run on the module while the
  host does something else.
- Save pin modes and the I²C address to EEPROM so they survive a power cycle.

### Diagnostics and management

- Three-line identification banner: firmware version, product name and module
details.
- Protocol revision and capability discovery, including per-pin names and
  valid modes, so a library can refuse a module with an incompatible revision
  and validate pin configuration locally.
- Card presence, filesystem type, capacity and free-space reporting.
- Module die temperature in whole kelvin.
- Pin-state readback, last-error codes and a STATUS frame with operation
  progress.

## Before and after

| Task | Without the module | With the module |
|---|---|---|
| Log a sensor reading | SD library + SPI bus + 4+ pins + level shifter + a FAT/exFAT stack in the host | `append_text("log.csv", row)` |
| Read a config or data file | Mount a volume, parse FAT/exFAT, size buffers on the host | open → read → close over I²C |
| List a directory | Walk FAT/exFAT directory entries yourself | `list_dir("/")` |
| Check card health | Parse the card's CSD registers | `card_info()` |
| Write from a fast producer | Blocking writes that stall the sample loop | asynchronous writes paced with `write_now()` (CircuitPython) or the non-blocking submit/poll API (Arduino) |
| Drive a WS2812B strip | Timing-critical host code or a second MCU | module-side frame or timed pin script |
| Add a second card | Another SPI bus and another chip-select pin | Second module at another address on the same bus |

## Architecture

```text
 host application
       |
       v
 Arduino / CircuitPython / Qwiic Python / MicroPython / ESP-IDF / Zephyr / ESPHome
       |
       |  I²C wire protocol, revision 2
       v
 I²C microSD Expansion module
       |
       v
 SD card and FAT16/FAT32/exFAT filesystem
```

**The module** owns the SD card, the FAT16/FAT32/exFAT filesystem, the SPI interface, the
expansion pins, the bit-bang engine and command/status handling.

**The host library** presents file, directory, pin and diagnostics operations in
its platform's idiom, translates them into protocol requests, and handles
responses and timeouts.

The module owns the filesystem and SD-card operations, keeping FAT and SPI
management out of the host application. Host-library updates do not directly
manage the card's filesystem, although application commands and storage
operations still carry the usual data-integrity risks. These include destructive
commands such as format, overwrite and raw block writes; removing power or the
card during a write; and using raw mode concurrently with a host-mounted
filesystem. The host never mounts the card, drives SPI or parses FAT/exFAT.

## How calls complete

A module operation is not finished when the I²C write is acknowledged: `STATUS.opDone`
must advance and the commit counter in `STATUS.result` must reach the expected byte
count. Blocking calls perform that polling for you, with the timeout scaling in
[protocol reference §8](protocol/Protocol-Reference.md#8-timeout-scaling). Submit/poll
APIs only submit work or read one `STATUS` frame per poll; the application polls a token
until it leaves the busy state, then checks committed bytes before assuming data is
durable. See [§3](protocol/Protocol-Reference.md#3-status-frame-the-heartbeat-of-every-operation)
and [durability and interrupted operations](protocol/Protocol-Reference.md#durability-and-interrupted-operations).

| Port | Direct file calls | Non-blocking submit/poll | Completion / error rule |
|---|---|---|---|
| Arduino | Blocking calls wait for `STATUS` completion before returning; one-shot helpers open, write, commit and close | `begin*()` + `pollOp()`; `writeNow()` / `readNow()` move only available bytes; absent from minimal and `Tinyi2cStorage` builds | `pollOp()` returns `MicroSDExpOpStatus` (`Busy`, `IoError`, `Ok`, `Failed`); a failed `STATUS` read returns `IoError` and leaves the token pending; a finished token is latched; `lastError()` carries the module code ([API](ports/Arduino/README.md#non-blocking-api-arduino)) |
| CircuitPython | Blocking property and method calls poll `STATUS` until completion or timeout; failures return `False`/`None`/`0` and set `last_error` | `AsyncOp` with `begin_open_write`, `begin_open_read`, `begin_close`, `begin_format`, `begin_query`, `poll_op`, `write_now`, `read_now`, `committed_bytes` | `poll_op()` returns `ASYNC_BUSY` (-1), `ASYNC_OK` (0), a module error code, or `ASYNC_IOERR` (-2) on a failed `STATUS` read (token stays pending); a finished token is latched; VFS facade raises `OSError` ([API](ports/CircuitPython/README.md#non-blocking-api)) |
| Qwiic Python | Blocking method calls poll `STATUS` in a sleep loop until completion or timeout; failures return `False`/`None` and set `last_error` | `AsyncOp` with `begin_open_write`, `begin_open_read`, `begin_close`, `begin_format`, `begin_query`, `poll_op`, `write_now`, `read_now`, `committed_bytes` | `poll_op()` returns `ASYNC_BUSY` (-1), `ASYNC_OK` (0), a module error code, or `ASYNC_IOERR` (-2) on a failed `STATUS` read (token stays pending); a finished token is latched; VFS facade raises `OSError` ([API](ports/qwiic_Py/README.md#non-blocking-api)) |
| MicroPython | Blocking method calls poll `STATUS` in a short sleep loop until completion or timeout; failures return `False`/`None` and set `last_error` | `AsyncOp` with `begin_*()`, `poll_op`, `write_now`, `read_now`, `committed_bytes`, `committed_bytes_checked` | `poll_op()` returns `ASYNC_BUSY` (-1), `ASYNC_OK` (0), a module error code, or `ASYNC_IOERR` (-2) on a failed `STATUS` read (token stays pending); a finished token is latched; VFS facade raises `OSError` ([API](ports/MicroPython/README.md#non-blocking-writes)) |
| ESP-IDF | Blocking `open*`, `write`, `read`, `sync` and `close` calls poll `STATUS` until completion or timeout; return values report success or size and `lastError()` reports the module code | `beginOpenWrite`, `beginOpenRead`, `beginClose`, `beginFormat`, `beginQuery`, `pollOp`, `writeNow`, `readNow`, `committedBytes` | `pollOp()` returns `MICROSDEXP_ASYNC_BUSY` (-1), `MICROSDEXP_ASYNC_OK` (0), a module error 1..6, or `MICROSDEXP_ASYNC_IOERR` (-2) on a failed `STATUS` read (token stays pending); a finished token is latched ([API](ports/ESP-IDF/README.md#non-blocking-api-esp-idf)) |
| Zephyr | Blocking `microsdexp_*` calls poll `STATUS` and block the calling thread; return codes report success or failure and `microsdexp_last_error()` (`microsdexp_sticky_error()`) holds the error | With `CONFIG_MICROSDEXP_ASYNC=y`: `microsdexp_begin_open_write`, `microsdexp_begin_open_read`, `microsdexp_begin_close`, `microsdexp_begin_format`, `microsdexp_begin_query`, `microsdexp_poll_op`, `microsdexp_write_now`, `microsdexp_read_now` | `microsdexp_poll_op()` returns `MICROSDEXP_ASYNC_BUSY` (-1), `MICROSDEXP_ASYNC_OK` (0), a module error 1..6, or `MICROSDEXP_ASYNC_IOERR` (-2) on a failed `STATUS` read (token stays pending); a finished token is latched ([API](ports/Zephyr/README.md#non-blocking-api)) |
| ESPHome | Component polls card and module state on `update_interval`; helper methods called from YAML lambdas block the ESPHome loop with fixed 15 s operation, 30 s commit and 300 s format budgets and return `bool`/values | Queued API: `submit_write_file()`, `submit_append_file()`, `submit_read_file()`, `submit_format_card()`; poll `operation_state()` / `operation_busy()`; one queued job at a time, no token object; `cancel_operation()` | Helpers return `bool` or the requested value and `last_error()` reports the module code; `operation_state()` reports `IDLE`/`RUNNING`/`DONE`/`ERROR`/`CANCEL_PENDING`/`CANCELLED`/`DETACHED`; `loop()` advances one step and `update()` only requests a refresh; entities publish state and show `unknown` while unavailable ([API](ports/ESPHome/docs/api.md)) |

## Supported platforms and libraries

| Platform | Implementation | Language | Installs through |
|---|---|---|---|
| **Arduino**<br>[`I2C-microSD-Expansion_Arduino`](https://github.com/syntax1269/I2C-microSD-Expansion_Arduino) | Arduino library | C++ | Arduino Library Manager, PlatformIO |
| **CircuitPython**<br>[`I2C_microSD_Expansion_CircuitPython`](https://github.com/syntax1269/I2C_microSD_Expansion_CircuitPython) | CircuitPython driver | Python | `lib/` on `CIRCUITPY`, [PyPI](https://pypi.org/project/i2c-microsd-expansion-circuitpython/) |
| **Qwiic Python**<br>[`I2C_microSD_Expansion_Qwiic_Py`](https://github.com/syntax1269/I2C_microSD_Expansion_Qwiic_Py) | Qwiic driver | Python | [PyPI](https://pypi.org/project/qwiic-sd-expansion-py/) |
| **MicroPython**<br>[`I2C_microSD_Expansion_MicroPython`](https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython) | MicroPython driver | Python | `mpremote`, `mip` |
| **ESP-IDF**<br>[`I2C_microSD_Expansion_ESP-IDF`](https://github.com/syntax1269/I2C_microSD_Expansion_ESP-IDF) | ESP-IDF component | C++ | ESP Component Registry |
| **Zephyr**<br>[`I2C_microSD_Expansion_Zephyr`](https://github.com/syntax1269/I2C_microSD_Expansion_Zephyr) | Zephyr module | C | West manifest / extra module |
| **ESPHome**<br>[`I2C-microSD-Expansion_ESPHome`](https://github.com/syntax1269/I2C-microSD-Expansion_ESPHome) | ESPHome component | C++ | `external_components` from the repository |

Each implementation follows its own ecosystem's naming, packaging, examples and
release cadence. Current versions are listed in the
[compatibility matrix](docs/compatibility.md); per-port guides live under
[`ports/`](ports).

## Source of truth and distribution

This repository is the central development home and the authoritative source of
truth for the whole software ecosystem: all seven host implementations, their
examples, their documentation and the protocol reference are maintained here.

The standalone repositories linked above are distribution targets, not
independent development branches. Do not edit them directly: their trees are
generated by `scripts/export_port.py` and the publish workflow. Each one carries
a single implementation in the layout its ecosystem expects, with its own tags
and releases.

- Changes originate here, so the seven ports stay on one protocol and one set of
  behaviours; the publishing workflow synchronises them to the standalone
  repositories.
- Each standalone repository is packaged for its own toolchain and released on
  its own schedule, under its own version number.
- The protocol is defined once, in the
  [protocol reference](protocol/Protocol-Reference.md), and copied into each
  port's documentation.

Publishing is reproducible from this repository:

- [`ports.json`](ports.json) — each port's source directory, distribution
  repository, current version, and optional PyPI package or ESP Component
  Registry target.
- [`scripts/export_port.py`](scripts/export_port.py) — writes a clean standalone
  tree for one port or all seven, with the license and the authoritative protocol
  page.
- [`scripts/sync_protocol.py`](scripts/sync_protocol.py) — copies the canonical
  protocol page into each port's wiki and the root `llms.txt` /
  `llms-full.txt` into `docs/`; `--check` reports drift in either.
- [`.github/workflows/publish-port.yml`](.github/workflows/publish-port.yml) —
  workflow that exports the port, builds and tests it for its ecosystem, then
  pushes the tree with a `v<version>` tag and release. For a port with a `pypi`
  entry in the manifest it then calls
  [`.github/workflows/publish-pypi.yml`](.github/workflows/publish-pypi.yml),
  which uploads the same version to PyPI. For a port with a `registry` entry it
  uploads the same version to the ESP Component Registry. A `registry` target
  needs a `license` field in the component's `idf_component.yml`, a `LICENSE`
  or `LICENSE.txt` file, and a `README.md` that matches the port README in the
  component directory; `scripts/validate_versions.py` checks these in the source
  tree and in the exported tree before publish.
- [`.github/workflows/publish-on-push.yml`](.github/workflows/publish-on-push.yml) —
  workflow that runs on every push to `main`. It checks each port's current
  `ports.json` version against the tags of its distribution repository and
  starts `publish-port.yml` for every port whose version is not published yet.
- [`.github/workflows/ci.yml`](.github/workflows/ci.yml) — runs on pull requests
  and is called by `publish-on-push.yml`: protocol sync, port inventory and
  repository URL checks, version validation, the shared conformance matrix,
  the three Python port suites, the ESP-IDF, Zephyr, Arduino and ESPHome host
  tests, ESPHome configuration validation and the three Arduino compile
  flavours (full, minimal, Tiny on Wire).

`publish-port.yml` also runs on demand (`workflow_dispatch`) with `port`,
`version` and `dry_run` inputs; a dry run exports and validates without
pushing or uploading. Publishing uses a `PUBLISH_TOKEN` repository secret with
write access to the seven distribution repositories, a `PYPI_API_TOKEN` secret
with upload access to the two PyPI projects, and an `IDF_COMPONENT_API_TOKEN`
secret with `write:components` access for the ESP Component Registry; the push
workflow needs no secret of its own and uses the built-in workflow token.

## Hardware requirements

Four wires connect the host to the module:

| Host | Module | Notes |
|---|---|---|
| SDA | SDA | Any I²C-capable pin |
| SCL | SCL | Any I²C-capable pin |
| GND | GND | Common ground is required |
| 3.3 V **or** 5 V | Power | Choose one — never connect both |

- **Logic levels:** SDA/SCL are translated and accept 3.3 V or 5 V host bus
  logic, so no external level shifter is needed on the I²C bus. The expansion
  pins (PA0, PA1, PA4, PA5, PA6, PA7) are direct 3.3 V MCU pins and are **not
  5 V tolerant**; their absolute maximum is VDD + 0.3 V (3.6 V with the 3.3 V
  rail). A 5 V WS2812B strip needs a level shifter on its data input.
- **Pull-ups:** 3.3 kΩ are fitted on the module. If your host already supplies
  pull-ups, remove the module's via the underside trace cut (CT1/CT2).
- **Power:** one supply only. The card draws short current peaks during writes,
  so keep the lead short and decoupled.
- **Address:** `0x6E` by default, re-addressable to `0x6A`–`0x6F`; the setting
  can be saved to EEPROM.
- **Bus speed:** 100 kHz, 400 kHz or 1 MHz. The clock belongs to the host's I²C
  peripheral and the library never changes it.
- **Raspberry Pi 1–4 / CM1–CM4:** the Broadcom BSC peripheral has a clock
  stretching bug; add `dtoverlay=i2c-gpio` to `/boot/config.txt`
  (`/boot/firmware/config.txt` on Bookworm) and reboot. Pi 5 and CM5 are
  unaffected.

**Where to buy:** the assembled module, with firmware installed, is sold by Unique Discoveries on Tindie ([product page](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/)). The microSD card is not included.

## Supported boards

| Library | Reference targets | Test status | Also works on |
|---|---|---|---|
| Arduino | Uno, Nano (ATmega328P), Mega, ESP32, ESP32‑S3, ESP8266, RP2040, SAMD, ATtiny85/84 | Example maintained | Any board with a Wire-compatible I²C peripheral |
| CircuitPython | RP2040, ESP32‑S3, SAMD | Driver tests + example | Any CircuitPython board with `busio.I2C` |
| Qwiic Python | Raspberry Pi 3/4/5, Pi Zero | Driver tests + example | Any CPython host with Blinka |
| MicroPython | ESP32, RP2040, Pyboard | Driver tests + example | Any board with `machine.I2C` or `machine.SoftI2C` |
| ESP-IDF | ESP32, ESP32‑S3, ESP32‑C3 | Example maintained | Other ESP32-family targets on ESP-IDF 5.2+ |
| Zephyr | `nucleo_f103rb` quickstart | Example maintained | Any board with an I²C controller (`CONFIG_I2C=y`) |
| ESPHome | `esp32dev` configuration | Example maintained | Any ESP32, ESP32-S3, ESP32-C3 or ESP8266 board with the `i2c` component |

**Reference targets** are the boards the examples and samples are written for.
**Driver tests** means the port ships an automated suite that drives the real
driver against an in-memory module, so the protocol, flow control and API are
exercised on a desktop with no hardware attached. **Example maintained** means
the example is kept building and current, with no in-tree test suite.

The right-hand column is a compatibility class — an I²C peripheral and language
runtime the port supports — not a claim that every board in it has been
individually validated on hardware. Start with the example for your family.

CircuitPython and Zephyr ship a throughput example (`sweep.py` and
`samples/throughput`); sustained rate depends on both your I²C clock and the
card's negotiated SPI clock (`sck_hz` in card info), not on the library.

## Installation

Detailed wiring, API and examples are in each port guide. The short version:

**Arduino** — Library Manager: *Sketch → Include Library → Manage Libraries*,
search `I2C_microSD_Expansion`, Install. PlatformIO:

```ini
lib_deps = https://github.com/syntax1269/I2C-microSD-Expansion_Arduino
```

**CircuitPython** — copy the package to the board's `lib/` directory:

```sh
cp -r i2c_microsd_module /path/to/CIRCUITPY/lib/
```

On a Linux or Raspberry Pi host running Blinka, install
[from PyPI](https://pypi.org/project/i2c-microsd-expansion-circuitpython/):

```sh
pip install i2c-microsd-expansion-circuitpython
```

**Qwiic Python** —
[qwiic_sd_expansion_py](https://pypi.org/project/qwiic-sd-expansion-py/) on
PyPI, which pulls in the `sparkfun_qwiic_i2c` transport:

```sh
pip install qwiic_sd_expansion_py
```

**MicroPython** — copy the single driver file to the board:

```sh
mpremote connect /dev/ttyUSB0 fs cp i2c_microsd.py :i2c_microsd.py
```

**ESP-IDF** — add the component from the ESP Component Registry:

```sh
idf.py add-dependency "syntax1269/i2c_microsd_expansion^0.1.0"
```

**Zephyr** — point a west build at the module, then enable it:

```sh
west build -b nucleo_f103rb -p always samples/quickstart \
  -- -DZEPHYR_EXTRA_MODULES=/path/to/I2C_microSD_Expansion_Zephyr
```

```conf
# prj.conf
CONFIG_I2C=y
CONFIG_LOG=y
CONFIG_MICROSDEXP=y
```

Port guides: [Arduino](ports/Arduino/README.md) ·
[CircuitPython](ports/CircuitPython/README.md) ·
[Qwiic Python](ports/qwiic_Py/README.md) ·
[MicroPython](ports/MicroPython/README.md) ·
[ESP-IDF](ports/ESP-IDF/README.md) · [Zephyr](ports/Zephyr/README.md) ·
[ESPHome](ports/ESPHome/README.md)

## Quick start

Arduino, on a board where `Wire` already uses the pins you wired:

```cpp
#include <Wire.h>
#include <I2C_microSD_Expansion.h>

I2CmicroSD sd;

void setup() {
  Serial.begin(115200);
  Wire.begin();                       // or Wire.begin(sda, scl)

  if (!sd.begin(0x6E, 400000)) {
    Serial.println(F("module not found"));
    return;
  }

  char banner[96];
  sd.version(banner, sizeof(banner)); // firmware banner
  Serial.println(banner);

  sd.writeText("HELLO.TXT", "HELLO-WORLD");
  Serial.println(sd.fileSize("HELLO.TXT"));
}
```

The equivalent for your platform is the quick-start section of its port guide.

## Compatibility

Three version numbers are independent, and only one of them is a contract:

| Number | Where it comes from | What it means |
|---|---|---|
| Firmware version | `version()` banner from the module | The build running on the module |
| Protocol revision | STATUS byte 0 (currently **2**) | The wire contract between module and library |
| Library version | The release you installed | That port's own feature set and fixes |

A library states the protocol revision it targets. Library versions do **not**
need to match across platforms: a new CircuitPython release does not imply a new
Arduino or Zephyr release. Installing or upgrading a host library never updates
module firmware, and module firmware is not part of these repositories — the
module ships with it, and `version()` is how you read it.

Revision 2 covers the file API, expansion pins and the bit-bang engine. A
breaking wire change increments the revision and requires every library to be
updated before the next coordinated release; an additive change keeps the
revision until a library opts in.

## Module firmware

The module runs its own firmware; these repositories are the host side of it.
Nothing here flashes, updates or replaces what runs on the module.

| Question | Answer |
|---|---|
| Minimum firmware | One that reports protocol revision **2** in STATUS byte 0. Each library release states the revision it targets and refuses a module that speaks one it does not implement. |
| Current revision | **2**, covering the file API, expansion pins and the bit-bang engine. |
| Reading the version | `version()` returns the three-line banner: firmware version, product name and module details. |
| Older firmware | Commands added after that firmware build answer with a NACK, which the library reports as an unsupported-operation error; the rest of the API keeps working. |
| Getting updates | Firmware is not distributed through these repositories, and upgrading a host library never writes to the module. |

## Documentation

- [Documentation site](https://i2c-microsd-expansion.readthedocs.io/) — all of
  the pages below, rendered as one browsable site.
- [Product architecture](docs/architecture.md)
- [Compatibility matrix](docs/compatibility.md)
- [Validation evidence index](docs/validation-evidence.md)
- [Bench summary](docs/bench.md)
- [Wire protocol reference](protocol/Protocol-Reference.md)
- [Conformance requirements](protocol/conformance.md)

Each port also includes its own API reference, wiki pages and runnable examples.

## Contributing

Issues and pull requests for any of the seven implementations belong in this
repository, so a fix lands in the shared source rather than in one distribution
copy. Read [CONTRIBUTING.md](CONTRIBUTING.md) for setup, protocol changes,
testing and versioning rules, and [SECURITY.md](SECURITY.md) for private
vulnerability reporting. Include the host, library version and firmware banner
(`version()`) in a bug report, plus the protocol revision from the STATUS frame
if you are working below the library API. Changelogs are owned per port in
`ports/<Port>/CHANGELOG.md`; there is no root changelog.

## License

MIT. See [LICENSE](LICENSE).


## Ownership and concurrency

One active host controller per module/address; one active file session and one async operation per module; multiple instances may control modules at different addresses on one shared I²C bus; the library supplies no shared-bus lock across instances, so the application serializes bus access, never calls from an ISR, and is not reentrant. See the [ownership and concurrency contract](docs/concurrency-and-ownership.md) for the per-port matrix.
