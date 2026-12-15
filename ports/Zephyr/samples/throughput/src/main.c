/*
 * throughput — measure sustained write and read rates on your own hardware.
 *
 * What it shows
 *   A 128 KiB pattern file written through the streaming API, read back, and
 *   verified byte for byte, with the elapsed times reported in KiB/s.
 *
 * Why it matters
 *   Numbers from someone else's board tell you very little about your board:
 *   pull-ups, cable length, card and negotiated SPI clock all move the result.
 *   Run this sample on your hardware to choose a bus speed, and keep the
 *   byte-identical check — a fast run that corrupts data is worse than a slow
 *   one. The sample writes one scratch file; delete it when you are done.
 *
 * What you need
 *   - the module with a formatted card (FAT16, FAT32 or exFAT), and enough
 *     free space for the
 *     test file;
 *   - a board overlay with the module node (see boards/);
 *   - for the 1 MHz result, set clock-frequency = <1000000> on the I2C bus
 *     node and make sure your wiring supports it.
 *
 * What you will see
 *   WRITE and READ lines with bytes, milliseconds and KiB/s, then a
 *   "byte-identical" line if the read-back matches the pattern.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <string.h>

#include <I2C_microSD_Expansion.h>

LOG_MODULE_REGISTER(throughput, LOG_LEVEL_INF);

static struct microsdexp_dev sd;

/*
 * One 4 KiB block of the pattern. Two buffers keep the comparison simple:
 * one holds what was read, the other what the pattern should have been at that
 * offset.
 */
static uint8_t buffer[4096];
static uint8_t expect[4096];

/*
 * Fill a block with a position-dependent pattern. Deriving every byte from its
 * file offset means a lost, duplicated or reordered block is detected — a
 * fixed repeated byte would not be.
 */
static void fill(uint8_t *dst, uint32_t base)
{
	for (uint32_t i = 0; i < sizeof(buffer); i++) {
		dst[i] = (uint8_t)((base + i * 13u + 7u) & 0xFFu);
	}
}

/* KiB/s, using 1024-byte kilobytes and guarding against a zero duration. */
static uint32_t kb_per_s(uint32_t bytes, uint32_t elapsed_ms)
{
	if (elapsed_ms == 0) {
		return 0;
	}
	return (uint32_t)(((uint64_t)bytes * 1000ULL) / (elapsed_ms * 1024ULL));
}

int main(void)
{
	if (microsdexp_init_from_dt(&sd, DT_NODELABEL(microsdexp)) != 0 ||
	    !microsdexp_is_ready(&sd) || !microsdexp_card_present(&sd)) {
		LOG_ERR("module or card not ready");
		return 0;
	}

	const uint32_t total = 128UL * 1024UL;

	/* ---- Write + commit -------------------------------------------- */
	fill(buffer, 0);

	uint32_t t0 = k_uptime_get_32();

	if (!microsdexp_open_write(&sd, "/throughput.bin")) {
		LOG_ERR("open for write failed: %d", microsdexp_last_error(&sd));
		return 0;
	}

	uint32_t written = 0;

	while (written < total) {
		/*
		 * Clamp the last block: total happens to divide evenly here,
		 * but hard-coding sizeof(buffer) would overrun a file of any
		 * other size. Bounds-safe loops are the habit worth copying.
		 */
		size_t chunk = MIN(sizeof(buffer), (size_t)(total - written));

		fill(buffer, written);

		size_t n = microsdexp_write(&sd, buffer, chunk);

		if (n == 0) {
			break;   /* module stopped accepting bytes */
		}
		written += (uint32_t)n;
	}

	/*
	 * close() waits for the committed-byte counter, so write_ms includes
	 * the card's flush time. That is the number a user actually cares
	 * about: the time until the data is safe.
	 */
	bool committed = microsdexp_close(&sd);
	uint32_t write_ms = k_uptime_get_32() - t0;

	LOG_INF("WRITE %u bytes in %u ms = %u KiB/s (commit=%s)",
		(unsigned)written, (unsigned)write_ms,
		(unsigned)kb_per_s(written, write_ms),
		committed ? "ok" : "FAILED");

	if (written != total) {
		LOG_ERR("short write: %u of %u", (unsigned)written,
			(unsigned)total);
		return 0;
	}

	/* ---- Timed read ------------------------------------------------ */
	t0 = k_uptime_get_32();

	uint32_t read = 0;

	if (!microsdexp_open_read(&sd, "/throughput.bin")) {
		LOG_ERR("open for read failed: %d", microsdexp_last_error(&sd));
		return 0;
	}

	while (read < total) {
		size_t n = microsdexp_read(&sd, buffer, sizeof(buffer));

		if (n == 0) {
			break;   /* end of file */
		}
		read += (uint32_t)n;
	}
	(void)microsdexp_close(&sd);

	uint32_t read_ms = k_uptime_get_32() - t0;

	LOG_INF("READ  %u bytes in %u ms = %u KiB/s", (unsigned)read,
		(unsigned)read_ms, (unsigned)kb_per_s(read, read_ms));

	/* ---- Verify every byte ----------------------------------------- */
	/*
	 * A second pass compares the file against the pattern. Speed without
	 * integrity is not a result: this is the check that says the bus speed
	 * you chose is actually safe on your wiring.
	 */
	bool identical = (read == total);

	if (identical && microsdexp_open_read(&sd, "/throughput.bin")) {
		uint32_t off = 0;

		while (off < total) {
			size_t want = MIN(sizeof(buffer),
					  (size_t)(total - off));

			fill(expect, off);

			size_t got = microsdexp_read(&sd, buffer, want);

			if (got != want || memcmp(buffer, expect, want) != 0) {
				identical = false;
				break;
			}
			off += (uint32_t)got;
		}
		(void)microsdexp_close(&sd);
	} else {
		identical = false;
	}
	LOG_INF("payload verification: %s",
		identical ? "byte-identical" : "FAILED");
	return 0;
}
