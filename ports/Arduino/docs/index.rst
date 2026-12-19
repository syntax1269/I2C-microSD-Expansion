I2C microSD Expansion — Arduino Library
=======================================

Add FAT16, FAT32 and exFAT file storage to any Arduino board with just two I²C
wires. The ``I2C microSD Expansion`` module owns the SD card and the
FAT16/FAT32/exFAT filesystem; your sketch opens files, writes and reads bytes,
lists directories and queries card health over plain ``Wire`` I²C. No FAT/exFAT
stack, SD driver or level shifter in your code.

The host owns the bus (``Wire.begin()``), just like any other I²C device.

**Where to buy:** the assembled `I²C microSD Expansion Module <https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/>`_ is available from Unique Discoveries on Tindie.

.. code-block:: cpp

   #include <Wire.h>
   #include <I2C_microSD_Expansion.h>

   I2CmicroSD microSDexp;

   void setup() {
     Serial.begin(115200);
     Wire.begin();
     if (!microSDexp.begin(0x6E, 400000)) {
       Serial.println(F("module not found"));
       while (1) delay(10);
     }
     MicroSDExpFile *f = openFile(&microSDexp, "HELLO.TXT", "w");
     if (f) {
       const uint8_t msg[] = "HELLO-WORLD";
       fileWrite(f, msg, sizeof(msg) - 1);
       fileClose(f);
     }
   }

   void loop() {}

Requirements
------------

* An Arduino board with a ``Wire`` I²C bus (AVR, ATtiny85 via TinyWireM,
  ESP32, ESP8266 and RP2040 are supported).
* An I²C microSD Expansion module with a microSD card (FAT16, FAT32 or exFAT; the module can format an unformatted or unknown card in place with mode 0 auto, mode 1 force FAT or mode 2 force exFAT — no PC needed).
* Call ``version()`` at startup for the three-line identification banner and
  ``moduleClockHz()`` for the measured CPU clock.

Installation
------------

Install ``I2C microSD Expansion`` from the Arduino Library Manager, or copy
this repository into your sketchbook's ``libraries/`` folder. The library is
zero-heap: fixed buffers, no ``String`` and no ``Serial`` output from the
library itself.

Design notes
------------

* One file can be open per module at a time. ``close()`` and ``sync()`` return
  only after the bytes are committed to the card.
* State is per instance by default: each ``I2CmicroSD`` owns its active-file
  handle and fixed I/O buffer, so several modules on one bus stay independent.
  ``I2CMICROSD_GLOBAL_STATE=1`` restores the legacy shared handle/buffer for
  one instance only (smallest RAM).
* The physical bus is shared. One ``Wire`` controller supplies the pins and the
  clock for every module; configure the clock once with
  :cpp:func:`I2CmicroSD::configureBus` and call ``begin(address)`` per module.
* The library is not reentrant, interrupt-safe or thread-safe: do not call it
  from an ISR, and serialize calls if more than one task can reach the same
  instance or the bus. Per-instance state separates modules, not concurrent
  calls.
* ``begin()`` reads the ``CAPABILITIES`` frame once. The frame reports the board's pin names and each pin's valid-mode mask; :cpp:func:`I2CmicroSD::setPinMode` and :cpp:func:`I2CmicroSD::pwmWrite` check it locally before sending a command.
* Expansion-pin modes apply in RAM only. Call :cpp:func:`I2CmicroSD::savePINMode` once when
  your configuration is final to persist them to the module's EEPROM.

.. toctree::
    :caption: API Reference
    :maxdepth: 3

    api
    verification

.. toctree::
    :caption: Examples

    examples

.. toctree::
    :caption: Links

    Source repository <https://github.com/syntax1269/I2C-microSD-Expansion_Arduino>
    Arduino Library Manager <https://docs.arduino.cc/software/ide-v2/tutorials/ide-v2-installing-a-library/>
    CircuitPython port <https://i2c-microsd-expansion-circuitpython.readthedocs.io/>
    Protocol reference <https://github.com/syntax1269/I2C-microSD-Expansion_Arduino/blob/main/docs/protocol.md>
    Wiring guide <https://github.com/syntax1269/I2C-microSD-Expansion_Arduino/blob/main/docs/wiring.md>

Indices and tables
------------------

* :ref:`genindex`
* :ref:`modindex`
* :ref:`search`

Building these docs locally
---------------------------

From the repository root::

    pip install -r docs/requirements.txt
    python -m sphinx -b html -W docs docs/_build/html

Blocking behavior
-----------------

Most high-level methods are **synchronous**: they poll the module's STATUS
frame with a short ``delay()`` until the operation completes or a timeout
expires. The I²C bus stays protocol-responsive, but your sketch/application is
blocked for the duration — plan for timeouts, real-time loops, cooperative
schedulers and ESP32 tasks.

Timeouts scale up on slow buses and are capped at 120 s by the host.
``begin()`` takes ~1.5 s; ``openWrite()``/``openRead()`` may retry up to six
times; ``write()``/``read()``/``sync()``/``close()`` can each wait tens of
seconds; ``format()`` is destructive and can take minutes (it uses its own unscaled 300 s budget).
``bitbang*()``/``showNeoPixels()``/``savePINMode()``/``diagnostics()`` only do a
bounded number of I²C transactions.


Non-blocking API
----------------

For sketches that cannot block, the submit/poll primitives never sleep:
``beginOpenWrite()``, ``beginOpenRead()``, ``beginClose()``, ``beginFormat()``
and ``beginQuery()`` submit a command and fill a :cpp:class:`MicroSDExpOp`
token; ``pollOp()`` reads STATUS while the operation runs and returns a
``MicroSDExpOpStatus``: ``Busy``, ``IoError``, ``Ok`` or ``Failed``. A finished
token is latched, so later polls return its result without another STATUS read.
After ``Failed``, ``lastError()`` names the error.
``writeNow()``/``readNow()`` move only the bytes that fit right now (zero means
"try again later"), and ``committedBytes()`` reports the commit counter.

Only one async operation may be pending at a time. While an async operation is
pending, synchronous queries and ``listDir()`` are refused locally with
``MICROSDEXP_INVALID`` and send no bus traffic. The API is compiled out by
default in ``I2CSDMODULE_MINIMAL`` builds; override with
``I2CMICROSD_NO_ASYNC=0/1``. The ``Tinyi2cStorage`` flavor does not include it.

.. literalinclude:: ../examples/AsyncWrite/AsyncWrite.ino
    :caption: examples/AsyncWrite/AsyncWrite.ino
    :language: cpp
    :linenos:

Checked queries
---------------

The checked overloads :cpp:func:`I2CmicroSD::exists`,
:cpp:func:`I2CmicroSD::fileSize` and :cpp:func:`I2CmicroSD::isDirectory` return
``true`` only when the command succeeded and write the answer through the
``out`` pointer, so "not found" is distinct from an I²C/card error.
:cpp:func:`I2CmicroSD::lastCallOk` is shorthand for checking ``lastError()``.
The original one-argument forms are unchanged.

