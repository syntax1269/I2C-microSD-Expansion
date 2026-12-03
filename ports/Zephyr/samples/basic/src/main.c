/*
 * basic — read the module's status, capabilities and health report.
 *
 * What it shows
 *   The read-only side of the API: whether the module answers, what the STATUS
 *   frame says, which features the module advertises, and the one-page
 *   diagnostics report.
 *
 * Why it matters
 *   These reads are how you tell "my code is wrong" from "my wiring is wrong".
 *   They touch no files and change no state, so this is the safe first sample
 *   to run on new hardware.
 *
 * What you need
 *   - the module powered and wired to the board's I2C bus;
 *   - a board overlay with the module node (see boards/).
 *
 * What you will see
 *   One line for the identification banner, one for STATUS, a capability
 *   summary and the diagnostics report.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <I2C_microSD_Expansion.h>

LOG_MODULE_REGISTER(basic, LOG_LEVEL_INF);

/* Caller-owned state; the driver allocates nothing. */
static struct microsdexp_dev sd;

int main(void)
{
	/*
	 * A failed initialisation here almost always means the overlay or the
	 * wiring, not the module: init reads STATUS before returning success.
	 */
	int rc = microsdexp_init_from_dt(&sd, DT_NODELABEL(microsdexp));

	if (rc != 0 || !microsdexp_is_ready(&sd)) {
		LOG_ERR("module not found on the bus (%d)", rc);
		return 0;
	}

	/*
	 * The banner is the module's identity: firmware version, product name
	 * and copyright. It is informational only — do not parse the version
	 * to decide which calls exist. Use microsdexp_supports() for that, so
	 * your application keeps working across module revisions.
	 */
	char banner[96];
	if (microsdexp_version(&sd, banner, sizeof(banner)) > 0) {
		LOG_INF("module: %s", banner);
	}

	/*
	 * STATUS is the module's live state machine:
	 *   rev      protocol revision (2 on current modules)
	 *   state    IDLE, ACCEPTED, BUSY_RX, BUSY_SD, TX_READY, COMPLETE,
	 *            ERROR or OVERFLOW
	 *   error    last module-side error code
	 *   rx_free  bytes the module can still accept for a write
	 *   tx_avail bytes staged and ready to read back
	 */
	struct microsdexp_status st;
	if (microsdexp_status(&sd, &st)) {
		LOG_INF("status: rev=%u state=%u error=%u rxFree=%u txAvail=%u",
			st.rev, st.state, st.error, st.rx_free, st.tx_avail);
	}

	/*
	 * Capabilities describe limits your application can size buffers from:
	 * maximum path length, number of open files, block sizes and feature
	 * bits. Older modules may not implement the frame; a missing frame is
	 * not fatal and the rest of the API keeps working.
	 */
	struct microsdexp_caps caps;
	if (microsdexp_capabilities(&sd, &caps)) {
		LOG_INF("capabilities: maxPath=%u maxOpenFiles=%u",
			caps.max_path, caps.max_open_files);
	}

	/*
	 * The diagnostics report is deliberately verbose: card mount state,
	 * FAT type, capacity, free space, I2C address and speed, module clock,
	 * pin modes and communication health. Print it first when something
	 * looks wrong.
	 */
	char report[1024];
	microsdexp_diagnostics(&sd, report, sizeof(report));
	LOG_INF("%s", report);
	return 0;
}
