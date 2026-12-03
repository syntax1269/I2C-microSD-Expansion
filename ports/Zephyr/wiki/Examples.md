# Examples

Nine complete Zephyr applications. Each one builds against this module, ships
board overlays for `nucleo_f103rb` and `esp32_devkitc_wroom`, and is heavily
commented so it doubles as a tutorial.

| Sample | What it shows |
|---|---|
| `quickstart` | Init, banner, write/append/read, size, diagnostics — start here |
| `basic` | STATUS frame, capability summary, full diagnostics report |
| `files` | One-shot and streaming I/O, size query, directory listing |
| `async` | Submit/poll open, write, close and read without blocking |
| `capabilities` | Capability frame, feature bits, card info, pins, temperature |
| `clock` | Set/read the module RTC, read the measured clock |
| `pins` | Digital output, PWM sweep, ADC and a WS2812B frame |
| `bitbang` | Workspace script profile played by the module |
| `throughput` | Transfer-rate measurement with a byte-identical check |

## Build and flash

```sh
west build -p always -b esp32_devkitc_wroom samples/quickstart \
  -- -DZEPHYR_EXTRA_MODULES=<module>
west flash
```

Swap the board name and sample directory for another target. If your board is
not one of the two with an overlay, copy `boards/nucleo_f103rb.overlay` into
`boards/<your-board>.overlay` and change the bus label.

## Choosing a sample

- New hardware: `basic`, then `quickstart`.
- Application skeleton: `quickstart` or `files`.
- Tight loop or RTOS application: `async`.
- LED, PWM or sensor on a spare pin: `pins`, then `bitbang`.
- Bus or card tuning: `throughput`, then [[Performance-Guide]].
