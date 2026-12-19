Examples
========

Each sample is a complete Zephyr application. Build one with:

.. code-block:: sh

   west build -p always -b <board> samples/<name> \
     -- -DZEPHYR_EXTRA_MODULES=<path-to-this-directory>
   west flash

Every sample ships board overlays for ``nucleo_f103rb`` and
``esp32_devkitc_wroom``; ``quickstart`` is build-checked for
``nucleo_f103rb`` and ``esp32s3_devkitc/esp32s3/procpu``. Copy one overlay to
``boards/<your-board>.overlay`` and adapt the bus label for your hardware; the
other overlays are adaptation examples.

Quickstart
----------

Probe the module, print its identification banner, write and append a file,
read it back, query its size and print a diagnostics report. Start here.

.. literalinclude:: ../samples/quickstart/src/main.c
   :caption: samples/quickstart/src/main.c
   :language: c
   :linenos:

Basic diagnostics
-----------------

Read the STATUS frame, the capability summary and a full one-page diagnostics
report — the first thing to run when a module misbehaves.

.. literalinclude:: ../samples/basic/src/main.c
   :caption: samples/basic/src/main.c
   :language: c
   :linenos:

Files and directories
---------------------

One-shot and streaming writes, a read-back, a size query and a directory
listing. Shows the durability rules: `sync` and `close` wait for the card.

.. literalinclude:: ../samples/files/src/main.c
   :caption: samples/files/src/main.c
   :language: c
   :linenos:

File positioning
----------------

Open without truncating, seek to an offset, overwrite in place, ask the module
for the cursor and read the 64-bit size. The sample checks capability byte 21
first: in raw mode the file API refuses with ``MICROSDEXP_WRONG_MODE`` before
any bus traffic.

.. literalinclude:: ../samples/position/src/main.c
   :caption: samples/position/src/main.c
   :language: c
   :linenos:

Non-blocking writes
-------------------

Submit an open, move bytes only when the module has room, then close and read
back, without ever sleeping inside the transfer loop.

.. literalinclude:: ../samples/async/src/main.c
   :caption: samples/async/src/main.c
   :language: c
   :linenos:

Capabilities and card information
---------------------------------

Print the capability frame, test feature bits, and query card, volume, pin and
temperature state.

.. literalinclude:: ../samples/capabilities/src/main.c
   :caption: samples/capabilities/src/main.c
   :language: c
   :linenos:

Date and time
-------------

Set the module's software RTC — used for FAT file timestamps — read it back,
and read the measured module clock.

.. literalinclude:: ../samples/clock/src/main.c
   :caption: samples/clock/src/main.c
   :language: c
   :linenos:

Expansion pins, PWM and a WS2812B frame
---------------------------------------

Toggle a digital output, sweep PWM duty, read the ADC and latch a three-pixel
WS2812B frame.

.. literalinclude:: ../samples/pins/src/main.c
   :caption: samples/pins/src/main.c
   :language: c
   :linenos:

Timed pin scripts
-----------------

Load a script into the module's bit-bang workspace and let the module play it,
so the host is free while the waveform runs.

.. literalinclude:: ../samples/bitbang/src/main.c
   :caption: samples/bitbang/src/main.c
   :language: c
   :linenos:

Throughput
----------

Measure sustained write and read rates and verify the payload byte for byte.
Use it to validate your bus speed and wiring.

.. literalinclude:: ../samples/throughput/src/main.c
   :caption: samples/throughput/src/main.c
   :language: c
   :linenos:

Next steps
----------

* :doc:`wiring` — power, pull-ups and expansion-pin limits.
* :doc:`devicetree` — add a second module or change the bus.
* :doc:`api` — the full call reference.
