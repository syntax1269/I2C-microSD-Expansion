# Raw block mode safety procedure

**Procedure pending — no results yet.** Every result row below still contains
`<pending>`; no physical raw-sector qualification has been recorded.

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
| `raw-mode-transition` | Version, commit, firmware, card, bus, supply, 10 cycles | `<pending>` | `<observations>` |
| `raw-power-mode-switch` | Version, commit, firmware, card, power-cut point, persisted byte 21 | `<pending>` | `<observations>` |
| `raw-power-block-write` | Version, commit, firmware, card, cut point, recovery state | `<pending>` | `<observations>` |
| `raw-file-guard` | Version, commit, firmware, refused commands, sector check | `<pending>` | `<observations>` |
| `raw-recovery` | Version, commit, firmware, unmount/format steps, round-trip | `<pending>` | `<observations>` |
| `raw-invalid-lba` | Version, commit, firmware, invalid LBAs, error names | `<pending>` | `<observations>` |
| `raw-boundary` | Version, commit, firmware, LBA 0 and last sector result | `<pending>` | `<observations>` |
| `raw-crc-integrity` | Version, commit, firmware, seeds, CRC/pattern result | `<pending>` | `<observations>` |
| `raw-state-guarantees` | Version, commit, firmware, documented promises and limits | `<pending>` | `<observations>` |

Power cuts and physical supply measurements are manual bench steps: the host
cannot remove module power or probe voltages over the I²C bus. Leave rows
pending until the run is executed and recorded.
