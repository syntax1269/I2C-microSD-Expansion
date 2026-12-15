/*
 * files — one-shot and streaming file I/O, plus a directory listing.
 *
 * What it shows
 *   Three ways to write the same data (one-shot, streamed, checked query) and
 *   how to list the resulting directory.
 *
 * Why it matters
 *   The two write styles have different costs and guarantees:
 *     - one-shot helpers open, write, commit and close in one call: simplest,
 *       and the safest choice for a whole file;
 *     - the streaming API keeps the file open so you can write in chunks and
 *       decide when to sync — better for large files and logging.
 *   Both end with the bytes committed to the card, not merely acknowledged.
 *
 * What you need
 *   - the module with a formatted card (FAT16, FAT32 or exFAT);
 *   - a board overlay with the module node (see boards/).
 *
 * What you will see
 *   The size of the text file, the result of the streamed write, the text read
 *   back, and the root directory listing.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <I2C_microSD_Expansion.h>

LOG_MODULE_REGISTER(files, LOG_LEVEL_INF);

static struct microsdexp_dev sd;

/*
 * Largest listing this sample keeps in RAM. list_dir() fills at most this many
 * entries; a full result means "possibly more", so treat it as truncation
 * rather than an exact count.
 */
#define LIST_MAX 16

static void list_root(void)
{
	struct microsdexp_dir_entry entries[LIST_MAX];
	uint8_t n = microsdexp_list_dir(&sd, "/", entries, ARRAY_SIZE(entries));

	LOG_INF("root contains %u entries%s", n,
		n == ARRAY_SIZE(entries) ? " (possibly truncated)" : "");

	for (uint8_t i = 0; i < n; i++) {
		/* 'D' = directory, 'F' = file; size is meaningless for dirs. */
		LOG_INF("  %c %-32s %u bytes",
			entries[i].is_dir ? 'D' : 'F', entries[i].name,
			(unsigned)entries[i].size);
	}
}

int main(void)
{
	if (microsdexp_init_from_dt(&sd, DT_NODELABEL(microsdexp)) != 0 ||
	    !microsdexp_is_ready(&sd)) {
		LOG_ERR("module not found on the bus");
		return 0;
	}

	if (!microsdexp_card_present(&sd)) {
		LOG_ERR("no card inserted");
		return 0;
	}

	/*
	 * One-shot text write: creates or truncates the file, writes the string,
	 * waits for the commit and closes. No handle to leak, no close to forget.
	 */
	if (!microsdexp_write_text(&sd, "/hello.txt", "hello from Zephyr\n")) {
		LOG_ERR("write_text failed: %d", microsdexp_last_error(&sd));
		return 0;
	}

	/*
	 * Checked size query. The bool is "did the command succeed"; the size is
	 * only meaningful when it is true. A plain 0 could also mean a bus error.
	 */
	uint32_t size = 0;
	if (microsdexp_file_size(&sd, "/hello.txt", &size)) {
		LOG_INF("/hello.txt is %u bytes", (unsigned)size);
	}

	/*
	 * Streaming write. Keep the file open only as long as you need it: the
	 * module has a single handle, and close() is what flushes and releases
	 * it. Here one small payload is written, then closed immediately.
	 */
	if (microsdexp_open_write(&sd, "/stream.bin")) {
		static const uint8_t payload[4] = {1, 2, 3, 4};
		size_t written = microsdexp_write(&sd, payload, sizeof(payload));
		bool ok = microsdexp_close(&sd);

		LOG_INF("streamed %u bytes, close=%d", (unsigned)written, ok);
	}

	/*
	 * Read the text file back. read() returns 0 at end of file, so a short
	 * file needs one call; a large file would loop until it returns 0. Keep
	 * the last byte for the string terminator.
	 */
	if (microsdexp_open_read(&sd, "/hello.txt")) {
		char buf[64];
		size_t n = microsdexp_read(&sd, (uint8_t *)buf, sizeof(buf) - 1);

		buf[n] = '\0';
		LOG_INF("read back: %s", buf);
		(void)microsdexp_close(&sd);
	}

	list_root();
	return 0;
}
