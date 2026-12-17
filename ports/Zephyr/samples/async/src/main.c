/*
 * async — write and read a file without ever sleeping inside the transfer.
 *
 * What it shows
 *   The submit/poll API: begin*() submits one command and returns a token,
 *   poll_op() reads STATUS while busy and returns the latched result once
 *   complete, and write_now()/read_now() move only the bytes the module can
 *   take right now.
 *
 * Why it matters
 *   The synchronous API blocks your thread until the module finishes. In a
 *   real device that thread usually has other work — sampling a sensor,
 *   servicing a protocol, keeping a display alive. With submit/poll you keep
 *   control: you decide how long to wait between polls and can do other work
 *   in the same loop.
 *
 * What you need
 *   - the module with a formatted card (FAT16, FAT32 or exFAT);
 *   - CONFIG_MICROSDEXP_ASYNC=y (the default);
 *   - a board overlay with the module node (see boards/).
 *
 * What you will see
 *   The number of bytes committed by the async write, then the text read back
 *   without blocking.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <I2C_microSD_Expansion.h>

LOG_MODULE_REGISTER(async, LOG_LEVEL_INF);

static struct microsdexp_dev sd;

/*
 * Wait for one submitted operation to finish, without blocking the driver.
 *
 * poll_op() performs at most one STATUS read per call, so this helper is the
 * only place that sleeps. A real application would do useful work here instead
 * of k_msleep(); the loop bound is the timeout.
 */
static bool waitop(struct microsdexp_op *op)
{
	for (int i = 0; i < 200; i++) {
		int r = microsdexp_poll_op(&sd, op);

		if (r == MICROSDEXP_ASYNC_OK) {
			return true;
		}
		if (r == MICROSDEXP_ASYNC_IOERR) {
			/* The STATUS read itself failed: wiring or bus problem. */
			LOG_ERR("STATUS read failed");
			return false;
		}
		k_msleep(10);
	}

	LOG_ERR("operation timed out");
	return false;
}

int main(void)
{
	if (microsdexp_init_from_dt(&sd, DT_NODELABEL(microsdexp)) != 0 ||
	    !microsdexp_is_ready(&sd) || !microsdexp_card_present(&sd)) {
		LOG_ERR("module or card not ready");
		return 0;
	}

	/*
	 * The payload is deliberately a byte array, not a string: write_now()
	 * takes a length, and the trailing newline is data, not a terminator.
	 */
	static const uint8_t payload[8] = "ASYNC!!\n";
	struct microsdexp_op op;

	/* Submit the open, then poll until the module reports completion. */
	if (!microsdexp_begin_open_write(&sd, "/async.txt", &op) || !waitop(&op)) {
		LOG_ERR("async open-write failed");
		return 0;
	}

	/*
	 * Move what fits. A zero return means "no room yet", not failure, so
	 * the loop sleeps briefly and retries with the same offset. This is the
	 * whole point of the API: the caller owns the pacing.
	 */
	size_t sent = 0;
	while (sent < sizeof(payload)) {
		size_t n = microsdexp_write_now(&sd, payload + sent,
						sizeof(payload) - sent);

		if (n == 0) {
			k_msleep(2);
		}
		sent += n;
	}

	/*
	 * close() is what commits and releases the handle. Its completion is
	 * the durability point: after this poll succeeds, the bytes are on the
	 * card.
	 */
	if (!microsdexp_begin_close(&sd, &op) || !waitop(&op)) {
		LOG_ERR("async close failed");
		return 0;
	}
	LOG_INF("async write committed: %u bytes", (unsigned)sent);

	/* Read it back with the same submit/poll pattern. */
	if (!microsdexp_begin_open_read(&sd, "/async.txt", &op) || !waitop(&op)) {
		LOG_ERR("async open-read failed");
		return 0;
	}

	char buf[64];
	size_t total = 0;
	int idle = 0;

	for (int i = 0; i < 200 && total < sizeof(buf) - 1; i++) {
		size_t n = microsdexp_read_now(&sd, (uint8_t *)buf + total,
					       sizeof(buf) - 1 - total);

		if (n == 0) {
			/*
			 * No bytes staged yet. Stop only after several quiet
			 * polls once we already have data, so a slow module is
			 * not mistaken for end of file.
			 */
			if (total > 0 && idle++ >= 5) {
				break;
			}
			k_msleep(5);
			continue;
		}
		total += n;
		idle = 0;
		k_msleep(2);
	}
	buf[total] = '\0';
	LOG_INF("async read: %s", buf);

	/*
	 * Release the read handle. Closing matters in async mode too: the
	 * module keeps one handle, and the next open fails while this one is
	 * still held.
	 */
	(void)microsdexp_begin_close(&sd, &op);
	(void)waitop(&op);
	return 0;
}
