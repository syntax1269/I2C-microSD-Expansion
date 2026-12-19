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
 *   expansion-pin modes in wire order and the die temperature in kelvin.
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
		 * commands; bitmap B bits describe algorithms and modes. Use
		 * the per-bitmap helpers with wire bit numbers: exFAT is B8
		 * (1UL << 8), NEO_LOOP is B10 (1UL << 10). CAPB macros are the
		 * legacy 1<<(16+N) masks for microsdexp_supports().
		 */
		LOG_INF("pins=%u scheme=%u cardDetect=%u exFAT=%s neoLoop=%s",
			caps.expansion_pin_count, caps.pin_name_scheme,
			caps.card_detect_present,
			microsdexp_supports_b(&sd, 1UL << 8) ? "yes" : "no",
			microsdexp_supports_b(&sd, 1UL << 10) ? "yes" : "no");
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
	 * Pin modes are reported in wire order for logical pin IDs 5, 2, 3, 0, 1,
	 * 4. 0xFF ("invalid") means the pin is absent on this module revision.
	 * The capability frame supplies the board pin names and valid-mode masks.
	 */
	static const uint8_t pins[6] = {
		MICROSDEXP_PIN_PA5, MICROSDEXP_PIN_PA6, MICROSDEXP_PIN_PA7,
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
