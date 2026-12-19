Qwiic Python — I²C microSD Expansion
====================================

``qwiic_sd_expansion_py`` is an independent Qwiic Python driver for the I²C
microSD Expansion module. It is dynamically discoverable by the Qwiic Python
package and works on any platform supported by ``qwiic_i2c``: a Raspberry Pi,
another Linux single-board computer, or desktop CPython with an I²C adapter.

The module owns the microSD card and the FAT16/FAT32/exFAT filesystem. Your
Python program opens files, writes and reads bytes, lists directories, queries
card health and drives the module's expansion pins and bit-bang engine over
plain I²C — with no FAT/exFAT stack, SD driver or level shifter in your code.

**Where to buy:** the assembled `I²C microSD Expansion Module <https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/>`_ is available from Unique Discoveries on Tindie.

.. code-block:: python

   import qwiic_sd_expansion_py

   microSDexp = qwiic_sd_expansion_py.QwiicSDExpansion()
   if not microSDexp.begin():
       raise SystemExit("microSD expansion not found")

   print(microSDexp.version())          # 3-line identification banner

   f = microSDexp.open("HELLO.TXT", "w")
   f.write(b"HELLO-WORLD")
   f.close()                            # returns once the bytes are on the card

   r = microSDexp.open("HELLO.TXT", "r")
   print(r.read(32))                    # b'HELLO-WORLD'
   r.close()

Use ``QwiicSDExpansion(address=0x6C)`` for a re-addressed module, or
``QwiicSDExpansion(i2c_driver=bus)`` to reuse a bus driver you already created.

Requirements
------------

* A Python 3 host with ``qwiic_i2c`` and an I²C bus.
* An I²C microSD Expansion module with a microSD card (FAT16, FAT32 or exFAT).
  The module can format the card in place with no PC: mode 0 auto-selects
  FAT16/FAT32 up to 32 GiB and exFAT above, mode 1 forces FAT and mode 2
  forces exFAT.
* Four wires: SDA, SCL, GND and power (3.3 V **or** 5 V, never both). Pull-ups
  are fitted on the module. See ``docs/wiring.md`` in the repository for
  board-specific notes.

Installation
------------

.. code-block:: sh

   pip install qwiic_sd_expansion_py

The ``sparkfun_qwiic_i2c`` transport is installed as a dependency. To work from
a checkout instead, run ``pip install .`` from the repository root.

Working with files
------------------

One file can be open per module at a time. ``close()`` and ``sync()`` are a
committed-data barrier: they return after the module reports the bytes written
to the card, so a clean restart sees them. They are **not** a power-failure
transaction guarantee — the card may still be finishing internal flash work, and
a cut during a directory or FAT metadata update can damage the filesystem. Use
the staged, checksummed pattern in ``ex7_config_save_load.py`` for settings that
must survive an unclean cut.

.. code-block:: python

   microSDexp.write_text("data.log", "sensor reading\n")   # create/truncate
   microSDexp.append_text("log.csv", "1,2,3\n")            # per-chunk commit
   microSDexp.append_file("raw.bin", bytes([1, 2, 3]))     # binary payload

   with microSDexp.open("data.log", "w") as f:
       f.write(b"sensor reading\n")

   with microSDexp.open("data.log", "r") as f:
       data = f.read(128)                                  # short at EOF

An append handle needs no ``close()``: the module commits and closes each chunk
as it arrives. Paths follow FAT semantics — ``/`` separator with an optional
leading slash, a trailing slash for a directory, and up to 259 characters. 8.3
names compare case-insensitively; long names are matched as stored, so reuse the
exact spelling that created them.

Three ways to use the card
--------------------------

* **Direct file API** — ``open()``, ``read()``, ``write()``, ``close()`` and
  the one-shot helpers.
* **VFS facade** — ``I2CmicroSDVfs`` provides VFS-style ``mount()``, ``open()``,
  ``listdir()``, ``stat()``, ``statvfs()`` and directory calls. Qwiic Python
  has no pluggable ``vfs.mount()`` API; call the facade directly.
* **Raw block device** — ``set_block_mode(1)`` switches to raw 512-byte sectors
  and ``I2CSDBlockDev`` provides ``readblocks()``, ``writeblocks()`` and
  ``ioctl()``. Capability byte 21 (``current_storage_mode``) reports ``0`` for
  file mode and ``1`` for raw mode. In raw mode the module file API is disabled
  (``WRONG_MODE``) and the host owns the card; only one side owns the filesystem
  at a time. The switch persists in module EEPROM, so restore file mode with
  ``set_block_mode(0)`` only after unmounting and syncing any host filesystem,
  or when none was mounted.

See ``examples/ex12_three_ways.py`` for all three layers.

Directories and queries
-----------------------

.. code-block:: python

   microSDexp.mkdir("logs")
   microSDexp.remove("temp.tmp")
   microSDexp.rmdir("empty")

   for entry in microSDexp.list_dir("/", max_entries=32):
       print("D" if entry.is_dir else "F", entry.name, entry.size)

   ok, present = microSDexp.exists_checked("data.bin")
   ok, size = microSDexp.file_size_checked("data.bin")

The ``*_checked`` variants return ``(ok, value)`` so "not found" stays distinct
from a failed I²C transaction. The plain forms remain convenient when a failed
query can simply be treated as "no".

Card, identity and diagnostics
------------------------------

.. code-block:: python

   print(microSDexp.version())          # full 3-line banner, newlines kept
   print(microSDexp.module_clock_hz())  # measured module CPU clock
   print(microSDexp.volume_name())      # FAT volume label, "" if none
   print(microSDexp.temperature_k())    # whole kelvin; 0xFFFF on error
   print(microSDexp.adc_pa5())          # 12-bit ADC; 0xFFFF on error

   info = microSDexp.card_info()
   print(info.mounted, info.fat_type, info.sck_hz)

``temperature_k()`` and ``adc_pa5()`` both return ``0xFFFF`` on any failure, so
check for the sentinel before using the number. ``card_present()`` reports
whether a card is inserted; the module also refuses card commands while none is.

Expansion pins and NeoPixel
---------------------------

The board layout decides the pin names and modes. A three-pin board exposes
PA5, PB2 and PB3: PA5 has digital, PWM and ADC; PB2 has digital and PWM; PB3
has digital and threshold PWM. A six-pin board exposes PA5, PA6, PA7, PA0, PA1
and PA4: PA5 and PA4 have digital, PWM and ADC; PA6 and PA7 have digital and
analog input but no PWM; PA0 is digital only; PA1 has digital and PWM. The ADC
read commands exist for PA5 and PA4 only.

The ``CAPABILITIES`` frame reports ``pin_name_scheme`` and a valid-mode mask for
every pin. ``pin_names()``, ``pin_name()`` and ``pin_supports_mode()`` expose
that data, and the driver rejects an invalid mode before any bus traffic.
Without a valid capability frame, scheme ``0`` and mask ``1F`` for every slot
allow modes 0..4 locally; a zero-mask pre-extension frame with a pin count
other than 3 or 6 reports every pin absent.

.. code-block:: python

   from qwiic_sd_expansion_py import (
       MICROSDEXP_PIN_PA5, MICROSDEXP_PIN_MODE_PWM_OUTPUT,
   )

   microSDexp.set_pin_mode(MICROSDEXP_PIN_PA5, 0)      # 0 = digital output
   microSDexp.write_pin(MICROSDEXP_PIN_PA5, 1)         # drive high
   microSDexp.set_pin_mode(MICROSDEXP_PIN_PA5, MICROSDEXP_PIN_MODE_PWM_OUTPUT)
   microSDexp.pwm_write(MICROSDEXP_PIN_PA5, 128)       # ~50 % duty
   microSDexp.save_pin_mode()                          # persist modes + address

Modes apply immediately in RAM; ``save_pin_mode()`` writes them to EEPROM, so
call it once when the configuration is final rather than on every change.

The bit-bang engine clocks out WS2812B frames by itself. The workspace is 256
bytes, so a frame is at most 85 pixels.

.. code-block:: python

   frame = bytearray(8 * 3)            # GRB, three bytes per pixel
   frame[1] = 40                       # first pixel: dim red
   microSDexp.set_pin_mode(MICROSDEXP_PIN_PA5, 0)
   microSDexp.bitbang_clear()
   microSDexp.show_neopixels(MICROSDEXP_PIN_PA5, frame, 8)

Date and time
-------------

The module keeps a software RTC used for FAT file timestamps. It advances once
set, so set it at startup from a clock you trust.

.. code-block:: python

   microSDexp.set_clock(2026, 11, 22, 14, 30, 0)
   print(microSDexp.read_clock())      # (year, month, day, hour, minute, second)

Diagnostics
-----------

:meth:`~qwiic_sd_expansion_py.QwiicSDExpansion.diagnostics` returns a one-page
health report for troubleshooting: module presence, the identification banner,
protocol revision, card and filesystem, volume name, capacity and free space,
I²C address, module clock, the date/time and all six pin modes. It is safe
before ``begin()`` (unreadable fields show as ``n/a``) and does not change
``last_error``.

.. code-block:: python

   print(microSDexp.diagnostics())

.. toctree::
    :caption: API Reference
    :maxdepth: 3

    api

.. toctree::
    :caption: Examples

    examples

.. toctree::
    :caption: Links

    Source repository <https://github.com/syntax1269/I2C_microSD_Expansion_Qwiic_Py>
    Qwiic Python (transport) <https://github.com/sparkfun/Qwiic_I2C_Py>
    Arduino port <https://i2c-microsd-expansion-arduino.readthedocs.io/>
    CircuitPython port <https://i2c-microsd-expansion-circuitpython.readthedocs.io/>
    PyPI package <https://pypi.org/project/qwiic-sd-expansion-py/>

Indices and tables
------------------

* :ref:`genindex`
* :ref:`modindex`
* :ref:`search`

Blocking behaviour
------------------

Most high-level methods are **synchronous**: they poll the module's STATUS frame
with a short sleep until the operation completes or a timeout expires. The bus
stays responsive at the protocol level, but your program is blocked for the
duration — plan for real-time loops, cooperative schedulers and threaded
applications.

Timeouts scale up on slow buses and are capped at 120 s. ``begin()`` takes about
a second and a half; ``open_write()``/``open_read()`` may retry up to six times;
``write()``/``read()``/``sync()``/``close()`` can each wait tens of seconds;
``format()`` is destructive and can take minutes. ``bitbang_*()``,
``show_neopixels()``, ``save_pin_mode()`` and ``diagnostics()`` only perform a
bounded number of I²C transactions.

Non-blocking API
----------------

If your program cannot block, use the submit/poll API: ``begin_open_write``,
``begin_open_read``, ``begin_close``, ``begin_format`` and ``begin_query``
submit a command without waiting;
:meth:`~qwiic_sd_expansion_py.QwiicSDExpansion.poll_op` performs one STATUS read
and returns ``ASYNC_BUSY``, ``ASYNC_OK`` or a module error. ``write_now`` and
``read_now`` move only what fits right now (zero or empty means "try again"),
and ``committed_bytes`` reports the commit counter. Only one operation may be
pending at a time. While an async operation is pending, synchronous queries and
``list_dir()`` are refused locally with ``INVALID`` and send no bus traffic. The
blocking API is unchanged.

Building these docs locally
---------------------------

From the repository root::

    pip install -r docs/requirements.txt
    python -m sphinx -b html -W docs docs/_build/html
