/*
 * clock — set the module's software RTC so FAT timestamps are correct.
 *
 * What it shows
 *   Writing and reading the module's date/time, and reading the module's
 *   measured CPU clock.
 *
 * Why it matters
 *   The FAT/exFAT filesystem stores a creation and modification time for every file.
 *   The module keeps a small software RTC for those timestamps; it starts at a
 *   default date and keeps advancing once set. Set it at boot (from a host RTC
 *   or a time server) and every file you write afterwards carries a useful
 *   timestamp instead of a fixed date.
 *
 *   The module clock rate (CPU Hz) is a diagnostic: it tells you how the
 *   module is running and is useful when timing appears odd.
 *
 * What you need
 *   - the module with a card inserted;
 *   - a board overlay with the module node (see boards/).
 *
 * What you will see
 *   The date/time you set, read back, and the measured module clock in Hz.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <I2C_microSD_Expansion.h>

LOG_MODULE_REGISTER(clock, LOG_LEVEL_INF);

static struct microsdexp_dev sd;

int main(void)
{
	if (microsdexp_init_from_dt(&sd, DT_NODELABEL(microsdexp)) != 0 ||
	    !microsdexp_is_ready(&sd)) {
		LOG_ERR("module not found");
		return 0;
	}

	/*
	 * Set the clock. The year must be in 2000..2255; anything else is
	 * rejected with MICROSDEXP_INVALID rather than being silently clamped,
	 * so a bad date cannot quietly produce wrong timestamps.
	 *
	 * In a real product, take these values from your own time source. A
	 * fixed date here keeps the sample deterministic.
	 */
	if (!microsdexp_set_clock(&sd, 2026, 12, 1, 12, 0, 0)) {
		LOG_ERR("set clock failed: %d", microsdexp_last_error(&sd));
		return 0;
	}

	/*
	 * Read it back to prove the write took effect. The module stores the date
	 * as six bytes — year offset from 2000, month, day, hour, minute, second —
	 * and the driver converts the year back to a full value for you.
	 *
	 * All six output pointers may be given; pass NULL for any field you do
	 * not need.
	 */
	uint16_t year;
	uint8_t month, day, hour, minute, second;

	if (microsdexp_read_clock(&sd, &year, &month, &day, &hour, &minute,
				  &second)) {
		LOG_INF("module clock: %04u-%02u-%02u %02u:%02u:%02u",
			year, month, day, hour, minute, second);
	} else {
		LOG_ERR("read clock failed: %d", microsdexp_last_error(&sd));
	}

	/*
	 * The module's measured CPU clock is a health/diagnostic value, not
	 * something your application needs to configure.
	 */
	uint32_t hz = microsdexp_module_clock_hz(&sd);

	if (hz == 0) {
		LOG_WRN("module clock unavailable");
	} else {
		LOG_INF("module clock rate: %u Hz", (unsigned)hz);
	}
	return 0;
}
