# expansion-pins — ESPHome example

Use two of the module's six expansion pins as a PWM dimmer and a heartbeat
output, so a board with no free GPIO still drives something.

**What you will learn**

- how `set_pin_mode()`, `pwm_write()` and `write_pin()` map to the module's own
  pin numbers and modes
- why the pin mode is written once, not on every loop
- how a `switch` and a `number` together make a dimmer with one duty write per
  change

**Hardware:** I²C microSD Expansion module with a FAT-formatted microSD card;
SDA → GPIO21, SCL → GPIO22, GND, 3.3 V (or 5 V, never both). An LED and a
resistor on PB2 show the dimmer; a second LED on PB3 blinks once a second. The
expansion pins are 3.3 V logic, so a 5 V load needs a driver or a level
shifter.

**Run**

```sh
esphome run expansion_pins.yaml
```

**Expected output.** On the first poll after the module is found:

```text
[i2c_microsd_expansion:141]:   Address: 0x6E (discovered)
[sd_pins]: PB3 is an output and PB2 is a PWM output
```

The LED on PB3 then blinks once a second. Turn on **Lamp power** and the LED on
PB2 lights at the **Lamp brightness** duty, `128` by default.

**Pin numbers and modes**

| Value | Pin | PWM | This board |
|---|---|---|---|
| `0` | PA0 | no, digital only | absent |
| `1` | PA1 | yes | absent |
| `2` | PB2 | yes | present |
| `3` | PB3 | no | present |
| `4` | PA4 | yes | absent |
| `5` | PA5 | yes | present |

The module reports which pins exist: a read of `PIN_MODE_READ` (`0x1E`) answers
`0xFF` for an absent pin. A command for an absent pin is refused with a NACK,
which the call reports as `false`. This example uses the three pins the board
breaks out.

Modes: `0` digital output, `1` PWM, `2` digital input, `3` input with pull-up,
`4` analog input. `pwm_write(pin, duty)` takes a duty of `0`–`255`.

**What the example does, step by step**

1. The 10 s interval waits until the hub has found the module. A node that boots
   before the module is powered does not lose its pin setup; the interval simply
   runs again.
2. It writes the two pin modes and then applies the current brightness, so the
   lamp comes back at the level it had before the reboot.
3. The 1 s interval toggles PA0. Each toggle is one short I²C write; the module
   holds the pin level between writes.
4. The `number` entity writes only the duty. It does not change the mode, so a
   slider move is one write and not two.

**Saving the modes**

A pin mode is module RAM state. The module starts with its EEPROM copy after a
power cycle, which is the old copy until **Save pin modes** is pressed once.
Press it when the wiring is final. The same button saves the I²C address.

**Adapt it**

- Change the pin number in both the mode write and the duty write. They must
  match, and the pin must be one of the four with PWM.
- Use `write_pin(3, true)` on PB3 for a relay. A relay needs a driver stage; the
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
