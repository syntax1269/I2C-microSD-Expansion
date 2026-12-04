# I²C microSD Expansion

One module, one wire protocol, six native host libraries.

The I²C microSD Expansion adds FAT file storage, expansion pins and a bit-bang
engine to a host over a two-wire I²C bus. The module owns the SD card and the
filesystem; each host library provides the same file, directory, pin and
diagnostics operations in its own language and package layout.

## What it does

- Read, write, append, list and remove files on a FAT-formatted SD card.
- Create and traverse directories and query card and file metadata.
- Use the module's expansion pins and bit-bang engine from the host.
- Read diagnostics, status frames and protocol error codes.
- Share one wire protocol across Arduino, CircuitPython, Qwiic Python,
  MicroPython, ESP-IDF and Zephyr.

The module firmware and card handling stay on the module. A host library never
accesses the SD card directly; it sends commands over I²C.

## Host libraries, not module firmware

Everything in this repository and in the six library repositories is
**host-side code**. The module's firmware — SD card access, the FAT filesystem,
the expansion pins, the bit-bang engine and the command/status handling — runs
on the module itself and is not part of these repositories.

- A host library never mounts the card, drives SPI or parses FAT. It sends
  protocol commands over I²C and reads the responses.
- Installing or upgrading a host library does not change the module firmware,
  and publishing a library release never reflashes a module.
- The compatibility contract is the wire protocol revision (currently **2**),
  not a matched pair of releases. Each release states the revision it targets,
  and `version()` prints the firmware banner of the module you are talking to.

## Before and after

| Task | Without the module | With the module |
|---|---|---|
| Log a sensor reading | SD library + SPI bus + 4+ pins + level shifter + a FAT stack in the host | `append_text("log.csv", row)` |
| Read a config or data file | Mount a volume, parse FAT, size buffers on the host | open → read → close over I²C |
| List a directory | Walk FAT directory entries yourself | `list_dir("/")` |
| Check card health | Parse the card's CSD registers | `card_info()` |
| Write from a fast producer | Blocking writes that stall the sample loop | queued writes drained with `write_now()` (CircuitPython) or the non-blocking submit/poll API (Arduino) |
| Drive a WS2812B strip | Timing-critical host code or a second MCU | module-side frame or timed pin script |
| Add a second card | Another SPI bus and another chip-select pin | Second module at another address on the same bus |

## Host libraries

| Library | Language | Distributes as | Documentation |
|---|---|---|---|
| Arduino | C++ | Arduino library, PlatformIO | [Arduino guide](ports/Arduino/README.md) |
| CircuitPython | Python | `lib/` package, PyPI | [CircuitPython guide](ports/CircuitPython/README.md) |
| Qwiic Python | Python | Qwiic driver (Qwiic_Py) | [Qwiic Python guide](ports/qwiic_Py/README.md) |
| MicroPython | Python | Single-file driver | [MicroPython guide](ports/MicroPython/README.md) |
| ESP-IDF | C++ | ESP-IDF component | [ESP-IDF guide](ports/ESP-IDF/README.md) |
| Zephyr | C | Zephyr module | [Zephyr guide](ports/Zephyr/README.md) |

Each library is published from its own repository, with its own releases and
version:

- [I2C-microSD-Expansion_Arduino](https://github.com/syntax1269/I2C-microSD-Expansion_Arduino) — v0.1.52
- [I2C_microSD_Expansion_CircuitPython](https://github.com/syntax1269/I2C_microSD_Expansion_CircuitPython) — v1.0.11
- [I2C_microSD_Expansion_Qwiic_Py](https://github.com/syntax1269/I2C_microSD_Expansion_Qwiic_Py) — v1.0.9
- [I2C_microSD_Expansion_MicroPython](https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython) — v1.0.0
- [I2C_microSD_Expansion_ESP-IDF](https://github.com/syntax1269/I2C_microSD_Expansion_ESP-IDF) — v0.1.0
- [I2C_microSD_Expansion_Zephyr](https://github.com/syntax1269/I2C_microSD_Expansion_Zephyr) — v1.0.0

## Install

**Arduino** — Library Manager: *Sketch → Include Library → Manage Libraries*,
search `I2C_microSD_Expansion`, Install. PlatformIO:

```ini
lib_deps = https://github.com/syntax1269/I2C-microSD-Expansion_Arduino
```

**CircuitPython** — copy the package to the board's `lib/` directory:

```sh
cp -r i2c_microsd_module /path/to/CIRCUITPY/lib/
```

On a Linux or Raspberry Pi host running Blinka, install from PyPI:

```sh
pip install i2c-microsd-expansion-circuitpython
```

**Qwiic Python** — the Qwiic package plus this driver:

```sh
pip install sparkfun_qwiic_i2c
git clone https://github.com/syntax1269/I2C_microSD_Expansion_Qwiic_Py
cd I2C_microSD_Expansion_Qwiic_Py && pip install .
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

Each port guide covers wiring, the host API and runnable examples for that
ecosystem.

## Supported boards

| Library | Boards and hosts | Notes |
|---|---|---|
| Arduino | Uno, Nano (ATmega328P), Mega, ESP32, ESP32‑S3, ESP8266, RP2040, SAMD, ATtiny85/84 | ATtiny needs TinyWireM and 8.3 filenames; on ESP32 call `Wire.begin(sda, scl)` with your pins |
| CircuitPython | Any board with `busio.I2C` — RP2040, ESP32‑S3, SAMD and others | `adafruit_bus_device` is bundled from CircuitPython 6.3 |
| Qwiic Python | Raspberry Pi 3/4/5, Pi Zero, and any CPython host with Blinka | Pi 1–4 need `dtoverlay=i2c-gpio` for the BSC clock-stretching bug; Pi 5 is unaffected |
| MicroPython | Any board with `machine.I2C` or `machine.SoftI2C` — ESP32, RP2040, Pyboard | Examples use GPIO21 (SDA) and GPIO22 (SCL) |
| ESP-IDF | ESP32, ESP32‑S3, ESP32‑C3 and other ESP32-family targets | ESP-IDF 5.2+, C++17 |
| Zephyr | Any board with an I²C controller (`CONFIG_I2C=y`) | Zephyr 3.7 LTS+; the quickstart builds on `nucleo_f103rb` |

All six libraries use address `0x6E` by default (`0x6A`–`0x6F` after
re-addressing), 100 kHz / 400 kHz / 1 MHz, and 3.3 V or 5 V bus logic with no
external level shifter. Four wires: SDA, SCL, GND and one supply.

## Start here

1. Choose the library for your host from the table above.
2. Follow its wiring and installation section.
3. Run its quick-start example against a module and a FAT-formatted card.
4. Use the shared protocol reference when you need command-level detail.

The wire protocol is the contract shared by all six libraries. It is defined once
in the [protocol reference](protocol/Protocol-Reference.md), with the shared
[conformance requirements](protocol/conformance.md) alongside it.

## Documentation

- [Product architecture](docs/architecture.md)
- [Library and protocol compatibility](docs/compatibility.md)
- [Wire protocol reference](protocol/Protocol-Reference.md)
- [Conformance requirements](protocol/conformance.md)

## License

MIT. See [LICENSE](LICENSE).
