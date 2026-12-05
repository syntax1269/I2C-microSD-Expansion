# Changelog

All notable changes to the ESP-IDF component are recorded here. The format
follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the
component uses [semantic versioning](https://semver.org/).

## [0.1.1] - 2026-12-05

### Added

- **`MICROSDEXP_CAPB_UTF8_NAMES` — bitmap B, bit 22.** The protocol bit a
  firmware sets once its FAT layer accepts non-ASCII UTF-8 paths. Every shipping
  firmware (v18.12.80 included) clears it, so a path containing a byte >= 0x80
  still fails with the component's open error (`ERR_OPEN` on the wire); query it
  with `supports()` rather than assuming the capability from the module model. No
  wire change.

## [0.1.0] — initial public release

### Added

- Native ESP-IDF host library (`i2c_microsd_expansion`) for the I²C microSD
  Expansion module, built on `driver/i2c_master.h` (ESP-IDF 5.2+).
- Streaming and one-shot file API: `openWrite` / `openRead` / `openAppend`,
  `write` / `read` / `sync` / `close`, and `writeText` / `writeFile` /
  `appendText` / `appendFile`.
- Directory operations (`mkdir`, `rmdir`, `remove`, `listDir`) and checked
  query overloads for `exists`, `fileSize` and `isDirectory`.
- Card and module information: `cardInfo`, `volumeName`, `moduleClockHz`,
  `temperatureK`, `adcPA5` / `adcPin`, and the three-line identification
  banner through `version()` / `firmwareBanner()`.
- Capability discovery with feature bits, so firmware can adapt to the module
  revision instead of guessing from a version string.
- Expansion-pin control (digital output, input, pull-up, PWM), persistence via
  `savePINMode()`, and the module-side bit-bang engine for WS2812B frames and
  timed pin scripts.
- Non-blocking submit/poll API (`beginOpenWrite`, `pollOp`, `writeNow`,
  `readNow`, `beginClose`) that never sleeps.
- One-page diagnostics report, both as a caller-owned buffer and through
  `ESP_LOGI`.
- Two bus-ownership modes: a component-owned bus created from pins, or a
  caller-owned `i2c_master_bus_handle_t` shared with other devices.
- 22 example projects covering storage, robustness, pins, multiple modules and
  browser-based file managers, each heavily commented for first-time users.
- Sphinx documentation for Read the Docs, plus a technical wiki covering the
  wire protocol, status polling, error codes and the bit-bang engine.

[0.1.0]: https://github.com/syntax1269/I2C_microSD_Expansion_ESP-IDF/releases/tag/v0.1.0
