/*
 * capabilities — ask the module what it can do, and read its card state.
 *
 * What it shows
 *   The capability frame (feature bitmaps and limits), a feature-bit query,
 *   the card/volume snapshot, the volume label, the current pin modes and the
 *   module die temperature.
 *
 * Why it matters
 *   Hard-coding limits (path length, block size, pin count) makes an
 *   application break on the next module revision. Reading the capability
 *   frame lets you size buffers and choose features from what the hardware
 *   actually reports. It is also optional: older modules NACK the query, and
 *   the driver reports MICROSDEXP_UNSUPPORTED instead of failing.
 *
 * What you need
 *   - the module with a card inserted;
 *   - a board overlay with the module node (see boards/).
 *
 * What you will see
 *   Feature bitmaps, the module's limits, card geometry, the volume label, the
 *   six pin modes in wire order and the die temperature in kelvin.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <I2C_microSD_Expansion.h>

LOG_MODULE_REGISTER(capabilities, LOG_LEVEL_INF);

static struct microsdexp_dev sd;

int main(void)
{
	if (microsdexp_init_from_dt(&sd, DT_NODELABEL(microsdexp)) != 0 ||
	    !microsdexp_is_ready(&sd)) {
		LOG_ERR("module not found");
		return 0;
	}

	/*
	 * The capability frame is the contract between this driver and the
	 * module. The driver caches it at initialisation, so this call is cheap
	 * and repeats the same answer.
	 *
	 * A missing frame is not an error you need to abort on: it means an
	 * older module. Check the boolean and fall back to conservative fixed
	 * limits if it is false.
	 */
	struct microsdexp_caps caps;

	if (!microsdexp_capabilities(&sd, &caps)) {
		LOG_WRN("capability frame unavailable: %d",
			microsdexp_last_error(&sd));
	} else {
		LOG_INF("features A=0x%08X B=0x%08X",
			(unsigned)caps.features_a, (unsigned)caps.features_b);
		LOG_INF("paths=%u rx=%u tx=%u openFiles=%u",
			caps.max_path, caps.rx_block_bytes,
			caps.tx_block_bytes, caps.max_open_files);

		/*
		 * Feature bits are grouped in two bitmaps. CAP bits describe
		 * commands; CAPB bits describe algorithms and modes. The
		 * driver's supports() helper knows which bitmap to test, so
		 * always ask through it rather than shifting bits yourself.
		 */
		LOG_INF("pins=%u cardDetect=%u exFAT=%s neoLoop=%s",
			caps.expansion_pin_count, caps.card_detect_present,
			microsdexp_supports(&sd, MICROSDEXP_CAPB_EXFAT) ? "yes"
									: "no",
			microsdexp_supports(&sd, MICROSDEXP_CAPB_NEO_LOOP) ? "yes"
									  : "no");
	}

	/*
	 * Card information is a single snapshot: mount state, FAT type, sector
	 * and cluster counts, free clusters and the negotiated card SPI clock.
	 * sck_hz is the best predictor of throughput — capacity and FAT type
	 * matter far less.
	 */
	struct microsdexp_card_info ci;

	if (microsdexp_card_info(&sd, &ci)) {
		LOG_INF("card: mounted=%u fat=%u sectors=%u free=%u sck=%u Hz",
			ci.mounted, ci.fat_type, (unsigned)ci.sector_count,
			(unsigned)ci.free_clusters, (unsigned)ci.sck_hz);
	}

	/* The FAT volume label is optional; an unset label reads as "". */
	char label[16];

	if (microsdexp_volume_name(&sd, label, sizeof(label))) {
		LOG_INF("volume label: %s", label[0] ? label : "(none)");
	}

	/*
	 * Pin modes are reported in wire order: PA5, PB2, PB3, PA0, PA1, PA4.
	 * 0xFF ("invalid") means the pin is absent on this module revision.
	 */
	uint8_t modes[6];

	if (microsdexp_read_all_pin_modes(&sd, modes)) {
		LOG_INF("pin modes: PA5=%u PB2=%u PB3=%u PA0=%u PA1=%u PA4=%u",
			modes[0], modes[1], modes[2], modes[3], modes[4],
			modes[5]);
	}

	/*
	 * Temperature is a whole number of kelvin, not an ADC count. The
	 * driver returns 0xFFFF on any failure, so check the sentinel before
	 * converting to Celsius.
	 */
	uint16_t kelvin = microsdexp_temperature_k(&sd);

	if (kelvin == 0xFFFF) {
		LOG_WRN("temperature unavailable");
	} else {
		LOG_INF("temperature: %u K (%d C)", kelvin, (int)kelvin - 273);
	}
	return 0;
}
