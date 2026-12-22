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
(ESP32-D0WD-V3 with ESP-IDF 6.1.1 and ESP8266EX ESP-01S). The earlier 17 December
file-position bench and 13 December wave bench remain the records for the other
ports; no earlier version implies a current version was tested.

| Port | Latest physically tested version | Central source commit | Firmware banner | Board/runtime | I²C clock | Card/filesystem | Feature scenarios covered | Current manifest version | Gap/status |
|---|---|---|---|---|---|---|---|---|---|
| Arduino | 0.1.67 (file-position, 17 Dec 2026); 0.1.62 (wave, 13 Dec 2026) | not recorded | `v19.12.00` (position); `v18.12.86` (wave) | ESP32 harness | 400 kHz (wave) | card; FAT16 (wave) | file-position, raw-mode guard; wave file/query suite | 0.1.76 | Not yet tested at 0.1.76 (build/upload attempted on ESP32-S3; application run not captured because reset landed in `boot:0x23` download mode) |
| CircuitPython | 1.0.31 (21 Dec 2026) | `d1b7f2d` | `v19.12.8` | RP2040-Zero, CircuitPython 11.0.0 | 1 MHz | exFAT 15,270 MiB (31,272,960 sectors); recovery formatted FAT32 | functional 26 PASS / 0 FAIL; raw-safety 24 PASS / 0 FAIL (details in procedure table) | 1.0.31 | Hardware tested; manual power-cut raw rows remain pending |
| Qwiic Python | 1.0.33 (21 Dec 2026) | `d1b7f2d` | `v19.12.8` | RP2040-Zero, CircuitPython 11.0.0 | 1 MHz | exFAT 15,270 MiB; recovery formatted exFAT | functional 24 PASS / 1 FAIL (bench assertion accepts only FAT12/16/32 although card is exFAT; data/API checks passed); raw-safety 21 PASS / 0 FAIL (details in procedure table) | 1.0.33 | Hardware tested; fix bench FAT expectation for exFAT |
| MicroPython | 1.0.23 (21 Dec 2026) | `d1b7f2d` | `v19.12.8` | ESP32-D0WD-V3, MicroPython v1.29.0 on 2026-08-24 | 1 MHz (100/400 kHz also checked) | FAT16 1,984,000 sectors (968.8 MiB) | raw/VFS 25 PASS / 1 FAIL (last-sector CARD_ERR 4, details in procedure table); 256 B file roundtrip at 100 kHz/400 kHz/1 MHz | 1.0.23 | Hardware tested; last-LBA failure on 1 GB card open |
| ESP-IDF | 0.1.9 (file-position); 0.1.5 (wave) | not recorded | `v19.12.00` (position); `v18.12.81` (wave) | ESP32 harness; ESP32-S3 (wave) | 400 kHz (wave) | card; FAT16 (wave) | file-position, raw-mode guard; wave health report | 0.1.19 | Not yet tested at 0.1.19 |
| Zephyr | 1.0.9 (file-position); 1.0.5 (wave) | not recorded | `v19.12.00` (position); `v18.12.81` (wave) | ESP32 harness; ESP32-S3 (wave) | 100 kHz (wave) | card; FAT16 (wave) | file-position, raw-mode guard; wave quickstart health report | 1.0.17 | Not yet tested at 1.0.17 |
| ESPHome | 0.1.11 (21 Dec 2026); 0.1.5 (file-position) | `d1b7f2d` | `v19.12.8` (runtime); `v19.12.00` (position) | ESP32-D0WD-V3 (ESP-IDF 6.1.1) and ESP8266EX ESP-01S, ESPHome 2026.12.1 | 100 kHz (runtime) | ESP32: FAT16 1,015,808,000 B; ESP8266: FAT16 1,967,128,576 B (runtime); card (position) | Runtime monitor PASS on both: queued write/append/read, 8-append load, busy reject, restart unavailable/restored, raw-reboot NACK error, missing-module build, 100 ms timeout build; ESP8266 slow format 6.09 s; earlier file-position and raw-mode guard | 0.1.11 | Hardware tested; physical card removal (missing-card) not performed; manual power cuts pending |

Per-port anchors: [Arduino](#arduino), [CircuitPython](#circuitpython),
[Qwiic Python](#qwiic-python), [MicroPython](#micropython),
[ESP-IDF](#esp-idf), [Zephyr](#zephyr), [ESPHome](#esphome).

## Per-feature evidence matrix

Each cell is a summary label; the dated sources are the
[file-position bench](bench.md#file-position-bench--17-december-2026),
[wave bench](bench.md#wave-bench--the-0160-wave),
[VFS-facade bench](bench.md#vfs-facade-bench--17-december-2026),
the 21–22 December bench section and the automated coverage table in
[compatibility](compatibility.md#automated-test-coverage).

| Port | File operations | Positioning / FILE_SIZE64 | Raw-mode guard | Raw-sector path and recovery | VFS facade | Pins / bit-bang | Async submit/poll | ESPHome scheduler |
|---|---|---|---|---|---|---|---|---|
| Arduino | Hardware tested (0.1.67/0.1.62) | Hardware tested (0.1.67) | Hardware tested (0.1.67) | Not exposed | Not exposed | Mock tested / Build/compile checked | Mock tested | Not exposed |
| CircuitPython | Hardware tested (1.0.31) | Hardware tested (1.0.24) | Hardware tested (1.0.31) | Hardware tested, partial (1.0.31: guards, CRC, LBA0/last write/verify, block device, FAT32 recovery; power cuts pending) | Hardware tested (1.0.31) | Mock tested | Mock tested | Not exposed |
| Qwiic Python | Hardware tested (1.0.33) | Hardware tested (1.0.25) | Hardware tested (1.0.33) | Hardware tested, partial (1.0.33: guards, LBA0 read, last write/verify, block device, exFAT recovery; power cuts pending) | Mock tested | Mock tested | Mock tested | Not exposed |
| MicroPython | Hardware tested (1.0.23) | Hardware tested (1.0.13) | Hardware tested (1.0.23) | Hardware tested, partial (1.0.23: guards, LBA0 read, invalid LBAs, block device, VfsFat mount/unmount, FAT16 recovery; last LBA read failed on 1 GB card; power cuts pending) | Hardware tested (1.0.23) | Mock tested | Mock tested | Not exposed |
| ESP-IDF | Hardware tested (0.1.9/0.1.5) | Hardware tested (0.1.9) | Hardware tested (0.1.9) | Not exposed | Not exposed | Mock tested / Build/compile checked | Mock tested | Not exposed |
| Zephyr | Hardware tested (1.0.9/1.0.5) | Hardware tested (1.0.9) | Hardware tested (1.0.9) | Not exposed | Not exposed | Mock tested / Build/compile checked | Mock tested | Not exposed |
| ESPHome | Hardware tested (0.1.11 runtime; 0.1.5 example) | Hardware tested (0.1.5) | Hardware tested (0.1.5) | Not exposed | Not exposed | Not exposed | Hardware tested (0.1.11 runtime queued write/append/read/format; busy reject; NACK/timeout errors) | Hardware tested (0.1.11 runtime: loop gap ≤37 ms, API/ICMP no errors, reset reason unchanged) |

The raw-mode guard is hardware tested. The raw-sector data path and recovery are
partially hardware tested on the three Python ports; manual power-cut rows and
the MicroPython 1 GB last-LBA failure remain open in the
[raw block mode safety procedure](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/validation/RAW-MODE-SAFETY.md).
[The hardware test record template](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/validation/HARDWARE-TEST-LOG.md)
is a **record template, not evidence**.

## Storage-media matrix

| Media / condition | FAT16 | FAT32 | exFAT | 4 GiB FILE_SIZE64 boundary |
|---|---|---|---|---|
| Physical hardware | Hardware tested (MicroPython 1.0.23 and ESP32 harness selftest on 1 GB card; ESPHome 0.1.11 runtime on ESP32/ESP8266 FAT16 cards, 21 Dec 2026) | Hardware tested (CircuitPython 1.0.31 raw recovery and file roundtrip, 21 Dec 2026) | Hardware tested (CircuitPython 1.0.31 and Qwiic Python 1.0.33, 15,270 MiB card, 21 Dec 2026) | Not yet tested |
| Automated checks | Mock tested / Build/compile checked | Mock tested / Build/compile checked | Mock tested / Build/compile checked | Mock tested |

## Bus-rate matrix

| I²C clock | Physical hardware | Current status |
|---|---|---|
| 100 kHz | MicroPython 1.0.23 256 B write/read roundtrip on FAT16 and ESPHome 0.1.11 runtime monitor on FAT16 (21 Dec 2026) | Hardware tested at representative hosts |
| 400 kHz | MicroPython 1.0.23 256 B write/read roundtrip on FAT16 (21 Dec 2026) | Hardware tested at representative host |
| 1 MHz | MicroPython 1.0.23 256 B roundtrip on FAT16; CircuitPython 1.0.31 and Qwiic Python 1.0.33 functional/raw runs on exFAT (21 Dec 2026) | Hardware tested at representative hosts; not every compatible board is individually validated |

## Per-port records

### Arduino

Source anchors: [file-position bench](bench.md#file-position-bench--17-december-2026),
[wave bench](bench.md#wave-bench--the-0160-wave). Latest physical record:
0.1.67 on firmware `v19.12.00`. Version 0.1.76 was built and uploaded to the
ESP32-S3 bench, but the application run was not captured because the S3 reset
entered `boot:0x23` ROM download mode; current manifest 0.1.76 is not counted
as hardware tested.

### CircuitPython

Source anchors: [file-position bench](bench.md#file-position-bench--17-december-2026),
[wave bench](bench.md#wave-bench--the-0160-wave) and the 21–22 December bench
section. Latest physical record: 1.0.31 on RP2040-Zero CircuitPython 11.0.0,
firmware `v19.12.8`, exFAT 15,270 MiB, 1 MHz: functional 26 PASS / 0 FAIL and
raw-safety 24 PASS / 0 FAIL. Manual raw power-cut rows remain pending.

### Qwiic Python

Source anchors: [file-position bench](bench.md#file-position-bench--17-december-2026),
[wave bench](bench.md#wave-bench--the-0160-wave) and the 21–22 December bench
section. Latest physical record: 1.0.33 on RP2040-Zero CircuitPython 11.0.0,
firmware `v19.12.8`, 1 MHz: functional 24 PASS / 1 FAIL (the bench check rejects
exFAT `fat=64`; data and API checks passed) and raw-safety 21 PASS / 0 FAIL.
Manual raw power-cut rows remain pending.

### MicroPython

Source anchors: [file-position bench](bench.md#file-position-bench--17-december-2026),
[VFS-facade bench](bench.md#vfs-facade-bench--17-december-2026),
[wave bench](bench.md#wave-bench--the-0160-wave) and the 21–22 December bench
section. Latest physical record: 1.0.23 on ESP32-D0WD-V3 with MicroPython
v1.29.0, firmware `v19.12.8`, FAT16 1 GB card: raw-safety 25 PASS / 1 FAIL (the
last sector LBA 1,983,999 read returned `CARD_ERR` 4 after a reported successful
write); guards, LBA0, invalid LBAs, block device, VfsFat mount/write/read/unmount
and FAT recovery passed. 256 B file roundtrip passed at 100 kHz, 400 kHz and
1 MHz. Manual raw power-cut rows remain pending.

### ESP-IDF

Source anchors: [file-position bench](bench.md#file-position-bench--17-december-2026),
[wave bench](bench.md#wave-bench--the-0160-wave). Latest physical record:
0.1.9 on firmware `v19.12.00`; current manifest 0.1.19 is not yet tested on
hardware.

### Zephyr

Source anchors: [file-position bench](bench.md#file-position-bench--17-december-2026),
[wave bench](bench.md#wave-bench--the-0160-wave). Latest physical record:
1.0.9 on firmware `v19.12.00`; current manifest 1.0.17 is not yet tested on
hardware.

### ESPHome

Source anchors: [file-position bench](bench.md#file-position-bench--17-december-2026)
and the 21–22 December bench section. Latest physical record: the 21 December
2026 0.1.11 runtime monitor on ESPHome 2026.12.1, firmware `v19.12.8`, 100 kHz, on ESP32-D0WD-V3
(ESP-IDF 6.1.1, FAT16 1,015,808,000 B) and ESP8266EX ESP-01S (FAT16
1,967,128,576 B). Both nodes passed queued write/append/read, an 8-append load,
busy refusal, module restart unavailable/restored transitions, a raw-reboot NACK
error with recovery, the missing-module build and monotonic uptime/reset-reason
checks; per-second loop gap peaked at 37 ms / 33 ms, API RTT and ICMP had no
failures. The ESP8266 node completed a slow queued format in 6.09 s with a
25 ms loop gap and a successful write/read after format. A test-only 100 ms
deadline build produced `ERROR`/`CARD` on queued reads with busy cleared. Earlier
hardware record: 0.1.5 compiled with ESPHome 2026.12.1 / ESP-IDF 6.1.1 and run
on the harness. Physical card removal (missing-card) was not performed; the
unavailable path was exercised by module absence and restart. Manual power cuts
remain pending.

## Release gating policy

The release evidence policy is in
[CONTRIBUTING §6](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/CONTRIBUTING.md#6-testing-and-hardware-evidence).
