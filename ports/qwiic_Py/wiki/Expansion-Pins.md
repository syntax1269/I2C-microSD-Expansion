# Expansion Pins Over Raw I²C

Besides storage, the module exposes six expansion pins on the six-pin layout,
the only supported layout. The valid modes come from the `CAPABILITIES` frame
(`0x45`). This page gives the raw commands; the host libraries wrap them as
`set_pin_mode()` / `write_pin()` / `pwm_write()`.

## Pin IDs vs. connector pins

| Signal | Pin ID | Digital | PWM | Analog input | ADC read |
|---|---|---|---|---|---|
| PA5 | `5` | yes | yes | yes | yes (`0x18`) |
| PA6 | `2` | yes | **no** | yes | no command |
| PA7 | `3` | yes | **no** | yes | no command |
| PA0 | `0` | yes | **no** | no | no |
| PA1 | `1` | yes | yes | no | no |
| PA4 | `4` | yes | yes | yes | yes (`0x34`) |

Pin IDs are the module's port-pin names, **not** the expansion-connector pin
positions: `PA5=5`, `PA6=2`, `PA7=3`, `PA0=0`, `PA1=1`, `PA4=4`. ID `7` is
reserved.

## Capability frame

`CAPABILITIES` byte `23` is `pin_name_scheme`, always `1` for the six names
PA5, PA6, PA7, PA0, PA1, PA4. Bytes `24`–`29` are one valid-mode mask per
slot, in `PIN_MODE_READ` order. Bit `m` (0–4) is set when mode `m` is valid;
`0x00` means the slot is absent.

The six-pin board reports masks `1F 1D 1D 0D 0F 1F`. Firmware that leaves bytes
`23`–`29` zero falls back by `expansion_pin_count`: 6 uses the six-pin masks
and any other count sets all masks to `00`. The driver exposes the result as
`capabilities().pin_name_scheme`, `pin_valid_modes`, `pin_names()`,
`pin_name(pin)` and `pin_supports_mode(pin, mode)`, and rejects an invalid mode
before sending a command.

## 1. Set a pin's mode

| Cmd | Name | Payload |
|---|---|---|
| `0x10` | `PA5_SET_MODE` | 1 byte mode |
| `0x12` | `PA6_SET_MODE` | 1 byte mode |
| `0x14` | `PA7_SET_MODE` | 1 byte mode |
| `0x32` | `PA0_SET_MODE` | 1 byte mode (digital only) |
| `0x35` | `PA1_SET_MODE` | 1 byte mode |
| `0x37` | `PA4_SET_MODE` | 1 byte mode |

Modes are `0` digital output, `1` PWM output, `2` digital input, `3` input with
pull-up and `4` analog input. The pin's `CAPABILITIES` mask says which modes it
accepts; a PWM request on PA0 or PA6/PA7 is NACKed.

```
W [0x12, 0x00]        # set ID 2 (PA6) to digital output
```

Key behaviors:

- The mode takes effect **immediately in RAM**.
- The module **never writes EEPROM on a mode change**. You can change modes as
  often as you like without wearing the EEPROM.
- A redundant "apply" of the mode already in RAM is a no-op on the module.
- A control write to a pin that is not in output mode is NACKed.

## 2. Drive a pin

| Cmd | Name | Payload |
|---|---|---|
| `0x11` | `PA5_CONTROL` | mode-dependent value |
| `0x13` | `PA6_CONTROL` | mode-dependent value |
| `0x15` | `PA7_CONTROL` | mode-dependent value |
| `0x33` | `PA0_CONTROL` | level (digital only) |
| `0x36` | `PA1_CONTROL` | level or PWM duty |
| `0x38` | `PA4_CONTROL` | level or PWM duty |

In digital-output mode the control value is the level: `0` = low, `1` = high
(any non-zero is treated as high). In PWM mode the same byte is the duty
`0..255` (`0` off, `255` full).

```
W [0x10, 0x00]        # PA5 = digital output
W [0x11, 0x01]        # PA5 = high
W [0x11, 0x00]        # PA5 = low

W [0x35, 0x01]        # PA1 = PWM output
W [0x36, 0x80]        # PA1 = 128/255 duty (~50%)
```

## 3. Read pin state

`R [0x1C] -> 1 byte`, a bitmask of the current pin levels:

| Bit | Pin |
|---|---|
| 0 | PA5 |
| 1 | ID 2 (PA6 or PA6) |
| 2 | ID 3 (PA7 or PA7) |
| 3 | PA4 |
| 4 | PA0 |
| 5 | PA1 |

```
R [0x1C] -> mask         # e.g. 0b001 = PA5 high
```

## 4. Analog input

`R [0x18] -> 2 bytes` returns the 12-bit ADC word from PA5. A six-pin board
adds `R [0x34] -> 2 bytes` for PA4. The ADC uses an internal `1.024 V`
reference, roughly `1 mV` per LSB. An unavailable channel is reported as
`0xFFFF`.

```
R [0x18] -> adc_word (LE)         # PA5, 0..4095, or 0xFFFF if unavailable
R [0x34] -> adc_word (LE)         # PA4, six-pin board only
```

`R [0x19]` (ID 3 ADC) always returns `0xFF` — there is no ADC read command for
ID 3. On a six-pin board PA6/PA7 accept analog-input mode, but their ADC values
have no read command in this protocol revision; use PA5 or PA4 for ADC reads.

## 5. Temperature

`R [0x17] -> 2-byte integer Kelvin (LE)`. This is the module die temperature
rounded to whole kelvin — **not** an ADC count and not a fixed-point value. The
host libraries expose it as `temperature_k()` / `temperatureK()`; subtract 273.15
for degrees Celsius (e.g. `294` ≈ 21 °C).
In the host libraries both the temperature and PA5 ADC calls use `0xFFFF`
as their error/unavailable sentinel.

## 6. Persist configuration to EEPROM

`W [0x1A]` with **no payload** (STOP only) writes the current pin modes **and the
I²C address** to the module's EEPROM so they survive reset/power loss.

```
W [0x10, 0x00]        # PA5 output
W [0x12, 0x00]        # PA6 output
...                    # final configuration
W [0x1A]              # persist once, at teardown
```

Because applies are RAM-only, call `0x1A` once when the configuration is final.
A redundant save (nothing changed since the last) is a harmless no-op. Expect a
brief NVM stall (~3 ms) while the EEPROM writes.

## 7. Change the module's I²C address

`W [0x16, addr]` changes the module's address live, applied from STOP. Valid
addresses are `0x6A`–`0x6F`. Persist the new address with `0x1A` so it survives a
reset.

```
W [0x16, 0x6C]        # module answers at 0x6C from now on
W [0x1A]              # persist it
```

Remember to update the address your master uses afterwards, and keep track of the
module — all six addresses are discoverable by the Qwiic driver.

## 8. Blinking a pin from raw commands

```
W [0x14, 0x00]        # ID 3 (PA7 or PA7) = output
loop:
    W [0x15, 0x01]    # ID 3 high
    delay(200)
    W [0x15, 0x00]    # ID 3 low
    delay(200)
```

For precisely-timed pulses, generating edges over I²C is limited by bus latency.
Use the module-side [bit-bang script engine](Bit-Bang-Engine.md) instead — it runs
on the module and needs no host involvement.

## See also

- [Bit-Bang Engine](Bit-Bang-Engine.md) — timed pin edges and WS2812B
- [Protocol Reference](Protocol-Reference.md#3-expansion-pins-and-housekeeping) — command table
- [Error Codes](Error-Codes.md)
