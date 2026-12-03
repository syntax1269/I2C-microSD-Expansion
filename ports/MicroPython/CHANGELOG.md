# Changelog — MicroPython host port

All notable changes to the MicroPython port are documented here.

## [1.0.0] - 2026-11-23

### Added

- **One-shot file helpers**: `write_text()` / `write_file()` create or truncate,
  write, commit and close in one call; `append_text()` / `append_file()` append
  atomically (no `close()` needed). Streaming API is unchanged.
- **`pwm_write(pin, duty)`** — raw duty `0..255` for a pin already in
  `PIN_MODE_PWM_OUTPUT`. `write_pin()` now passes its value through unchanged
  instead of coercing it to `0/1`. PA0 is rejected; PB3 is threshold-only.
  New `examples/ex12_pwm_fade.py`.

- Initial MicroPython driver using `machine.I2C` or `SoftI2C`: protocol rev 2
  streaming file core (`open_write` / `open_read` / `write` / `read` / `sync` /
  `close`), `version`, `card_present`, `reboot` and `read_status`.
- **capability discovery**: `CMD_CAPABILITIES (0x45)`, `Capabilities`,
  `capabilities()` and `supports(bit)`, with CRC-16/CCITT-FALSE validation over
  frame bytes 0..29.
- `MicroSDExpError.UNSUPPORTED` for modules that do not implement a command;
  a NACK on `0x45` is non-fatal in `begin()`.
- Automatic read-path selection: `readfrom_mem()` for hardware I²C (true
  write-then-read repeated START), explicit repeated START for `SoftI2C`.
- Sphinx documentation (`docs/`) and a fourteen-example teaching set (`examples/`),
  each with a header, wiring notes and expected output.

### Fixed

- A rejected `open_write()` / `open_read()` left the module in ERROR state, so
  every later open failed until a CLOSE was sent. The driver now sends CLOSE
  automatically on a failed open while preserving the original `last_error`.
- `card_present()` documentation now notes that boards without card detect do
  not implement the command; examples check `card_detect_present` first.
- `docs/api.rst` used non-existent `featuresA` / `featuresB` names and listed a
  reserved `DirEntry` class. Both corrected; only implemented APIs are shown.

### Documentation

- Full capability reference: all capability-frame bitmap A (0–27) and B (0–8) bits, a
  "used by this port" column, and the `supports()` high-A-bit limitation.
- README sections for capabilities in use, blocking behaviour / timeouts and
  troubleshooting; `docs/api.rst` gained module constants and timing tables.
- `examples/ex11_reboot.py` covers the previously undocumented `reboot()` call.
