Examples
########

Each example is standalone. The opening comment in every file states what it
shows, why it matters, what hardware it needs and what you should see, so the
files double as the tutorial.

Start with the quick start: it proves the wiring, the power and the card in one
short program.

Quick start
-----------

.. literalinclude:: ../examples/ex0_quickstart.py
    :caption: examples/ex0_quickstart.py
    :linenos:

Write, close, read back
-----------------------

Qwiic discovery when the ``qwiic`` package is present, with a checked
open/write/close/read sequence.

.. literalinclude:: ../examples/ex1_file_write_read.py
    :caption: examples/ex1_file_write_read.py
    :linenos:

Directory and card information
------------------------------

.. literalinclude:: ../examples/ex2_directory_and_card.py
    :caption: examples/ex2_directory_and_card.py
    :linenos:

Expansion pins and NeoPixel output
----------------------------------

.. literalinclude:: ../examples/ex3_pins_and_neopixel.py
    :caption: examples/ex3_pins_and_neopixel.py
    :linenos:

Health report
-------------

.. literalinclude:: ../examples/ex4_diagnostics.py
    :caption: examples/ex4_diagnostics.py
    :linenos:

Non-blocking write
------------------

.. literalinclude:: ../examples/ex5_nonblocking_write.py
    :caption: examples/ex5_nonblocking_write.py
    :linenos:

Ring-buffer data logger
-----------------------

500 Hz sampling into a 512-byte ring, drained with ``write_now()``.

.. literalinclude:: ../examples/ex6_sensor_ring_logger.py
    :caption: examples/ex6_sensor_ring_logger.py
    :linenos:

Persistent config manager
-------------------------

Checked queries, a checksummed config file and a staged update.

.. literalinclude:: ../examples/ex7_config_save_load.py
    :caption: examples/ex7_config_save_load.py
    :linenos:

Dual-module mirror and failover
-------------------------------

Two modules on one bus, with ``sticky_error`` failover.

.. literalinclude:: ../examples/ex8_dual_module_mirror.py
    :caption: examples/ex8_dual_module_mirror.py
    :linenos:

Sensor alert with a module-side strobe
--------------------------------------

CSV logging plus a timed bit-bang script the module plays on logical ID 2
(PB2 on a three-pin board, PA6 on a six-pin board).

.. literalinclude:: ../examples/ex9_threshold_bitbang_alert.py
    :caption: examples/ex9_threshold_bitbang_alert.py
    :linenos:

PWM fade
--------

Duty 0..255 on an expansion pin, with the waveform generated on the module.

.. literalinclude:: ../examples/ex10_pwm_fade.py
    :caption: examples/ex10_pwm_fade.py
    :linenos:

One-shot file helpers
---------------------

Create, write, commit and close in one call, or append in committed chunks.
A multi-chunk append is not a transaction: a failure can leave a committed
prefix in the file.

.. literalinclude:: ../examples/ex11_one_shot_files.py
    :caption: examples/ex11_one_shot_files.py
    :linenos:

Software RTC date and time
--------------------------

Set the module's software RTC at startup so new files get a real timestamp.

.. literalinclude:: ../examples/set_clock.py
    :caption: examples/set_clock.py
    :linenos:

Three ways to use the card
--------------------------

The direct file API, the ``I2CmicroSDVfs`` facade and raw 512-byte sectors
through ``I2CSDBlockDev``, with capability byte 21 checked before and after a
mode switch. Raw writes are opt-in. While raw mode is active the module file
API is disabled (``WRONG_MODE``) and the host owns the card; only one side owns
the filesystem at a time. Raw mode persists in EEPROM. The example mounts no
host filesystem, so it restores file mode in a ``finally`` block; if you mount
a host filesystem on ``I2CSDBlockDev``, unmount and sync it before calling
``set_block_mode(0)``.

.. literalinclude:: ../examples/ex12_three_ways.py
    :caption: examples/ex12_three_ways.py
    :linenos:

Seek, tell, resume-open and 64-bit size
----------------------------------------

``open_read_write()`` reopens a file without truncating it, ``seek()`` moves
the cursor, ``tell()`` asks the module for the real position and
``file_size64_checked()`` returns the 64-bit size. The example checks
capability byte 21 first: in raw mode the file API refuses with
``WRONG_MODE`` (11) before any bus traffic.

.. literalinclude:: ../examples/ex13_seek_tell.py
    :caption: examples/ex13_seek_tell.py
    :linenos:
