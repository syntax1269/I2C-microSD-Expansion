# I²C microSD Expansion — ESPHome Component

FAT16, FAT32 and exFAT storage and up to six expansion pins in an ESPHome
configuration, over two I²C wires. The module owns the SD card, the
FAT16/FAT32/exFAT filesystem, the SPI timing and the expansion pins; the ESP32
runs the sensor logic.

This component is the ESPHome host library for the
[I²C microSD Expansion](https://github.com/syntax1269/I2C-microSD-Expansion)
module. It speaks the shared wire protocol, revision 2, through the ESPHome
`i2c` component.

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.

```{toctree}
:maxdepth: 2
:caption: Contents

api
```

## What the component configures for you

The hub is designed to need as little YAML as possible:

| Task | How it is handled |
|---|---|
| Find the module | Scans `0x6A`–`0x6F` at start-up. A candidate is accepted only when it answers with a revision-2 STATUS frame and a banner that starts with `v<digit>` and names the product. |
| Choose the address | Uses the address that answered. A configured `address` is probed first, then the scan continues. |
| Learn the limits | Reads the CAPABILITIES frame, checks its CRC-16, and takes the path limit, read and write block sizes, pin names and valid pin modes from it. |
| Report capabilities | Publishes the supported feature bits from both capability bitmaps. |
| Set the FAT clock | With a `time` source configured, sets the module clock at start-up and once an hour. |
| Recover | A module that stops answering is rediscovered on a later poll. |

## Requirements

* ESPHome 2026.12.1 (tested release), on an ESP32, ESP32-S3, ESP32-C3 or ESP8266. `ports.json` is the authoritative release version; the external component has no manifest version field and `docs/conf.py`/`CHANGELOG.md` mirror it.
* An I²C microSD Expansion module with a microSD card — FAT16, FAT32 or exFAT
  (the module can format a card in place).
* SDA, SCL, GND and one supply on VIN — 3.3 V or 5 V, never both. SDA/SCL are
  level-translated (external side VIN-referenced, MCU side 3.3 V) so 3.3 V and
  5 V host logic is accepted. Expansion pins are direct 3.3 V MCU pins and are
  not 5 V tolerant (absolute maximum VDD + 0.3 V = 3.6 V at VDD = 3.3 V).

## Installation

```yaml
external_components:
  - source: github://syntax1269/I2C-microSD-Expansion_ESPHome
    components: [i2c_microsd_expansion]

i2c:
  sda: GPIO21
  scl: GPIO22
  frequency: 400kHz

i2c_microsd_expansion:
  id: microsd
  update_interval: 30s
```

`i2c:` is required because the component is a device on that bus. No `address:`
line is needed.

## Configuration reference

### `i2c_microsd_expansion`

| Option | Type | Default | Meaning |
|---|---|---|---|
| `id` | ID | — | Use it as `i2c_microsd_expansion_id` on every entity |
| `address` | I²C address | discovered | Probe this address first, then scan `0x6A`–`0x6F` |
| `update_interval` | time | `60s` | Poll period for card, temperature and clock readings |
| `time_id` | ID | — | Time source for the module's FAT timestamp clock |
| `sync_time` | boolean | `true` | Set the module clock from `time_id` on the next poll after start-up (within one `update_interval`), after rediscovery and hourly; retries on each poll until the time source is valid |

### Sensors

| `type` | Unit | Meaning |
|---|---|---|
| `card_free_space` | B | Free bytes, from free clusters and the reported cluster size |
| `card_capacity` | B | Card capacity in bytes |
| `card_used` | % | Used percentage |
| `card_sck` | Hz | Card's negotiated SPI clock |
| `temperature` | °C | Module die temperature |
| `module_clock` | Hz | Measured module CPU clock |

### Text sensors

| `type` | Meaning |
|---|---|
| `firmware_version` | First line of the identification banner |
| `card_type` | FAT type and card class |
| `volume_name` | FAT volume label |
| `features` | Supported feature bits from the capability frame |

### Binary sensor and buttons

| Platform | `type` | Meaning |
|---|---|---|
| `binary_sensor` | `card_present` | A card is inserted |
| `button` | `reboot` | Restart the module |
| `button` | `save_config` | Persist pin modes and the I²C address to EEPROM |
| `button` | `sync_clock` | Set the module clock from the time source now |

## Example

```yaml
esphome:
  name: microsd-expansion

esp32:
  board: esp32dev

i2c:
  sda: GPIO21
  scl: GPIO22
  scan: true
  frequency: 400kHz

i2c_microsd_expansion:
  id: microsd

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

## Examples

The `examples/` folder of the repository holds complete configurations with
walkthroughs:

| File | What it shows |
|---|---|
| `examples/quickstart.yaml` | Discovery, the card sensors and the module entities |
| `examples/address-change/` | Move the module from `0x6E` to `0x6B` from ESPHome, with buttons and an entity that shows the live address |
| `examples/data-logger/` | Append one CSV row per interval and publish the result of the last write |
| `examples/queued-write/` | Queue a write from a button and poll `operation_state()` without blocking the loop |
| `examples/file-manager/` | Write, append, read, check and delete a file from text entities and buttons |
| `examples/expansion-pins/` | A PWM dimmer and a heartbeat output on the module's expansion pins |
| `examples/card-maintenance/` | Card geometry, a guarded format and the module restart button |

## Changing the I²C address

The module answers at `0x6E` from the factory. Call `change_address()` from a
lambda to move it:

```yaml
- lambda: |-
    if (id(microsd).change_address(0x6B)) {
      ESP_LOGI("sd_address", "the module now answers at 0x6B");
    }
```

The call sends command `0x16`, probes the new address, then saves the address
to the module's EEPROM. The hub follows the move, so the same configuration file
keeps working. Discovery scans `0x6A`–`0x6F`, so no `address:` line is needed
after the move.

## Design notes

* **One file open per module.** That is the module's design; the helpers close
  what they open.
* **Committed, not transactional.** A successful write means the module reported
  the bytes written to the card. A power cut during card-internal work can still
  damage the filesystem and may require filesystem repair or a reformat, so keep
  one record per line and validate on read.
* **Queued, loop-safe operations.** `submit_write_file()`, `submit_append_file()`,
  `submit_read_file()` and `submit_format_card()` copy at most 1024 bytes into a
  fixed buffer and return immediately. `loop()` performs at most one I²C
  transaction per call; `update()` only requests a refresh. One operation at a
  time; a second submit returns `false` with `ERR_INVALID` and an oversize
  payload returns `false` with `ERR_OVERFLOW`. Poll `operation_state()`
  (`IDLE`, `RUNNING`, `DONE`, `ERROR`), `last_operation()` and
  `operation_data()`. The remaining direct helpers are **blocking** and wait up
  to 15 s (operation), 30 s (commit) or 300 s (format); avoid them in frequent
  lambdas/loop. When no module answers, numeric sensors publish `NaN`, text
  sensors `"unknown"` and `card_present` `false`.
* **Fixed budgets.** The component does not read the bus clock. The module has
  its own watchdog: a lock-up resets the module and releases SDA/SCL, so these
  are the host's retry ceilings, not normal module states. The module's
  `reboot()` is a watchdog reset; let it answer again before the next call.
* **No allocation.** One 260-byte transaction buffer, a 112-byte banner and the
  1024-byte queued job buffers are fixed members.
* **Polling only.** The bus is touched from `loop()` or from a blocking lambda
  you call, never from an ISR.
* **Shared bus.** The module is one device on the ESPHome `i2c` component; other
  devices are unaffected, and a second module is a second hub entry.

## Troubleshooting

| Symptom | Likely cause | Fix |
|---|---|---|
| `No module answered in 0x6A-0x6F` | Wiring or power | Check SDA, SCL, GND and one supply; enable `scan: true` and read the log. The paragraph is logged once per absence |
| Reads fail after discovery | Bus clock too high for the wiring | Set `frequency: 100kHz` |
| `No usable capabilities frame` | Firmware predates the command | Not fatal: baseline limits are used |
| Entities stay `unknown` | First interval not reached, or no card | Wait one interval; check `card_present` |
| Card not mounted | Unformatted card or unsupported filesystem | Call `format_card(0)` once; `1` forces FAT, `2` forces exFAT |
| Module unresponsive after bad traffic | Invalid command latched the state | Press the `reboot` button |

The wire protocol itself is documented in `wiki/Protocol-Reference.md`.
