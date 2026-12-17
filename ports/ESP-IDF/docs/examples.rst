Examples
========

Every example is a standalone ESP-IDF project under ``examples/``. Build any of
them with:

.. code-block:: sh

   cd examples/<Name>
   idf.py set-target esp32     # or esp32s3 / esp32c3
   idf.py build flash monitor

The projects reference the sibling ``i2c_microsd_expansion`` component from this
source tree; a registry install uses the managed component instead.

All examples use the same wiring: SDA -> GPIO21, SCL -> GPIO22, GND, and 3.3 V
(or 5 V — one only, never both). The pins are named constants at the top of each
``main/app_main.cpp``.

Start here
----------

* ``QuickStart`` — write a file and read it back; prints the identification
  banner.
* ``basic`` — the guided tour: identity, capability discovery, one-shot and
  streaming calls, diagnostics, and both bus-ownership modes.

Files and directories
---------------------

* ``BasicReadWrite`` — verified 64 KB round trip with CRC-32.
* ``FileSizeCheck`` — query the size, then read exactly that many bytes.
* ``FilePosition`` — open without truncating, seek, overwrite in place, tell the
  cursor, read the 64-bit size and check capability byte 21 (raw mode refuses
  file calls locally with ``MICROSDEXP_WRONG_MODE``).
* ``OneShotFiles`` — ``writeText`` / ``appendText`` / ``appendFile`` helpers.
* ``CheckedQueries`` — checked ``exists`` / ``fileSize`` / ``isDirectory``.
* ``LongFileName`` — long names and nested directories.
* ``ConfigSaveLoad`` — stage, verify and promote a settings file.
* ``Diagnostics`` — one-page health report, console and buffer form.

Robustness
----------

* ``AbruptRecovery`` — interrupt a write, reset the module, recover cleanly.
* ``AsyncWrite`` — non-blocking submit/poll write API.
* ``SensorRingLogger`` — batch samples in RAM and flush in efficient blocks.

Pins and indicators
-------------------

* ``NeoPixelBlit`` — WS2812B strip via the module's bit-bang engine.
* ``BitBangScript`` — timed pin-edge script running on the module.
* ``ThresholdBitbangAlert`` — CSV logging with a module-side strobe.
* ``PwmFade`` — PWM dimming on an expansion pin, with capability-checked mode validation.
* ``SetClock`` — set and read the FAT timestamp clock.

Multiple modules
----------------

* ``TwoInstances`` — two modules on one caller-owned bus, independent handles.
* ``DualModuleMirror`` — failover when the first module stops answering.

Web interfaces
--------------

* ``WebSDModule`` — full browser file manager (synchronous file API).
* ``WebSDModuleAsync`` — the same manager using the non-blocking API.
* ``WebSDModuleSlim`` — compact browser file manager.

The web examples need Wi-Fi credentials: run ``idf.py menuconfig`` and fill in
**I²C microSD Expansion web demo → WiFi SSID / password**. With the SSID empty
they start their own access point (``microsd-expansion`` / ``microsd-demo`` at
``192.168.4.1``).

What the examples have in common
--------------------------------

Each one opens with a comment block that states what it shows, what it prints
and what hardware it needs, then comments the reasoning behind each step. They
all use fixed buffers instead of heap allocations, check every call that can
fail, and call ``end()`` when they are done — the conventions to copy into your
own project.
