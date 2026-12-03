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

The module exposes six expansion pins. They are 3.3 V logic:

* ``PA0`` — digital output only.
* ``PA1`` — digital output, PWM.
* ``PB2`` — digital output, PWM, threshold output.
* ``PB3`` — digital output, PWM, threshold output.
* ``PA4`` — digital output, PWM, ADC.
* ``PA5`` — digital output, PWM, ADC, and the default WS2812B data pin.

A 5 V WS2812B strip needs a level shifter on its data input. ``PB2`` and
``PB3`` double as the debug UART on some boards, so check your carrier before
using them.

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
