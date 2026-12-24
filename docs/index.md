# I²C microSD Expansion

**Dedicated microSD storage and peripheral expansion over a plain I²C bus.**

The I²C microSD Expansion is a storage and I/O module for microcontrollers and
single-board computers. Two signal wires carry everything: FAT16, FAT32 and exFAT file storage, up
to six extra pins and a module-side bit-bang engine. The module owns the SD card,
the filesystem, the SPI timing and the LED-strip timing, so the host firmware
carries none of it.

**One hardware platform. One I²C protocol. Seven software implementations.**

Arduino, CircuitPython, Qwiic Python, MicroPython, ESP-IDF, Zephyr and ESPHome
each have a library written for that ecosystem's conventions. All seven speak
the same wire protocol, revision 2, to the same module.

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.

## What the module gives you

**microSD storage.** Create, open, read, write, append and close files; create,
remove and traverse directories; list entries, query file size and free space;
reformat an unformatted or unknown card in place, with no PC involved. FAT16,
FAT32 and exFAT are supported. `FORMAT` mode `0` chooses FAT16/FAT32 on cards
up to 32 GiB and exFAT above 32 GiB; mode `1` forces FAT; mode `2` forces exFAT.
Buffered transfers use flow control, with committed-data semantics on `close()`
and `sync()`.

MicroPython, CircuitPython and Qwiic Python expose three access layers: the
direct file API, a VFS-style facade (`I2CmicroSDVfs`) and raw 512-byte sectors
(`I2CSDBlockDev`). `CAPABILITIES` byte 21 reports file mode (`0`) or raw block
mode (`1`); only one side owns the filesystem at a time.

**Expansion I/O.** Six module pins addressable as digital I/O, PWM, analog
input, NeoPixel and timed bit-bang output, driven from the host over the same
two wires. They do not consume host GPIOs. The six-pin layout is the only
supported layout: logical IDs are 0=PA0, 1=PA1, 2=PA6, 3=PA7, 4=PA4 and 5=PA5,
and wire slots 0..5 are PA5, PA6, PA7, PA0, PA1 and PA4. The `CAPABILITIES`
frame reports the valid modes of every pin; unavailable pins count as zero.

**Diagnostics.** Status frames, protocol error codes, a signed diagnostics block
and a firmware version banner make the module observable from the host side
without a logic analyzer.

## Documentation map

```{toctree}
:caption: Guide
:maxdepth: 2

architecture
compatibility
raw-block-mode
vfs-facade
concurrency-and-ownership
bench
validation-evidence
```

Validation evidence is indexed in [docs/validation-evidence.md](validation-evidence.md).
[The hardware test record template](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/validation/HARDWARE-TEST-LOG.md)
is a **record template, not evidence**. The [raw block mode safety procedure](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/validation/RAW-MODE-SAFETY.md)
records the executed rows and the rows that remain pending: MicroPython 1.0.24
passed both manual power-cut rows on 23 December 2026, while those rows remain
pending for CircuitPython and Qwiic Python.

```{toctree}
:caption: Protocol
:maxdepth: 2

Protocol-Reference
conformance
```

## Host libraries

Each library is the public programming surface for one ecosystem. Versions move
independently; the protocol revision is what they share.

| Library | Language | Version | Documentation | Repository |
|---|---|---|---|---|
| Arduino | C++ | 0.1.77 | [Read the Docs](https://i2c-microsd-expansion-arduino.readthedocs.io/) | [I2C-microSD-Expansion_Arduino](https://github.com/syntax1269/I2C-microSD-Expansion_Arduino) |
| CircuitPython | Python | 1.0.32 | [Read the Docs](https://i2c-microsd-expansion-circuitpython.readthedocs.io/) | [I2C_microSD_Expansion_CircuitPython](https://github.com/syntax1269/I2C_microSD_Expansion_CircuitPython) |
| Qwiic Python | Python | 1.0.34 | [Read the Docs](https://i2c-microsd-expansion-qwiic-py.readthedocs.io/) | [I2C_microSD_Expansion_Qwiic_Py](https://github.com/syntax1269/I2C_microSD_Expansion_Qwiic_Py) |
| MicroPython | Python | 1.0.24 | [Read the Docs](https://i2c-microsd-expansion-micropython.readthedocs.io/) | [I2C_microSD_Expansion_MicroPython](https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython) |
| ESP-IDF | C++ | 0.1.19 | [Read the Docs](https://i2c-microsd-expansion-esp-idf.readthedocs.io/) | [I2C_microSD_Expansion_ESP-IDF](https://github.com/syntax1269/I2C_microSD_Expansion_ESP-IDF) |
| Zephyr | C | 1.0.17 | [docs/](https://github.com/syntax1269/I2C_microSD_Expansion_Zephyr/tree/main/docs) | [I2C_microSD_Expansion_Zephyr](https://github.com/syntax1269/I2C_microSD_Expansion_Zephyr) |
| ESPHome | C++ | 0.1.16 | [Read the Docs](https://i2c-microsd-expansion-esphome.readthedocs.io/) | [I2C-microSD-Expansion_ESPHome](https://github.com/syntax1269/I2C-microSD-Expansion_ESPHome) |

Install the current version of the library for your host from its package
channel; the [compatibility matrix](compatibility.md) records the channels and
the shared bus properties. The two Python host libraries are published on PyPI
as
[i2c-microsd-expansion-circuitpython](https://pypi.org/project/i2c-microsd-expansion-circuitpython/)
(CircuitPython) and
[qwiic-sd-expansion-py](https://pypi.org/project/qwiic-sd-expansion-py/)
(Qwiic).

## Contributing and security

- [Contributing guide](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/CONTRIBUTING.md)
- [Security policy](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/SECURITY.md)

## Source repository

The [I2C-microSD-Expansion repository](https://github.com/syntax1269/I2C-microSD-Expansion)
holds the module documentation, the wire protocol reference and the source of all
seven host libraries. The standalone library repositories are distribution targets
built from it.

- [Wire protocol reference](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/protocol/Protocol-Reference.md)
- [Conformance requirements](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/protocol/conformance.md)
- [Product architecture](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/docs/architecture.md)
- [License (MIT)](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/LICENSE)

## Building these docs locally

From the repository root:

```console
pip install -r docs/requirements.txt
python -m sphinx -b html -W --keep-going docs docs/_build/html
```

Warnings fail the build, as they do on Read the Docs. Then open
`docs/_build/html/index.html`. The protocol pages include the files
under `protocol/`, so a local build always shows the same text as the repository.


## Ownership and concurrency

One active host controller per module/address; one active file session and one async operation per module; multiple instances may control modules at different addresses on one shared I²C bus; the library supplies no shared-bus lock across instances, so the application serializes bus access, never calls from an ISR, and is not reentrant. See the [ownership and concurrency contract](concurrency-and-ownership.md) for the per-port matrix.
