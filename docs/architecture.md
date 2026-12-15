# Product architecture

## One module, seven host libraries

The I²C microSD Expansion is a storage and I/O module with host libraries in
seven ecosystems. The host library is the public programming surface; the wire protocol
is the contract between that library and the module.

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

## Responsibilities

- **Module:** owns the SD card, the FAT16/FAT32/exFAT filesystem, the expansion pins, the
  bit-bang engine and the command/status handling.
- **Wire protocol:** defines commands, responses, status frames, error codes,
  addressing and timeout behaviour.
- **Host library:** presents native file, directory, pin and diagnostics
  operations, reads the `CAPABILITIES` frame to learn pin names and valid
  modes, and translates calls into protocol requests.
- **Host application:** uses the library. It does not access the card or the
  module's internal state directly.

## Capabilities

The public host API covers:

- file creation, reading, writing, appending and removal;
- directory creation, listing and traversal;
- card metadata and free-space queries;
- card formatting across FAT16, FAT32 and exFAT;
- expansion-pin control, per-pin mode discovery and bit-bang scripts;
- module status, diagnostics and protocol error reporting.

The exact command set, STATUS layout, error codes and timing rules are in the
[protocol reference](Protocol-Reference.md).

## Electrical and bus model

The module and every host library use the same I²C address range, bus speeds and
logic levels. The compatibility matrix records the current address, speed and
voltage expectations.

## Native packaging

Each host library is installable through its ecosystem's native channel. The
seven libraries share a protocol revision, not a source layout or API naming
scheme.
That lets each host use its normal package tooling while remaining interoperable
with the same module firmware.

## Compatibility

Protocol revision 2 is common to the seven libraries. A host library release states
the protocol revision it targets; the [compatibility matrix](compatibility.md)
lists the current libraries and versions.

## Documentation scope

This page covers the module storage model, the seven host libraries, the wire
protocol and compatibility. Installation, API details and runnable examples live
with each library; command-level details live in the protocol reference.
