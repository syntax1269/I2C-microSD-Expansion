/*
 * pins — drive the module's expansion pins: digital, PWM, ADC and WS2812B.
 *
 * What it shows
 *   Every kind of expansion-pin use in one sample:
 *     - a digital output toggling,
 *     - an analog input read on PA5,
 *     - a PWM duty sweep,
 *     - a three-pixel WS2812B frame on PA5,
 *     - and persisting the final pin configuration.
 *
 * Why it matters
 *   The expansion pins are the module's "spare GPIO" feature: your host board
 *   does not need free pins, timers or an LED library. The module drives the
 *   pin itself, so a WS2812B frame or a PWM ramp costs you two I2C
 *   transactions, not a peripheral. The capability frame supplies the board
 *   pin names and valid modes for the two expansion-pin layouts.
 *
 * What you need
 *   - the module powered and wired to the board's I2C bus;
 *   - something on the pins you want to observe: an LED and resistor on PA5,
 *     and a three-pixel WS2812B strip on PA5 with its own 5 V supply;
 *   - a board overlay with the module node (see boards/).
 *
 * What you will see
 *   The current pin names/modes, a PA5 blink, a PA5 PWM ramp, the PA5 ADC
 *   reading and a short red/green/blue frame on the strip. PA5 exists on both
 *   expansion-pin layouts.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <I2C_microSD_Expansion.h>

LOG_MODULE_REGISTER(pins, LOG_LEVEL_INF);

static struct microsdexp_dev sd;

int main(void)
{
	if (microsdexp_init_from_dt(&sd, DT_NODELABEL(microsdexp)) != 0 ||
	    !microsdexp_is_ready(&sd)) {
		LOG_ERR("module not found on the bus");
		return 0;
	}

	/*
	 * Read the modes first. Modes are reported in wire order for logical pin
	 * IDs 5, 2, 3, 0, 1, 4. A value of 0xFF means the pin is not present on
	 * this module revision. The capability frame supplies the board pin names
	 * (PB2/PB3 on the three-pin layout, PA6/PA7 on the six-pin layout) and the
	 * valid-mode mask.
	 */
	static const uint8_t pins[6] = {
		MICROSDEXP_PIN_PA5, MICROSDEXP_PIN_PB2, MICROSDEXP_PIN_PB3,
		MICROSDEXP_PIN_PA0, MICROSDEXP_PIN_PA1, MICROSDEXP_PIN_PA4,
	};
	uint8_t modes[6];

	if (microsdexp_read_all_pin_modes(&sd, modes)) {
		for (int i = 0; i < 6; i++) {
			LOG_INF("pin %s: mode=%u valid=0x%02X",
				microsdexp_pin_name(&sd, pins[i]), modes[i],
				microsdexp_pin_valid_modes(&sd, pins[i]));
		}
	}

	/* ---- Digital output -------------------------------------------- */
	/*
	 * Mode 0 is a plain digital output. The change applies in RAM
	 * immediately; nothing is written to the module's EEPROM until you ask
	 * for it with save_pin_modes() at the end of the sample. PA5 is present
	 * on both layouts.
	 */
	if (microsdexp_set_pin_mode(&sd, MICROSDEXP_PIN_PA5,
				    MICROSDEXP_PIN_MODE_DIGITAL_OUTPUT)) {
		for (int i = 0; i < 4; i++) {
			(void)microsdexp_write_pin(&sd, MICROSDEXP_PIN_PA5,
						   (uint8_t)(i & 1));
			k_msleep(250);   /* visible blink: 250 ms per level */
		}
	}

	/* ---- Analog input ---------------------------------------------- */
	/*
	 * PA5 is ADC-capable, but only while the pin is in analog mode. Set the
	 * mode before reading; reading a pin that is still a digital or PWM
	 * output returns the error sentinel instead of a measurement.
	 */
	uint16_t adc = 0xFFFF;

	if (microsdexp_set_pin_mode(&sd, MICROSDEXP_PIN_PA5,
				    MICROSDEXP_PIN_MODE_ANALOG_INPUT)) {
		adc = microsdexp_adc_pa5(&sd);
	}
	if (adc == 0xFFFF) {
		LOG_WRN("PA5 ADC unavailable");
	} else {
		LOG_INF("PA5 ADC: %u counts", adc);
	}

	/* ---- PWM ------------------------------------------------------- */
	/*
	 * PWM needs its own mode. Duty is 0..255 and is passed through
	 * unchanged: 0 = off, 255 = full.
	 *
	 * Note the loop counter type: a uint8_t counter would wrap at 256 and
	 * never terminate. Use an int and cast at the call.
	 */
	if (microsdexp_set_pin_mode(&sd, MICROSDEXP_PIN_PA5,
				    MICROSDEXP_PIN_MODE_PWM_OUTPUT)) {
		for (int duty = 0; duty <= 255; duty += 51) {
			(void)microsdexp_pwm_write(&sd, MICROSDEXP_PIN_PA5,
						   (uint8_t)duty);
			k_msleep(100);
		}
		(void)microsdexp_pwm_write(&sd, MICROSDEXP_PIN_PA5, 0);
	}

	/* ---- WS2812B frame --------------------------------------------- */
	/*
	 * A WS2812B data line must be a digital output before the frame is
	 * pushed, so restore that mode after the PWM demo. PA5 is the module's
	 * default strip pin.
	 *
	 * The payload is raw GRB order, three bytes per pixel. These three
	 * pixels are dim red, green and blue so the order is obvious on the
	 * strip.
	 */
	static const uint8_t grb[9] = {
		0x00, 0x40, 0x00,   /* pixel 0: green */
		0x40, 0x00, 0x00,   /* pixel 1: red   */
		0x00, 0x00, 0x40,   /* pixel 2: blue  */
	};

	if (microsdexp_set_pin_mode(&sd, MICROSDEXP_PIN_PA5,
				    MICROSDEXP_PIN_MODE_DIGITAL_OUTPUT) &&
	    microsdexp_show_neopixels(&sd, MICROSDEXP_PIN_PA5, grb, 3)) {
		LOG_INF("WS2812B frame latched");

		/*
		 * The module clocks the frame out itself. Leave the bus quiet
		 * for a frame time (about 30 us per pixel plus the reset gap)
		 * or the next command can corrupt the tail of the frame.
		 */
		k_msleep(5);
	}

	/*
	 * Persist the modes once, when the configuration is final. This is the
	 * only call that writes the module's EEPROM, so keep it out of loops.
	 */
	microsdexp_save_pin_modes(&sd);
	return 0;
}
