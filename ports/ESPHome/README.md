# I²C microSD Expansion — ESPHome component

**FAT and exFAT storage and up to six expansion pins in your ESPHome configuration, over two I²C
wires. No address to look up, no YAML boilerplate per module.**

The I²C microSD Expansion module owns the SD card, the FAT16/FAT32/exFAT
filesystem, the expansion pins and the LED-strip timing. ESPHome talks to it through this
external component, so a node can log readings to a card, read a settings file
back, or switch an extra pin — without an SD driver, an SPI bus or a filesystem
stack in the ESP32's flash.

The component is the ESPHome host library for the
[I²C microSD Expansion](https://github.com/syntax1269/I2C-microSD-Expansion)
module. The same wire protocol, revision 2, is implemented by the
[Arduino](https://github.com/syntax1269/I2C-microSD-Expansion_Arduino),
[CircuitPython](https://github.com/syntax1269/I2C_microSD_Expansion_CircuitPython),
[MicroPython](https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython),
[Qwiic Python](https://github.com/syntax1269/I2C_microSD_Expansion_Qwiic_Py),
[ESP-IDF](https://github.com/syntax1269/I2C_microSD_Expansion_ESP-IDF) and
[Zephyr](https://github.com/syntax1269/I2C_microSD_Expansion_Zephyr) ports.
Source and issue tracker: [I2C-microSD-Expansion_ESPHome](https://github.com/syntax1269/I2C-microSD-Expansion_ESPHome).

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.

---

## What the component does on its own

| Task | How it is handled |
|---|---|
| Find the module | Scans `0x6A`–`0x6F` at start-up. Accepts a candidate only when it answers with a revision-2 STATUS frame and an identification banner that starts with `v<digit>` and names the product. |
| Pick the address | Uses the address that answered. A second module on the same bus gets its own entry. |
| Learn the limits | Reads the CAPABILITIES frame, checks its CRC-16, and takes the path length, read/write block sizes, pin names and valid pin modes from it. A module that predates the frame falls back to baseline limits and layout masks. |
| Report what the module can do | Publishes the supported feature bits from both capability bitmaps. |
| Set the FAT timestamp clock | If a `time` source is configured, the module clock is set from it at start-up and once an hour, so new files carry real dates. |
| Recover from a reset | A module that stops answering is rediscovered on a later poll instead of needing a restart of the node. |
| Keep entities quiet | Only the entities you configure are created. Nothing is polled that no entity asks for. |

Everything is done with fixed buffers: the component allocates nothing at run
time.

## Hardware check

On an ESP8266 (ESP-01S, SDA = GPIO2, SCL = GPIO0, 100 kHz) this component was
run against a module with a FAT card:

* discovery found the module at `0x6E`, without an `address:` line;
* the CAPABILITIES frame passed its CRC-16 (`path 259 B`, write and read block
  `128 B`, one open file);
* `write_file()` wrote 100 bytes and 200 bytes, and `read_file()` read each one
  back byte for byte; a 5-byte append then read back as the same 205 bytes;
* `file_size()`, `file_exists()` and `remove_file()` gave the right answers;
* `set_pin_mode()`, `pwm_write()` and `write_pin()` ran on the six-pin layout
  pins PA5, PA6, PA7, PA0, PA1 and PA4, with unsupported modes refused;
* `set_clock()`, `read_clock()`, `save_config()` and `firmware_banner()`
  returned what the module reported;
* `append_file()` wrote CSV rows to the card, each call returning `true`;
* `change_address(0x6B)` moved the module, and the next boot discovered it at
  `0x6B` — the saved address survived the reset.

The example configurations ran on the same bench with no crash and no failed
call. The log holds one timing note: a card write takes tens of milliseconds,
which is longer than the 50 ms ESPHome expects from a lambda.

The ESP32, ESP32-S3 and ESP32-C3 paths are covered by the compile checks in the
publish workflow, not by a bench run.

## Requirements

* ESPHome **2026.12.1** (the tested release; `esphome config` validates every
example and the test configs for ESP8266, ESP32 and ESP32-C3), on an ESP32,
  ESP32-S3, ESP32-C3 or ESP8266.
* An I²C microSD Expansion module with a microSD card — FAT16, FAT32 or exFAT
  (the module can format a card in place).
* SDA, SCL, GND and power. SDA/SCL pass through an on-module level translator
  with the external side VIN-referenced and the MCU side at 3.3 V, so 3.3 V and
  5 V host logic is accepted and no external shifter is needed on the bus. The
  module fits 3.3 kΩ pull-ups.
* Expansion pins are direct 3.3 V MCU pins and are not 5 V tolerant; the
  absolute maximum is VDD + 0.3 V (3.6 V at VDD = 3.3 V).

## Version source

`ports.json` in the umbrella repository is the authoritative release manifest.
This external component has no manifest version field; `docs/conf.py` and
`CHANGELOG.md` mirror the manifest version and are checked by
`scripts/validate_versions.py`. The tested ESPHome release is `2026.12.1`.

## Wiring

| Host | Module |
|---|---|
| Any GPIO (example uses GPIO21) | SDA |
| Any GPIO (example uses GPIO22) | SCL |
| GND | GND |
| 3.3 V **or** 5 V | VIN (one supply only — never both) |

The expansion pins are direct 3.3 V MCU pins and are not 5 V tolerant (absolute
maximum VDD + 0.3 V, 3.6 V at VDD = 3.3 V). A 5 V WS2812B strip needs a level
shifter on its data input.

## Install

Point ESPHome at this repository. The component is under `components/`, which is
where `external_components` looks:

```yaml
external_components:
  - source: github://syntax1269/I2C-microSD-Expansion_ESPHome
    components: [i2c_microsd_expansion]
```

From a checkout of the repository, use the local path instead:

```yaml
external_components:
  - source:
      type: local
      path: ../components
    components: [i2c_microsd_expansion]
```

## Quick start

```yaml
i2c:
  sda: GPIO21
  scl: GPIO22
  scan: true
  frequency: 400kHz

i2c_microsd_expansion:
  id: microsd
  update_interval: 30s

sensor:
  - platform: i2c_microsd_expansion
    i2c_microsd_expansion_id: microsd
    type: card_free_space
    name: "Card free space"

text_sensor:
  - platform: i2c_microsd_expansion
    i2c_microsd_expansion_id: microsd
    type: firmware_version
    name: "Module firmware"
```

That is the whole configuration. There is no `address:` line and no per-module
setup: the hub finds the module, reads its capabilities and starts polling.

The complete example is [examples/quickstart.yaml](examples/quickstart.yaml).

## Configuration

### Hub

```yaml
i2c_microsd_expansion:
  id: microsd            # optional
  address: 0x6C          # optional; discovery is the default
  update_interval: 60s   # how often card and module state is read
  time_id: home_time     # optional; keeps the module clock set
  sync_time: true        # set to false to leave the module clock alone
```

| Option | Default | Meaning |
|---|---|---|
| `address` | — | Probe this address first, then continue scanning. Use it when a module was moved outside `0x6A`–`0x6F`, or to reach a specific module first. |
| `update_interval` | `60s` | Poll period for card, temperature and clock readings. |
| `time_id` | — | An ESPHome `time` source. The module clock is set from it on the next poll after start-up (within one `update_interval`), after the module is rediscovered, and once an hour. Set-up retries on each poll until the time source is valid. |
| `sync_time` | `true` | Set to `false` to keep the module's own clock. |

### Entities

| Platform | `type` | Publishes |
|---|---|---|
| `sensor` | `card_free_space` | Free bytes, from free clusters and the cluster size the card reports |
| `sensor` | `card_capacity` | Capacity in bytes, from the sector count |
| `sensor` | `card_used` | Used percentage |
| `sensor` | `card_sck` | The card's negotiated SPI clock in Hz |
| `sensor` | `temperature` | Module die temperature in °C |
| `sensor` | `module_clock` | Measured module CPU clock in Hz |
| `binary_sensor` | `card_present` | Whether a card is inserted |
| `text_sensor` | `firmware_version` | First line of the identification banner |
| `text_sensor` | `card_type` | FAT type and card class |
| `text_sensor` | `volume_name` | FAT volume label |
| `text_sensor` | `features` | Supported feature bits from the capability frame |
| `button` | `reboot` | Restart the module |
| `button` | `save_config` | Persist pin modes and the I²C address to EEPROM |
| `button` | `sync_clock` | Set the module clock from the time source now |

Every entity takes `i2c_microsd_expansion_id` to name its hub. Several modules
on one bus are separate hubs with separate ids.

## Writing and reading files

File calls are made from a lambda. Paths are NUL-terminated ASCII; the component
checks the length against the module's reported `max_path` before any bus
traffic.

### Queued non-blocking operations

`submit_write_file()`, `submit_append_file()`, `submit_read_file()` and
`submit_format_card()` copy their input into a fixed 1024-byte buffer and return
at once. `loop()` advances the job with at most one I²C transaction per call,
and `update()` only requests a refresh without touching storage. One operation
runs at a time; a second submit while busy returns `false` with
`last_error() == ERR_INVALID` (5). Payloads over 1024 bytes are refused with
`ERR_OVERFLOW` (6). Poll `operation_state()` (`IDLE`, `RUNNING`, `DONE`,
`ERROR`, `CANCEL_PENDING`, `CANCELLED`, `DETACHED`), `operation_busy()`,
`last_operation()` and `operation_data()` from a lambda or `interval`.
`cancel_operation()` is cooperative host cleanup, not a remote abort: before a
mutating command is sent it cancels immediately to `CANCELLED`; between append
chunks it reports the committed prefix; write/read cleanup enters
`CANCEL_PENDING` until the in-flight command settles and `CLOSE_FLUSH`
completes; `FORMAT_CARD` cannot be cancelled after `FORMAT` is sent; a cleanup
failure or timeout enters `DETACHED` with `durability == UNKNOWN` and blocks
submits and blocking helpers; the next non-busy poll sends `CLOSE_FLUSH` and
clears the job to `IDLE` when close completes, and `reboot()` or rediscovery
also clear it. Queued operation failures, cancellations and detach log their
state and error. See [docs/api.md](docs/api.md) for the full contract. Three
consecutive failed status polls mark the module unavailable; numeric sensors
publish `NaN`, text sensors `"unknown"` and `card_present` `false`. Later
polls keep discovering the module, probing one candidate address per `loop()`
call while it is absent, and the entities recover when it answers.

### Blocking file helpers

The calls in this section and the rest of the API table are **BLOCKING — avoid
in frequent lambdas/loop**: they wait on the bus for up to 15 s (operation),
30 s (commit) or 300 s (format). Use the queued API for long or frequent work.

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

| Call | Behaviour |
|---|---|
| `write_file(path, data, len)` | Create or truncate, write in flow-paced blocks, flush and close. |
| `append_file(path, data, len)` | Append in blocks. Each block is one append-and-close on the module, so a short append is already durable. |
| `read_file(path, buffer, capacity, &read_len)` | Open, stream into your buffer until the card's end of file, close. |
| `file_exists(path, &exists)` | Checked query: `false` means the query failed, `*exists` is the answer. Refused locally with `ERR_INVALID` while a writable streaming handle is open (including a read/write handle after a read starts); read-only handles may query. |
| `file_size(path, &size)` | Checked query for the byte size (32-bit, deprecated; use `file_size64`). |
| `file_size64(path, &size)` | Checked 64-bit size query (`FILE_SIZE64`, firmware v19.12+). |
| `open_write(path)` · `open_read(path)` · `open_read_write(path)` · `read(...)` · `write(...)` · `close()` | Offset-based file handle. `open_read` starts the stream on the first `read()`, and `open_read_write` opens without truncating. |
| `seek(offset, origin)` · `tell(&cursor)` · `position()` | Position the open file (`origin` `0` only), query the 64-bit cursor, or read the cached cursor (refreshed after 5 s idle). |
| `remove_file(path)` · `make_dir(path)` · `remove_dir(path)` | Directory and file housekeeping. |
| `set_clock(...)` · `read_clock(...)` · `sync_clock_from_time()` | FAT timestamps. |
| `reboot()` · `save_config()` · `format_card(mode)` | Module housekeeping. `format_card()` is destructive and uses a 300 s budget. Mode `0` auto (FAT16/FAT32 up to 32 GiB, exFAT above), `1` force FAT, `2` force exFAT. |
| `change_address(new_address)` | Move the module to `0x6A`–`0x6F`, follow it there and save the address to EEPROM. Discovery finds it there on the next boot, so no `address:` line is needed. |
| `set_pin_mode(pin, mode)` · `write_pin(pin, level)` · `pwm_write(pin, duty)` | Expansion pins. The component checks the capability mode mask before bus traffic; unsupported modes and absent pins are refused with `ERR_INVALID`. |
| `card_present(&present)` · `card_info(&info)` · `firmware_banner(buffer, size)` | Card and module information. |
| `module_present()` · `module_address()` · `capabilities()` · `last_error()` | State of the hub. |

Pin numbers are logical IDs `0`–`5`; names and valid modes come from the
CAPABILITIES frame. `capabilities().pin_name_scheme` is always `1` (logical IDs
0=PA0, 1=PA1, 2=PA6, 3=PA7, 4=PA4, 5=PA5; any other value is normalized to
`1`), `capabilities().pin_valid_modes[0..5]` holds the masks in `PIN_MODE_READ`
wire order (PA5, PA6, PA7, PA0, PA1, PA4), bit `m` means mode `m` is valid and
`0` means absent. The helpers `pin_name(pin)`, `pin_mode_mask(pin)` and
`pin_supports_mode(pin, mode)` apply the resolved layout.

* `5` = PA5 and `4` = PA4 (all five modes, ADC read).
* `2` = PA6 and `3` = PA7 (digital and analog input, no PWM; no ADC read
  command exists for either).
* `1` = PA1 (digital and PWM); `0` = PA0 (digital only).

Pin modes are `0` digital output, `1` PWM, `2` digital input, `3` input with
pull-up, `4` analog input. A frame with any non-zero mask is authoritative for
all six slots. When a pre-extension firmware reports all six masks as zero, the
component applies the six-pin fallback for count 6 (`1F 1D 1D 0D 0F 1F`) and
reports scheme `1` with all masks `0x00` for any other count. Without a valid
capability frame, scheme `1` and mask `1F` for every slot allow modes 0..4
locally, and the module remains the authority.

`format_card(0)` chooses FAT16/FAT32 on cards up to 32 GiB and exFAT above
32 GiB; `format_card(1)` forces FAT and `format_card(2)` forces exFAT. Mode `2`
needs exFAT support (CAPABILITIES bitmap B bit 8) and a card of at least
512 MiB. Every format mode erases the card; older firmware rejects mode `2`.

## Examples

| File | What it shows |
|---|---|
| [`examples/README.md`](examples/README.md) | Index and the conventions every example shares |
| [`examples/quickstart.yaml`](examples/quickstart.yaml) | Discovery, the card sensors and the module entities — the five-minute introduction |
| [`examples/address-change/`](examples/address-change/) | Move the module from `0x6E` to `0x6B` and back from ESPHome, with a live address entity and the Home Assistant service form |
| [`examples/data-logger/`](examples/data-logger/) | Append one CSV row per interval, check the result, publish the last write state |
| [`examples/queued-write/`](examples/queued-write/) | Queue a write from a button and poll `operation_state()` without blocking the loop |
| [`examples/file-manager/`](examples/file-manager/) | Write, append, read, check and delete a file from text entities and buttons |
| [`examples/file-position/`](examples/file-position/) | Seek, tell, resume-open, 64-bit size and the storage-mode check from a button |
| [`examples/expansion-pins/`](examples/expansion-pins/) | A PWM dimmer on PA5 and a heartbeat output on logical pin 2 (PA6 or PA6), with the pin modes written once |
| [`examples/card-maintenance/`](examples/card-maintenance/) | `card_info()` details, a guarded `format_card()` and the restart button |

Each example is a standalone configuration: copy it into your ESPHome folder
and run `esphome run <file>.yaml`.

## Design notes

* **One file per module at a time.** That is the module's design. `write_file()`
  and `append_file()` close what they open.
* **Committed, not transactional.** A successful write means the module reported
  the bytes written to the card. A power cut during card-internal work or a FAT
  metadata update can still damage the filesystem and may require filesystem
  repair or a reformat; keep one record per line and validate on read. Append
  blocks are committed one at a time, so an interrupted multi-chunk write or
  `append_file()` call can leave a committed prefix.
* **Fixed time budgets.** Operations wait up to 15 s, commits up to 30 s and a
  format up to 300 s. The component does not read the bus clock, so a very slow
  bus needs a longer budget for the biggest files.
* **Loop safety.** Queued operations perform at most one I²C transaction per
  `loop()` call (the call that finds the module chains its probe, banner and
  capabilities reads) and never block `update()`. The legacy blocking helpers
  can hold the ESPHome loop for up to 15 s (operation), 30 s (commit) or 300 s
  (format) when the module is mid-reboot or the bus glitches; they are
  suitable only for short occasional calls. ESPHome expects a lambda to return
  in tens of milliseconds, so prefer the queued API for writes, reads and
  format.
* **Reboot waits.** `reboot()` is a watchdog reset on the module. Let the module
  answer again before the next call; a call sent immediately after `reboot()`
  can race the reset and returns an error. If the module is not present, let
  discovery find it before sending `reboot()`.
* **Bounded buffers.** One 260-byte transaction buffer plus a 112-byte banner.
  No allocation in the component.
* **Polling, not interrupts.** Every read happens in `update()` or in a lambda
  you call; the I²C bus is never touched from an ISR.
* **Sharing the bus.** The module is one device on the ESPHome `i2c` component.
  Other devices on the same bus are unaffected, and a second module is a second
  hub entry.

## Troubleshooting

| Symptom | Likely cause | Fix |
|---|---|---|
| `No module answered in 0x6A-0x6F` | Wiring, no common ground, or both supplies connected | Check SDA/SCL/GND and power; run `i2c:` with `scan: true` and look for the address in the log. The paragraph is logged once per absence; discovery keeps running. |
| The module is found but reads fail | Bus clock too high for the wiring | Lower `frequency` to `100kHz` |
| `No usable capabilities frame` | Firmware older than the CAPABILITIES command | Not fatal: baseline limits are used and the rest of the API works |
| Entities stay `unknown` | `update_interval` not reached yet, or no card | Wait one interval; check the `card_present` entity |
| Card not mounted | Unformatted card or unsupported filesystem | Call `format_card(0)` once — it builds FAT16/FAT32 up to 32 GiB or exFAT above. All format modes erase the card |
| `append_file()` fails mid-record | Bus or card error during a block | Treat the file as a committed prefix; add a checksum per line |
| Module unresponsive after bad traffic | Out-of-order or invalid command latched the state | Press the `reboot` button; retrying alone will not clear it |

## Raw block mode

This port has no raw-sector API. When the cached capability frame reports raw block mode (`storage_mode == 1`), file, directory, query, format and positioning calls are refused locally with `ERR_WRONG_MODE` (`11`) before bus traffic. See the [raw block mode guide](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/docs/raw-block-mode.md) for the mode contract and warnings.

## Host tests

Host-side component tests compile off-target with a C++17 compiler and
scripted ESPHome/I2C stubs (no board or ESPHome install needed):

```sh
cd ports/ESPHome
g++ -std=c++17 -Wall -Wextra -I tests/host/stubs -I ../../tests/conformance -I components/i2c_microsd_expansion \
  components/i2c_microsd_expansion/i2c_microsd_expansion.cpp tests/host/test_component.cpp \
  -o /tmp/esphome_host && /tmp/esphome_host
```

Expected output: `ESPHome host tests: 53 passed` (all 23 shared conformance
scenarios plus discovery, queue, cancellation cleanup/detach, unavailable-on-loss
and failure paths, timeout and entity checks). See
[tests/host/README.md](tests/host/README.md).

## Documentation

* Published documentation: <https://i2c-microsd-expansion-esphome.readthedocs.io/>
* [docs/index.md](docs/index.md) — configuration, entities and design notes.
* [docs/api.md](docs/api.md) — the callable API, for lambdas.
* `wiki/Protocol-Reference.md` — the wire protocol, for direct I²C work.
* Ready-to-run example: [examples/quickstart.yaml](examples/quickstart.yaml).

Build the documentation locally:

```sh
pip install -r docs/requirements.txt
sphinx-build -b html docs _build/html
```

## Ownership

This port is owned and maintained solely by
[syntax1269](https://github.com/syntax1269).

## License

MIT. See [LICENSE](LICENSE). Not affiliated with the SD Association.


## Ownership and concurrency

Multiple modules at different addresses on one bus are supported with separate `i2c_microsd_expansion` component ids. One active host controller owns each module/address; one active file session and one async operation are allowed per module. ESPHome is single-threaded loop code: call only from main/loop/lambda context, never from an ISR; the queued API rejects a concurrent submit; blocking helpers block the loop. See the [central contract](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/docs/concurrency-and-ownership.md) for the per-port matrix.
