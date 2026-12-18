# expansion-pins — ESPHome example

Use two module expansion pins as a PWM dimmer and a heartbeat output, so a board
with no free GPIO still drives something. The example uses PA5 for PWM and
logical pin ID 2 for the heartbeat, so it works on both the three-pin (PB2) and
six-pin (PA6) layouts, with capability masks applied automatically.

**What you will learn**

- how `set_pin_mode()`, `pwm_write()` and `write_pin()` map to the module's own
  pin numbers and modes
- why the pin mode is written once, not on every loop
- how a `switch` and a `number` together make a dimmer with one duty write per
  change

**Hardware:** I²C microSD Expansion module with a FAT- or exFAT-formatted
microSD card; SDA → GPIO21, SCL → GPIO22, GND, 3.3 V (or 5 V, never both). An
LED and a resistor on PA5 show the dimmer; a second LED on ID 2 (PB2 on the
three-pin layout, PA6 on the six-pin layout) blinks once a second. The
expansion pins are 3.3 V logic, so a 5 V load needs a driver or a level
shifter.

**Run**

```sh
esphome run expansion_pins.yaml
```

**Expected output.** On the first poll after the module is found:

```text
[i2c_microsd_expansion:141]:   Address: 0x6E (discovered)
[sd_pins]: PB2 is an output and PA5 is a PWM output
```

On a six-pin module the first name is `PA6` instead of `PB2`. The LED on ID 2
then blinks once a second. Turn on **Lamp power** and the LED on PA5 lights at
the **Lamp brightness** duty, `128` by default.

**Pin numbers and modes**

| ID | Three-pin layout | Six-pin layout | Valid modes |
|---|---|---|---|
| `0` | absent | PA0 | digital only |
| `1` | absent | PA1 | digital, PWM |
| `2` | PB2 | PA6 | three-pin: digital, PWM; six-pin: digital, analog input (no PWM) |
| `3` | PB3 | PA7 | three-pin: digital, threshold PWM; six-pin: digital, analog input (no PWM) |
| `4` | absent | PA4 | all five modes; ADC read |
| `5` | PA5 | PA5 | all five modes; ADC read |

Modes: `0` digital output, `1` PWM, `2` digital input, `3` input with pull-up,
`4` analog input. `pwm_write(pin, duty)` takes a duty of `0`–`255`.

Names and valid modes come from CAPABILITIES bytes 23–29. The component
exposes `pin_name(pin)`, `pin_mode_mask(pin)` and `pin_supports_mode(pin, mode)`;
`capabilities().pin_name_scheme` and `capabilities().pin_valid_modes` hold the
raw decoded values. A frame with any non-zero mask is authoritative for all six
slots; old firmware that reports zeros gets the layout fallback above by pin
count. PA6 and PA7 accept analog-input mode but have no ADC read command; ADC
reads exist only for PA5 and PA4.

**What the example does, step by step**

1. The 10 s interval waits until the hub has found the module. A node that boots
   before the module is powered does not lose its pin setup; the interval simply
   runs again.
2. It writes the two pin modes and then applies the current brightness, so the
   lamp comes back at the level it had before the reboot.
3. The 1 s interval toggles ID 2 (PB2 or PA6). Each toggle is one short I²C
   write; the module holds the pin level between writes.
4. The `number` entity writes only the duty. It does not change the mode, so a
   slider move is one write and not two.

**Saving the modes**

A pin mode is module RAM state. The module starts with its EEPROM copy after a
power cycle, which is the old copy until **Save pin modes** is pressed once.
Press it when the wiring is final. The same button saves the I²C address.

**Adapt it**

- Change the pin number in both the mode write and the duty write. They must
  match, and `pin_supports_mode(pin, 1)` must be true. PA5 and PA1 PWM on both
  layouts; PB2 (ID 2) PWMs only on the three-pin layout, while PA6 (ID 2) and
  PA7 (ID 3) reject PWM on the six-pin layout.
- Use `write_pin(2, true)` on ID 2 for a relay. A relay needs a driver stage; the
  pin supplies only a logic signal.
- Read a button on a present pin in `2` (digital input) mode — the module holds
  the level, but this component does not publish it as an entity yet, so a pin
  read is not part of this example.

**Limits worth knowing**

- Do not move a pin that something else drives. The module does not know what
  the pin is connected to.
- The pins are 3.3 V. A 5 V WS2812B strip needs a level shifter on its data
  input.
- A PWM duty change is a command on the same bus as the card. Keep the dimmer
  slider slow if a card write must finish quickly.

See the [example index](../README.md) and the
[component README](../../README.md) for the rest of the set.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
