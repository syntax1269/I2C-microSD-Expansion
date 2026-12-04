# Compatibility matrix

All six host libraries implement the same wire protocol, revision 2. They differ
only in host language, package layout and API naming.

| Library | Language | Version | Install through |
|---|---|---|---|
| Arduino | C++ | 0.1.52 | Arduino Library Manager |
| CircuitPython | Python | 1.0.13 | [PyPI](https://pypi.org/project/i2c-microsd-expansion-circuitpython/) |
| Qwiic Python | Python | 1.0.14 | [PyPI](https://pypi.org/project/qwiic-sd-expansion-py/) |
| MicroPython | Python | 1.0.1 | Python package |
| ESP-IDF | C++ | 0.1.0 | ESP Component Registry |
| Zephyr | C | 1.0.0 | Zephyr module |

## Protocol

| Property | Value |
|---|---|
| Wire protocol revision | 2 |
| Default address | `0x6E` (7-bit) |
| Address range | `0x6A`–`0x6F` |
| Bus speeds | 100 kHz, 400 kHz, 1 MHz |
| Logic | 3.3 V, 5 V tolerant bus |

The module and every library use the same command set, STATUS frame, error codes,
path rules and timeout scaling. See the
[protocol reference](Protocol-Reference.md).

## API naming

The protocol is shared; the host API names are native to each language. For
example, Python libraries use Python naming while the Arduino library follows
Arduino C++ conventions. The capability set and wire behaviour are the same.

## Versioning

Libraries are versioned independently. A newer CircuitPython release does not
imply that the Arduino or Zephyr library has changed. Install the current version
for your host from its package channel.

A host library release states the protocol revision it targets. A protocol change
that adds commands without changing existing behaviour keeps the current revision
until a library opts in; a breaking wire change increments the revision and
requires every library to be updated before the next coordinated release.
