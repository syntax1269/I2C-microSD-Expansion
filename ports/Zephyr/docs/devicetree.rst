Devicetree guide
================

The driver has no hard-coded pins or bus addresses. Every instance is described
by an I²C child node using the module's own compatible string.

Binding
-------

The binding lives in ``dts/bindings/i2c-microsd-expansion.yaml``:

.. code-block:: yaml

   compatible: "syntax1269,i2c-microsd-expansion"
   include: i2c-device.yaml
   required property: reg (I²C address, normally 0x6E)

The vendor prefix is declared in ``dts/bindings/vendor-prefixes.txt``, so
Zephyr accepts the compatible without warnings.

Overlay example
---------------

.. code-block:: dts

   &i2c1 {
           status = "okay";
           clock-frequency = <400000>;

           microsdexp: microsd-expansion@6e {
                   compatible = "syntax1269,i2c-microsd-expansion";
                   reg = <0x6E>;
           };
   };

* Replace ``i2c1`` with the bus your board provides. The bus must have
  ``status = "okay"`` and a ``clock-frequency``; the driver reads that clock
  for timeout scaling and falls back to ``CONFIG_MICROSDEXP_I2C_FREQUENCY``
  when the property is absent.
* ``clock-frequency`` selects the hardware bus speed: ``100000`` (Sm, safe
  default), ``400000`` (Fm) or ``1000000`` (Fm+). The driver also uses it to
  scale timeouts and never shortens a timeout below the base value.
* Keep ``CONFIG_MICROSDEXP_WRITE_CHUNK`` at 128 or below: that is the module's
  write block, and a chunk is only sent when the module reports room for it.
  Keep ``CONFIG_MICROSDEXP_READ_CHUNK`` at 128 for the same reason.
* ``reg`` is the module's I²C address. The default hardware address is
  ``0x6E``.
* The node label before the colon (``microsdexp:``) is what
  ``DT_NODELABEL(microsdexp)`` refers to. Keep the two in step if you rename
  it. The ``label`` string property is deprecated in Zephyr, so these
  examples do not use it.

Each sample ships a ``boards/nucleo_f103rb.overlay`` demonstrating this wiring;
``quickstart`` is build-checked for ``nucleo_f103rb`` and
``esp32s3_devkitc/esp32s3/procpu``. For another board, copy that file to
``boards/<your-board>.overlay`` in the sample or application directory and
change the bus label.

Initialisation
--------------

.. code-block:: c

   #include <I2C_microSD_Expansion.h>

   static struct microsdexp_dev sd;

   int rc = microsdexp_init_from_dt(&sd, DT_NODELABEL(microsdexp));

``microsdexp_init_from_dt()`` expands to ``microsdexp_init_bus()`` with the bus
device, address and clock taken from devicetree. It verifies that the bus device
is ready, reads a STATUS frame and queries capabilities. A module that does not
answer STATUS makes initialisation fail with ``-ENODEV``.

For applications that already have an ``i2c_dt_spec``, call
``microsdexp_init()`` or ``microsdexp_init_with_speed()`` directly.

Multiple modules
----------------

Declare one node per module, each with a distinct address, and one
``struct microsdexp_dev`` per node:

.. code-block:: dts

   &i2c1 {
           status = "okay";
           clock-frequency = <400000>;

           microsdexp0: microsd-expansion@6e {
                   compatible = "syntax1269,i2c-microsd-expansion";
                   reg = <0x6E>;
           };

           microsdexp1: microsd-expansion@6f {
                   compatible = "syntax1269,i2c-microsd-expansion";
                   reg = <0x6F>;
           };
   };

Contexts are independent — no static shared handle or buffer — so two modules
can be driven concurrently from separate threads when the mutex option is on.
