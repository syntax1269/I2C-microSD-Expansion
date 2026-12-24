# Product architecture

## One module, seven host libraries

The I²C microSD Expansion is a storage and I/O module with host libraries in
seven ecosystems. The host library is the public programming surface; the wire protocol
is the contract between that library and the module.

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.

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
  modes, and translates calls into protocol requests. Simple calls wait for
  `STATUS` completion; non-blocking submit/poll APIs submit one request and
  poll a token or completion state until it reports success or an error. The library does not change how
  the module commits data: `sync()` and `close()` wait for the committed byte
  count, an interrupted multi-chunk append or streaming write can leave a
  committed prefix, and power loss during directory or FAT metadata updates can
  damage the filesystem and may require filesystem repair or a reformat.
- **Host application:** uses the library. It does not access the card or the
  module's internal state directly.

## File-access layers

In file mode the module owns the FAT16/FAT32/exFAT filesystem, and the
MicroPython, CircuitPython and Qwiic Python libraries expose three file-access
layers:

- **Direct file API** — open, write, sync/close and read calls, plus directory
  and query helpers. `SEEK` (`0x3C`), `TELL` (`0x3D`), `OPEN_RDWR` (`0x3E`) and
  `FILE_SIZE64` (`0x3F`) move and report the file cursor, reopen an existing
  file read/write without truncating it, and return 64-bit file sizes;
  capability bits A2 (`SEEK`, also gates `OPEN_RDWR`/`FILE_SIZE64`) and A3
  (`TELL`) report support.
- **VFS-style facade** — `I2CmicroSDVfs` presents VFS-style methods and
  context-manager file handles over the same driver. On MicroPython it can be
  mounted with `vfs.mount()`; on CircuitPython and Qwiic Python the methods are
  called directly. See the [VFS facade contract](vfs-facade.md) for the shared
  support table, exception mapping and per-port differences.
- **Raw block device** — after switching the module to raw block mode with
  `BLOCK_MODE` (`0x53`), `I2CSDBlockDev` exposes fixed 512-byte sectors through
  `readblocks()` / `writeblocks()` for `VfsFat`, `VfsLfs2` or direct sector I/O.
  Raw mode bypasses the module's filesystem, persists in module EEPROM, and is
  reported in `CAPABILITIES` byte 21 (`0` = file mode, `1` = raw block mode).
  While raw mode is active the module file API is disabled (`WRONG_MODE`) and
  the host owns the card; only one side owns the filesystem at a time. Never
  use the module file API and a host-mounted filesystem concurrently. Switch
  back to file mode only after unmounting and syncing the host filesystem, or
  when none was mounted. These three libraries gate the layers on byte 21 and
  on the raw capability bits.

## Capabilities

The public host API covers:

- file creation, reading, writing, appending, removal, seeking/telling and
  64-bit file size;
- directory creation, listing and traversal;
- card metadata and free-space queries;
- card formatting across FAT16, FAT32 and exFAT;
- expansion-pin control, per-pin mode discovery and bit-bang scripts;
- module status, diagnostics and protocol error reporting.

The exact command set, STATUS layout, error codes and timing rules are in the
[protocol reference](Protocol-Reference.md).

## Electrical and bus model

The module and every host library share the I²C address range and bus speeds.
The board input accepts 3.3 V or 5 V (one supply only); an on-board 3.3 V
regulator powers the controller and card. SDA/SCL pass through a bidirectional
level translator whose external side is referenced to the board input supply
and whose controller side is 3.3 V, so the I²C bus supports 3.3 V or 5 V host
logic. The six expansion pins (PA0, PA1, PA4, PA5, PA6, PA7) are direct 3.3 V
controller pins, are not 5 V tolerant, and have an absolute maximum of
VDD + 0.3 V (3.6 V with the 3.3 V rail). The [compatibility matrix](compatibility.md)
records the full electrical limits and pin capabilities.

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


## Ownership and concurrency

One active host controller per module/address; one active file session and one async operation per module; multiple instances may control modules at different addresses on one shared I²C bus; the library supplies no shared-bus lock across instances, so the application serializes bus access, never calls from an ISR, and is not reentrant. See the [ownership and concurrency contract](concurrency-and-ownership.md) for the per-port matrix.
