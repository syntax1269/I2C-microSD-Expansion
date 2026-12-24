# Raw block mode safety procedure

**Procedure partially executed — some manual power-cut rows remain pending.**
The 21–23 December 2026 bench recorded results for the rows below. On
23 December 2026, MicroPython 1.0.24 recorded both power-cut rows using a relay
that switches module VIN. CircuitPython and Qwiic Python power-cut rows remain
`<pending>` and no claim is made for them.

This procedure checks raw block mode on a real module and card. It is a bench
procedure, not a claim that the checks have already run. Record each run in
[the hardware test record template](HARDWARE-TEST-LOG.md), using generic
labels and keeping raw logs outside this repository.

> **Warning:** Raw block mode bypasses the filesystem and can overwrite
> partitions, filesystems and backups. Use a disposable SD card only, back up
> anything important first, and confirm every LBA before a write. The module
> file API and a host-mounted filesystem must never own the card at the same
> time. A 5 V supply never goes to an expansion pin; expansion pins are not 5 V
> tolerant.

## Required record fields

Every row must include the run identity, host environment, storage media,
electrical and bus fields, result fields, conditions and recovery notes, and
provenance from the hardware test record template. In addition, record the I²C
frequency, supply voltage, firmware version, library version and commit for
each raw-mode row.

## Safety matrix

1. **Enter and leave raw mode repeatedly.** Send `BLOCK_MODE` (`0x53`) target
   `1`, wait for reboot, re-read `CAPABILITIES` byte 21 and confirm it reports
   raw mode. Send target `0`, wait for reboot and confirm file mode. Repeat at
   least 10 cycles and record every transition result.
2. **Power interruption during mode switching.** Cut power after issuing
   `BLOCK_MODE` before or after the reboot completes. On restart, read
   `CAPABILITIES` byte 21 and record the persisted mode. Confirm the module
   can still switch back safely to file mode.
3. **Power interruption during block writes.** Write known sectors, cut power
   mid-write, and restart. Confirm raw reads still answer without a host hang.
   Restore file mode and record whether the card filesystem is consistent,
   repairable or requires formatting. Do not claim an atomic-write guarantee:
   raw mode bypasses filesystem checks and an interrupted write can leave
   metadata inconsistent.
4. **File commands while raw mode is active.** With capability byte 21 equal
   to `1`, issue `OPEN`, `LIST_DIR`, `MAKE_DIR`, `FORMAT` and `SEEK`. Record
   the documented refusal for each command. Confirm no call reports silent
   success and raw sector contents are unchanged.
5. **Recovery after an interrupted write or mode transition.** After
   unmounting any host filesystem (or when none was mounted), switch to file
   mode, format or recreate the test filesystem, and confirm normal file
   operations. Then round-trip raw → file → raw once more.
6. **Boundary sectors and invalid addresses.** Read and write LBA 0 and the
   last sector reported by `CARD_INFO.sector_count`. Try invalid LBAs equal to
   `sector_count` and `0xFFFFFFFF`; both must fail safely. Do not write beyond
   card bounds, and write only to disposable media.
7. **Data integrity.** Write deterministic 512-byte patterns to at least three
   sectors, read them back, and verify the pattern or CRC. Record every
   mismatch, timeout and retry.
8. **State guarantees.** Record what the firmware promises and does not
   promise: the selected mode persists in EEPROM; an interrupted raw write can
   leave the filesystem inconsistent; recovery is limited to filesystem repair
   or formatting; raw mode bypasses filesystem checks.

## Results table

| Check | Required record fields | Run result | Notes |
|---|---|---|---|
| `raw-mode-transition` | Version, commit, firmware, card, bus, supply, 10 cycles | 2026-12-22 PASS | CircuitPython 1.0.31 on RP2040-Zero (CP 11.0.0), firmware `v19.12.8`, central commit `d1b7f2d`, exFAT 31,272,960 sectors, 1 MHz, USB 3.3 V bench supply (not metered): 10/10 enter + 10/10 exit cycles passed (`mode=1` then `mode=0` after each reboot); final raw→file roundtrip passed |
| `raw-power-mode-switch` | Version, commit, firmware, card, power-cut point, persisted byte 21 | 2026-12-23 PASS | MicroPython 1.0.24 on ESP32-D0WD-V3 (MicroPython v1.29.0), protocol revision 2, firmware `v19.12.8`, central commit `4c9c21d`, FAT16 1,984,000 sectors, 1 MHz, 3.3 V bench supply (not metered): relay on ESP32 GPIO17 cut module VIN about 150 ms after the cut point was signalled, just after `BLOCK_MODE` (`0x53`) target 1 was sent, with power off for 10 s. After restart capability byte 21 reported the persisted raw mode `1`; `BLOCK_MODE` target 0 restored file mode on the first attempt (`mode=0`) |
| `raw-power-block-write` | Version, commit, firmware, card, cut point, recovery state | 2026-12-23 PASS | MicroPython 1.0.24, protocol revision 2, same host, runtime, firmware, commit, card, bus and supply as the row above: in raw mode, 512-byte pattern writes to sectors from LBA 1000 were interrupted by a 10 s module VIN cut after 2 sector writes returned; no atomic-write claim. After restart capability byte 21 reported raw mode `1`, a raw read of sector 1000 answered (return value checked, contents not compared), `BLOCK_MODE` target 0 restored file mode on the first attempt, and the recovery file write/readback/remove round trip passed without formatting the card (runner label `consistent`; no filesystem checker was run). A final raw→file round trip passed |
| `raw-file-guard` | Version, commit, firmware, refused commands, sector check | 2026-12-22 PASS | CircuitPython 1.0.31: OPEN, LIST_DIR, MAKE_DIR, FORMAT, SEEK, FILE_SIZE64, COPY and free-space commands refused (wire NACK and host API refusal; OPEN/LIST_DIR/MAKE_DIR/FORMAT `WRONG_MODE` 11, SEEK/FILE_SIZE64/COPY/free-space `INVALID` 1); sector 1000 CRC32 `3D1C0CA2` unchanged and mode still raw. Qwiic Python 1.0.33: OPEN/LIST_DIR/MAKE_DIR/FORMAT refused. MicroPython 1.0.23 on ESP32-D0WD-V3 (MicroPython 1.29.0, FAT16 1 GB): OPEN/LIST_DIR/MAKE_DIR/FORMAT refused with `WRONG_MODE` 11. All at firmware `v19.12.8`, central commit `d1b7f2d`, 1 MHz, 3.3 V bench supply (not metered) |
| `raw-recovery` | Version, commit, firmware, unmount/format steps, round-trip | 2026-12-22 PASS | CircuitPython 1.0.31: exited raw after destructive LBA0/last writes, formatted FAT32, file roundtrip, VFS facade mount/write/read/unmount, final raw→file. Qwiic Python 1.0.33: exited raw, formatted exFAT, file roundtrip, final raw→file. MicroPython 1.0.23: exited raw, formatted FAT16, 512 B direct file roundtrip, mounted `I2CSDBlockDev` through `os.mount`, wrote/read and unmounted, file visible in file mode, final raw→file. Card/filesystem was disposable in each run |
| `raw-invalid-lba` | Version, commit, firmware, invalid LBAs, error names | 2026-12-22 PASS | CircuitPython 1.0.31 and Qwiic Python 1.0.33 on 31,272,960-sector card, and MicroPython 1.0.23 on 1,984,000-sector card: reads at `sector_count` and `0xFFFFFFFF` returned `None`, writes returned `False`; CircuitPython also recorded `last_error=6` (`INVALID`) for both reads and writes. Qwiic and MicroPython logs check only the `None`/`False` return values, not `last_error` |
| `raw-boundary` | Version, commit, firmware, LBA 0 and last sector result | 2026-12-22 PARTIAL | LBA 0 read passed on CircuitPython 1.0.31, Qwiic Python 1.0.33 and MicroPython 1.0.23; LBA 0 write/verify passed on CircuitPython 1.0.31 only. Last sector 31,272,959 write/verify passed on CircuitPython 1.0.31 and Qwiic Python 1.0.33 (exFAT 31,272,960 sectors). On the 1 GB FAT16 card with MicroPython 1.0.23, last sector 1,983,999 read failed `CARD_ERR` 4, write returned True, and readback failed `CARD_ERR` 4; this last-LBA failure remains open. On 22 December 2026 a MicroPython 1.0.24 rerun (central commit `536eeda`, same ESP32-D0WD-V3, MicroPython v1.29.0 and 1 GB FAT16 card, raw/VFS 25 PASS / 1 FAIL) reproduced the same signature: last sector read `CARD_ERR` 4, write True, readback `CARD_ERR` 4; sectors 1,983,998 down to 1,983,872 read 512 B correctly and invalid LBAs 1,984,000 and `0xFFFFFFFF` returned `INVALID` 6. CircuitPython 1.0.32 and Qwiic Python 1.0.34 raw reruns on the exFAT 31,272,960-sector card passed last-sector write/verify. Cross-card and cross-host isolation controls were not completed, so the last-LBA cause remains open |
| `raw-crc-integrity` | Version, commit, firmware, seeds, CRC/pattern result | 2026-12-22 PASS | CircuitPython 1.0.31: seeds 144/37/91 at LBAs 1000/2000/3000, full 512 B compare and CRC32 `D4CD39D5` / `8479D44E` / `25DD3E94`. Qwiic Python 1.0.33: LBA 1000 write/verify and last-sector boundary passed. MicroPython 1.0.23: LBAs 1000 and 2000 full 512 B write/read verified; logs show no mismatches (retry count not instrumented) |
| `raw-state-guarantees` | Version, commit, firmware, documented promises and limits | 2026-12-23 UPDATED | Mode persists in EEPROM slot 7 and is reported in capability byte 21 after reboot; raw mode bypasses filesystem checks and file commands are refused there; interrupted raw writes are not atomic and can corrupt metadata; recovery is formatting or filesystem repair; MicroPython 1.0.24 manual power-cut observations recorded 23 December 2026 (two rows above); CircuitPython and Qwiic Python manual power-cut observations remain pending |

For the two 23 December 2026 MicroPython rows, host operating system, operator,
wiring length, pull-ups and card identity were not recorded. The shared run
fields (board, runtime, card, bus, supply, conditions and provenance) are in the
[23 December bench record](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/docs/bench.md#manual-power-cut-and-card-removal-bench--23-december-2026).

Power cuts and physical supply measurements are manual bench steps: the I²C
host cannot remove module power or probe voltages over the I²C bus. A bench
relay such as the ESP32 GPIO17 relay used on 23 December 2026 can switch module
VIN; the cut and its recovery are still run and recorded by hand, and supply
voltage is not metered. Leave rows pending until the run is executed and
recorded.
