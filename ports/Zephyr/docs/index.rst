I2C microSD Expansion — Zephyr Driver
=====================================

Add FAT16, FAT32 and exFAT file storage to any Zephyr board with two I²C wires.
The ``I2C microSD Expansion`` module owns the SD card and the
FAT16/FAT32/exFAT filesystem; your application opens files, streams bytes, lists
directories and queries card health over an ordinary I²C bus. No FAT/exFAT
stack, SD driver or level shifter in your firmware.

The driver is plain C, configured through devicetree and Kconfig, with no heap
allocation, no global state and no C++ requirement.

**Where to buy:** the assembled `I²C microSD Expansion Module <https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/>`_ is available from Unique Discoveries on Tindie.

.. code-block:: c

   #include <zephyr/kernel.h>
   #include <I2C_microSD_Expansion.h>

   static struct microsdexp_dev sd;

   int main(void)
   {
           /* Check the module before using it: a silent failure here would
            * turn every later call into a timeout. */
           if (microsdexp_init_from_dt(&sd, DT_NODELABEL(microsdexp)) != 0 ||
               !microsdexp_is_ready(&sd)) {
                   printk("module not found - check wiring and power\n");
                   return 0;
           }

           /* Check the return value of every call that touches the bus, and
            * tell the user which file failed to be written. */
           if (!microsdexp_write_text(&sd, "/hello.txt", "Hello from Zephyr\n")) {
                   printk("write failed: error %d\n", microsdexp_last_error(&sd));
           }

           char banner[96];
           if (microsdexp_version(&sd, banner, sizeof(banner)) > 0) {
                   printk("%s\n", banner);
           }
           return 0;
   }

Requirements
------------

* Zephyr 3.7 LTS or newer, with the matching Zephyr SDK. ``samples/quickstart``
  is build-checked for ``nucleo_f103rb`` and
  ``esp32s3_devkitc/esp32s3/procpu``.
* A board with an I²C controller (``CONFIG_I2C=y``).
* An I²C microSD Expansion module with a microSD card. FAT16, FAT32 and exFAT
  are supported, and an unformatted or unknown card can be formatted in place.
* ``CONFIG_I2C=y``, ``CONFIG_LOG=y`` and ``CONFIG_MICROSDEXP=y``.

Adding the driver
-----------------

Add this repository to your west manifest, or pass it at build time:

.. code-block:: sh

   west build -b <board> -p always samples/quickstart \
     -- -DZEPHYR_EXTRA_MODULES=<path-to-this-directory>

Your application's ``CMakeLists.txt`` needs the include directory and the
library target:

.. code-block:: cmake

   target_include_directories(app PRIVATE ${MICROSDEXP_INCLUDE_DIR})
   target_link_libraries(app PRIVATE microsdexp)

Version and verification
------------------------

``ports.json`` at the repository root is the authoritative release version for
this port. ``zephyr/module.yml`` identifies the module but has no version
field; ``docs/conf.py`` and ``CHANGELOG.md`` mirror the ``ports.json`` number.

The driver is C11 standard plain C with no C++ dependency and no writable global state:
all state lives in the caller-owned ``struct microsdexp_dev``. Host-side error
tests (``tests/host/test_microsdexp_errors.c``, 38 tests, including all 22
shared conformance scenarios) compile the real
driver as C against stub Zephyr headers; see ``tests/host/README.md`` for the
command and what they prove. They do not replace a ``west build`` or a bench
run with a module.

Design notes
------------

* One file is open at a time by design. ``microsdexp_close()`` and
  ``microsdexp_sync()`` return only after the bytes are committed to the card.
  This is not a power-failure transaction guarantee: a power cut during card
  flash work or a FAT metadata update can damage the filesystem and may require
  filesystem repair or a reformat.
* Every function takes a caller-owned ``struct microsdexp_dev``: no heap, no
  global state, and several modules can be driven independently.
* An I²C ACK is not a commit. Durability comes from the module's committed-byte
  counter, which ``sync()`` and ``close()`` wait for.
* With ``CONFIG_MICROSDEXP_THREAD_SAFE=y`` (the default) each call holds the
  instance mutex. Disable it only for single-threaded applications.

.. toctree::
   :caption: API Reference
   :maxdepth: 3

   api

.. toctree::
   :caption: Guides

   wiring
   devicetree

.. toctree::
   :caption: Examples

   examples

.. toctree::
   :caption: Links

   Source repository <https://github.com/syntax1269/I2C_microSD_Expansion_Zephyr>
   Zephyr documentation <https://docs.zephyrproject.org/>
   Arduino port <https://i2c-microsd-expansion-arduino.readthedocs.io/>

Power and voltage limits
------------------------

VIN accepts 3.3 V or 5 V (one supply only, never both). SDA/SCL pass through an
on-module level translator: the external side is referenced to VIN and the MCU
side is 3.3 V, so 3.3 V and 5 V host logic is accepted. Expansion pins PA5,
PA6, PA7, PA0, PA1 and PA4 are direct 3.3 V MCU pins and are **not 5 V
tolerant**; the absolute maximum is VDD + 0.3 V (3.6 V at VDD = 3.3 V).

Indices and tables
------------------

* :ref:`genindex`
* :ref:`modindex`
* :ref:`search`

Building these docs locally
---------------------------

From the repository root:

.. code-block:: sh

   pip install -r docs/requirements.txt
   python -m sphinx -b html -W docs docs/_build/html
