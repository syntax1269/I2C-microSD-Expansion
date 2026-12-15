/*
 * quickstart — prove the module works, then write and read a file.
 *
 * What it shows
 *   The shortest end-to-end path: initialise from devicetree, read the
 *   identification banner, write and append a text file, read it back, query
 *   its size and print a health report.
 *
 * Why it matters
 *   Every later sample builds on these four habits:
 *     1. check that initialisation and the card are ready before using them;
 *     2. check the return value of every call that touches the bus;
 *     3. treat "written" and "committed" as different things;
 *     4. close the file, so the module flushes and releases its handle.
 *
 * What you need
 *   - an I2C microSD Expansion module with a formatted microSD card (FAT16,
 *     FAT32 or exFAT);
 *   - SDA, SCL, GND and one power wire (3.3 V or 5 V, never both);
 *   - a board overlay that declares the module node (see boards/).
 *
 * What you will see
 *   The three-line identification banner, the file size, the file contents and
 *   a one-page diagnostics report on the console.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <I2C_microSD_Expansion.h>

/* One log module per sample keeps console output easy to read. */
LOG_MODULE_REGISTER(quickstart, LOG_LEVEL_INF);

/*
 * The driver keeps every byte of state in this struct: no heap, no globals.
 * It is static here because the sample runs forever in main(); a real
 * application can place it on the stack, in a struct or in a driver instance.
 */
static struct microsdexp_dev sd;

int main(void)
{
	/*
	 * Initialise from devicetree. The macro pulls the bus device, the I2C
	 * address (`reg`) and the bus clock out of the overlay, so nothing is
	 * hard-coded here. A non-zero return means the bus did not open; a
	 * module that does not answer STATUS also fails initialisation.
	 */
	if (microsdexp_init_from_dt(&sd, DT_NODELABEL(microsdexp)) != 0 ||
	    !microsdexp_is_ready(&sd)) {
		LOG_ERR("module not found — check wiring, address and overlay");
		return 0;
	}

	/*
	 * The identification banner is three lines: firmware version, product
	 * name and copyright. Use a buffer of about 96 bytes: version() copies
	 * the whole banner and reports INVALID rather than truncating it.
	 */
	char banner[96];
	if (microsdexp_version(&sd, banner, sizeof(banner)) > 0) {
		LOG_INF("identification: %s", banner);
	}

	/*
	 * A missing card is not a bus error, so it gets its own check. The
	 * module also refuses card commands while no card is inserted; catching
	 * it here just gives a clearer message.
	 */
	if (!microsdexp_card_present(&sd)) {
		LOG_ERR("no card inserted");
		return 0;
	}

	/*
	 * One-shot write: opens (creating or truncating), writes, waits for the
	 * bytes to reach the card, and closes. There is no separate close() to
	 * forget. The return value covers the whole sequence.
	 */
	if (!microsdexp_write_text(&sd, "/zephyr.txt", "Hello from Zephyr\n")) {
		LOG_ERR("write failed: %d", microsdexp_last_error(&sd));
		return 0;
	}

	/*
	 * Append commits per chunk: the module commits and closes each chunk as
	 * it arrives, so it does not half-commit a chunk. A call that spans
	 * several chunks is not a transaction and can leave a committed prefix.
	 * Card-internal persistence is still not a power-failure guarantee.
	 */
	if (!microsdexp_append_text(&sd, "/zephyr.txt", "Second line\n")) {
		LOG_ERR("append failed: %d", microsdexp_last_error(&sd));
		return 0;
	}

	/*
	 * Queries take an output pointer so that "not found" (false answer,
	 * command succeeded) is distinct from "the bus failed" (call returns
	 * false). Prefer this form whenever the difference matters.
	 */
	uint32_t size = 0;
	if (microsdexp_file_size(&sd, "/zephyr.txt", &size)) {
		LOG_INF("file size: %u bytes", (unsigned)size);
	}
	bool found = false;
	if (microsdexp_exists(&sd, "/zephyr.txt", &found)) {
		LOG_INF("exists: %s", found ? "yes" : "no");
	}

	/*
	 * Streaming read. read() returns the bytes moved this call and 0 at end
	 * of file, so one call is enough for a short file. Always keep one byte
	 * for the NUL terminator before printing the buffer as a string.
	 */
	if (microsdexp_open_read(&sd, "/zephyr.txt")) {
		char buf[128];
		size_t n = microsdexp_read(&sd, (uint8_t *)buf, sizeof(buf) - 1);

		buf[n] = '\0';
		LOG_INF("content:\n%s", buf);

		/* Close even on the read path: it releases the module's handle. */
		(void)microsdexp_close(&sd);
	}

	/*
	 * diagnostics() writes a fixed-format report into your buffer and logs
	 * its length. It is safe to call even when initialisation failed, which
	 * makes it the first thing to print in a support request.
	 */
	char report[1024];
	microsdexp_diagnostics(&sd, report, sizeof(report));
	LOG_INF("%s", report);
	return 0;
}
