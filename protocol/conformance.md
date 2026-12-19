# Protocol conformance

A port is conformant when it implements the behaviour in
[`Protocol-Reference.md`](Protocol-Reference.md) and its own suite covers the
requirements below. The tests are language-native; the requirements are shared.
The shared mock runner (`tests/conformance/run.py`) indexes the shared mock
scenarios across CircuitPython, Qwiic Python and MicroPython. Mock tests,
compile checks and hardware checks are separate validation levels: the port
table below classifies what each entry point proves, and the validation records
list what was actually run. Compiled ports without a host mock are built by
their native toolchain checks; they are never counted as mock passes.

The mandatory baseline requirements and the optional capability bits (with
their fallback rules) are defined in
[Protocol-Reference.md § Baseline requirements versus optional capabilities](Protocol-Reference.md#baseline-requirements-versus-optional-capabilities).
The [compatibility matrix](../docs/compatibility.md) lists the public feature
surface of all seven ports.

## Required behaviour

| Area | Requirement |
|---|---|
| Addressing | Default `0x6E`; re-address in `0x6A`–`0x6F`; survive a bus rescan |
| Transactions | One command per transaction; repeated START for reads; STOP publishes a write |
| STATUS | Decode state, `result`, `error`, `txAvail` and `rxFree`; poll until `COMPLETE` or `ERROR` |
| Streaming | Drain `READ_FILE` / `LIST_DIR` while `TX_READY`; stop at `COMPLETE` or `ERROR` |
| Chunking | Respect the negotiated chunk size; a multi-chunk append is a committed prefix, not a transaction |
| Positioning | `SEEK (0x3C)` with origin `0` only, 64-bit `TELL (0x3D)`, resume `OPEN_RDWR (0x3E)` without truncating and 64-bit `FILE_SIZE64 (0x3F)`; lazy read priming so `open_read()` → `seek()` → `read()` works; reject a closed handle with `NO_FILE` and a non-zero origin locally with `INVALID`; cache the cursor and refresh it with `TELL` after a 5 s idle gap |
| Paths | Shared scenario `path-semantics`: `/` separator with optional leading `/`; trailing `/` = directory; `/` alone is root; 259-byte cap checked in bytes before I2C; 8.3 names compare case-insensitively, long names as stored; backslash and `.`/`..` bytes pass through unchanged; no host-side folding or alias generation |
| Metadata | `MAKE_DIR`, `REMOVE_DIR`, `REMOVE_FILE`, `IS_DIRECTORY`, `FILE_EXISTS`, `LIST_DIR` |
| Clock | Write and read the six-byte software RTC; reject out-of-range fields locally |
| Capabilities | Shared scenarios `capability-missing`, `capability-malformed`, `capability-reserved`: read and CRC-check the 32-byte frame; validate `storage_mode` (byte 21, `0` file or `1` raw) and use `pin_name_scheme` and `pin_valid_modes[]` (bytes 23–29), with the documented fallback when masks are zero; malformed frames are discarded and optional bits are required before optional operations |
| Storage mode | Report `storage_mode`; where the port exposes raw block access, gate file and raw calls on the cached mode and reject a mismatch before I2C traffic; ports without a raw API refuse file-tier calls in cached raw mode. See the [raw block mode guide](../docs/raw-block-mode.md) |
| Pins | Mode read wire order slots 0..5 (PA5, ID 2, ID 3, PA0, PA1, PA4); names come from `pin_name_scheme`; `0xFF` means absent; reject a mode the pin does not advertise |
| Formatting | `FORMAT` accepts modes `0` auto, `1` force FAT and `2` force exFAT; reject other values locally |
| Errors | Map module error codes to the port's public error type; no silent success on a short frame |
| Timeouts | Scale with the bus clock, never below the base; `FORMAT` uses its own budget |

## Port validation table

| Port | Directory | Native validation command | What it proves |
|---|---|---|---|
| Arduino | `ports/Arduino` | `pio ci ports/Arduino/examples/QuickStart/QuickStart.ino --lib=ports/Arduino --board=esp32dev` | Compile check for the library and quickstart sketch only; no host mock suite. |
| CircuitPython | `ports/CircuitPython` | `cd ports/CircuitPython && python tests/test_local.py` | Mock-driver suite plus shared conformance scenarios; does not prove hardware timing or card media. |
| Qwiic Python | `ports/qwiic_Py` | `cd ports/qwiic_Py && python tests/test_qwiic_sd_expansion_py.py` | Mock-driver unittest suite plus shared conformance scenarios; does not prove hardware timing or card media. |
| MicroPython | `ports/MicroPython` | `cd ports/MicroPython && PYTHONPATH=. python tests/test_driver.py` | Mock-driver suite plus shared conformance scenarios; does not prove hardware timing or card media. |
| ESP-IDF | `ports/ESP-IDF` | `cd ports/ESP-IDF/examples/basic && idf.py set-target esp32 && idf.py build` | Compile/build check only; no host mock suite. |
| Zephyr | `ports/Zephyr` | `west build -p always -b <board> ports/Zephyr/samples/quickstart -- -DZEPHYR_EXTRA_MODULES=$PWD/ports/Zephyr` | Compile/build check only; no host mock suite. |
| ESPHome | `ports/ESPHome` | `cd ports/ESPHome && esphome config examples/quickstart.yaml`; for C++ changes also `esphome compile examples/quickstart.yaml` from a temporary copy | Schema/config validity and compile only; does not prove runtime storage behaviour. |

## Hardware checks

The host-side suites use a mock module. For a change that touches storage,
metadata or recovery, run these checks on a real module and card:

- 64 KB write/read round trip with CRC verification.
- Seek/tell round trip: write a file, reopen, seek to a known offset, read
  back and confirm `TELL` matches; resume with `OPEN_RDWR` and confirm no
  truncation; verify `FILE_SIZE64` matches `FILE_SIZE` and the refusals
  (append handle, seek past EOF on a write handle, non-zero origin, active
  read stream).
- Append across several chunks, including a deliberately interrupted transfer;
  the committed prefix stays readable.
- Directory create/remove and file rename/remove, with `LIST_DIR` and
  `IS_DIRECTORY` verified after each step.
- Recovery after a host stops mid-write: the module closes the abandoned file
  and keeps the committed prefix.
- Raw block mode: switch modes with `BLOCK_MODE` (`0x53`), verify capability
  byte 21 reports the new mode, read and write a 512-byte sector, then restore
  file mode.
- Power-cut matrix in `ports/Arduino/examples/AbruptRecovery/README.md`,
  including cuts during directory and FAT metadata updates.

The power-cut item cannot be automated over I2C: the host cannot remove the
module's power. Record the result of each cut in the test log.
