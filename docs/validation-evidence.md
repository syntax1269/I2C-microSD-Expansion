# Validation evidence index

This index separates physical hardware results from automated and pending
checks. It is built only from dated records already present in the repository;
missing facts are stated as not recorded or not yet tested rather than inferred.
See the [bench summary](bench.md) for the dated run details and the
[raw block mode safety procedure](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/validation/RAW-MODE-SAFETY.md)
for the pending raw-sector qualification.

## Labels

| Label | Meaning |
|---|---|
| **Hardware tested** | A dated physical run exists in the bench record at the stated library/firmware version. It does not imply later manifest versions were tested. |
| **Mock tested** | Automated host stub or mock tests pass; not physical hardware evidence. |
| **Build/compile checked** | A compiler, toolchain or configuration check passed; no hardware behaviour is claimed. |
| **Procedure pending** | A procedure exists but has no dated result yet. |
| **Not exposed** | The port does not expose that feature. |

## Latest validation by port and version

The latest file-position bench was run on 17 December 2026 on the ESP32 harness
with module firmware `v19.12.00`; the earlier wave bench used FAT16 cards and
the firmware versions shown in [the wave bench](bench.md#wave-bench--the-0160-wave).
The bench summary does not record a central source commit for those runs, so
that cell is not filled in here. Current manifest versions are checked against
the exact dated records; no earlier version implies a current version was
tested.

| Port | Latest physically tested version | Central source commit | Firmware banner | Board/runtime | I²C clock | Card/filesystem | Feature scenarios covered | Current manifest version | Gap/status |
|---|---|---|---|---|---|---|---|---|---|
| Arduino | 0.1.67 (file-position, 17 Dec 2026); 0.1.62 (wave, 13 Dec 2026) | not recorded | `v19.12.00` (position); `v18.12.86` (wave) | ESP32 harness | 400 kHz (wave) | card; FAT16 (wave) | file-position, raw-mode guard; wave file/query suite | 0.1.76 | Not yet tested at 0.1.76 |
| CircuitPython | 1.0.24 (file-position); 1.0.21 (wave) | not recorded | `v19.12.00` (position); `v18.12.81` (wave) | ESP32 harness; ESP32-S3 (wave) | 1 MHz (wave) | card; FAT16 (wave) | file-position, raw-mode guard; wave file/query suite | 1.0.31 | Not yet tested at 1.0.31 |
| Qwiic Python | 1.0.25 (file-position); 1.0.22 (wave) | not recorded | `v19.12.00` (position); `v18.12.81` (wave) | ESP32 harness; ESP32-S3 (wave) | 1 MHz (wave) | card; FAT16 (wave) | file-position, raw-mode guard; wave file/query suite | 1.0.33 | Not yet tested at 1.0.33 |
| MicroPython | 1.0.13 (file-position and VFS bench); 1.0.9 (wave) | not recorded | `v19.12.00` (position/VFS); `v18.12.81` (wave) | ESP32 harness; ESP32-S3 (wave) | 1 MHz (wave) | card; FAT16 (wave) | file-position, raw-mode guard, VFS facade; wave file/query suite | 1.0.23 | Not yet tested at 1.0.23 |
| ESP-IDF | 0.1.9 (file-position); 0.1.5 (wave) | not recorded | `v19.12.00` (position); `v18.12.81` (wave) | ESP32 harness; ESP32-S3 (wave) | 400 kHz (wave) | card; FAT16 (wave) | file-position, raw-mode guard; wave health report | 0.1.19 | Not yet tested at 0.1.19 |
| Zephyr | 1.0.9 (file-position); 1.0.5 (wave) | not recorded | `v19.12.00` (position); `v18.12.81` (wave) | ESP32 harness; ESP32-S3 (wave) | 100 kHz (wave) | card; FAT16 (wave) | file-position, raw-mode guard; wave quickstart health report | 1.0.17 | Not yet tested at 1.0.17 |
| ESPHome | 0.1.5 (file-position) | not recorded | `v19.12.00` | ESP32 harness; ESPHome 2026.12.1 / ESP-IDF 6.1.1 | not recorded | card | file-position, raw-mode guard | 0.1.10 | Not yet tested at 0.1.10 |

Per-port anchors: [Arduino](#arduino), [CircuitPython](#circuitpython),
[Qwiic Python](#qwiic-python), [MicroPython](#micropython),
[ESP-IDF](#esp-idf), [Zephyr](#zephyr), [ESPHome](#esphome).

## Per-feature evidence matrix

Each cell is a summary label; the dated sources are the
[file-position bench](bench.md#file-position-bench--17-december-2026),
[wave bench](bench.md#wave-bench--the-0160-wave),
[VFS-facade bench](bench.md#vfs-facade-bench--17-december-2026) and the
automated coverage table in [compatibility](compatibility.md#automated-test-coverage).

| Port | File operations | Positioning / FILE_SIZE64 | Raw-mode guard | Raw-sector path and recovery | VFS facade | Pins / bit-bang | Async submit/poll | ESPHome scheduler |
|---|---|---|---|---|---|---|---|---|
| Arduino | Hardware tested (0.1.67/0.1.62) | Hardware tested (0.1.67) | Hardware tested (0.1.67) | Procedure pending | Not exposed | Mock tested / Build/compile checked | Mock tested | Not exposed |
| CircuitPython | Hardware tested (1.0.24/1.0.21) | Hardware tested (1.0.24) | Hardware tested (1.0.24) | Procedure pending | Mock tested | Mock tested | Mock tested | Not exposed |
| Qwiic Python | Hardware tested (1.0.25/1.0.22) | Hardware tested (1.0.25) | Hardware tested (1.0.25) | Procedure pending | Mock tested | Mock tested | Mock tested | Not exposed |
| MicroPython | Hardware tested (1.0.13/1.0.9) | Hardware tested (1.0.13) | Hardware tested (1.0.13) | Procedure pending | Hardware tested (1.0.13) | Mock tested | Mock tested | Not exposed |
| ESP-IDF | Hardware tested (0.1.9/0.1.5) | Hardware tested (0.1.9) | Hardware tested (0.1.9) | Not exposed | Not exposed | Mock tested / Build/compile checked | Mock tested | Not exposed |
| Zephyr | Hardware tested (1.0.9/1.0.5) | Hardware tested (1.0.9) | Hardware tested (1.0.9) | Not exposed | Not exposed | Mock tested / Build/compile checked | Mock tested | Not exposed |
| ESPHome | Hardware tested (0.1.5, compile/run example) | Hardware tested (0.1.5) | Hardware tested (0.1.5) | Not exposed | Not exposed | Not exposed | Not exposed | Procedure pending (runtime watchdog/Wi-Fi monitor not run) |

The raw-mode guard is tested locally and physically; the raw-sector data path and
recovery are **Procedure pending** until the
[raw block mode safety procedure](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/validation/RAW-MODE-SAFETY.md)
has dated results. [The hardware test record template](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/validation/HARDWARE-TEST-LOG.md)
is a **record template, not evidence**.

## Storage-media matrix

| Media / condition | FAT16 | FAT32 | exFAT | 4 GiB FILE_SIZE64 boundary |
|---|---|---|---|---|
| Physical hardware | Hardware tested at wave versions (FAT16 card); current manifest versions not yet tested | Not yet tested | Not yet tested | Not yet tested |
| Automated checks | Mock tested / Build/compile checked | Mock tested / Build/compile checked | Mock tested / Build/compile checked | Mock tested |

## Bus-rate matrix

| I²C clock | Physical hardware | Current status |
|---|---|---|
| 100 kHz | Zephyr 1.0.5 wave health report (13 Dec 2026) | Not yet tested at current manifest versions |
| 400 kHz | Arduino 0.1.62 and ESP-IDF 0.1.5 wave runs (13 Dec 2026) | Not yet tested at current manifest versions |
| 1 MHz | CircuitPython 1.0.21, Qwiic Python 1.0.22 and MicroPython 1.0.9 wave runs (13 Dec 2026) | Not yet tested at current manifest versions |

## Per-port records

### Arduino

Source anchors: [file-position bench](bench.md#file-position-bench--17-december-2026),
[wave bench](bench.md#wave-bench--the-0160-wave). Latest physical record:
0.1.67 on firmware `v19.12.00`; current manifest 0.1.76 is not yet tested on
hardware.

### CircuitPython

Source anchors: [file-position bench](bench.md#file-position-bench--17-december-2026),
[wave bench](bench.md#wave-bench--the-0160-wave). Latest physical record:
1.0.24 on firmware `v19.12.00`; current manifest 1.0.31 is not yet tested on
hardware.

### Qwiic Python

Source anchors: [file-position bench](bench.md#file-position-bench--17-december-2026),
[wave bench](bench.md#wave-bench--the-0160-wave). Latest physical record:
1.0.25 on firmware `v19.12.00`; current manifest 1.0.33 is not yet tested on
hardware.

### MicroPython

Source anchors: [file-position bench](bench.md#file-position-bench--17-december-2026),
[VFS-facade bench](bench.md#vfs-facade-bench--17-december-2026),
[wave bench](bench.md#wave-bench--the-0160-wave). Latest physical record:
1.0.13 on firmware `v19.12.00`; current manifest 1.0.23 is not yet tested on
hardware.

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

Source anchors: [file-position bench](bench.md#file-position-bench--17-december-2026).
Latest physical record: 0.1.5 compiled with ESPHome 2026.12.1 against ESP-IDF
6.1.1 and run on the harness; current manifest 0.1.10 is not yet tested on
hardware. Scheduler/watchdog/Wi-Fi runtime behaviour is Procedure pending.

## Release gating policy

The release evidence policy is in
[CONTRIBUTING §6](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/CONTRIBUTING.md#6-testing-and-hardware-evidence).
