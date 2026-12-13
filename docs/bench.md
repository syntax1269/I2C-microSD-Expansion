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
a bench run adds them here. The Arduino port at 0.1.62 is the first of them; see
the wave bench below.

## Wave bench — Arduino 0.1.62

The 0.1.60+ wave changed the async file state, the file-handle view and the
read-prime handling in the Arduino, ESP-IDF, Zephyr, CircuitPython, Qwiic Python
and MicroPython ports. The Arduino port at 0.1.62 was benched on 13 December
2026 on the ESP32 harness (SDA GPIO21, SCL GPIO22, 400 kHz) against a bridge at
firmware `v18.12.86` with a FAT16 card:

| Measure | Result |
|---|---|
| Bench checks | 32 passed, 0 failed |
| 64 KiB round trip | CRC32 `D660AF09`, 0 mismatches, 2,794 ms to write |
| Bridge banner | `v18.12.86` |
| Capabilities frame | rev 2, firmware 18.12.86, featuresA `00000900`, featuresB `00000400` |
| Card | FAT16, 3,862,528 sectors |

The run covers the module identity, the card and volume read, a 64 KiB write
and read back with a matching CRC, directory listings, the error surface, the
pin, ADC, temperature and clock calls, and a recovered listing after a refused
open. The other six ports have no bench run at their wave versions yet. ESPHome
did not change in this wave, so the table above still covers it at 0.1.2.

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
