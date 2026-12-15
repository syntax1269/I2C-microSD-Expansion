Wiring
======

Four wires connect the host board to the module.

=============  ===================
Host           Module
=============  ===================
SDA            SDA
SCL            SCL
GND            GND
3.3 V or 5 V   Power (one only)
=============  ===================

Power and logic
---------------

* The module accepts 3.3 V or 5 V bus logic, so **no external level shifter is
  needed** on the I²C lines.
* Power the module from **one** supply. Never connect 3.3 V and 5 V at the same
  time.
* 3.3 kΩ pull-ups are fitted on the module. If your board already provides
  pull-ups, remove the module's via the underside trace cut. 3.3 kΩ is chosen
  over 4.7 kΩ so that 1 MHz operation remains reliable.
* The module answers at address ``0x6E`` by default.

Expansion pins
--------------

The module exposes up to six expansion pins, depending on the board layout.
They are 3.3 V logic. The ``CAPABILITIES`` frame reports the layout's pin
names and the valid modes of every pin; the host driver validates a mode
against that mask before sending a command.

**Three-pin layout (PA5, PB2, PB3):**

* ``PA5`` — digital output/input, PWM, analog input, ADC read (0x18), and the
  default WS2812B data pin.
* ``PB2`` — digital output/input and PWM. No ADC read command.
* ``PB3`` — digital output/input and PWM (threshold output, not true timer PWM).
  No ADC read command.
* ``PA0``, ``PA1`` and ``PA4`` are absent.

**Six-pin layout (PA5, PA6, PA7, PA0, PA1, PA4):**

* ``PA5`` — digital output/input, PWM, analog input, ADC read (0x18), and the
  default WS2812B data pin.
* ``PA6`` — digital output/input and analog-input mode. No PWM.
* ``PA7`` — digital output/input and analog-input mode. No PWM.
* ``PA0`` — digital only.
* ``PA1`` — digital output/input and PWM.
* ``PA4`` — digital output/input, PWM, analog input and ADC read (0x34).

``PA6`` and ``PA7`` have no ADC read command in this protocol even though they
accept analog-input mode. ``PB2_SET_MODE`` and ``PB3_SET_MODE`` are legacy
command names for logical pin IDs 2 and 3; on the six-pin layout those commands
address ``PA6`` and ``PA7``.

A 5 V WS2812B strip needs a level shifter on its data input.

Bus speed
---------

Start at 400 kHz. 100 kHz is the safest choice on long cables or weak
pull-ups. 1 MHz works on short, well-decoupled wiring; verify it with the
byte-identical check in ``samples/throughput`` before relying on it.

Board notes
-----------

* **Nucleo-F103RB** — the samples drive the module from ``&i2c1``. Connect the
  module to the board's I²C1 pins and common ground.
* **ESP32 DevKitC** — the samples use the default I²C pins and a 1 MHz bus in
  ``samples/throughput``; the other samples stay at 400 kHz.

For your own board, copy a sample's ``boards/*.overlay`` file, keep the module
node, and change the bus label and clock frequency to match your hardware.
