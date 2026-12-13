# Bench summary

The I²C microSD Expansion is tested on physical hardware: the module, a FAT
card and one board per host library. This page summarises the record. It is a
product summary, not a release log.

## Results

| Measure | Result |
|---|---|
| Test executions | 2,753 |
| Passed | 2,670 |
| Failed, kept in the record | 83 |
| Lifetime pass rate | 97.0% |
| Full-suite runs (25 or more tests) | 57 |
| Full-suite pass rate | 99.7% |
| Latest full run | 28 / 28 |
| Last 12 full-suite runs (current release) | 100% |
| Host-suite checks | 125, zero failures |
| Board-matrix cells | 24 decided: 15 pass, 0 fail, 9 halted, 0 blocked |

A run is one execution of a named suite. A test passes only when its assertion
holds. A full-suite run has 25 or more tests. A failed test stays in the record;
the lifetime rate includes the early exploratory runs. The last 12 full-suite
runs of the current release finished with no failures; the latest full run is
28 / 28. The full record is the project's validation report; this page keeps the
headline figures.

The board matrix counts one result per library per board. A halted cell is a
combination with no runtime on that board, such as CircuitPython on a board
without a CircuitPython build. A halted cell is never counted as a pass. The
mock suites are listed separately: they catch regressions and are never counted
as hardware evidence.

## Version span

The record covers all seven host libraries at these versions:

| Library | Version |
|---|---|
| Arduino | 0.1.59 |
| CircuitPython | 1.0.20 |
| Qwiic Python | 1.0.21 |
| MicroPython | 1.0.8 |
| ESP-IDF | 0.1.4 |
| Zephyr | 1.0.4 |
| ESPHome | 0.1.2 |

Versions released after this table have not yet been through the bench. The
table names the last set that was: releases after it are covered by their own
port test suites, which is a compile and mock gate, not hardware evidence, until
a bench run adds them here. Five of the newer releases have such a run; see the
wave bench below.

## Wave bench — the 0.1.60+ wave

The 0.1.60+ wave changed the async file state, the file-handle view and the
read-prime handling in the Arduino, ESP-IDF, Zephyr, CircuitPython, Qwiic Python
and MicroPython ports. Six of those ports were benched on 13 December 2026,
each against a module with a FAT16 card:

| Library | Version | Host and bus | Module | Result |
|---|---|---|---|---|
| Arduino | 0.1.62 | ESP32, 400 kHz | `v18.12.86` | 32 checks, 0 failed |
| CircuitPython | 1.0.21 | ESP32-S3, 1 MHz | `v18.12.81` | 26 checks, 0 failed, 17.4 s |
| Qwiic Python | 1.0.22 | ESP32-S3, 1 MHz | `v18.12.81` | 30 checks, 0 failed, 15.8 s |
| ESP-IDF | 0.1.5 | ESP32-S3, 400 kHz | `v18.12.81` | diagnostics report, `Communication: OK` |
| MicroPython | 1.0.9 | ESP32-S3, 1 MHz | `v18.12.81` | 22 checks, 0 failed, 18.6 s |
| Zephyr | 1.0.5 | ESP32-S3, 100 kHz | `v18.12.81` | health report, `Communication: OK` |

Every run except Zephyr's wrote 64 KiB and read it back byte for byte, with
CRC32 `D660AF09` and no mismatch, and removed its own file. The Arduino run took 2,794 ms to
write; the CircuitPython, Qwiic and MicroPython figures are host-side Python
timings, not a throughput benchmark. Each run also covered the module identity
and banner, the capability frame, the card and volume read, directory listings
and the error surface, including a listing straight after a refused open.

The ESP-IDF run is the example's own health report: it reports the pins it was
built for (`SDA=2 SCL=1`), the module banner, the capability frame, a 31-byte
read back of the file it wrote, and `Communication: OK`. The module on that
harness is at `v18.12.81`, which is older than the `v18.12.86` on the ESP32
harness; the version is printed in the table rather than merged.

The Zephyr run is the quickstart sample's own sequence on the same harness: it
wrote `/zephyr.txt`, appended a second line, read the 30 bytes back, confirmed
the file exists, and printed the diagnostics report that ends
`Communication: OK`. The overlay for that board runs the bus at 100 kHz, which
is the speed the report prints. ESPHome did not change in this wave, so the
version table above still covers it at 0.1.2.

One line in the Zephyr log comes from the platform, not from this library, and
the page states it rather than hiding it. At every boot the Zephyr image logs
`Detected size(4096k) larger than the size in the binary image header(2048k)`
and then uses 2 MB, because the size it compares is the ROM's flash record and
Zephyr's boot path leaves that at its 2 MB default. Neither sample setting that
looks relevant changes it: `CONFIG_ESPTOOLPY_FLASHSIZE_4MB` was built, flashed
and booted on this board and the line stayed, and `CONFIG_FLASH_SIZE` is not
overridable from a sample fragment (the build kept 8388608). The sample itself
lives inside the first 1 MB, so the clamp does not reach it. Read the Zephyr row
as a health run on a 4 MB part whose upper 2 MB Zephyr does not address.

## Evidence index

Each port's repository holds the suite that produced its result. The suites
cover the same module over the same wire protocol: file and directory
operations, error paths, pin and bit-bang functions, and a throughput check
where the host supports one.

| Library | Suite |
|---|---|
| Arduino | Full and tiny file-core suites |
| CircuitPython | Portable driver suite and board run |
| Qwiic Python | Portable driver suite and host run |
| MicroPython | Portable driver suite and board run |
| ESP-IDF | Example build and board run |
| Zephyr | Sample build and board run |
| ESPHome | Example compile and board run |
