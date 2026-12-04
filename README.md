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

## Host libraries

| Library | Language | Install through | Documentation |
|---|---|---|---|
| Arduino | C++ | Arduino Library Manager | [Arduino guide](ports/Arduino/README.md) |
| CircuitPython | Python | Python package | [CircuitPython guide](ports/CircuitPython/README.md) |
| Qwiic Python | Python | Python package | [Qwiic Python guide](ports/qwiic_Py/README.md) |
| MicroPython | Python | Python package | [MicroPython guide](ports/MicroPython/README.md) |
| ESP-IDF | C++ | ESP Component Registry | [ESP-IDF guide](ports/ESP-IDF/README.md) |
| Zephyr | C | Zephyr module | [Zephyr guide](ports/Zephyr/README.md) |

Each port guide covers wiring, installation, the host API and runnable examples.
Each library is also published from its own repository and release channel:

- [I2C-microSD-Expansion_Arduino](https://github.com/syntax1269/I2C-microSD-Expansion_Arduino)
- [I2C_microSD_Expansion_CircuitPython](https://github.com/syntax1269/I2C_microSD_Expansion_CircuitPython)
- [I2C_microSD_Expansion_Qwiic_Py](https://github.com/syntax1269/I2C_microSD_Expansion_Qwiic_Py)
- [I2C_microSD_Expansion_MicroPython](https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython)
- [I2C_microSD_Expansion_ESP-IDF](https://github.com/syntax1269/I2C_microSD_Expansion_ESP-IDF)
- [I2C_microSD_Expansion_Zephyr](https://github.com/syntax1269/I2C_microSD_Expansion_Zephyr)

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
