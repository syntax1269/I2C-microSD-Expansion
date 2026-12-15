/*
 * bitbang — let the module play a timed pin script by itself.
 *
 * What it shows
 *   Loading a script into the module's 256-byte bit-bang workspace and
 *   executing it with the script profile. The host is free while the waveform
 *   runs.
 *
 * Why it matters
 *   Some jobs are better delegated: a status LED that must blink at an exact
 *   rate, a strobe synchronized to a sensor, a pin sequence that would be
 *   disrupted by scheduler jitter. The module has its own timer, so the script
 *   keeps running even if your application is busy or the bus is idle.
 *
 * Script format
 *   The workspace holds a flat byte stream. Each opcode is followed by its own
 *   operands, so the script below decodes as:
 *
 *     0x01              SET_HIGH
 *     0x04 200          DELAY_MS 200
 *     0x02              SET_LOW
 *     0x04 200          DELAY_MS 200
 *     0x05 0x00 5       LOOP_GOTO offset 0, five passes
 *
 *   The result is a 2 Hz blink (200 ms high, 200 ms low) repeated five times.
 *
 * What you need
 *   - the module powered and wired to the board's I2C bus;
 *   - an LED with a resistor on PA5, the module's default bit-bang pin;
 *   - a board overlay with the module node (see boards/).
 *
 * What you will see
 *   The LED blinks five times while the console prints one line.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <I2C_microSD_Expansion.h>

LOG_MODULE_REGISTER(bitbang, LOG_LEVEL_INF);

static struct microsdexp_dev sd;

int main(void)
{
	if (microsdexp_init_from_dt(&sd, DT_NODELABEL(microsdexp)) != 0 ||
	    !microsdexp_is_ready(&sd)) {
		LOG_ERR("module not found");
		return 0;
	}

	/*
	 * Select the bit-bang data pin. PA5 is the default; logical IDs 2 and 3
	 * are the alternatives (PB2/PB3 on the three-pin layout, PA6/PA7 on the
	 * six-pin layout). The driver also sets the pin's mode, so no separate
	 * set_pin_mode() call is needed here.
	 */
	if (!microsdexp_bitbang_set_mode(&sd, MICROSDEXP_PIN_PA5)) {
		LOG_ERR("bit-bang pin setup failed");
		return 0;
	}

	/*
	 * SET_HIGH, DELAY_MS 200, SET_LOW, DELAY_MS 200, LOOP 5 times.
	 * Keep the array static const: it is program data, not stack traffic.
	 */
	static const uint8_t blink[] = {
		0x01,               /* SET_HIGH                  */
		0x04, 200,          /* DELAY_MS 200              */
		0x02,               /* SET_LOW                   */
		0x04, 200,          /* DELAY_MS 200              */
		0x05, 0x00, 5       /* LOOP_GOTO offset 0, x5    */
	};

	/*
	 * Copy the script into the module's workspace. The offset is in bytes;
	 * a script can be loaded in pieces, which is why the API takes one.
	 */
	if (!microsdexp_bitbang_buffer(&sd, 0, blink, sizeof(blink))) {
		LOG_ERR("workspace write failed");
		return 0;
	}

	/*
	 * Execute it with the script profile. The call returns once the module
	 * has accepted the command, not when the waveform finishes.
	 */
	if (!microsdexp_bitbang_execute(&sd, MICROSDEXP_BITBANG_PROFILE_SCRIPT)) {
		LOG_ERR("script execution failed");
		return 0;
	}
	LOG_INF("script profile executed (%u bytes)", (unsigned)sizeof(blink));

	/*
	 * Stay quiet while the script plays: 5 passes x (200 + 200) ms, plus
	 * margin. Any I2C traffic during execution is harmless to the script,
	 * but waiting makes the demo's output match what you see on the LED.
	 */
	k_msleep(2100);

	/*
	 * Clear the workspace so the next frame or script starts from a known
	 * state. This matters when the next payload is shorter than this one.
	 */
	microsdexp_bitbang_clear(&sd);
	return 0;
}
