# Getting started

## Requirements

- A Zephyr workspace on **Zephyr 3.7 LTS** or newer, with the matching Zephyr
  SDK.
- A board with an I²C controller and pull-ups on SDA/SCL.
- An I²C microSD Expansion module with a microSD card. FAT16, FAT32 and exFAT
  are supported, and an unformatted or unknown card can be formatted in place.

## Wire it

Connect SDA, SCL, GND and one power wire (3.3 V or 5 V, never both). The module
answers at address `0x6E` and pulls the bus up with 3.3 kΩ on-board resistors.
See [[Devicetree-Guide]] for the bus node and the `clock-frequency` setting.

## Add the driver

Add this repository to your west manifest, or pass it at build time:

```sh
west build -b <board> -p always samples/quickstart \
  -- -DZEPHYR_EXTRA_MODULES=<path-to-this-directory>
```

Then enable it in `prj.conf`:

```conf
CONFIG_I2C=y
CONFIG_LOG=y
CONFIG_MICROSDEXP=y
```

## Describe the module

```dts
&i2c0 {
	status = "okay";
	clock-frequency = <400000>;

	microsdexp: microsd-expansion@6e {
		compatible = "syntax1269,i2c-microsd-expansion";
		reg = <0x6E>;
	};
};
```

The node label before the colon (`microsdexp:`) is the name
`DT_NODELABEL(microsdexp)` refers to, so rename both together.

## First application

```c
#include <zephyr/kernel.h>
#include <I2C_microSD_Expansion.h>

static struct microsdexp_dev sd;

int main(void)
{
	if (microsdexp_init_from_dt(&sd, DT_NODELABEL(microsdexp)) != 0 ||
	    !microsdexp_is_ready(&sd)) {
		return 0;
	}

	if (microsdexp_write_text(&sd, "/hello.txt", "hello\n")) {
		char buf[64];
		if (microsdexp_open_read(&sd, "/hello.txt")) {
			size_t n = microsdexp_read(&sd, (uint8_t *)buf,
						   sizeof(buf) - 1);
			buf[n] = '\0';
			printk("%s", buf);
			(void)microsdexp_close(&sd);
		}
	}
	return 0;
}
```

## Prove it

Flash `samples/quickstart`. It prints the identification banner, writes and
reads a file, and prints a diagnostics report — a complete check of wiring,
card and driver in one run. If that works, every other sample will.

## Where to go next

- [[Examples]] — the full sample list.
- [[File-Operations]] — choose between one-shot, streaming and non-blocking I/O.
- [[Performance-Guide]] — pick a bus speed with confidence.
