# Protocol conformance

A port is conformant when it implements the behaviour in
[`Protocol-Reference.md`](Protocol-Reference.md) and its own suite covers the
requirements below. The tests are language-native; the requirements are shared.
The shared mock runner (`tests/conformance/run.py`) indexes the shared mock
scenarios across CircuitPython, Qwiic Python and MicroPython. Mock tests, host
stub tests, compile checks and hardware checks are separate validation levels:
the port table below classifies what each entry point proves, and the
validation records list what was actually run. Compiled ports with host stub
tests report only the scenarios those tests cover; native builds and stub tests
are never counted as mock passes.

The mandatory baseline requirements and the optional capability bits (with
their fallback rules) are defined in
[Protocol-Reference.md § Baseline requirements versus optional capabilities](Protocol-Reference.md#baseline-requirements-versus-optional-capabilities).
The [compatibility matrix](../docs/compatibility.md) lists the public feature
surface of all seven ports.

## Validation levels and minimum suites

Validation has three distinct levels. A result at one level never implies a
result at another:

| Port | Unit/mock suite | Static/build check | Integration/hardware |
|---|---|---|---|
| Arduino | Host stub tests (`tests/host/test_file_api.cpp`, 30 tests): all 23 shared conformance scenarios plus file API, metadata guard, zero-write sync, pending async and query refusals; Tiny sync/query (`tests/host/test_tiny_sync.cpp`, 1 test) | `pio ci` QuickStart, NanoMinimal and Tiny85 flavours | Manual bench checklist; record in the validation log |
| CircuitPython | `tests/test_local.py` (mock) | Package build/check in the PyPI workflow | Manual bench; hardware-pending scenarios flagged |
| Qwiic Python | `tests/test_qwiic_sd_expansion_py.py` (mock) | Package build/check | Manual bench |
| MicroPython | `tests/test_driver.py` (mock) | Package build/check | Manual bench |
| ESP-IDF | Host stub tests (`tests/host/test_transaction_errors.cpp`, 39 tests): all 23 shared conformance scenarios plus transport errors, malformed frames, recovery and capability gates | `idf.py build` basic example | Manual bench |
| Zephyr | Host stub tests (`tests/host/test_microsdexp_errors.c`, 40 tests): all 23 shared conformance scenarios plus transport error/timeout mapping, malformed frame rejection, STATUS-poll timeout and retry, recovery, two-instance independence, capability gates, metadata guard and zero-write sync | `west build` quickstart | Manual bench |
| ESPHome | Host stub tests (`tests/host/test_component.cpp`, 33 tests): all 23 shared conformance scenarios plus discovery, blocking handles, queued operations, slow commits, timeouts, bounded reads and delegated entity setup | `esphome config` plus `esphome compile` | Manual bench; runtime entity tests tracked |

Minimum required suite for every change: the port's compile/build check must
pass; for the three Python ports the mock suite must also pass. A change that
touches storage, metadata or recovery also requires the hardware checks below
with a record in [validation/HARDWARE-TEST-LOG.md](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/validation/HARDWARE-TEST-LOG.md);
hardware-dependent steps stay open until they are executed. The ESP-IDF and
Zephyr host stub tests count as unit tests and are listed in this table.

A `pass` in the shared summary means the mock cell ran and passed. Compiled
ports never receive `pass` from a build or a host stub test: a scenario proven
by a port's host stub tests is shown as
`unit-pass: host stub tests (not mock)` only when `tests/conformance/coverage.json`
names the test symbol and the symbol exists in that port's harness source. A
scenario a port does not cover is shown as `not exposed: <reason>` with a
non-empty reason. Neither cell is counted as a mock pass, and a missing or
unknown coverage ID fails the runner.

The shared runner drives these twenty-three scenarios in each of the three
mock-driven Python ports (69 mock-driven cells). Each scenario has an owning
test with the same ID in its docstring and name; the runner maps the port
columns to those tests.

| Scenario | Expected behaviour | CircuitPython | Qwiic Python | MicroPython |
|---|---|---|---|---|
| `status-failed-short` | A failed STATUS read aborts the operation or leaves it pending; it is never treated as success. | `test_scenario_status_failed_short` | `TestSharedScenarios.test_scenario_status_failed_short` | `test_scenario_status_failed_short` |
| `nack-during-write` | A NACKed WRITE fails safely or retries; a later retry commits valid bytes and length. | `test_scenario_nack_during_write` | `TestSharedScenarios.test_scenario_nack_during_write` | `test_scenario_nack_during_write` |
| `interrupted-append` | A failed append reports an error, leaves the committed prefix readable and lets a retry succeed. | `test_scenario_interrupted_append` | `TestSharedScenarios.test_scenario_interrupted_append` | `test_scenario_interrupted_append` |
| `repeated-close-sync` | Repeated sync and close calls are idempotent and keep the committed bytes intact. | `test_scenario_repeated_close_sync` | `TestSharedScenarios.test_scenario_repeated_close_sync` | `test_scenario_repeated_close_sync` |
| `seek-eof-read` | Seek past EOF on a read handle is allowed; the next read returns empty with OK. | `test_scenario_seek_eof_read` | `TestSharedScenarios.test_scenario_seek_eof_read` | `test_scenario_seek_eof_read` |
| `mixed-read-write` | A read/write handle seeks, overwrites the selected range and preserves all other bytes. | `test_scenario_mixed_read_write` | `TestSharedScenarios.test_scenario_mixed_read_write` | `test_scenario_mixed_read_write` |
| `capability-reserved` | Truncated or reserved capability frames fail cleanly; reserved bits never enable features. | `test_scenario_capability_reserved` | `TestSharedScenarios.test_scenario_capability_reserved` | `test_scenario_capability_reserved` |
| `reboot-pending` | Reboot or abandonment clears pending work and invalidates cached capabilities. | `test_scenario_reboot_pending` | `TestSharedScenarios.test_scenario_reboot_pending` | `test_scenario_reboot_pending` |
| `pending-query-refusal` | While an async op is pending, legacy queries, `sync()`, sync open, seek, format and close calls, and `set_block_mode()` refuse locally with `INVALID` and send no transaction. | `test_scenario_pending_query_refusal` | `TestSharedScenarios.test_scenario_pending_query_refusal` | `test_scenario_pending_query_refusal` |
| `mode-switch` | Cached raw mode refuses file calls locally; a same-mode switch is a no-op that keeps the handle. | `test_scenario_mode_switch` | `TestSharedScenarios.test_scenario_mode_switch` | `test_scenario_mode_switch` |
| `multiple-addresses` | Modules at other runtime addresses keep independent state, handles and files. | `test_scenario_multiple_addresses` | `TestSharedScenarios.test_scenario_multiple_addresses` | `test_scenario_multiple_addresses` |
| `timeout-retry` | A wait timeout reports TIMEOUT; a later wait against advancing completion succeeds. | `test_scenario_timeout_retry` | `TestSharedScenarios.test_scenario_timeout_retry` | `test_scenario_timeout_retry` |
| `malformed-stream` | A short stream frame fails with INVALID and discards the partial data. | `test_scenario_malformed_stream` | `TestSharedScenarios.test_scenario_malformed_stream` | `test_scenario_malformed_stream` |
| `unexpected-bus-response` | A wrong-answer device is rejected and never adopted as the module. | `test_scenario_unexpected_bus_response` | `TestSharedScenarios.test_scenario_unexpected_bus_response` | `test_scenario_unexpected_bus_response` |
| `metadata-query-guard` | While a writable streaming session is open, metadata queries refuse locally with `INVALID`, zero bus traffic and no state change; read-only and append queries and the following `sync()` still work. | `test_scenario_metadata_query_guard` | `TestSharedScenarios.test_scenario_metadata_query_guard` | `test_scenario_metadata_query_guard` |
| `zero-write-sync` | A zero-write `sync()` returns success without polling and preserves a latched error; `close()` still performs the barrier. | `test_scenario_zero_write_sync` | `TestSharedScenarios.test_scenario_zero_write_sync` | `test_scenario_zero_write_sync` |
| `opdone-wrap` | An operation completing from `op_done` 255 to 0 succeeds; a reset status with `op_done` 0 and `IDLE` still times out. | `test_scenario_opdone_wrap` | `TestSharedScenarios.test_scenario_opdone_wrap` | `test_scenario_opdone_wrap` |
| `queue-full-overflow` | STATUS errors `ERR_QUEUE` and `ERR_OVERFLOW` map to `QUEUE_FULL` and `OVERFLOW`; a retry succeeds with data intact. | `test_scenario_queue_full_overflow` | `TestSharedScenarios.test_scenario_queue_full_overflow` | `test_scenario_queue_full_overflow` |
| `interrupted-streaming-write` | A failed second chunk keeps the committed prefix readable on close/reopen; retry leaves a consistent readable file. | `test_scenario_interrupted_streaming_write` | `TestSharedScenarios.test_scenario_interrupted_streaming_write` | `test_scenario_interrupted_streaming_write` |
| `read-prefetch-seek` | Read prefetch advances the module cursor; `seek()` moves back, reads exact bytes and `tell()` matches after each read. | `test_scenario_read_prefetch_seek` | `TestSharedScenarios.test_scenario_read_prefetch_seek` | `test_scenario_read_prefetch_seek` |
| `stale-capability-cache` | Reboot or malformed refresh clears cached capabilities; a gated call refuses locally with `UNSUPPORTED` and zero traffic; valid refresh restores the feature. | `test_scenario_stale_capability_cache` | `TestSharedScenarios.test_scenario_stale_capability_cache` | `test_scenario_stale_capability_cache` |
| `one-open-file` | A second open is refused locally with the documented error and no transaction; pending async refuses another submit; close then open succeeds. | `test_scenario_one_open_file` | `TestSharedScenarios.test_scenario_one_open_file` | `test_scenario_one_open_file` |
| `write-then-read-guard` | A read/write handle that wrote bytes and then started reading is still a writable session: metadata queries refuse locally with `INVALID` and zero bus traffic, and, where the port exposes `sync()`, it still waits for the written byte count. Read-only handles, append handles and a pure read stream with zero bytes written may query. | `test_scenario_write_then_read_guard` | `TestSharedScenarios.test_scenario_write_then_read_guard` | `test_scenario_write_then_read_guard` |

The runner counts 69 mock-driven cells (23 scenarios times 3 ports). Compiled
ports appear in `--summary` as either `unit-pass: host stub tests (not mock)`
or `not exposed: <reason>`, driven by `tests/conformance/coverage.json`, and
are never counted as mock passes.

## Required behaviour

| Area | Requirement |
|---|---|
| Addressing | Default `0x6E`; re-address in `0x6A`–`0x6F`; survive a bus rescan |
| Transactions | One command per transaction; repeated START for reads; STOP publishes a write |
| STATUS | Decode state, `result`, `error`, `txAvail` and `rxFree`; poll until `COMPLETE` or `ERROR` |
| Streaming | Drain `READ_FILE` / `LIST_DIR` while `TX_READY`; stop at `COMPLETE` or `ERROR` |
| Chunking | Respect the negotiated chunk size; a multi-chunk append is a committed prefix, not a transaction |
| Positioning | `SEEK (0x3C)` with origin `0` only, 64-bit `TELL (0x3D)`, resume `OPEN_RDWR (0x3E)` without truncating and 64-bit `FILE_SIZE64 (0x3F)`; lazy read priming so `open_read()` → `seek()` → `read()` works; reject a closed handle with `NO_FILE` and a non-zero origin locally with `INVALID`; cache the cursor and refresh it with `TELL` after a 5 s idle gap |
| Paths | Path semantics checked in each port suite (not one of the 23 runner-indexed scenarios): `/` separator with optional leading `/`; trailing `/` = directory; `/` alone is root; 259-byte cap checked in bytes before I2C; 8.3 names compare case-insensitively, long names as stored; backslash and `.`/`..` bytes pass through unchanged; no host-side folding or alias generation |
| Metadata | `MAKE_DIR`, `REMOVE_DIR`, `REMOVE_FILE`, `IS_DIRECTORY`, `FILE_EXISTS`, `LIST_DIR` |
| Clock | Write and read the six-byte software RTC; reject out-of-range fields locally |
| Capabilities | Port suites cover missing and malformed frames; shared runner scenario `capability-reserved` covers truncated and reserved frames. Read and CRC-check the 32-byte frame; validate `storage_mode` (byte 21, `0` file or `1` raw) and use `pin_name_scheme` and `pin_valid_modes[]` (bytes 23–29), with the documented fallback when masks are zero; malformed frames are discarded and optional bits are required before optional operations |
| Storage mode | Report `storage_mode`; where the port exposes raw block access, gate file and raw calls on the cached mode and reject a mismatch before I2C traffic; ports without a raw API refuse file-tier calls in cached raw mode. See the [raw block mode guide](../docs/raw-block-mode.md) |
| Pins | Mode read wire order slots 0..5 (PA5, PA6, PA7, PA0, PA1, PA4); fixed six-pin names with scheme `1`; `0xFF` means absent; reject a mode the pin does not advertise |
| Formatting | `FORMAT` accepts modes `0` auto, `1` force FAT and `2` force exFAT; reject other values locally |
| Errors | Map module error codes to the port's public error type; no silent success on a short frame |
| Timeouts | Scale with the bus clock, never below the base; `FORMAT` uses its own budget |

## Port validation commands and what they prove

| Port | Directory | Native validation command | What it proves |
|---|---|---|---|
| Arduino | `ports/Arduino` | Host stubs: `g++ -std=c++17 -Wall -Wextra -Itests/host/stubs -I../../tests/conformance -I src tests/host/test_file_api.cpp src/I2C_microSD_Expansion.cpp -o /tmp/arduino_host && /tmp/arduino_host`; compile check: `pio ci ports/Arduino/examples/QuickStart/QuickStart.ino --lib=ports/Arduino --board=esp32dev` | Host stub tests (30 cases, including all 23 shared conformance scenarios) plus Tiny sync/query (1 case) and compile check for the library and quickstart sketch; no host mock suite. |
| CircuitPython | `ports/CircuitPython` | `cd ports/CircuitPython && python tests/test_local.py` | Mock-driver suite plus shared conformance scenarios; does not prove hardware timing or card media. |
| Qwiic Python | `ports/qwiic_Py` | `cd ports/qwiic_Py && python tests/test_qwiic_sd_expansion_py.py` | Mock-driver unittest suite plus shared conformance scenarios; does not prove hardware timing or card media. |
| MicroPython | `ports/MicroPython` | `cd ports/MicroPython && PYTHONPATH=. python tests/test_driver.py` | Mock-driver suite plus shared conformance scenarios; does not prove hardware timing or card media. |
| ESP-IDF | `ports/ESP-IDF` | `g++ -std=c++17 -DI2CSD_HOST_TEST -Itests/host/stubs -I../../tests/conformance -Ii2c_microsd_expansion/include tests/host/test_transaction_errors.cpp i2c_microsd_expansion/src/I2C_microSD_Expansion.cpp -o /tmp/i2csd_idf_host && /tmp/i2csd_idf_host`; release build: `idf.py build` on the basic example | Host stub unit tests (39 cases, including all 23 shared conformance scenarios) for transport errors, frames, recovery, instances, capability gates, metadata guard and zero-write sync; native build check; no full mock suite or hardware timing proof. |
| Zephyr | `ports/Zephyr` | `gcc -std=iso9899:2011 -DCONFIG_MICROSDEXP_ASYNC=1 -Itests/host/stubs -I../../tests/conformance -Iinclude -Isrc tests/host/test_microsdexp_errors.c src/microsdexp.c -o /tmp/i2csd_zephyr_host && /tmp/i2csd_zephyr_host`; release build: `west build` quickstart | Host stub unit tests (40 cases, including all 23 shared conformance scenarios) for transport errors, frames, polling, recovery, instances, capability gates, metadata guard and zero-write sync; native build check; no full mock suite or hardware timing proof. |
| ESPHome | `ports/ESPHome` | Host stubs: `g++ -std=c++17 -Wall -Wextra -Itests/host/stubs -I../../tests/conformance -Icomponents/i2c_microsd_expansion components/i2c_microsd_expansion/i2c_microsd_expansion.cpp tests/host/test_component.cpp -o /tmp/esphome_host && /tmp/esphome_host`; `esphome config examples/quickstart.yaml`; for C++ changes also `esphome compile examples/quickstart.yaml` from a temporary copy | Host stub unit tests (33 cases, including all 23 shared conformance scenarios) for blocking handles, queued operations, slow commits, NACKs, timeouts, bounded reads, metadata guard, capability gates, pending refusal and two instances; schema/config validity and compile; does not prove runtime storage behaviour. |

### Not covered by automated checks

- **Arduino:** host stub tests cover all 23 shared conformance scenarios plus
  the file API, metadata guard, write-then-read query/sync guard, zero-write
  sync, pending-async refusal and query refusals. Runtime timing, close/sync ordering, two-instance isolation,
  shared-bus clock ownership and non-reentrancy need a board and the module.
- **ESP-IDF:** host stub tests cover all 23 shared conformance scenarios plus
  transport error mapping, failed STATUS and malformed capability frames,
  recovery, two-instance state, local capability gates and the write-then-read
  query/sync guards. There is no full
  mock suite outside the shared scenarios; timing and physical card recovery
  need a board and the module.
- **Zephyr:** host stub tests cover all 23 shared conformance scenarios plus
  transport error mapping, malformed frames, STATUS-poll timeout and retry,
  recovery, two-instance state, local capability gates, metadata query guard,
  write-then-read query/sync guard and zero-write sync. There is no full mock suite; storage operations, timing and
  card recovery need a board and the module.
- **ESPHome:** host stub tests cover all 23 shared conformance scenarios plus
  discovery, blocking handles, queued operations, slow commits, timeouts,
  bounded reads, write-then-read query guard and two-instance isolation; entity updates, disconnect/reconnect
  and runtime storage operations need a board and the module.
- **All ports:** the mock suites do not prove physical bus timing, card media
  behaviour, power loss or the electrical limits of the module.

## Hardware checks

The host-side suites use a mock module. For a change that touches storage,
metadata or recovery, run these checks on a real module and card and record
the result in [validation/HARDWARE-TEST-LOG.md](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/validation/HARDWARE-TEST-LOG.md):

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

The power-cut item cannot be automated over I2C alone: the host cannot remove
the module's power over the bus. A bench relay can switch module VIN; the
23 December 2026 MicroPython manual bench used a relay on the ESP32 bench board
for its power-cut tests. Record the result of each cut in the test log or the
dated validation record.
