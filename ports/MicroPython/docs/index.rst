MicroPython — I2C microSD Expansion
====================================

``i2c_microsd`` is the MicroPython host driver for the I²C microSD Expansion
module. The module owns the SD card and the FAT16/FAT32/exFAT filesystem; your code uses
plain I²C to open files, stream bytes, query the card and read the module's
capability frame.

**Where to buy:** the assembled `I²C microSD Expansion Module <https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/>`_ is available from Unique Discoveries on Tindie.

.. code-block:: python

   from machine import I2C, Pin
   from i2c_microsd import I2CmicroSD

   i2c = I2C(0, scl=Pin(22), sda=Pin(21), freq=100000)
   microSDexp = I2CmicroSD(i2c)
   if not microSDexp.begin():
       raise RuntimeError("module not found")

   microSDexp.open_write("/HELLO.TXT")
   microSDexp.write(b"HELLO-WORLD")
   microSDexp.sync()
   microSDexp.close()

   microSDexp.open_read("/HELLO.TXT")
   print(microSDexp.read(32))       # b'HELLO-WORLD'
   microSDexp.close()

Requirements
------------

* A MicroPython host with a hardware or software I²C bus (``machine.I2C`` or
  ``SoftI2C``).
* An I²C microSD Expansion module with a microSD card. The module supports
  FAT16, FAT32 and exFAT. `format(0)` chooses FAT16/FAT32 up to 32 GiB and
  exFAT above 32 GiB; `format(1)` forces FAT and `format(2)` forces exFAT.
* One supply — 3.3 V or 5 V, never both — and SDA/SCL/GND wiring. See
  :doc:`wiring`.

Installation
------------

Copy ``i2c_microsd.py`` to the device filesystem::

    mpremote connect <PORT> fs cp i2c_microsd.py :i2c_microsd.py

Design notes
------------

* One file open at a time. ``sync()`` and ``close()`` wait for the commit.
* ``last_error`` reports the most recent call. ``UNSUPPORTED`` means the module
  does not implement a command; ``INVALID`` means a response was malformed.
* The read path (``readfrom_mem`` versus an explicit repeated START) is chosen
  automatically from the I²C object you provide.
* The module flushes and closes an open file after five seconds of I²C silence —
  re-open before writing again after a long pause.
* Three file-access layers are available: the direct file API, the
  ``I2CmicroSDVfs`` facade (mountable with ``vfs.mount()`` or callable
  directly), and raw 512-byte sectors through ``I2CSDBlockDev`` after
  ``set_block_mode(1)``. Capability byte 21 reports the active mode (``0`` =
  file, ``1`` = raw block). In raw mode the module file API is disabled
  (``WRONG_MODE``) and the host owns the card; only one side owns the
  filesystem at a time. Raw mode persists in EEPROM, so restore file mode with
  ``set_block_mode(0)`` only after unmounting and syncing any host filesystem,
  or when none was mounted.

Blocking behaviour
------------------

High-level calls poll STATUS in a short sleep loop and block until the operation
finishes or a host-side timeout expires:

.. list-table::
   :header-rows: 1

   * - Method
     - Host-side budget
   * - ``begin()``
     - STATUS probe plus one capability query
   * - ``open_write()`` / ``open_read()`` / ``close()``
     - 5 s operation wait
   * - ``write()``
     - up to 400 STATUS polls per 64-byte chunk (``poll_ms`` each)
   * - ``read()``
     - 5 s drain
   * - ``sync()``
     - 15 s commit wait
   * - ``format()``
     - its own 300 s budget
   * - ``read_status()`` / ``version()`` / ``capabilities()``
     - one or two I²C transactions

The module also flushes and closes a file after five seconds of I²C silence; see
``examples/ex9_idle_recovery.py``.

Contents
--------

.. toctree::
   :maxdepth: 2

   api
   examples
   protocol
   wiring
