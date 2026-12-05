# Changelog

All notable changes to this library are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and the project uses
[semantic versioning](https://semver.org/).

## v1.0.1

- Add `MICROSDEXP_CAPB_UTF8_NAMES` (bitmap B, bit 22), the bit a firmware sets
  once its FAT layer accepts non-ASCII UTF-8 paths. Every shipping firmware
  clears it (v18.12.80 included), so such a path still fails to open; query it
  with `microsdexp_supports()` rather than assuming it from the module model. No
  wire change.

## v1.0.0

- Initial native Zephyr C driver (Zephyr 3.7 LTS baseline).
- Devicetree-based bus, address and clock configuration, with a module-specific
  compatible string and binding.
- Zero-heap caller-owned context, fixed buffers, no C++ dependency.
- Synchronous file API plus one-shot write, append and read helpers.
- Optional submit/poll (non-blocking) API via `CONFIG_MICROSDEXP_ASYNC`.
- Directory queries, card information, capability discovery and
  buffer-plus-log diagnostics.
- Expansion-pin digital modes, PWM, ADC and WS2812B bit-bang output.
- Samples: `quickstart`, `basic`, `files`, `async`, `capabilities`, `clock`,
  `pins`, `bitbang`, `throughput`.
