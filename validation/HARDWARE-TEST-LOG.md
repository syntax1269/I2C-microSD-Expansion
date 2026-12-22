# Hardware test record template

**Record template — not evidence.** This file is a blank template; it contains
no dated physical test results. Use it to copy fields into a new dated record
and link completed summaries from
[docs/validation-evidence.md](../docs/validation-evidence.md).

Use this template for every test run on physical hardware. Copy the table rows
into a new dated record; keep the headings so a reader can compare runs.

> **Warning:** Destructive tests (format, overwrite, rename/remove, raw block
> writes, power cuts during writes) must run only on disposable media. Never
> put module-chip names, COM port names, firmware filenames or internal paths
> in a completed public record; use generic labels and keep raw logs outside
> this repository. A completed record is a summary of one run, not a guarantee
> about other cards, hosts or conditions.

## Run identity

| Field | Value |
|---|---|
| Date | `<YYYY-MM-DD>` |
| Operator | `<name or initials>` |
| Release / library version | `<version>` |
| Public commit | `<git commit>` |
| Module firmware version | `<version banner>` |
| Board revision / layout | `<board revision, six-pin layout>` |
| Test ID | `<suite or check name>` |

## Host environment

| Field | Value |
|---|---|
| Host board / MCU | `<host board>` |
| Operating system | `<OS and version>` |
| Toolchain / runtime | `<toolchain and version>` |
| Port and version | `<port name and version>` |

## Storage media

| Field | Value |
|---|---|
| SD-card manufacturer / model / CID | `<identity or generic label>` |
| Capacity | `<GiB>` |
| Filesystem | `<FAT16, FAT32 or exFAT>` |
| Formatting options | `<format mode or host format>` |
| Disposable-media flag | `<yes/no>` |

## Electrical and bus

| Field | Value |
|---|---|
| I²C frequency | `<100 kHz, 400 kHz or 1 MHz>` |
| Wiring length | `<length>` |
| Pull-up values | `<on-module 3.3 kΩ, host pull-ups or cut traces>` |
| Supply voltage and source | `<3.3 V or 5 V, one supply only>` |
| Expansion-pin load | `<none, LED + resistor, level shifter, other>` |

Never apply 5 V to an expansion pin. Expansion pins are direct 3.3 V pins and
are not 5 V tolerant; absolute maximum is VDD + 0.3 V (3.6 V at VDD = 3.3 V).

## Test result

| Field | Value |
|---|---|
| Duration | `<seconds>` |
| Operation count | `<count>` |
| Transfer sizes | `<bytes per operation>` |
| CRC / pattern check | `<pass/fail and method>` |
| Timeouts | `<count>` |
| Retries | `<count>` |
| Errors | `<count and error names>` |
| Overall result | `<pass/fail>` |

## Conditions and recovery

| Field | Value |
|---|---|
| Test conditions | `<temperature, cable, card state, other>` |
| Interruptions | `<none, host stop, power cut, card removal>` |
| Recovery behaviour | `<observed state after restart or retry>` |
| Observations | `<short factual notes>` |

## Provenance

| Field | Value |
|---|---|
| Raw logs / results | `<where the raw record is kept outside this repository>` |
| Reproducibility steps | `<command or procedure reference>` |
| Result scope | `<this revision only>` |

## Current revision versus lifetime aggregate

Record current-revision results in the table above. Keep lifetime aggregates
separate: a lifetime total combines runs from different firmware releases,
boards, cards and test suites and must never be presented as a result for the
current revision.

| Scope | Firmware / version | Date range | Runs | Result |
|---|---|---|---|---|
| Current revision | `<firmware and library version>` | `<single date or range>` | `<count>` | `<pass/fail>` |
| Lifetime aggregate | `<version span>` | `<start to end>` | `<count>` | `<rate or summary>` |

## Example filled row (placeholders only)

| Field | Example |
|---|---|
| Run identity | `2026-01-01` / `<operator>` / `<library version>` / `<commit>` / `<firmware version>` / `<board revision, six-pin layout>` / `file-roundtrip` |
| Host environment | `<host board>` / `<OS>` / `<toolchain>` / `<port and version>` |
| Storage media | `<card label>` / `<GiB>` / `<filesystem>` / `<format mode>` / `disposable: yes` |
| Electrical and bus | `400 kHz` / `<length>` / `on-module 3.3 kΩ` / `3.3 V` / `LED + resistor` |
| Test result | `<duration>` / `<operations>` / `<sizes>` / `pattern pass` / `0` timeouts / `0` retries / `0` errors / `pass` |
| Conditions and recovery | `<conditions>` / `none` / `not applicable` / `<notes>` |
| Provenance | Raw record kept outside this repository; `<reproducibility step>`; current revision only |
