# Expansion Pins Over Raw I²C

Besides storage, the module exposes six spare pins: PA5, PA6, PA7, PA0, PA1 and
PA4 (wire slots 0..5 in `PIN_MODE_READ` order). They are direct 3.3 V MCU pins
and are **not 5 V tolerant**; the absolute maximum is VDD + 0.3 V (3.6 V at
VDD = 3.3 V).

You can drive them as digital outputs, inputs or PWM, read their state, sample
PA5/PA4 with the ADC, and persist their configuration to EEPROM. This page
gives the raw commands; the host libraries wrap them as `setPinMode()` /
`writePin()` / `pwmWrite()` (C++) or `set_pin_mode()` / `write_pin()` /
`pwm_write()` (Python).

## Pin IDs vs. connector pins

The logical IDs are fixed: 0=PA0, 1=PA1, 2=PA6, 3=PA7, 4=PA4, 5=PA5. The
`CAPABILITIES` frame bytes 23–29 report `pin_name_scheme` (always `1`, any
other value normalized to `1`) and the valid modes per wire slot:

| Wire slot | Pin | Pin ID | Valid modes |
|---|---|---|---|
| 0 | PA5 | `5` | all five modes; ADC read `0x18` |
| 1 | PA6 | `2` | digital + analog input; no PWM, no ADC read command |
| 2 | PA7 | `3` | digital + analog input; no PWM, no ADC read command |
| 3 | PA0 | `0` | digital only |
| 4 | PA1 | `1` | digital + PWM |
| 5 | PA4 | `4` | all five modes; ADC read `0x34` |

The modes are `0` digital output, `1` PWM output, `2` digital input, `3` input
with pull-up and `4` analog input. In the capability frame each mask bit `m`
describes mode `m`: `0x1F` all five, `0x1D` no PWM, `0x0F` no analog input,
`0x0D` digital only, `0x00` absent. The six-pin layout advertises scheme `1`
with masks `1F 1D 1D 0D 0F 1F`. Any non-zero mask block is authoritative for all
six slots. Pre-extension firmware that leaves bytes 23–29 zero uses the six-pin
masks as the fallback for count 6 and reports scheme `1` with all masks `0x00`
for any other count. A missing or invalid capability frame uses scheme `1` with
mask `1F` on every slot, and the module remains the authority.

PA6 and PA7 accept analog input mode `4` but have no PWM and no ADC read
command; the read commands exist for PA5 and PA4 only. PA0 is digital only.

## 1. Set a pin's mode

| Cmd | Name | Payload |
|---|---|---|
| `0x10` | `PA5_SET_MODE` | 1 byte mode |
| `0x12` | `PA6_SET_MODE` | 1 byte mode |
| `0x14` | `PA7_SET_MODE` | 1 byte mode |
| `0x32` | `PA0_SET_MODE` | 1 byte mode (digital only) |
| `0x35` | `PA1_SET_MODE` | 1 byte mode |
| `0x37` | `PA4_SET_MODE` | 1 byte mode |

`PA6_SET_MODE` and `PA7_SET_MODE` are legacy slot names for IDs 2 and 3; on a
six-pin board they set PA6 and PA7.

Mode `0` = digital output, `1` = PWM output, `2` = digital input, `3` = input
with pull-up, `4` = analog input. The board NACKs a mode its pin does not
support (for example PWM on PA0 or on PA6/PA7), and the host library also
checks the capability mask and rejects it locally with `MICROSDEXP_INVALID`
before any bus traffic.

```
W [0x12, 0x00]        # set ID 2 to digital output (PA6 or PA6)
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

| Bit | Wire slot / pin |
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

`R [0x18] -> 2 bytes` returns the 12-bit ADC word from PA5. The extended board
adds `R [0x34] -> 2 bytes` for PA4. The ADC uses an internal `1.024 V`
reference, roughly `1 mV` per LSB. An unavailable channel is reported as
`0xFFFF`. On the six-pin layout PA6 and PA7 accept analog input mode `4`, but
no ADC read command exists for them in this protocol revision.

```
R [0x18] -> adc_word (LE)         # PA5, 0..4095, or 0xFFFF if unavailable
R [0x34] -> adc_word (LE)         # PA4, extended board only
```

`R [0x19]` (legacy PA7 ADC slot) always returns `0xFF` — `ADC_READ_PA7` is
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
W [0x14, 0x00]        # output on ID 3 (PA7, or PA7 on six-pin)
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
