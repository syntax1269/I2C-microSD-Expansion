Examples
########

Every example lives in ``examples/`` and is a standalone MicroPython program.
Each file opens with a header that explains what it teaches, what you need, how
to wire it and what output to expect.

ex0_quickstart.py
-----------------

Probe the module, print a capability summary and round-trip one file.

ex1_file_write_read.py
----------------------

Write a 256-byte pattern, commit it, re-open, read it back and compare.

ex2_capabilities.py
-------------------

Print the module's capability frame, pin-name scheme and valid-mode masks, and
test individual feature bits, including the ``supports()`` bitmap-B caveat.

ex3_bus_selection.py
--------------------

Run the same driver over hardware ``I2C`` and ``SoftI2C``; demonstrates that the
read path is selected automatically and that the first bus must be released
before the second takes the pins.

ex4_status_polling.py
---------------------

Decode the raw STATUS frame and watch an operation move to completion, using the
driver's own state constants.

ex5_large_file_stream.py
------------------------

Stream a 16 KiB file in 64-byte blocks with commit progress from
``STATUS.result`` and explicit backpressure handling.

ex6_config_save_load.py
-----------------------

Stage, verify and promote a configuration file. An interrupted update is
detected by its checksum and the program falls back to defaults.

ex7_dual_module.py
------------------

Two modules on one bus, one ``I2CmicroSD`` instance per module, with a graceful
path when the second module is absent.

ex8_error_handling.py
---------------------

Normalised errors, ``UNSUPPORTED`` versus ``INVALID``, optional card detect and
I²C bus exceptions.

ex9_idle_recovery.py
--------------------

The five-second idle auto-close and how to re-open safely afterwards.

ex10_raw_i2c.py
---------------

Talk to the module without the driver, using both repeated-START mechanisms.

ex11_reboot.py
--------------

Reboot the module as a last-resort recovery, then re-probe and verify a file
round-trip.

ex12_pwm_fade.py
----------------

Fade an LED on PA5 using the module's own PWM generator; PA5 has PWM on every
board layout.

ex13_one_shot_files.py
----------------------

``write_text`` / ``write_file`` / ``append_text`` / ``append_file`` — the
single-call forms that need no manual handle management.

ex14_three_ways.py
------------------

The three file-access layers side by side: the direct file API, the
``I2CmicroSDVfs`` facade, and raw 512-byte sectors through ``I2CSDBlockDev``.
It also reads capability byte 21 (``current_storage_mode``). While raw mode is
active the module file API is disabled (``WRONG_MODE``) and the host owns the
card; only one side owns the filesystem at a time. Raw mode persists in EEPROM.
The example mounts no host filesystem, so it restores file mode in a
``finally`` block; if you mount a host filesystem on ``I2CSDBlockDev``, unmount
and sync it before calling ``set_block_mode(0)``. Raw writes are opt-in.

ex15_seek_tell.py
-----------------

Reopen without truncating, seek to an offset, overwrite in place, ask the
module for the cursor and read the 64-bit size. The example checks capability
byte 21 first: in raw mode the file API refuses with ``WRONG_MODE`` (11) before
any bus traffic.

Running on a device
-------------------

Copy the driver and an example to the device filesystem::

   mpremote connect <PORT> fs cp i2c_microsd.py :i2c_microsd.py
   mpremote connect <PORT> fs cp examples/ex0_quickstart.py :main.py
   mpremote connect <PORT> repl

Or run one once without installing it as ``main.py``::

   mpremote connect <PORT> run examples/ex0_quickstart.py

Set ``SCL_PIN`` and ``SDA_PIN`` at the top of the example for your board.
