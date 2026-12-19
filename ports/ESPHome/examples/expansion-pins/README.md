# expansion-pins — ESPHome example

Use two module expansion pins as a PWM dimmer and a heartbeat output, so a board
with no free GPIO still drives something. The example uses PA5 for PWM and
logical pin ID 2 (PA6) for the heartbeat on the six-pin layout, with capability
masks applied automatically.

**What you will learn**

- how `set_pin_mode()`, `pwm_write()` and `write_pin()` map to the module's own
  pin numbers and modes
- why the pin mode is written once, not on every loop
- how a `switch` and a `number` together make a dimmer with one duty write per
  change

**Hardware:** I²C microSD Expansion module with a FAT- or exFAT-formatted
microSD card; SDA → GPIO21, SCL → GPIO22, GND, and VIN → 3.3 V (or 5 V, one
supply only, never both). The I²C lines are level-translated (external side
VIN-referenced, MCU side 3.3 V). An LED and a resistor on PA5 show the dimmer;
a second LED on ID 2 (PA6) blinks once a second. Expansion pins are direct
3.3 V MCU pins and are not 5 V tolerant (absolute maximum VDD + 0.3 V = 3.6 V
at VDD = 3.3 V), so a 5 V load needs a driver or a level shifter.

**Run**

```sh
esphome run expansion_pins.yaml
```

**Expected output.** On the first poll after the module is found:

```text
[i2c_microsd_expansion:141]:   Address: 0x6E (discovered)
[sd_pins]: PA6 is an output and PA5 is a PWM output
```

The LED on ID 2 (PA6) then blinks once a second. Turn on **Lamp power** and the
LED on PA5 lights at the **Lamp brightness** duty, `128` by default.

**Pin numbers and modes**

| ID | Pin | Valid modes |
|---|---|---|
| `0` | PA0 | digital only |
| `1` | PA1 | digital, PWM |
| `2` | PA6 | digital, analog input (no PWM, no ADC read) |
| `3` | PA7 | digital, analog input (no PWM, no ADC read) |
| `4` | PA4 | all five modes; ADC read |
| `5` | PA5 | all five modes; ADC read |

Modes: `0` digital output, `1` PWM, `2` digital input, `3` input with pull-up,
`4` analog input. `pwm_write(pin, duty)` takes a duty of `0`–`255`.

Names and valid modes come from CAPABILITIES bytes 23–29. The component
exposes `pin_name(pin)`, `pin_mode_mask(pin)` and `pin_supports_mode(pin, mode)`;
`capabilities().pin_name_scheme` and `capabilities().pin_valid_modes` hold the
raw decoded values. A frame with any non-zero mask is authoritative for all six
slots; old firmware that reports zeros gets the six-pin fallback (`1F 1D 1D 0D
0F 1F`) for count 6 and reports everything absent for any other count. A
missing or invalid capability frame uses scheme 1 with mask `1F` on every slot.
PA6 and PA7 accept analog-input mode but have no ADC read command; ADC reads
exist only for PA5 and PA4.

**What the example does, step by step**

1. The 10 s interval waits until the hub has found the module. A node that boots
   before the module is powered does not lose its pin setup; the interval simply
   runs again.
2. It writes the two pin modes and then applies the current brightness, so the
   lamp comes back at the level it had before the reboot.
3. The 1 s interval toggles ID 2 (PA6). Each toggle is one short I²C write;
   the module holds the pin level between writes.
4. The `number` entity writes only the duty. It does not change the mode, so a
   slider move is one write and not two.

**Saving the modes**

A pin mode is module RAM state. The module starts with its EEPROM copy after a
power cycle, which is the old copy until **Save pin modes** is pressed once.
Press it when the wiring is final. The same button saves the I²C address.

**Adapt it**

- Change the pin number in both the mode write and the duty write. They must
  match, and `pin_supports_mode(pin, 1)` must be true. PA5, PA1 and PA4 have
  PWM; PA6 (ID 2), PA7 (ID 3) and PA0 (ID 0) reject PWM.
- Use `write_pin(2, true)` on ID 2 for a relay. A relay needs a driver stage; the
  pin supplies only a logic signal.
- Read a button on a present pin in `2` (digital input) mode — the module holds
  the level, but this component does not publish it as an entity yet, so a pin
  read is not part of this example.

**Limits worth knowing**

- Do not move a pin that something else drives. The module does not know what
  the pin is connected to.
- The pins are direct 3.3 V MCU pins and are not 5 V tolerant (absolute maximum
  VDD + 0.3 V, 3.6 V at VDD = 3.3 V). A 5 V WS2812B strip needs a level shifter
  on its data input.
- A PWM duty change is a command on the same bus as the card. Keep the dimmer
  slider slow if a card write must finish quickly.

See the [example index](../README.md) and the
[component README](../../README.md) for the rest of the set.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
