I²C microSD Expansion — ESP-IDF Component
=========================================

Add FAT16, FAT32 and exFAT storage to any ESP32-family project with just two I²C
wires. The **I²C microSD Expansion** module owns the SD card and the
FAT16/FAT32/exFAT filesystem; your firmware opens files, writes and reads bytes,
lists directories, queries card health and drives the module's spare pins over
plain I²C. No FAT/exFAT stack, SD driver, SPI bus or level shifter in your
application.

This component is the native ESP-IDF host library. It uses the ESP-IDF I²C
master driver and has no Arduino framework dependency.

**Where to buy:** the assembled `I²C microSD Expansion Module <https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/>`_ is available from Unique Discoveries on Tindie.

.. code-block:: cpp

   #include "I2C_microSD_Expansion.h"

   I2CmicroSD microSDexp;

   extern "C" void app_main(void) {
     // The component creates and owns the bus on SDA=21, SCL=22.
     if (!microSDexp.begin(21, 22, 0x6E, 400000)) {
       return;
     }
     microSDexp.writeText("HELLO.TXT", "HELLO-WORLD");
     microSDexp.end();
   }

Why use the module?
-------------------

* **Two wires, no storage stack.** The module owns the card and runs FAT16,
  FAT32 and exFAT; the host sends commands and moves bytes.
* **Committed data by default.** ``close()`` and ``sync()`` return only after
  the module reports the data written to the card, so a clean restart sees it.
  This is not a power-failure transaction guarantee: a cut during card-internal
  flash work or a FAT metadata update can still damage the filesystem and may
  require filesystem repair or a reformat.
* **Bounded resources.** Fixed buffers, no ``String``, no heap allocation in the
  library. RAM use is visible in the map file.
* **More than storage.** Up to six expansion pins with per-pin names and
  valid modes from the capability frame, PWM and a module-side bit-bang engine
  that can drive a WS2812B strip or play a timed pin script while your firmware
  gets on with its real work.
* **Portable host API.** The same calls exist for Arduino, CircuitPython,
  MicroPython and Qwiic Python.

Requirements
------------

* ESP-IDF 5.2 or newer (tested on ESP-IDF 5.4.5), C++17, and an ESP32,
  ESP32-S3, ESP32-C3 or other ESP32-family target.
* An I²C microSD Expansion module with a microSD card (FAT16, FAT32 or exFAT,
  or a card the module can format in place — no PC needed).
* SDA, SCL, GND and power. SDA/SCL are level-translated (external side
  VIN-referenced, MCU side 3.3 V) so 3.3 V and 5 V host logic is accepted; the
  expansion pins are direct 3.3 V MCU pins and not 5 V tolerant (absolute
  maximum VDD + 0.3 V = 3.6 V at 3.3 V). The module has
  3.3 kΩ pull-ups fitted.

Installation
------------

.. code-block:: sh

   idf.py add-dependency "syntax1269/i2c_microsd_expansion^0.1.0"

Or copy the ``i2c_microsd_expansion/`` component into your project's
``components/`` directory. The library is zero-heap: fixed buffers, no
``String`` and no console output of its own unless you call
``logDiagnostics()``.

Wiring
------

============  ==========================
Host          Module
============  ==========================
Any GPIO      SDA (examples use 21)
Any GPIO      SCL (examples use 22)
GND           GND
3.3 V or 5 V  Power (one only, never both)
============  ==========================

Pass the pins to ``begin()``. The component creates the bus for you, and it
never reconfigures pins you did not give it.

Version and verification
------------------------

``ports.json`` at the repository root is the authoritative release version for
this port. ``i2c_microsd_expansion/idf_component.yml`` is the package and
registry manifest synchronized with it by ``scripts/validate_versions.py``;
``docs/conf.py`` and ``CHANGELOG.md`` mirror the same number.

Declared minimum: ESP-IDF 5.2, the first release with the
``driver/i2c_master.h`` API used here. Tested version: ESP-IDF 5.4.5.
Host-side error-path tests (``tests/host/test_transaction_errors.cpp``, 37 tests covering all 22 shared conformance scenarios)
run with a host C++17 compiler against stub headers; see
``tests/host/README.md`` for the command and what they prove. They do not
replace an ESP-IDF build or a bench run with a module.

Design notes
------------

* One file can be open per module at a time. ``close()`` and ``sync()`` return
  only after the bytes are committed to the card.
* State is per instance by default: each ``I2CmicroSD`` owns its active-file
  handle and I/O buffer, so several modules stay independent. Set
  ``I2CMICROSD_GLOBAL_STATE=1`` for one shared handle/buffer (smallest RAM,
  single instance only).
* The physical bus is shared: one controller and clock for every device on it.
  Per-instance state separates modules, not concurrent calls.
* The library is not reentrant, interrupt-safe or thread-safe: do not call it
  from an ISR, and serialize calls if more than one task can reach the same
  instance or the bus. The HTTP examples rely on the server task serializing
  handlers.
* Bus ownership is explicit: ``begin(sda, scl, ...)`` creates a bus the
  component frees in ``end()``; ``begin(bus_handle, ...)`` shares a
  caller-owned bus with other I²C devices and never deletes it.
* ``begin()`` probes the configured address first, then ``0x6A``–``0x6F`` for a
  module that was re-addressed earlier. A candidate must answer with a plausible
  STATUS frame and a readable banner before it is accepted.

Performance
-----------

Throughput is governed by two clocks: the I²C bus and the card's own SPI clock,
reported as ``cardInfo().sckHz``.

* 400 kHz is a good default; 100 kHz is the safe choice for long or untidy
  wiring; 1 MHz works well on short, clean connections.
* Batch small records in RAM and write them in blocks rather than issuing one
  append per sample (see ``examples/SensorRingLogger``).
* The negotiated card SPI clock matters more than capacity or FAT type.
* The first write after a module reset is slower while the card re-trains.

.. toctree::
   :maxdepth: 2
   :caption: Contents:

   wiring
   api
   examples
   protocol

Indices and tables
==================

* :ref:`genindex`
* :ref:`search`
