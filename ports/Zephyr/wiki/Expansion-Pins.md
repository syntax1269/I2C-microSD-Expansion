# Expansion pins

The module exposes six expansion pins: PA5, PA6, PA7, PA0, PA1 and PA4. Your
host board needs no free GPIO, timer or LED peripheral to use them. They are
direct 3.3 V MCU pins and are **not 5 V tolerant**; the absolute maximum is
VDD + 0.3 V (3.6 V at VDD = 3.3 V). The `CAPABILITIES` frame reports the pin
names and each pin's valid-mode mask; the driver uses it for names and local
mode validation.

## Pin layout

| Pin | Digital | PWM | Analog input | ADC read | Bit-bang data |
|---|---|---|---|---|---|
| PA5 (ID 5) | yes | yes | yes | `0x18` | yes (default) |
| PA6 (ID 2) | yes | no | yes | no | yes |
| PA7 (ID 3) | yes | no | yes | no | yes |
| PA0 (ID 0) | yes | no | no | no | no |
| PA1 (ID 1) | yes | yes | no | no | no |
| PA4 (ID 4) | yes | yes | yes | `0x34` | no |

Logical IDs map 0=PA0, 1=PA1, 2=PA6, 3=PA7, 4=PA4, 5=PA5; wire slots 0..5 in
`PIN_MODE_READ` order are PA5, PA6, PA7, PA0, PA1, PA4. `pin_name_scheme` is
always 1; any other value is normalized to 1. The command constants
`MICROSDEXP_PIN_PA6` and `MICROSDEXP_PIN_PA7` address logical IDs 2 and 3.

Modes: `DIGITAL_OUTPUT`, `PWM_OUTPUT`, `DIGITAL_INPUT`, `INPUT_PULLUP`,
`ANALOG_INPUT`.

Any non-zero mask block is authoritative for all six slots. A pre-extension
frame with all mode masks zero falls back by `expansion_pin_count`: 6 pins use
scheme 1 and masks `1F 1D 1D 0D 0F 1F`; any other count uses scheme 1 and all
masks `00` (every slot absent). Without a valid capability frame, scheme 1 and
mask `1F` for every slot allow modes 0..4 locally, and the module remains the
authority.

- `microsdexp_set_pin_mode()` applies a mode in RAM immediately; a redundant
  apply is a local no-op and costs no bus transaction. A pin or mode not
  advertised by the capability frame is rejected with `MICROSDEXP_INVALID`.
- `microsdexp_write_pin()` drives a digital output; an absent pin is rejected
  with `MICROSDEXP_INVALID`.
- `microsdexp_read_pin_mode()` / `microsdexp_read_all_pin_modes()` read the
  current modes. `microsdexp_read_all_pin_modes()` returns them in wire order:
  PA5, ID 2, ID 3, PA0, PA1, PA4. `0xFF` means the pin is absent.
- `microsdexp_pin_name()` resolves 0=PA0, 1=PA1, 2=PA6, 3=PA7, 4=PA4, 5=PA5.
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
