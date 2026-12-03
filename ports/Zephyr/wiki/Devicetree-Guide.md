# Devicetree guide

No pins or address are hard-coded. Every instance is an I²C child node:

```dts
&i2c0 {
    status = "okay";
    clock-frequency = <100000>;

    microsdexp: microsd-expansion@6e {
        compatible = "syntax1269,i2c-microsd-expansion";
        reg = <0x6E>;
    };
};
```

- Use the bus label your board provides (`&i2c0`, `&i2c1`, ...).
- `reg` is the module address (`0x6E` by default).
- The node label before the colon (`microsdexp:`) is what
  `DT_NODELABEL(microsdexp)` refers to; rename both together.
- `clock-frequency` on the bus sets the hardware speed and the driver's timeout
  scaling. If the property is missing, the driver falls back to
  `CONFIG_MICROSDEXP_I2C_FREQUENCY`. Use `100000` (Sm, safe default), `400000`
  (Fm) or `1000000` (Fm+, only with wiring that supports it — see
  [[Performance-Guide]]).
- Keep `CONFIG_MICROSDEXP_WRITE_CHUNK` at 128 bytes or below: that is the
  module's write block, and the driver only sends a chunk when STATUS reports
  room for it. Keep `CONFIG_MICROSDEXP_READ_CHUNK` at 128 for the same reason.
- `microsdexp_init_from_dt(&sd, DT_NODELABEL(microsdexp))` uses all of the
  above.

The binding is `dts/bindings/i2c-microsd-expansion.yaml`; the vendor prefix is
declared in `dts/bindings/vendor-prefixes.txt`.

## Multiple modules

Declare one node per module at distinct addresses, and one
`struct microsdexp_dev` per node. Contexts share nothing, so the instances are
independent; with `CONFIG_MICROSDEXP_THREAD_SAFE=y` they can also be used from
different threads.

```dts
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
```

## Board overlays

Each sample ships `boards/nucleo_f103rb.overlay` and
`boards/esp32_devkitc_wroom.overlay`. Copy one to
`boards/<your-board>.overlay` in your application directory and change the bus
label.
