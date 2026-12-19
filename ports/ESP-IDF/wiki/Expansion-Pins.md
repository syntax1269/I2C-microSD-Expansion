# Expansion Pins Over Raw I²C

Besides storage, the module exposes spare pins. The board has one of two
layouts:

| Layout | Pins (wire slots 0..5) |
|---|---|
| Three-pin | PA5, PB2, PB3 |
| Six-pin | PA5, PA6, PA7, PA0, PA1, PA4 |

You can drive them as digital outputs, inputs or PWM, read their state, sample
PA5/PA4 with the ADC, and persist their configuration to EEPROM. This page
gives the raw commands; the host libraries wrap them as `setPinMode()` /
`writePin()` / `pwmWrite()` (C++) or `set_pin_mode()` / `write_pin()` /
`pwm_write()` (Python).

## Pin IDs vs. connector pins

The logical IDs are fixed: PA0 = `0`, PA1 = `1`, PA4 = `4`, PA5 = `5`, and IDs
`2` and `3`. The names of IDs 2 and 3 depend on the board layout, and the
`CAPABILITIES` frame bytes 23–29 report both the names and the valid modes:

| Wire slot | Scheme 0 name | Scheme 1 name | Pin ID | Valid modes |
|---|---|---|---|---|
| 0 | PA5 | PA5 | `5` | all five modes; ADC read `0x18` |
| 1 | PB2 | PA6 | `2` | scheme 0: digital + PWM; scheme 1: digital + analog input, no PWM |
| 2 | PB3 | PA7 | `3` | scheme 0: digital + threshold-only PWM; scheme 1: digital + analog input, no PWM |
| 3 | PA0 | PA0 | `0` | digital only |
| 4 | PA1 | PA1 | `1` | digital + PWM |
| 5 | PA4 | PA4 | `4` | all five modes; ADC read `0x34` |

The modes are `0` digital output, `1` PWM output, `2` digital input, `3` input
with pull-up and `4` analog input. In the capability frame each mask bit `m`
describes mode `m`: `0x1F` all five, `0x1D` no PWM, `0x0F` no analog input,
`0x0D` digital only, `0x00` absent. Six-pin boards advertise scheme `1` with
masks `1F 1D 1D 0D 0F 1F`; three-pin boards advertise scheme `0` with
`1F 0F 0F 00 00 00`. Pre-extension firmware that leaves bytes 23–29 zero uses
these same masks as the fallback for counts 6 and 3; any other count gives
scheme 0 and every pin absent. Without a valid capability frame, scheme 0 and
mask `1F` on every slot allow modes 0..4 locally, and the module remains the
authority.

Pins that do not exist on a given module revision read back as `0xFF`; check
`readAllPinModes()` or `pinSupportsMode()` rather than assuming every pin is
present. On the six-pin layout PA6 and PA7 accept analog input mode `4` but
have no ADC read command; the read commands exist for PA5 and PA4 only.

\* PB3 mode `1` is a threshold output, not true timer PWM: duty `0..127`
drives LOW and `128..255` drives HIGH. Use PA5, PA1 or PA4 for true timer PWM;
PB2 is also PWM on the three-pin layout. PA6 and PA7 have no PWM.

Pin IDs are the module port numbers, **not** the expansion-connector pin positions.
ID `7` is reserved. The command names `PB2_SET_MODE` and `PB3_SET_MODE` are
legacy slot names for IDs 2 and 3; on a six-pin board they address PA6 and PA7.

## 1. Set a pin's mode

| Cmd | Name | Payload |
|---|---|---|
| `0x10` | `PA5_SET_MODE` | 1 byte mode |
| `0x12` | `PB2_SET_MODE` | 1 byte mode |
| `0x14` | `PB3_SET_MODE` | 1 byte mode |
| `0x32` | `PA0_SET_MODE` | 1 byte mode (digital only) |
| `0x35` | `PA1_SET_MODE` | 1 byte mode |
| `0x37` | `PA4_SET_MODE` | 1 byte mode |

`PB2_SET_MODE` and `PB3_SET_MODE` are legacy slot names for IDs 2 and 3; on a
six-pin board they set PA6 and PA7.

Mode `0` = digital output, `1` = PWM output, `2` = digital input, `3` = input
with pull-up, `4` = analog input. The board NACKs a mode its pin does not
support (for example PWM on PA0 or on PA6/PA7), and the host library also
checks the capability mask and rejects it locally with `MICROSDEXP_INVALID`
before any bus traffic.

```
W [0x12, 0x00]        # set ID 2 to digital output (PB2 or PA6)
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
| `0x13` | `PB2_CONTROL` | mode-dependent value |
| `0x15` | `PB3_CONTROL` | mode-dependent value |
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

| Bit | Wire slot / pin |
|---|---|
| 0 | PA5 |
| 1 | ID 2 (PB2 or PA6) |
| 2 | ID 3 (PB3 or PA7) |
| 3 | PA4 |
| 4 | PA0 |
| 5 | PA1 |

```
R [0x1C] -> mask         # e.g. 0b001 = PA5 high
```

## 4. Analog input

`R [0x18] -> 2 bytes` returns the 12-bit ADC word from PA5. The extended board
adds `R [0x34] -> 2 bytes` for PA4. The ADC uses an internal `1.024 V`
reference, roughly `1 mV` per LSB. An unavailable channel is reported as
`0xFFFF`. On the six-pin layout PA6 and PA7 accept analog input mode `4`, but
no ADC read command exists for them in this protocol revision.

```
R [0x18] -> adc_word (LE)         # PA5, 0..4095, or 0xFFFF if unavailable
R [0x34] -> adc_word (LE)         # PA4, extended board only
```

`R [0x19]` (legacy PB3 ADC slot) always returns `0xFF` — `ADC_READ_PB3` is
reserved; it has no ADC read path on either layout.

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
W [0x12, 0x00]        # PB2 output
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
W [0x14, 0x00]        # output on ID 3 (PB3, or PA7 on six-pin)
loop:
    W [0x15, 0x01]    # high
    delay(200)
    W [0x15, 0x00]    # low
    delay(200)
```

For precisely-timed pulses, generating edges over I²C is limited by bus latency.
Use the module-side [bit-bang script engine](Bit-Bang-Engine.md) instead — it runs
on the module and needs no host involvement.

## See also

- [Bit-Bang Engine](Bit-Bang-Engine.md) — timed pin edges and WS2812B
- [Protocol Reference](Protocol-Reference.md#3-expansion-pins-and-housekeeping) — command table
- [Error Codes](Error-Codes.md)
