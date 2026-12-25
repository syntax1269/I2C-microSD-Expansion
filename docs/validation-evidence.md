# Validation evidence index

This index separates physical hardware results from automated and pending
checks. It is built only from dated records already present in the repository;
missing facts are stated as not recorded or not yet tested rather than inferred.
See the [bench summary](bench.md) for the dated run details and the
[raw block mode safety procedure](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/validation/RAW-MODE-SAFETY.md)
for the partially executed raw-sector qualification.

## Labels

| Label | Meaning |
|---|---|
| **Hardware tested** | A dated physical run exists in the bench record at the stated library/firmware version. It does not imply later manifest versions were tested. |
| **Mock tested** | Automated host stub or mock tests pass; not physical hardware evidence. |
| **Build/compile checked** | A compiler, toolchain or configuration check passed; no hardware behaviour is claimed. |
| **Procedure pending** | A procedure exists but has no dated result yet. |
| **Not exposed** | The port does not expose that feature. |

## Latest validation by port and version

The 21–22 December 2026 bench ran current-version checks against module firmware
`v19.12.8` (central source commit `d1b7f2d`) on the RP2040-Zero (CircuitPython
11.0.0), ESP32-D0WD-V3 (MicroPython 1.29.0) and ESPHome 2026.12.1 benches
(ESP32-D0WD-V3 with ESP-IDF 6.1.1 and ESP8266EX ESP-01S). The 22 December 2026
rerun tested CircuitPython 1.0.32, Qwiic Python 1.0.34, MicroPython 1.0.24 and
ESPHome 0.1.12 (central source commit `536eeda`, module firmware `v19.12.8`);
the ESP32 ESPHome build used ESP-IDF 5.4.5. A 23 December 2026 manual bench
tested MicroPython 1.0.24 with module firmware `v19.12.8` (central source
commit `4c9c21d`): 14 PASS / 0 FAIL, covering a 1024 KB baseline, nine
relay-driven module power-cut tests and four manual SD card removal/insertion
tests on the ESP32-D0WD-V3 with a 1 GB FAT16 card at 1 MHz. Details are in the
[manual bench section](bench.md#manual-power-cut-and-card-removal-bench--23-december-2026).
On 24 December 2026, CircuitPython 1.0.32 (27 PASS / 0 FAIL) and Qwiic Python
1.0.34 (27 PASS / 0 FAIL) on the RP2040-Zero (CircuitPython 11.0.0), and
ESP-IDF 0.1.19 (28 PASS / 0 FAIL) on the ESP32-D0WD-V3 (ESP-IDF 5.4.5), ran a
6.05 GB exFAT file-size test at 1 MHz with module firmware `v19.12.8` on a
15,270 MiB exFAT card (31,272,960 sectors) for the RP2040-Zero and a 7.28 GiB
exFAT card (15,265,792 sectors) for the ESP32-D0WD-V3. CircuitPython 1.0.32,
Qwiic Python 1.0.34, ESP-IDF 0.1.19 and MicroPython 1.0.25 (ESP32-D0WD-V3,
MicroPython v1.29.0) also ran 4 GiB boundary tests at 1 MHz with module
firmware `v19.12.8` on larger
exFAT cards (61,067,264 sectors for the RP2040-Zero; 249,737,216 sectors for
the ESP32-D0WD-V3). Details are in the
[exFAT bench section](bench.md#exfat-file-size-and-4-gib-boundary-bench--24-december-2026).
The earlier 17 December file-position bench and 13 December wave bench remain
the records for the other ports; no earlier version implies a current version
was tested.

| Port | Latest physically tested version | Central source commit | Firmware banner | Board/runtime | I²C clock | Card/filesystem | Feature scenarios covered | Current manifest version | Gap/status |
|---|---|---|---|---|---|---|---|---|---|
| Arduino | 0.1.67 (file-position, 17 Dec 2026); 0.1.62 (wave, 13 Dec 2026) | not recorded | `v19.12.00` (position); `v18.12.86` (wave) | ESP32 harness | 400 kHz (wave) | card; FAT16 (wave) | file-position, raw-mode guard; wave file/query suite | 0.1.77 | Not yet tested at 0.1.77 (0.1.76 build/upload attempted on ESP32-S3; application run not captured because reset landed in `boot:0x23` download mode) |
| CircuitPython | 1.0.32 (22 Dec 2026; exFAT 24 Dec 2026) | `536eeda` | `v19.12.8` | RP2040-Zero, CircuitPython 11.0.0 | 1 MHz | exFAT 15,270 MiB (31,272,960 sectors) for the 24 Dec 6.05 GB file-size and 22 Dec runs; exFAT 29.12 GiB (61,067,264 sectors) for the 24 Dec boundary run | raw-safety 24 PASS / 0 FAIL (10 cycles, guards, CRC, boundaries, block device, recovery, VFS); write-session VFS `stat()` `EIO` host-tested; exFAT 6.05 GB file-size 27 PASS / 0 FAIL (24 Dec 2026: `FILE_SIZE64` exact 6,052,931,584 B; seek/tell/read at `0x100000000` and `size - 64`; seek at and past EOF; read/write marker writes at `0x100000000` and `size - 64`, size unchanged, read-back); exFAT boundary 95 PASS / 0 FAIL (24 Dec 2026: `FILE_SIZE64` exact at `0xFFFFFFFE`, `0xFFFFFFFF`, `0x100000000`, `0x100000001`; tail marker; seek/tell/read/write/EOF above 4 GiB) | 1.0.32 | Hardware tested; exFAT 6.05 GB file-size and 4 GiB boundary passed (24 Dec 2026); manual power-cut raw rows remain pending |
| Qwiic Python | 1.0.34 (22 Dec 2026; exFAT 24 Dec 2026) | `536eeda` | `v19.12.8` | RP2040-Zero, CircuitPython 11.0.0 | 1 MHz | exFAT 15,270 MiB (31,272,960 sectors) for the 24 Dec 6.05 GB file-size and 22 Dec runs; exFAT 29.12 GiB (61,067,264 sectors) for the 24 Dec boundary run | functional 25 PASS / 0 FAIL (bench check now accepts exFAT `fat=64`); raw-safety 21 PASS / 0 FAIL; write-session VFS `stat()` `EIO` host-tested; exFAT 6.05 GB file-size 27 PASS / 0 FAIL (24 Dec 2026: `FILE_SIZE64` exact 6,052,931,584 B; seek/tell/read at `0x100000000` and `size - 64`; seek at and past EOF; read/write marker writes at `0x100000000` and `size - 64`, size unchanged, read-back); exFAT boundary 95 PASS / 0 FAIL (24 Dec 2026: `FILE_SIZE64` exact at `0xFFFFFFFE`, `0xFFFFFFFF`, `0x100000000`, `0x100000001`; tail marker; seek/tell/read/write/EOF above 4 GiB) | 1.0.34 | Hardware tested; exFAT 6.05 GB file-size and 4 GiB boundary passed (24 Dec 2026); manual power-cut raw rows remain pending |
| MicroPython | 1.0.25 (24 Dec 2026); 1.0.24 (22 Dec 2026; manual bench 23 Dec 2026) | `5f58f46`; `536eeda`; `4c9c21d` (manual bench) | `v19.12.8` | ESP32-D0WD-V3, MicroPython v1.29.0 on 2026-08-24 | 1 MHz | exFAT 119.08 GiB (249,737,216 sectors) for the 24 Dec boundary run; FAT16 1,984,000 sectors (968.8 MiB) for 1.0.24 | exFAT boundary 95 PASS / 0 FAIL (24 Dec 2026: `FILE_SIZE64` exact at `0xFFFFFFFE`, `0xFFFFFFFF`, `0x100000000`, `0x100000001`; tail marker; seek/tell/read/write/EOF above 4 GiB); raw/VFS 25 PASS / 1 FAIL at 1.0.24 (last-sector `CARD_ERR` 4, details in procedure table); diagnostic probe: lower LBAs pass, invalid LBAs `INVALID` 6; manual bench 14 PASS / 0 FAIL at 1.0.24 (23 Dec 2026: baseline, 9 relay power-cut tests, 4 card-removal tests) | 1.0.25 | Hardware tested at 1.0.25 for the exFAT 4 GiB boundary and 64-bit positioning (24 Dec 2026); 6.05 GB file-size test not run at 1.0.25; last-LBA failure open; cross-card/cross-host isolation not completed; raw/VFS, manual power-cut and card-removal bench not rerun at 1.0.25; no atomic-write claim |
| ESP-IDF | 0.1.19 (exFAT 24 Dec 2026); 0.1.9 (file-position); 0.1.5 (wave) | `f15c740` (0.1.19); not recorded (earlier) | `v19.12.8` (exFAT); `v19.12.00` (position); `v18.12.81` (wave) | ESP32-D0WD-V3, ESP-IDF 5.4.5 (exFAT); ESP32 harness; ESP32-S3 (wave) | 1 MHz (exFAT); 400 kHz (wave) | exFAT 15,265,792 sectors (7,816,085,504 B, 7.28 GiB) for the 24 Dec 6.05 GB file-size run; exFAT 249,737,216 sectors (119.08 GiB) for the 24 Dec boundary run; card/FAT16 (wave) | exFAT 6.05 GB file-size 28 PASS / 0 FAIL (24 Dec 2026: `FILE_SIZE64` exact 6,052,931,584 B; seek/tell/read at `0x100000000` and `size - 64`; seek at and past EOF; read/write marker writes at `0x100000000` and `size - 64`, size unchanged, read-back); exFAT boundary 97 PASS / 0 FAIL (`tested=4`; 24 Dec 2026: `FILE_SIZE64` exact at `0xFFFFFFFE`, `0xFFFFFFFF`, `0x100000000`, `0x100000001`; tail marker; seek/tell/read/write/EOF above 4 GiB); file-position, raw-mode guard; wave health report | 0.1.19 | Hardware tested at 0.1.19 for exFAT 6.05 GB file-size and 4 GiB boundary positioning (24 Dec 2026); other suites not yet tested at 0.1.19 |
| Zephyr | 1.0.9 (file-position); 1.0.5 (wave) | not recorded | `v19.12.00` (position); `v18.12.81` (wave) | ESP32 harness; ESP32-S3 (wave) | 100 kHz (wave) | card; FAT16 (wave) | file-position, raw-mode guard; wave quickstart health report | 1.0.17 | Not yet tested at 1.0.17 |
| ESPHome | 0.1.12 (22 Dec 2026); 0.1.11/0.1.5 earlier | `536eeda` | `v19.12.8` (runtime); `v19.12.00` (position) | ESP32-D0WD-V3 (ESP-IDF 5.4.5) and ESP8266EX ESP-01S, ESPHome 2026.12.1 | 100 kHz (runtime) | ESP32: FAT16 1,015,808,000 B; ESP8266: FAT16 1,967,128,576 B (runtime); card (position) | Full 32-entity runtime monitor PASS on both nodes (ESP8266 on retry after transient Wi-Fi timeouts): queued write/append/read, 8-append load, busy reject, restart, NACK fault | 0.1.16 | Not yet tested at 0.1.16; latest physical record is 0.1.12 (baseline runtime on ESP32/ESP8266); physical card removal (missing-card) and manual module power cuts pending |

Per-port anchors: [Arduino](#arduino), [CircuitPython](#circuitpython),
[Qwiic Python](#qwiic-python), [MicroPython](#micropython),
[ESP-IDF](#esp-idf), [Zephyr](#zephyr), [ESPHome](#esphome).

## Per-feature evidence matrix

Each cell is a summary label; the dated sources are the
[file-position bench](bench.md#file-position-bench--17-december-2026),
[wave bench](bench.md#wave-bench--the-0160-wave),
[VFS-facade bench](bench.md#vfs-facade-bench--17-december-2026),
the 21–22 December bench section, the
[23 December manual bench](bench.md#manual-power-cut-and-card-removal-bench--23-december-2026),
the [24 December exFAT bench](bench.md#exfat-file-size-and-4-gib-boundary-bench--24-december-2026)
and the automated coverage table in
[compatibility](compatibility.md#automated-test-coverage).

In the per-feature matrix, `Async submit/poll` is the public non-blocking API
(on ESPHome, the single-job queued API polled with `operation_state()` /
`operation_busy()` with no token object); `ESPHome scheduler` records ESPHome's
internal per-loop queue and is not exposed by the other ports.

| Port | File operations | Positioning / FILE_SIZE64 | Raw-mode guard | Raw-sector path and recovery | VFS facade | Pins / bit-bang | Async submit/poll | ESPHome scheduler |
|---|---|---|---|---|---|---|---|---|
| Arduino | Hardware tested (0.1.67/0.1.62) | Hardware tested (0.1.67) | Hardware tested (0.1.67) | Not exposed | Not exposed | Mock tested / Build/compile checked | Mock tested | Not exposed |
| CircuitPython | Hardware tested (1.0.32 recovery/file roundtrip, 6.05 GB file-size and exFAT boundary) | Hardware tested (1.0.24; 1.0.32 exFAT file-size and boundary 24 Dec 2026) | Hardware tested (1.0.32) | Hardware tested, partial (1.0.32: guards, CRC, LBA0/last write/verify, block device, FAT32 recovery; power cuts pending) | Hardware tested (1.0.32; write-session `stat()` `EIO` host-tested) | Mock tested | Mock tested | Not exposed |
| Qwiic Python | Hardware tested (1.0.34; 6.05 GB file-size and exFAT boundary 24 Dec 2026) | Hardware tested (1.0.25; 1.0.34 exFAT file-size and boundary 24 Dec 2026) | Hardware tested (1.0.34) | Hardware tested, partial (1.0.34: guards, LBA0 read, last write/verify, block device, exFAT recovery; power cuts pending) | Mock tested (write-session `stat()` `EIO` host-tested) | Mock tested | Mock tested | Not exposed |
| MicroPython | Hardware tested (1.0.24 recovery/file roundtrip and 23 Dec 2026 manual power-cut/card-removal bench; 1.0.25 exFAT boundary 24 Dec 2026) | Hardware tested (1.0.13; 1.0.25 exFAT boundary 24 Dec 2026) | Hardware tested (1.0.24) | Hardware tested, partial (1.0.24: guards, CRC, invalid LBAs, block device, VfsFat mount/unmount, FAT16 recovery, raw power-cut switch/write rows 23 Dec 2026; last LBA read failed on 1 GB card) | Hardware tested (1.0.24; write-session `stat()` `EIO` host-tested) | Mock tested | Mock tested | Not exposed |
| ESP-IDF | Hardware tested (0.1.19 exFAT file-size and boundary; 0.1.9/0.1.5) | Hardware tested (0.1.9; 0.1.19 exFAT file-size and boundary 24 Dec 2026) | Hardware tested (0.1.9) | Not exposed | Not exposed | Mock tested / Build/compile checked | Mock tested | Not exposed |
| Zephyr | Hardware tested (1.0.9/1.0.5) | Hardware tested (1.0.9) | Hardware tested (1.0.9) | Not exposed | Not exposed | Mock tested / Build/compile checked | Mock tested | Not exposed |
| ESPHome | Hardware tested (0.1.12 runtime; 0.1.5 example) | Hardware tested (0.1.5) | Hardware tested (0.1.5) | Not exposed | Not exposed | Not exposed | Hardware tested (0.1.12 runtime queued write/append/read; busy reject; restart; NACK fault) | Hardware tested (0.1.12 runtime baseline: queue, restart, NACK, network/reset checks; card removal and power cuts pending) |

The raw-mode guard is hardware tested. The 6.05 GB exFAT file-size test passed
on CircuitPython 1.0.32, Qwiic Python 1.0.34 and ESP-IDF 0.1.19 (27/0, 27/0 and
28/0), and the 4 GiB `FILE_SIZE64` boundary and 64-bit positioning are hardware
tested on CircuitPython 1.0.32, Qwiic Python 1.0.34, ESP-IDF 0.1.19 and
MicroPython 1.0.25 (24 December 2026). The
raw-sector data path and recovery are partially hardware tested on the three
Python ports. MicroPython 1.0.24 has dated manual results for both raw
power-cut rows (23 December 2026), and its file-mode power-cut and
card-removal tests also passed; CircuitPython and Qwiic Python raw power-cut
rows remain pending. The MicroPython 1 GB last-LBA
failure (cross-card/cross-host isolation not completed), untested card removal
and power cuts on the other ports, and ESPHome physical card removal/module
power cuts remain open in the
[raw block mode safety procedure](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/validation/RAW-MODE-SAFETY.md).
[The hardware test record template](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/validation/HARDWARE-TEST-LOG.md)
is a **record template, not evidence**.

## Storage-media matrix

| Media / condition | FAT16 | FAT32 | exFAT | 4 GiB FILE_SIZE64 boundary |
|---|---|---|---|---|
| Physical hardware | Hardware tested (MicroPython 1.0.24 and ESP32 harness selftest on 1 GB card; ESPHome 0.1.12 runtime on ESP32/ESP8266 FAT16 cards, 22 Dec 2026; MicroPython 1.0.24 manual power-cut/card-removal bench on 1 GB FAT16 card, 23 Dec 2026) | Hardware tested (CircuitPython 1.0.32 raw recovery and file roundtrip, 22 Dec 2026) | Hardware tested (CircuitPython 1.0.32 and Qwiic Python 1.0.34, 15,270 MiB card, 22 Dec 2026; 6.05 GB file-size test on CircuitPython 1.0.32 and Qwiic Python 1.0.34 (15,270 MiB card) and ESP-IDF 0.1.19 (7.28 GiB card), 24 Dec 2026; 4 GiB boundary test on CircuitPython 1.0.32, Qwiic Python 1.0.34, ESP-IDF 0.1.19 and MicroPython 1.0.25 (29.12 GiB and 119.08 GiB cards), 24 Dec 2026) | Hardware tested (CircuitPython 1.0.32, Qwiic Python 1.0.34, ESP-IDF 0.1.19 and MicroPython 1.0.25, 24 Dec 2026: exact `FILE_SIZE64` for `0xFFFFFFFE`, `0xFFFFFFFF`, `0x100000000` and `0x100000001`, tail marker read, seek/tell/read/write/EOF above 4 GiB; 95/95/97/95 PASS, 0 FAIL) |
| Automated checks | Mock tested / Build/compile checked | Mock tested / Build/compile checked | Mock tested / Build/compile checked | Mock tested |

## Bus-rate matrix

| I²C clock | Physical hardware | Current status |
|---|---|---|
| 100 kHz | MicroPython 1.0.23 256 B write/read roundtrip on FAT16 and ESPHome 0.1.12 runtime baseline on FAT16 (22 Dec 2026) | Hardware tested at representative hosts |
| 400 kHz | MicroPython 1.0.23 256 B write/read roundtrip on FAT16 (21 Dec 2026) | Hardware tested at representative host |
| 1 MHz | MicroPython 1.0.24 raw/VFS (25 PASS / 1 FAIL boundary) and manual power-cut/card-removal bench (14 PASS / 0 FAIL, 23 Dec 2026); CircuitPython 1.0.32 raw and Qwiic Python 1.0.34 functional/raw runs on exFAT (22 Dec 2026); exFAT 6.05 GB file-size on CircuitPython 1.0.32, Qwiic Python 1.0.34 and ESP-IDF 0.1.19 (27/0, 27/0, 28/0) and 4 GiB boundary on CircuitPython 1.0.32, Qwiic Python 1.0.34, ESP-IDF 0.1.19 and MicroPython 1.0.25 (24 Dec 2026) | Hardware tested at representative hosts; not every compatible board is individually validated |

## Per-port records

### Arduino

Source anchors: [file-position bench](bench.md#file-position-bench--17-december-2026),
[wave bench](bench.md#wave-bench--the-0160-wave). Latest physical record:
0.1.67 on firmware `v19.12.00`. Version 0.1.76 was built and uploaded to the ESP32-S3 bench, but the application run was not captured because the S3 reset entered `boot:0x23` ROM download mode; version 0.1.76 is not counted as hardware tested, and current manifest 0.1.77 is not yet tested on hardware.

### CircuitPython

Source anchors: [file-position bench](bench.md#file-position-bench--17-december-2026),
[wave bench](bench.md#wave-bench--the-0160-wave), the 21–22 December bench
section and the [24 December exFAT bench](bench.md#exfat-file-size-and-4-gib-boundary-bench--24-december-2026).
Latest physical record: 1.0.32 on RP2040-Zero CircuitPython 11.0.0, firmware
`v19.12.8`, 1 MHz, central commit `536eeda`: raw-safety 24 PASS / 0 FAIL and
write-session VFS `stat()` `EIO` covered by host tests (22 Dec 2026, exFAT
15,270 MiB card); exFAT 6.05 GB file-size 27 PASS / 0 FAIL (24 Dec 2026, exFAT
15,270 MiB card: `FILE_SIZE64` exact 6,052,931,584 B, read/seek/tell at
`0x100000000` and `size - 64`, seek at and past EOF, read/write marker writes
at `0x100000000` and `size - 64`, size unchanged, read-back); exFAT 4 GiB
boundary 95 PASS / 0 FAIL (24 Dec 2026, exFAT 29.12 GiB card: exact
`FILE_SIZE64` at `0xFFFFFFFE`, `0xFFFFFFFF`, `0x100000000` and `0x100000001`,
tail marker, seek/tell/read/write/EOF above 4 GiB). Manual raw power-cut rows
remain pending.

### Qwiic Python

Source anchors: [file-position bench](bench.md#file-position-bench--17-december-2026),
[wave bench](bench.md#wave-bench--the-0160-wave), the 21–22 December bench
section and the [24 December exFAT bench](bench.md#exfat-file-size-and-4-gib-boundary-bench--24-december-2026).
Latest physical record: 1.0.34 on RP2040-Zero CircuitPython 11.0.0, firmware
`v19.12.8`, 1 MHz, central commit `536eeda`: functional 25 PASS / 0 FAIL (bench
check now accepts exFAT `fat=64`) and raw-safety 21 PASS / 0 FAIL on 22 Dec
2026 (exFAT 15,270 MiB card); write-session VFS `stat()` `EIO` covered by host
tests; exFAT 6.05 GB file-size 27 PASS / 0 FAIL (24 Dec 2026, exFAT 15,270 MiB
card: `FILE_SIZE64` exact 6,052,931,584 B, read/seek/tell at `0x100000000` and
`size - 64`, seek at and past EOF, read/write marker writes at `0x100000000`
and `size - 64`, size unchanged, read-back); exFAT 4 GiB boundary 95 PASS /
0 FAIL (24 Dec 2026, exFAT 29.12 GiB card: exact `FILE_SIZE64` at
`0xFFFFFFFE`, `0xFFFFFFFF`, `0x100000000` and `0x100000001`, tail marker,
seek/tell/read/write/EOF above 4 GiB). Manual raw power-cut rows remain
pending.

### MicroPython

Source anchors: [file-position bench](bench.md#file-position-bench--17-december-2026),
[VFS-facade bench](bench.md#vfs-facade-bench--17-december-2026),
[wave bench](bench.md#wave-bench--the-0160-wave), the 21–22 December bench
section, the [23 December manual bench](bench.md#manual-power-cut-and-card-removal-bench--23-december-2026)
and the [24 December exFAT bench](bench.md#exfat-file-size-and-4-gib-boundary-bench--24-december-2026).
Latest physical records: 1.0.25 on ESP32-D0WD-V3 with MicroPython v1.29.0,
firmware `v19.12.8`, exFAT card (249,737,216 sectors, 119.08 GiB), 1 MHz,
24 December 2026, central commit `5f58f46`: exFAT 4 GiB boundary 95 PASS /
0 FAIL (exact `FILE_SIZE64` at `0xFFFFFFFE`, `0xFFFFFFFF`, `0x100000000` and
`0x100000001`, tail marker, seek/tell/read/write/EOF above 4 GiB). The
6.05 GB file-size test was not run at 1.0.25. Raw/VFS and the manual
power-cut/card-removal bench were not rerun at 1.0.25. Earlier records: 1.0.24
on the same ESP32-D0WD-V3 with MicroPython
v1.29.0, firmware `v19.12.8`, FAT16 1 GB card (1,984,000 sectors), 1 MHz.

On 22 December 2026 (central commit `536eeda`), raw-safety ran 25 PASS /
1 FAIL: the last sector LBA 1,983,999 read returned `CARD_ERR` 4 after a
reported successful write. Guards, LBA0, invalid LBAs, block device, VfsFat
mount/write/read/unmount and FAT recovery passed. A diagnostic probe read all
lower tested LBAs 512 B correctly, got `CARD_ERR` 4 on the last sector read,
and got `INVALID` 6 on LBAs 1,984,000 and `0xFFFFFFFF`. Cross-card and
cross-host isolation controls were not completed.

On 23 December 2026 (central commit `4c9c21d`) the [manual power-cut and
card-removal bench](bench.md#manual-power-cut-and-card-removal-bench--23-december-2026)
passed 14 / 14: a 1024 KB baseline, nine relay-driven module power-cut tests
(idle, 1024 KB file write, `mkdir`, many files, `remove`/`rmdir`, staged config
update, `format`, raw mode switch, raw block writes) and four manual card
removal/insertion tests (idle, 1024 KB file write, metadata operations, raw
block mode). The relay on ESP32 GPIO17 broke module VIN for 10 s in the power
tests. Every recovery check passed a file write, readback and remove round trip
without formatting the card (the runner's `consistent` label); no filesystem
checker was run. The raw power-cut rows are recorded in the raw block mode
safety procedure; the last-sector failure above remains open, and no
atomic-write guarantee is claimed.

### ESP-IDF

Source anchors: [file-position bench](bench.md#file-position-bench--17-december-2026),
[wave bench](bench.md#wave-bench--the-0160-wave) and the [24 December exFAT bench](bench.md#exfat-file-size-and-4-gib-boundary-bench--24-december-2026).
Latest physical records: 0.1.19 on ESP32-D0WD-V3 with ESP-IDF 5.4.5, firmware
`v19.12.8`, 1 MHz, 24 December 2026, central commit `f15c740`: exFAT 6.05 GB
file-size 28 PASS / 0 FAIL (7.28 GiB card, 15,265,792 sectors, 7,816,085,504 B:
`FILE_SIZE64` exact 6,052,931,584 B, read/seek/tell at `0x100000000` and
`size - 64`, seek at and past EOF, read/write marker writes at `0x100000000`
and `size - 64`, size unchanged, read-back); exFAT 4 GiB boundary 97 PASS /
0 FAIL (`tested=4`, exFAT card 249,737,216 sectors, 119.08 GiB: exact
`FILE_SIZE64` at `0xFFFFFFFE`, `0xFFFFFFFF`, `0x100000000` and `0x100000001`,
tail marker, seek/tell/read/write/EOF above 4 GiB). Earlier records: 0.1.9 on
firmware `v19.12.00` (file-position and raw-mode guard) and 0.1.5 on
`v18.12.81` (wave health report). Other suites are not yet tested at 0.1.19.

### Zephyr

Source anchors: [file-position bench](bench.md#file-position-bench--17-december-2026),
[wave bench](bench.md#wave-bench--the-0160-wave). Latest physical record:
1.0.9 on firmware `v19.12.00`; current manifest 1.0.17 is not yet tested on
hardware.

### ESPHome

Source anchors: [file-position bench](bench.md#file-position-bench--17-december-2026)
and the 21–22 December bench section. Latest physical record: 0.1.12 on 22
December 2026, central commit `536eeda`, ESPHome 2026.12.1, firmware `v19.12.8`,
100 kHz: full 32-entity runtime monitor PASS on ESP32-D0WD-V3 (ESP-IDF 5.4.5,
FAT16 1,015,808,000 B) and ESP8266EX ESP-01S (FAT16 1,967,128,576 B). Both nodes
passed queued write/append/read, an 8-append load, busy refusal, module restart
unavailable/restored transitions, a raw-reboot NACK error with recovery, and
network/reset-reason checks. The ESP8266 node passed on retry after transient
Wi-Fi ping/API timeouts in two earlier attempts. Earlier records: 0.1.11 full
monitor on 21 December 2026 (including the missing-module and 100 ms deadline
builds and a 6.09 s slow queued format on ESP8266) and 0.1.5 compiled with
ESPHome 2026.12.1 / ESP-IDF 6.1.1 and run on the harness. Physical card removal
(missing-card) was not performed on 0.1.12; manual module power cuts remain
pending.

The current manifest version 0.1.16 is not yet recorded as hardware tested.

## Release gating policy

The release evidence policy is in
[CONTRIBUTING §6](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/CONTRIBUTING.md#6-testing-and-hardware-evidence).
