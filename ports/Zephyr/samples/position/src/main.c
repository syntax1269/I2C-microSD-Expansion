/*
 * position — seek, tell, resume-open and 64-bit size on one file.
 *
 * What it shows
 *   open_read_write() opens an existing file without truncating it and
 *   resumes the module's preserved cursor for the same path. seek() moves to
 *   an absolute offset, tell() asks the module where the cursor really is,
 *   an overwrite in the middle keeps the file length, and file_size64()
 *   reports that length as a 64-bit number.
 *
 * Storage mode
 *   Capability byte 21 (current_storage_mode) is the authoritative mode:
 *   0 = file mode, 1 = raw block mode. In raw mode every file call fails
 *   with MICROSDEXP_WRONG_MODE before any bus traffic. This port has no
 *   raw-sector calls, so put the module back in file mode from a raw-capable
 *   host (BLOCK_MODE 0) first.
 *
 * What you need
 *   - the module with a formatted card (FAT16, FAT32 or exFAT);
 *   - a board overlay with the module node (see boards/).
 *
 * What you will see
 *     storage mode: 0 (0=file, 1=raw)
 *     size: 16 bytes
 *     resumed cursor at: 16
 *     seek(8) -> tell: 8
 *     cursor after close: 12
 *     read at 8: LATE
 *     read at 12: CDEF
 *     size after in-place write: 16 bytes
 *     whole file: 01234567LATECDEF
 *     OK - SEEK/TELL/OPEN_RDWR/FILE_SIZE64 work
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <I2C_microSD_Expansion.h>
#include <string.h>

LOG_MODULE_REGISTER(position, LOG_LEVEL_INF);

static struct microsdexp_dev sd;

static const char k_path[] = "/posdemo.txt";
static const char k_initial[] = "0123456789ABCDEF";
static const char k_patch[] = "LATE";
static const char k_expected[] = "01234567LATECDEF";
#define FILE_SIZE 16

int main(void)
{
	if (microsdexp_init_from_dt(&sd, DT_NODELABEL(microsdexp)) != 0 ||
	    !microsdexp_is_ready(&sd)) {
		LOG_ERR("module not found on the bus");
		return 0;
	}

	/* 1. Check the storage mode before touching a file. */
	struct microsdexp_caps caps;
	if (!microsdexp_capabilities(&sd, &caps)) {
		LOG_ERR("capabilities failed: %d", microsdexp_last_error(&sd));
		return 0;
	}
	LOG_INF("storage mode: %u (0=file, 1=raw)", (unsigned)caps.current_storage_mode);
	if (caps.current_storage_mode != 0) {
		LOG_ERR("module is in raw mode: use BLOCK_MODE 0 from a raw-capable host first");
		return 0;
	}

	/* 2. Create a 16-byte file. */
	if (!microsdexp_write_text(&sd, k_path, k_initial)) {
		LOG_ERR("write_text failed: %d", microsdexp_last_error(&sd));
		return 0;
	}

	uint64_t size = 0;
	if (!microsdexp_file_size64(&sd, k_path, &size)) {
		LOG_ERR("file_size64 failed: %d", microsdexp_last_error(&sd));
		return 0;
	}
	LOG_INF("size: %llu bytes", (unsigned long long)size);
	if (size != FILE_SIZE) {
		LOG_ERR("unexpected size after create");
		return 0;
	}

	/* 3. Reopen without truncating and read the resumed cursor. */
	if (!microsdexp_open_read_write(&sd, k_path)) {
		LOG_ERR("open_read_write failed: %d", microsdexp_last_error(&sd));
		return 0;
	}
	uint64_t cursor = 0;
	if (!microsdexp_tell(&sd, &cursor)) {
		LOG_ERR("tell failed: %d", microsdexp_last_error(&sd));
		return 0;
	}
	LOG_INF("resumed cursor at: %llu", (unsigned long long)cursor);

	/* 4. Seek to offset 8 and overwrite four bytes. */
	if (!microsdexp_seek(&sd, 8, MICROSDEXP_SEEK_ORIGIN_START) ||
	    !microsdexp_tell(&sd, &cursor)) {
		LOG_ERR("seek/tell failed: %d", microsdexp_last_error(&sd));
		return 0;
	}
	LOG_INF("seek(8) -> tell: %llu", (unsigned long long)cursor);

	if (microsdexp_write(&sd, (const uint8_t *)k_patch, 4) != 4) {
		LOG_ERR("write at offset failed: %d", microsdexp_last_error(&sd));
		return 0;
	}
	/* TELL reads the worker's published cursor snapshot; it moves when the
	 * write is committed, so close() first and then ask.
	 */
	if (!microsdexp_close(&sd)) {
		LOG_ERR("close failed: %d", microsdexp_last_error(&sd));
		return 0;
	}
	if (!microsdexp_tell(&sd, &cursor)) {
		LOG_ERR("tell after close failed: %d", microsdexp_last_error(&sd));
		return 0;
	}
	LOG_INF("cursor after close: %llu", (unsigned long long)cursor);

	/* 5. Read the patched bytes at offsets 8 and 12. */
	uint8_t buf[32];
	size_t got = 0;

	if (!microsdexp_open_read(&sd, k_path) ||
	    !microsdexp_seek(&sd, 8, MICROSDEXP_SEEK_ORIGIN_START)) {
		LOG_ERR("open_read/seek 8 failed: %d", microsdexp_last_error(&sd));
		return 0;
	}
	got = microsdexp_read(&sd, buf, 4);
	buf[got] = '\0';
	(void)microsdexp_close(&sd);
	LOG_INF("read at 8: %s", (const char *)buf);

	if (!microsdexp_open_read(&sd, k_path) ||
	    !microsdexp_seek(&sd, 12, MICROSDEXP_SEEK_ORIGIN_START)) {
		LOG_ERR("open_read/seek 12 failed: %d", microsdexp_last_error(&sd));
		return 0;
	}
	got = microsdexp_read(&sd, buf, 4);
	buf[got] = '\0';
	(void)microsdexp_close(&sd);
	LOG_INF("read at 12: %s", (const char *)buf);

	/* 6. The in-place write did not change the file length. */
	if (!microsdexp_file_size64(&sd, k_path, &size)) {
		LOG_ERR("file_size64 failed: %d", microsdexp_last_error(&sd));
		return 0;
	}
	LOG_INF("size after in-place write: %llu bytes", (unsigned long long)size);

	/* 7. Read the whole file back and compare. */
	if (!microsdexp_open_read(&sd, k_path)) {
		LOG_ERR("open_read failed: %d", microsdexp_last_error(&sd));
		return 0;
	}
	got = microsdexp_read(&sd, buf, sizeof(buf) - 1);
	(void)microsdexp_close(&sd);
	buf[got] = '\0';
	LOG_INF("whole file: %s", (const char *)buf);

	bool ok = (size == FILE_SIZE) && (got == FILE_SIZE) &&
		  (memcmp(buf, k_expected, FILE_SIZE) == 0);
	if (ok) {
		LOG_INF("OK - SEEK/TELL/OPEN_RDWR/FILE_SIZE64 work");
	} else {
		LOG_ERR("MISMATCH - the file does not match what was written");
	}
	return 0;
}
