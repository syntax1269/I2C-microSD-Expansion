# Expansion pins

The module exposes six expansion pins. Your host board needs no free GPIO,
timer or LED peripheral to use them.

| Pin ID | Digital | PWM | ADC | Bit-bang data | Notes |
|---|---|---|---|---|---|
| `MICROSDEXP_PIN_PA5` | yes | yes | yes | yes | Default WS2812B data pin |
| `MICROSDEXP_PIN_PB2` | yes | yes | no | yes | Threshold output; debug UART on some carriers |
| `MICROSDEXP_PIN_PB3` | yes | yes | no | yes | Threshold output; debug UART on some carriers |
| `MICROSDEXP_PIN_PA0` | yes | no | no | no | Digital only |
| `MICROSDEXP_PIN_PA1` | yes | yes | no | no | PWM |
| `MICROSDEXP_PIN_PA4` | yes | yes | yes | no | PWM and ADC |

Modes: `DIGITAL_OUTPUT`, `PWM_OUTPUT`, `DIGITAL_INPUT`, `INPUT_PULLUP`,
`ANALOG_INPUT`.

- `microsdexp_set_pin_mode()` applies a mode in RAM immediately; a redundant
  apply is a local no-op and costs no bus transaction.
- `microsdexp_write_pin()` drives a digital output.
- `microsdexp_read_pin_mode()` / `microsdexp_read_all_pin_modes()` read the
  current modes. `microsdexp_read_all_pin_modes()` returns them in wire order:
  PA5, PB2, PB3, PA0, PA1, PA4. `0xFF` means the pin is absent.
- `microsdexp_capabilities()` reports `expansion_pin_count`.

## PWM

`microsdexp_pwm_write(pin, duty)` sends a duty of 0..255 through unchanged
(0 = off, 255 = full). Put the pin in `MICROSDEXP_PIN_MODE_PWM_OUTPUT` first.
PA0 has no PWM. `samples/pins` sweeps the duty range.

## ADC

`microsdexp_adc_pin(pin, ...)` and `microsdexp_adc_pa5()` return raw counts.
The pin must be in `MICROSDEXP_PIN_MODE_ANALOG_INPUT`; a pin left in a digital
or PWM mode returns the `0xFFFF` error sentinel. PA4 and PA5 are ADC-capable.

## WS2812B bit-bang

`microsdexp_show_neopixels(pin, grb, count)` sets the bit-bang mode, pushes a
whole frame and latches it in one call. Frames are raw GRB triplets, at most
255 bytes (85 pixels). Put the pin in `DIGITAL_OUTPUT` first, and leave the bus
quiet until the frame has latched.

For a timed waveform instead of pixels, use
`microsdexp_bitbang_set_mode()`, `microsdexp_bitbang_buffer()`,
`microsdexp_bitbang_execute()` with `MICROSDEXP_BITBANG_PROFILE_SCRIPT`, and
`microsdexp_bitbang_clear()`. See `samples/bitbang`.

## Persistence

Pin modes apply in RAM only. `microsdexp_save_pin_modes()` is the only call that
writes the module's EEPROM, so call it once when your configuration is final
rather than in a loop.
