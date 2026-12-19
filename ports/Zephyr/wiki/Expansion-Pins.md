# Expansion pins

The module exposes up to six expansion pins, depending on the board layout.
Your host board needs no free GPIO, timer or LED peripheral to use them. The
`CAPABILITIES` frame reports the pin-name scheme and each pin's valid-mode
mask; the driver uses it for names and local mode validation.

## Pin layouts

| Layout | Pin | Digital | PWM | Analog input | ADC read | Bit-bang data |
|---|---|---|---|---|---|---|
| Three-pin | PA5 (ID 5) | yes | yes | yes | `0x18` | yes |
| Three-pin | PB2 (ID 2) | yes | yes | no | no | yes |
| Three-pin | PB3 (ID 3) | yes | threshold-only | no | no | yes |
| Six-pin | PA5 (ID 5) | yes | yes | yes | `0x18` | yes (default) |
| Six-pin | PA6 (ID 2) | yes | no | yes | no | yes |
| Six-pin | PA7 (ID 3) | yes | no | yes | no | yes |
| Six-pin | PA0 (ID 0) | yes | no | no | no | no |
| Six-pin | PA1 (ID 1) | yes | yes | no | no | no |
| Six-pin | PA4 (ID 4) | yes | yes | yes | `0x34` | no |

On the three-pin layout PA0, PA1 and PA4 are absent. On the six-pin layout the
wire slots for logical IDs 2 and 3 are PA6 and PA7, even though the command
constants are named `MICROSDEXP_PIN_PB2` and `MICROSDEXP_PIN_PB3`.

Modes: `DIGITAL_OUTPUT`, `PWM_OUTPUT`, `DIGITAL_INPUT`, `INPUT_PULLUP`,
`ANALOG_INPUT`.

A pre-extension frame with all mode masks zero falls back by
`expansion_pin_count`: 6 pins use scheme 1 and masks `1F 1D 1D 0D 0F 1F`; 3 pins
use scheme 0 and masks `1F 0F 0F 00 00 00`; any other count uses scheme 0 and
all masks `00` (every slot absent). Without a valid capability frame, scheme 0
and mask `1F` for every slot allow modes 0..4 locally, and the module remains
the authority.

- `microsdexp_set_pin_mode()` applies a mode in RAM immediately; a redundant
  apply is a local no-op and costs no bus transaction. A pin or mode not
  advertised by the capability frame is rejected with `MICROSDEXP_INVALID`.
- `microsdexp_write_pin()` drives a digital output; an absent pin is rejected
  with `MICROSDEXP_INVALID`.
- `microsdexp_read_pin_mode()` / `microsdexp_read_all_pin_modes()` read the
  current modes. `microsdexp_read_all_pin_modes()` returns them in wire order:
  PA5, ID 2, ID 3, PA0, PA1, PA4. `0xFF` means the pin is absent.
- `microsdexp_pin_name()` resolves the board name (`PA6`/`PA7` for scheme 1,
  `PB2`/`PB3` for scheme 0).
- `microsdexp_pin_valid_modes()` returns the pin's bitmask and
  `microsdexp_pin_mode_supported()` checks one mode.

## PWM

`microsdexp_pwm_write(pin, duty)` sends a duty of 0..255 through unchanged
(0 = off, 255 = full). Put the pin in `MICROSDEXP_PIN_MODE_PWM_OUTPUT` first.
PA0 has no PWM; on the six-pin layout PA6 and PA7 have no PWM either, and the
driver rejects them locally. `samples/pins` sweeps the duty range.

## ADC

`microsdexp_adc_pin(pin, ...)` and `microsdexp_adc_pa5()` return raw counts
for PA5 and PA4, the only pins with ADC read commands. The pin must be in
`MICROSDEXP_PIN_MODE_ANALOG_INPUT`; a pin left in a digital or PWM mode returns
the `0xFFFF` error sentinel. PA6 and PA7 accept analog-input mode on the
six-pin layout but have no ADC read command, so `microsdexp_adc_pin()` rejects
them with `MICROSDEXP_INVALID`.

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
