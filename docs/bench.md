# Bench summary

The I²C microSD Expansion is tested on physical hardware: the module, a FAT
card and one board per host library. This page summarises the record. It is a
product summary, not a release log. Record new runs with the
[hardware test record template](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/validation/HARDWARE-TEST-LOG.md). Keep
current-revision results separate from lifetime aggregates: the totals below
span several firmware releases, boards and cards.

## Results

| Measure | Scope | Result |
|---|---|---|
| Bench runs | Lifetime aggregate (several firmware releases, boards and cards) | 944 (664 structured runs + 280 log-only runs) |
| Test executions | Lifetime aggregate | 5,569 |
| Passed | Lifetime aggregate | 5,326 |
| Failed, kept in the record | Lifetime aggregate | 243 |
| Lifetime pass rate | Lifetime aggregate | 95.6% |
| Full-suite runs (25 or more tests) | Lifetime aggregate | 95 |
| Full-suite pass rate | Lifetime aggregate | 99.7% |
| Latest full run | Current revision at 17 December 2026, firmware v19.11.00 | 31 / 31 |
| Last 12 full-suite runs | Aggregate at 17 December 2026, firmware span v19.11.00 and earlier | 361 / 363 (99.4%) |
| Latest full-run firmware | Current revision at 17 December 2026 | v19.11.00 (91 builds in the record) |
| Latest full-run peak write / read | Current revision at 17 December 2026, firmware v19.11.00 | 54.8 / 50.7 KB/s |
| Host-suite checks | Record aggregate | 125, zero failures |
| Board-matrix cells | Record aggregate | 24 decided: 15 pass, 0 fail, 9 halted, 0 blocked |

The [validation evidence index](validation-evidence.md) maps these dated results
to per-port, per-feature, storage-media and bus-rate labels. Labels distinguish
**Hardware tested**, **Mock tested**, **Build/compile checked**, **Procedure
pending** and **Not exposed**; a current manifest version with no exact record
is marked not yet tested at that version.

A run is one execution of a named suite. A test passes only when its assertion
holds. A full-suite run has 25 or more tests. A failed test stays in the record;
the lifetime rate includes the early exploratory runs. Of the 944 bench runs,
664 carry structured per-test results and 280 are log-only transcripts recovered
from their result-summary block. The latest full-suite run passed 31 of 31 tests
on firmware v19.11.00; the last 12 full-suite runs passed 361 of 363 tests. The
full record is the project's validation report; this page keeps the headline
figures.

The board matrix counts one result per library per board. A halted cell is a
combination with no runtime on that board, such as CircuitPython on a board
without a CircuitPython build. A halted cell is never counted as a pass. The
mock suites are listed separately: they catch regressions and are never counted
as hardware evidence.

## Version span

The record covers all seven host libraries at these versions:

| Library | Version |
|---|---|
| Arduino | 0.1.67 |
| CircuitPython | 1.0.24 |
| Qwiic Python | 1.0.25 |
| MicroPython | 1.0.13 |
| ESP-IDF | 0.1.9 |
| Zephyr | 1.0.9 |
| ESPHome | 0.1.5 |

Every version in this table was checked on the ESP32 harness on
17 December 2026 with its file-position example and its wrong-mode guard test,
against firmware `v19.12.00`; see the file-position bench below. Earlier, six
ports were benched at their 0.1.60+ wave versions on 13 December 2026:
Arduino 0.1.62, CircuitPython 1.0.21, Qwiic Python 1.0.22, ESP-IDF 0.1.5,
MicroPython 1.0.9 and Zephyr 1.0.5. See the wave bench below.

The capability-vocabulary releases — Arduino 0.1.68, CircuitPython 1.0.25,
Qwiic Python 1.0.26, MicroPython 1.0.14, ESP-IDF 0.1.10, Zephyr 1.0.10 and
ESPHome 0.1.6 — changed capability constants, documentation and Python
`supports_b()` validation. They were checked with the port suites, compile-time
tests and toolchain builds; the hardware record above stays at the versions
that ran the file-position bench. Arduino 0.1.69 documents `writePushes()` and
`writeNacks()` and resets those counters in `begin()`; it was checked with the
Arduino build, an ESP32 hardware test and the fast gate. CircuitPython 1.0.26,
Qwiic Python 1.0.27 and MicroPython 1.0.15 keep an open file when
`set_block_mode()` is a no-op; the three ports were checked with the port
suites, and MicroPython also with an ESP32 hardware test.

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

The Arduino, CircuitPython, Qwiic Python and MicroPython runs wrote 64 KiB and
read it back byte for byte, with CRC32 `D660AF09` and no mismatch, and removed
their own file. The Arduino run took 2,794 ms to write; the CircuitPython, Qwiic
and MicroPython figures are host-side Python timings, not a throughput
benchmark. Those four runs also covered the module identity and banner, the
capability frame, the card and volume read, directory listings and the error
surface, including a listing straight after a refused open. The ESP-IDF and
Zephyr runs are the examples' own shorter health reports, described next.

The ESP-IDF run is the example's own health report: it reports the pins it was
built for (`SDA=2 SCL=1`), the module banner, the capability frame, a 31-byte
read back of the file it wrote, and `Communication: OK`. The module on that
harness is at `v18.12.81`, which is older than the `v18.12.86` on the ESP32
harness; the version is printed in the table rather than merged.

The Zephyr run is the quickstart sample's own sequence on the same harness: it
wrote `/zephyr.txt`, appended a second line, read the 30 bytes back, confirmed
the file exists, and printed the diagnostics report that ends
`Communication: OK`. The overlay for that board runs the bus at 100 kHz, which
is the speed the report prints. ESPHome did not change in this wave; its current
0.1.5 release is covered by the file-position bench below.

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

## File-position bench — 17 December 2026

All seven host libraries were tested on the ESP32 harness with the
module at `v19.12.00` and a card. Each port ran its new file-position
example: write a 16-byte file, reopen it read/write, seek to offset 8, write
4 bytes, close, ask TELL for the cursor, read at offsets 8 and 12, check the
size and confirm the whole file (`01234567LATECDEF`). The example prints the
cursor after close because TELL returns the worker's cursor snapshot, which
moves when the write commits (12), not before close (8). The
[protocol reference](Protocol-Reference.md) pins when the snapshot is fresh
(after `SEEK`, a returned `sync()` or a completed `CLOSE_FLUSH`); the
24 December bench below records a `TELL` immediately after a write that
returned the pre-write cursor on two ports.

| Library | Version | File-position example | Raw-mode guard |
|---|---|---|---|
| Arduino | 0.1.67 | PASS | PASS |
| CircuitPython | 1.0.24 | PASS | PASS |
| Qwiic Python | 1.0.25 | PASS | PASS |
| MicroPython | 1.0.13 | PASS | PASS |
| ESP-IDF | 0.1.9 | PASS | PASS |
| Zephyr | 1.0.9 | PASS | PASS |
| ESPHome | 0.1.5 | PASS | PASS |

The raw-mode guard test put the module in raw mode (`BLOCK_MODE 1`,
capability frame `mode=1`) and called file operations from each port. Every
port refused them with `WRONG_MODE` (11); the Arduino, ESP-IDF, Zephyr and
ESPHome ports now do this locally from the cached capability frame before any
bus traffic. The module was returned to file mode (`BLOCK_MODE 0`) afterwards.
The ESPHome example was compiled with ESPHome 2026.12.1 against ESP-IDF 6.1.1
and flashed to the harness.

The bench runner now records SEEK and TELL as the `seek-tell` test. The
17 December `capability-frame` + `seek-tell` run passed 2/2 and the
`async-256b-roundtrip` run passed 1/1, both against firmware `v19.12.00`; the
refreshed bench record lists `seek-tell` at 1/1 and includes these runs in its
timeline.

## VFS-facade bench — 17 December 2026

MicroPython 1.0.13 ran the VFS facade on the ESP32 harness against firmware
`v19.12.00` and a card: write, append and read back (`hello world!`), `stat`,
`statvfs`, directory create and list, file and directory remove, single-open
`EMFILE`, missing-file `ENOENT`, read-only `EROFS`, `rename` `ENOTSUP` and the
cached-frame raw-mode refusal all passed; the separate raw-mode guard test also
passed with the module switched to raw mode (table above). A protocol probe on
the same setup confirmed that `FILE_SIZE`, `FILE_SIZE64`, `FILE_EXISTS` and
`IS_DIRECTORY` are accepted while a file is open and leave an open read stream
intact. During an open write session the two size queries report the last
closed size (0 for a new file), and any query replaces the `STATUS.result`
latch, so the probe's write-progress `sync()` timed out until `CLOSE_FLUSH`
closed the file (the file was intact, 6 bytes).

## Review 9a bench — 21–22 December 2026

Current-version checks ran on disposable cards with module firmware `v19.12.8`
and central source commit `d1b7f2d`, all at 1 MHz unless noted. Supply was the
bench USB 3.3 V rail (voltage not metered). Private raw logs were kept outside
the public repository.

| Port / bench | Version | Board / runtime | Card | Result |
|---|---|---|---|---|
| CircuitPython | 1.0.31 | RP2040-Zero, CircuitPython 11.0.0 | exFAT, 31,272,960 sectors (15,270 MiB), 12 MHz card SPI | Functional 26 PASS / 0 FAIL; raw-safety 24 PASS / 0 FAIL (details in procedure table); 64 KiB CRC `D660AF09` |
| Qwiic Python | 1.0.33 | RP2040-Zero, CircuitPython 11.0.0 | exFAT, 31,272,960 sectors | Functional 24 PASS / 1 FAIL (bench check accepts only FAT12/16/32 for `CARD_INFO.fat`, so exFAT `fat=64` failed; file/data and API checks passed); raw-safety 21 PASS / 0 FAIL (details in procedure table) |
| MicroPython | 1.0.23 | ESP32-D0WD-V3, MicroPython v1.29.0, SCL=GPIO22/SDA=GPIO21 | FAT16, 1,984,000 sectors (968.8 MiB), 12 MHz card SPI | Raw/VFS 25 PASS / 1 FAIL (details in procedure table; last sector 1,983,999 read/verify failed with `CARD_ERR` 4). Separate 256 B file roundtrip passed at 100 kHz, 400 kHz and 1 MHz |
| ESPHome | 0.1.11 | ESP32-D0WD-V3 (ESP-IDF 6.1.1) and ESP8266EX ESP-01S, ESPHome 2026.12.1, 100 kHz | ESP32: FAT16 1,015,808,000 B; ESP8266: FAT16 1,967,128,576 B | Runtime monitor PASS on both (21 Dec 2026): queued write/append/read, 8-append load, busy reject, module restart unavailable/restored, raw-reboot NACK error, missing-module build, shortened-deadline timeout build; ESP8266 slow queued format 6.09 s. Details below |
| Arduino | 0.1.76 | ESP32-S3 Super Mini (`Wire.begin(2,1)`), USB CDC | not reached | Build/upload attempted; application run not captured because host resets landed in ROM download `boot:0x23`. Not counted as a hardware run |

Raw-mode safety procedure results are in the
[raw block mode safety procedure](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/validation/RAW-MODE-SAFETY.md): executed
rows pass except `raw-boundary`, which is partial because of the MicroPython
1 GB last-sector failure above. At the time of that rerun,
`raw-power-mode-switch` and `raw-power-block-write` were `<pending>` because
no manual power cut had been performed; both rows were recorded for MicroPython
on 23 December 2026 (below), and remain pending for CircuitPython and Qwiic
Python. FAT16, FAT32 and exFAT have dated physical coverage; the 4 GiB
`FILE_SIZE64` boundary, ESP-IDF 0.1.19 and Zephyr 1.0.17 remain untested at
the time of that rerun. The 24 December exFAT bench below later covered the
6.05 GB exFAT file-size test on CircuitPython 1.0.32, Qwiic Python 1.0.34 and
ESP-IDF 0.1.19, and the 4 GiB `FILE_SIZE64` boundary on CircuitPython 1.0.32,
Qwiic Python 1.0.34, ESP-IDF 0.1.19 and MicroPython 1.0.25; Zephyr 1.0.17
remains untested.

The ESPHome 0.1.11 runtime monitor ran on 21 December 2026 with ESPHome
2026.12.1 at 100 kHz on two nodes against module firmware `v19.12.8`: an
ESP32-D0WD-V3 (ESP-IDF 6.1.1,
FAT16 card 1,015,808,000 B) and an ESP8266EX ESP-01S (FAT16 card
1,967,128,576 B). Both nodes passed the 32-entity monitor: queued 1024-byte
write, append and read with pattern check (`first=3 last=252 sum=130560`), a
second submit refused with `INVALID` while busy, eight back-to-back queued
appends, module restart with unavailable entities (`card_present=false`, text
`unknown`, numeric `NAN`) then restoration, a raw module reboot during a queued
append producing `ERROR`/`CARD` with busy cleared and recovery, and monotonic
uptime with unchanged reset reason. Under the sustained queued load the
per-second loop gap peaked at 37 ms (ESP8266) and 33 ms (ESP32); API
`device_info` RTT replies had no errors (max 134.7 ms and 40.2 ms) and ICMP
ping had no failures. A test-only shortened-deadline build (100 ms queued
deadline) produced `ERROR`/`CARD` on two queued reads with busy cleared and a
21 ms loop gap. The missing-module build (no module on the configured I2C pins)
published `card_present=false`, firmware/type/features `unknown`, numeric
`NAN`, refused a queued submit, and stayed network-responsive. On the ESP8266
node a queued format of the 1.8 GiB card completed in 6.09 s with a 25 ms loop
gap, 50 API replies with no errors and a successful write/read after format.
Physical card removal (missing-card) was not performed; the unavailable path
was exercised by module absence and restart. The monitor found and the 0.1.11
component fixed three runtime issues: read drains above 127 bytes failed on
the 128-byte I2C bus buffer; closing a prefix read left stale TX bytes keeping
STATUS at `TX_READY`; and `reboot()` now publishes unavailable entities
immediately. The monitor build used a test-only raw reboot helper for NACK
injection; the public component has no test-only fault API.

## 22 December 2026 verification rerun

Current-version reruns after the Review 10 fixes ran on disposable cards with
module firmware `v19.12.8` and central source commit `536eeda`, at 1 MHz unless
noted. Supply was the bench USB 3.3 V rail (voltage not metered). The 21–22
December record above remains as history.

| Port / bench | Version | Board / runtime | Card | Result |
|---|---|---|---|---|
| CircuitPython | 1.0.32 | RP2040-Zero, CircuitPython 11.0.0 | exFAT, 31,272,960 sectors | Raw-safety 24 PASS / 0 FAIL (10 raw/file cycles, file guards, 3-sector CRC, LBA 0 and last-sector write/verify, invalid LBAs, block device, FAT32 recovery, VFS mount/write/read/unmount, final raw→file). Write-session VFS `stat()` `EIO` behavior is covered by host tests |
| Qwiic Python | 1.0.34 | RP2040-Zero, CircuitPython 11.0.0 | exFAT, 31,272,960 sectors | Functional 25 PASS / 0 FAIL (the bench check now accepts exFAT `fat=64`); raw-safety 21 PASS / 0 FAIL. Write-session VFS `stat()` `EIO` behavior is covered by host tests |
| MicroPython | 1.0.24 | ESP32-D0WD-V3, MicroPython v1.29.0, SCL=GPIO22/SDA=GPIO21 | FAT16, 1,984,000 sectors | Raw/VFS 25 PASS / 1 FAIL: the last sector 1,983,999 read/verify failed with `CARD_ERR` 4. A diagnostic probe read 512 B correctly from every lower tested LBA (1,983,998 down to 1,983,872), got `CARD_ERR` 4 on the last sector read, saw write return True and readback fail `CARD_ERR` 4, and got `INVALID` 6 on LBAs 1,984,000 and `0xFFFFFFFF`. Cross-card and cross-host isolation controls were not completed; the last-LBA cause remains open |
| ESPHome | 0.1.12 | ESP32-D0WD-V3 (ESP-IDF 5.4.5, ESPHome 2026.12.1, 100 kHz) and ESP8266EX ESP-01S (ESPHome 2026.12.1, 100 kHz) | ESP32: FAT16 1,015,808,000 B; ESP8266: FAT16 1,967,128,576 B | Full 32-entity runtime monitor PASS on both nodes (queued write/append/read, busy reject, 8-append load, module restart unavailable/restored, raw-reboot NACK error, network and reset-reason checks). The ESP8266 node passed on retry after transient Wi-Fi ping/API timeouts in two earlier attempts. Physical card removal and manual module power cuts were not performed |

At the time of the 22 December rerun, manual power-cut raw rows were
`<pending>`, and physical card removal and ESPHome module power cuts had not
been performed. The 23 December manual bench below later covered MicroPython
power cuts and card removal. No atomic-write guarantee is claimed.

## Manual power-cut and card-removal bench — 23 December 2026

MicroPython 1.0.24 ran a guided manual bench on 23 December 2026: 14 PASS /
0 FAIL. The fields from the
[hardware test record template](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/validation/HARDWARE-TEST-LOG.md)
are recorded below; fields the run did not record are marked not recorded.

| Field | Value |
|---|---|
| Run identity | 2026-12-23; operator not recorded; MicroPython 1.0.24; public commit `4c9c21d`; module firmware `v19.12.8`; protocol revision 2; suite: manual power-cut and card-removal bench (14 tests) |
| Host environment | ESP32-D0WD-V3, MicroPython v1.29.0 on 2026-08-24, SCL=GPIO22/SDA=GPIO21; port MicroPython 1.0.24; host PC operating system not recorded |
| Storage media | FAT16 card, 1,984,000 sectors (968.8 MiB); manufacturer, model, CID and prior formatting not recorded; disposable card; the interrupted `power-format` test issues `format(0)` |
| Electrical and bus | I²C 1 MHz; 3.3 V bench supply switched at module VIN by a relay controlled by ESP32 GPIO17 (voltage not metered); wiring length, pull-ups, ambient temperature and cable not recorded; expansion pins unused |
| Test result | Duration 413 s (21:12:15–21:19:08); 14 tests, 14 PASS / 0 FAIL; transfers: 1024-byte chunks in a 1024 KB baseline write and read, 512-byte raw sectors, smaller file and directory metadata operations; pattern checks passed on the baseline (no mismatch) and on the raw sector 1001 write/readback; timeout, retry and lower-level error counts not recorded |
| Conditions and recovery | Interruptions: nine relay power cuts (module VIN off for 10 s) and four manual card removals; recovery: for every interrupted test the module restarted, the card remounted and a file write, readback and remove round trip passed without formatting the card (the runner labels this `consistent`); no filesystem checker was run; no atomic-write guarantee is claimed |
| Provenance | Raw logs and JSON kept outside the public repository; procedure: guided bench with a 1024 KB baseline, the nine power-cut points and four card-removal points listed below; result scope: this revision, board, card and run only |

For the nine power-cut tests, a relay controlled by GPIO17 on the ESP32 bench
board broke the module VIN supply for 10 s and restored it. After restore, the
bench waited for the module to answer and the card to mount, then ran its
checks. For the four card tests, the operator removed and reinserted the card
when prompted.

| Test | Interruption | Observed result after restore or reinsertion |
|---|---|---|
| `baseline` | none | Bus scan found 2 devices; card mounted (FAT16, 1,984,000 sectors); 1024 KB write and read with no mismatch; write 35,531 ms (28 KB/s), read 37,133 ms (27 KB/s) |
| `power-idle` | Power cut while idle | Module returned in file mode, card mounted, file round trip passed |
| `power-file-write` | Power cut during a 1024 KB file write | Cut after 4 chunks (4 KB) were accepted; recovery file round trip passed without formatting; a 1024-byte file was readable; the new-pattern prefix check was false |
| `power-mkdir` | Power cut during directory creation | 1 `mkdir` returned before the cut; 2 valid run-prefix directories present; no invalid entries; root listable; recovery file round trip passed without formatting |
| `power-many-files` | Power cut while creating files in one new directory | 2 file writes returned before the cut and both files were present; no partial or invalid content; recovery file round trip passed without formatting |
| `power-remove` | Power cut during `remove`/`rmdir` | 3 files removed before the cut; 33 entries remained; no invalid entries; recovery file round trip passed without formatting |
| `power-config-stage` | Power cut during a staged config update | No full stage completed; live config held valid new content; temporary file remained; recovery file round trip passed without formatting |
| `power-format` | Power cut during `format(0)` | Format did not complete before the cut; card remounted; recovery file round trip passed without formatting |
| `power-raw-mode-switch` | Power cut after `BLOCK_MODE` (`0x53`) target 1 was sent | Capability byte 21 reported raw mode (`1`) after restart; switching back to file mode succeeded on the first attempt (`mode=0`) |
| `power-raw-block-write` | Power cut during raw 512-byte sector writes | 2 sector writes returned before the cut; capability byte 21 still reported raw mode (`1`) after restart; a raw read of sector 1000 answered; file mode restored on the first attempt; recovery file round trip passed without formatting; final raw→file round trip passed |
| `card-idle` | Card removed and reinserted while idle | Card mounted (FAT16); recovery file round trip passed without formatting |
| `card-file-write` | Card removed during a 1024 KB file write | Cut after 63 chunks (63 KB) were accepted; after reinsertion the card mounted; the file prefix read returned 0 bytes; recovery file round trip passed without formatting |
| `card-metadata` | Card removed during file and directory creation | 12 files and 12 directory entries present after reinsertion; 1 entry counted partial; no invalid entries; recovery file round trip passed without formatting |
| `card-raw-mode` | Card removed while in raw block mode | Card returned in raw mode; a 512-byte raw sector write and readback matched; file mode restored; recovery file round trip passed without formatting |

The raw power-cut rows are also recorded in the
[raw block mode safety procedure](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/validation/RAW-MODE-SAFETY.md);
its CircuitPython and Qwiic Python raw power-cut rows remain pending. No
filesystem checker was run: `consistent` in the runner output is the recovery
file round trip described above, not a full filesystem integrity check.

## exFAT file-size and 4 GiB boundary bench — 24 December 2026

Four ports with 64-bit file positioning ran exFAT tests on disposable cards
with module firmware `v19.12.8`, at 1 MHz; supply voltage was not metered.
Central source commits: `536eeda` for CircuitPython 1.0.32 and Qwiic Python
1.0.34, `f15c740` for ESP-IDF 0.1.19 and `5f58f46` for MicroPython 1.0.25.

### 6.05 GB file-size test

CircuitPython 1.0.32, Qwiic Python 1.0.34 and ESP-IDF 0.1.19 first ran a
file-size and 64-bit positioning test on an existing exFAT file of
6,052,931,584 B (`0x168C86800`, 6.05 GB). The RP2040-Zero bench used a
15,270 MiB exFAT card (31,272,960 sectors); the ESP32-D0WD-V3 bench used a
7.28 GiB exFAT card (15,265,792 sectors, 7,816,085,504 B).

| Port | Version | Board / runtime | Card | Result |
|---|---|---|---|---|
| CircuitPython | 1.0.32 | RP2040-Zero, CircuitPython 11.0.0 | exFAT, 31,272,960 sectors (15,270 MiB) | 27 PASS / 0 FAIL |
| Qwiic Python | 1.0.34 | RP2040-Zero, CircuitPython 11.0.0 | exFAT, 31,272,960 sectors (15,270 MiB) | 27 PASS / 0 FAIL |
| ESP-IDF | 0.1.19 | ESP32-D0WD-V3, ESP-IDF 5.4.5 | exFAT, 15,265,792 sectors (7,816,085,504 B) | 28 PASS / 0 FAIL |

Checks on all three ports:

- `FILE_SIZE64` returned 6,052,931,584 B (`0x168C86800`); the legacy 32-bit
  size query returned 1,757,964,288 (`0x68C86800`), truncated as expected.
- On a read handle, seeks to `0x100000000` and `size - 64` returned the
  expected `TELL` and read 64 bytes; `seek(size)` and `seek(size + 1)` were
  allowed and `read(1)` returned 0 bytes.
- On a read/write handle, `seek(size)` and `seek(0x100000000)` were allowed
  and `seek(size + 1)` was refused with `INVALID` (6). 16-byte markers were
  written at `0x100000000` and `size - 64`, then `sync()` and `close()`
  succeeded. The file size stayed 6,052,931,584 B; after reopen both markers
  were read back (the rest of the 64-byte tail region unchanged), and EOF
  still returned 0 bytes.
- After `sync()` the `TELL` was `size - 48` on all three ports. Immediately
  after the 16-byte write at `0x100000000`, `TELL` returned `0x100000010` on
  CircuitPython and the pre-write offset `0x100000000` on Qwiic Python and
  ESP-IDF; the marker read-back passed on all three. The ESP-IDF run has one
  extra check that the module is in file storage mode.

The [protocol reference](Protocol-Reference.md) pins the snapshot freshness
contract behind both observations: it is fresh after `SEEK`, a returned
`sync()` or a completed `CLOSE_FLUSH`, and a `TELL` immediately after a write
call returns is not guaranteed to reflect that write.

An earlier Qwiic Python attempt reported 2 failures because the bench test
used 15-byte marker strings for 16-byte writes and reads; the markers were
fixed to 16 bytes and the clean rerun is the logged result above.

### 4 GiB boundary test on larger cards

For the boundary test, the RP2040-Zero bench (CircuitPython 11.0.0) used an
exFAT card of 61,067,264 sectors (31,266,439,168 B, 29.12 GiB); the
ESP32-D0WD-V3 bench used an exFAT card of 249,737,216 sectors
(127,865,454,592 B, 119.08 GiB). Each port ran one test over four zero-filled
files of exact size 4,294,967,294 B (`0xFFFFFFFE`), 4,294,967,295 B
(`0xFFFFFFFF`), 4,294,967,296 B (`0x100000000`) and 4,294,967,297 B
(`0x100000001`), each with a 64-byte tail marker at `size - 64` (seed `0x51`,
CRC `E280FD44`).

| Port | Version | Board / runtime | Card | Result |
|---|---|---|---|---|
| CircuitPython | 1.0.32 | RP2040-Zero, CircuitPython 11.0.0 | exFAT, 61,067,264 sectors (29.12 GiB) | 95 PASS / 0 FAIL |
| Qwiic Python | 1.0.34 | RP2040-Zero, CircuitPython 11.0.0 | exFAT, 61,067,264 sectors (29.12 GiB) | 95 PASS / 0 FAIL |
| ESP-IDF | 0.1.19 | ESP32-D0WD-V3, ESP-IDF 5.4.5 | exFAT, 249,737,216 sectors (119.08 GiB) | 97 PASS / 0 FAIL (`tested=4`) |
| MicroPython | 1.0.25 | ESP32-D0WD-V3, MicroPython v1.29.0 | exFAT, 249,737,216 sectors (119.08 GiB) | 95 PASS / 0 FAIL |

Checks per file on all four ports:

- `FILE_SIZE64` returned the exact value for all four sizes. The legacy 32-bit
  `SIZE32` query truncated the upper pair to `0` and `1`.
- The read handle seeked to `size - 64`, reported the matching `TELL`, and read
  the 64-byte tail marker with CRC `E280FD44`. On the `0x100000001` file the
  marker at `0xFFFFFFC1` spans the 4 GiB boundary.
- Read handle at and past EOF: `seek(size)` allowed and `read(1)` returned
  0 bytes; `seek(size + 1)` allowed and `read(1)` returned 0 bytes. At
  `0x100000000` a read returned 0 bytes on the `0x100000000` file and 1 byte
  `0x0a` on the `0x100000001` file.
- Read/write handle: `seek(size)` allowed; `seek(size + 1)` refused with
  `INVALID` (6); `seek(0x100000000)` refused with `INVALID` (6) below 4 GiB and
  allowed on the upper pair. A 16-byte marker written at `0x100000000` was
  followed by `sync()` and `close()`; `TELL` after `sync()` returned
  `0x100000010`, `FILE_SIZE64` returned `0x100000010` (4,294,967,312 B), the
  read-back matched the marker, and a read at `0x100000010` returned 0 bytes.
- For the two files below 4 GiB, an in-place 16-byte marker write at
  `size - 64` left the size unchanged; the original 64-byte tail marker was
  restored and verified with CRC `E280FD44`.

The write at `0x100000000` extended both upper files to 4,294,967,312 B on the
tested card. The card was restored to the exact boundary sizes before the next
run. No raw-mode block command ran in these tests.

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
