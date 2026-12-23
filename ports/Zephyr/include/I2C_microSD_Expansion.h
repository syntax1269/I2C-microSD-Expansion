#ifndef I2C_MICROSD_EXPANSION_H
#define I2C_MICROSD_EXPANSION_H
// Public C API for the Zephyr I2C microSD Expansion driver.
// Caller-owned context, fixed buffers, no heap, no C++ dependency.
// One open file at a time; all state lives in struct microsdexp_dev.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <zephyr/devicetree.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/kernel.h>

#include "I2C_microSD_Expansion_Config.h"

#ifdef __cplusplus
extern "C" {
#endif

// ---- Errors ---------------------------------------------------------------
enum microsdexp_error {
	MICROSDEXP_OK = 0,
	MICROSDEXP_NO_MODULE,
	MICROSDEXP_NO_FILE,
	MICROSDEXP_OPEN_FAIL,
	MICROSDEXP_CARD_ERR,
	MICROSDEXP_QUEUE_FULL,
	MICROSDEXP_INVALID,
	MICROSDEXP_OVERFLOW,
	MICROSDEXP_TIMEOUT,
	MICROSDEXP_NO_CARD,
	MICROSDEXP_UNSUPPORTED,
	MICROSDEXP_WRONG_MODE      /* cached capability mode is raw block mode */
};

// ---- Wire snapshots (parsed byte-by-byte; no packed structs) --------------
struct microsdexp_status {
	uint8_t rev;
	uint8_t state;
	uint8_t op_done;
	uint8_t error;
	uint16_t rx_free;
	uint16_t tx_avail;
	uint32_t result;
};

struct microsdexp_card_info {
	uint8_t mounted;
	uint8_t fat_type;
	uint8_t card_type;
	uint8_t reserved;
	uint32_t sector_count;
	uint32_t free_clusters;
	uint16_t err_code;
	uint16_t err_data;
	uint32_t cluster_count;
	uint32_t sck_hz;
};

struct microsdexp_caps {
	uint8_t rev, fw_major, fw_minor, fw_patch;
	uint32_t features_a, features_b;
	uint16_t max_path, rx_block_bytes, tx_block_bytes;
	uint8_t expansion_pin_count, card_detect_present, max_open_files;
	uint8_t current_storage_mode;
	uint8_t max_file_name;
	uint8_t pin_name_scheme;
	uint8_t pin_valid_modes[6];
};

struct microsdexp_dir_entry {
	uint8_t is_dir;
	uint32_t size;
	char name[64];
};

// Feature bits for microsdexp_supports().
#define MICROSDEXP_CAP_RENAME          (1UL << 0)
#define MICROSDEXP_CAP_ATOMIC_REPLACE  (1UL << 1)
#define MICROSDEXP_CAP_SEEK            (1UL << 2)
#define MICROSDEXP_CAP_TELL            (1UL << 3)
#define MICROSDEXP_CAP_CRC16           (1UL << 4)
/* Bitmap A bits 16..31 cannot be expressed through microsdexp_supports(): a mask
 * at or above 1<<16 means bitmap B there, and bitmap A's 24..27 are numerically
 * bitmap B's 8..11. Pass these to microsdexp_supports_a() instead. */
#define MICROSDEXP_CAPA_CARD_PRESENT      (1UL << 24)  /* CMD 0x39 */
#define MICROSDEXP_CAPA_FILE_CRC32_BEGIN  (1UL << 25)  /* CMD 0x54 */
#define MICROSDEXP_CAPA_FILE_CRC32_RESULT (1UL << 26)  /* CMD 0x55 */
#define MICROSDEXP_CAPA_COPY_PROGRESS     (1UL << 27)  /* CMD 0x56 */
/* Bitmap B bit N is (1UL << N) in features_b. These legacy CAPB macros add
 * the 1<<16 offset expected by microsdexp_supports(); pass wire masks below
 * 1<<16 to microsdexp_supports_b() instead (exFAT is 1UL << 8). */
#define MICROSDEXP_CAPB_PKT_CRC16          (1UL << 16)  /* B0 */
#define MICROSDEXP_CAPB_FILE_CRC32         (1UL << 17)  /* B1 */
#define MICROSDEXP_CAPB_BLOCK_MODE_PERSIST (1UL << 20)  /* B4 */
#define MICROSDEXP_CAPB_BLOCK_ERASE_IOCTL  (1UL << 21)  /* B5, not advertised */
#define MICROSDEXP_CAPB_UTF8_NAMES         (1UL << 22)  /* B6, reserved */
#define MICROSDEXP_CAPB_TWO_OPEN_FILES     (1UL << 23)  /* B7 */
#define MICROSDEXP_CAPB_EXFAT              (1UL << 24)  /* B8 */
#define MICROSDEXP_CAPB_NEO_LOOP           (1UL << 26)  /* B10, bit-bang profile 0x03 */

// SEEK (0x3C) origin values. Only START (0) is defined.
#define MICROSDEXP_SEEK_ORIGIN_START 0

// Module expansion pin IDs.
#define MICROSDEXP_PIN_PA0 0
#define MICROSDEXP_PIN_PA1 1
#define MICROSDEXP_PIN_PA6 2
#define MICROSDEXP_PIN_PA7 3
#define MICROSDEXP_PIN_PA4 4
#define MICROSDEXP_PIN_PA5 5

// Expansion-pin modes.
#define MICROSDEXP_PIN_MODE_DIGITAL_OUTPUT 0
#define MICROSDEXP_PIN_MODE_PWM_OUTPUT     1
#define MICROSDEXP_PIN_MODE_DIGITAL_INPUT  2
#define MICROSDEXP_PIN_MODE_INPUT_PULLUP   3
#define MICROSDEXP_PIN_MODE_ANALOG_INPUT   4
#define MICROSDEXP_PIN_MODE_INVALID        0xFF

// Pin-name scheme from CAPABILITIES byte 23 (always six-pin PA6/PA7 names).
#define MICROSDEXP_PIN_NAME_SCHEME_PA6_PA7 1

// Valid-mode mask bits from CAPABILITIES bytes 24..29.
#define MICROSDEXP_PIN_VALID_MODE_DIGITAL_OUTPUT (1U << 0)
#define MICROSDEXP_PIN_VALID_MODE_PWM_OUTPUT     (1U << 1)
#define MICROSDEXP_PIN_VALID_MODE_DIGITAL_INPUT  (1U << 2)
#define MICROSDEXP_PIN_VALID_MODE_INPUT_PULLUP   (1U << 3)
#define MICROSDEXP_PIN_VALID_MODE_ANALOG_INPUT   (1U << 4)

// Bit-bang profiles.
#define MICROSDEXP_BITBANG_PROFILE_NEOPIXEL 0x01
#define MICROSDEXP_BITBANG_PROFILE_SCRIPT   0x02

// ---- Status state/errors (from STATUS frame) ------------------------------
#define MICROSDEXP_ST_IDLE      0
#define MICROSDEXP_ST_ACCEPTED  1
#define MICROSDEXP_ST_BUSY_RX   2
#define MICROSDEXP_ST_BUSY_SD   3
#define MICROSDEXP_ST_TX_READY  4
#define MICROSDEXP_ST_COMPLETE  5
#define MICROSDEXP_ST_ERROR     6
#define MICROSDEXP_ST_OVERFLOW  7

#define MICROSDEXP_ERR_NONE     0
#define MICROSDEXP_ERR_NO_FILE  1
#define MICROSDEXP_ERR_OPEN     2
#define MICROSDEXP_ERR_CARD     3
#define MICROSDEXP_ERR_QUEUE    4
#define MICROSDEXP_ERR_INVALID  5
#define MICROSDEXP_ERR_OVERFLOW 6

// ---- Context --------------------------------------------------------------
struct microsdexp_file {
	uint8_t open;
	uint8_t error;
	uint8_t mode; // 0 = read, 1 = write, 2 = append
	struct microsdexp_dev *dev;
};

/* A finished token is latched: poll_op() records the result and returns it on
 * later calls without reading another STATUS frame.
 */
struct microsdexp_op {
	uint8_t done_before;
	uint8_t kind;
	uint8_t complete; /* 1 once result is latched */
	int8_t result;    /* latched module error code, 0 = OK */
};

enum microsdexp_op_kind {
	MICROSDEXP_OP_NONE = 0,
	MICROSDEXP_OP_OPEN_WRITE,
	MICROSDEXP_OP_OPEN_READ,
	MICROSDEXP_OP_CLOSE,
	MICROSDEXP_OP_FORMAT,
	MICROSDEXP_OP_QUERY
};

enum microsdexp_async {
	MICROSDEXP_ASYNC_IOERR = -2,
	MICROSDEXP_ASYNC_BUSY = -1,
	MICROSDEXP_ASYNC_OK = 0
};

struct microsdexp_dev {
	struct i2c_dt_spec bus;
	uint32_t scl_hz;
	uint16_t poll_ms;
	uint16_t flow_poll_ms;
	size_t read_chunk;
	uint8_t addr;
	uint8_t last_error;
	uint8_t sticky_error;
	bool ready;
	bool file_open;
	bool append_mode;
	bool read_started;
	bool read_only;      // handle opened by microsdexp_open_read(): writes are refused
	bool read_write;     // handle opened by microsdexp_open_read_write(): reads allowed
	bool cursor_valid;
	uint64_t cursor;
	uint32_t cursor_ms;
	bool async_pending;
	bool caps_ok;
	struct microsdexp_caps caps;
	uint8_t scratch[MICROSDEXP_SCRATCH_BYTES];
	char append_path[MICROSDEXP_PATH_MAX];
	uint8_t pin_last_mode[8];
	uint32_t base_written;
	uint32_t written;
	uint32_t last_active_ms;
	struct microsdexp_file active_file;
#if defined(CONFIG_MICROSDEXP_THREAD_SAFE) && CONFIG_MICROSDEXP_THREAD_SAFE
	struct k_mutex mtx;
#endif
};

// ---- Setup ---------------------------------------------------------------
int microsdexp_init(struct microsdexp_dev *dev, struct i2c_dt_spec bus);
// scl_hz feeds timeout scaling only; it does NOT change the bus clock. The
// bus speed belongs to the controller and comes from devicetree
// (clock-frequency) or your own i2c_configure(). Keep scl_hz equal to that
// rate: several modules on one bus must all scale from the same value.
int microsdexp_init_with_speed(struct microsdexp_dev *dev, struct i2c_dt_spec bus,
			       uint32_t scl_hz);
int microsdexp_init_bus(struct microsdexp_dev *dev, const struct device *bus,
			uint8_t addr, uint32_t scl_hz);
// node is a devicetree node identifier with a reg property and an I2C bus.
#define microsdexp_init_from_dt(dev, node)                                   \
	microsdexp_init_bus((dev), DEVICE_DT_GET(DT_BUS(node)),              \
			    DT_REG_ADDR(node),                               \
			    DT_PROP_OR(DT_BUS(node), clock_frequency,         \
				       CONFIG_MICROSDEXP_I2C_FREQUENCY))

bool microsdexp_is_ready(struct microsdexp_dev *dev);
uint8_t microsdexp_address(struct microsdexp_dev *dev);
void microsdexp_set_poll_interval(struct microsdexp_dev *dev, uint16_t ms);
void microsdexp_set_read_chunk(struct microsdexp_dev *dev, size_t bytes);
size_t microsdexp_read_chunk(struct microsdexp_dev *dev);
void microsdexp_recover_bus(struct microsdexp_dev *dev);

enum microsdexp_error microsdexp_last_error(struct microsdexp_dev *dev);
enum microsdexp_error microsdexp_sticky_error(struct microsdexp_dev *dev);
bool microsdexp_last_call_ok(struct microsdexp_dev *dev);
void microsdexp_clear_error(struct microsdexp_dev *dev);
bool microsdexp_file_open(struct microsdexp_dev *dev);

// ---- Transport-level queries ---------------------------------------------
bool microsdexp_status(struct microsdexp_dev *dev, struct microsdexp_status *out);
bool microsdexp_capabilities(struct microsdexp_dev *dev, struct microsdexp_caps *out);
bool microsdexp_supports(struct microsdexp_dev *dev, uint32_t feature_bit);
/* Bitmap A bits 16..31 (wire numbering) and bitmap B by its own bit numbers. */
bool microsdexp_supports_a(struct microsdexp_dev *dev, uint32_t a_bit);
bool microsdexp_supports_b(struct microsdexp_dev *dev, uint32_t b_bit);
bool microsdexp_card_present(struct microsdexp_dev *dev);
bool microsdexp_card_info(struct microsdexp_dev *dev, struct microsdexp_card_info *out);
bool microsdexp_volume_name(struct microsdexp_dev *dev, char *buf, size_t len);
uint8_t microsdexp_firmware_banner(struct microsdexp_dev *dev, char *buf, uint8_t len);
uint8_t microsdexp_version(struct microsdexp_dev *dev, char *buf, uint8_t len);
uint32_t microsdexp_module_clock_hz(struct microsdexp_dev *dev);
uint16_t microsdexp_temperature_k(struct microsdexp_dev *dev);
uint16_t microsdexp_adc_pin(struct microsdexp_dev *dev, uint8_t pin);
uint16_t microsdexp_adc_pa5(struct microsdexp_dev *dev);
uint32_t microsdexp_committed_bytes(struct microsdexp_dev *dev);
int microsdexp_wait_for_op(struct microsdexp_dev *dev, uint8_t done_before,
			   uint32_t timeout_ms, bool scale);
bool microsdexp_wait_for_committed(struct microsdexp_dev *dev, uint32_t target,
				   uint32_t timeout_ms);

// ---- Synchronous file API -------------------------------------------------
bool microsdexp_open_write(struct microsdexp_dev *dev, const char *path);
// Open for reading. The stream primes on the first microsdexp_read(), so
// microsdexp_seek() may be called between open and read.
bool microsdexp_open_read(struct microsdexp_dev *dev, const char *path);
bool microsdexp_open_append(struct microsdexp_dev *dev, const char *path);
// OPEN_RDWR (0x3E): open read/write without truncating; creates a missing
// file. Reopening the same path resumes the module cursor clamped to the file
// size; a different path starts at offset 0. Reads and writes are both allowed.
bool microsdexp_open_read_write(struct microsdexp_dev *dev, const char *path);
size_t microsdexp_write(struct microsdexp_dev *dev, const uint8_t *buf, size_t len);
size_t microsdexp_read(struct microsdexp_dev *dev, uint8_t *buf, size_t len);
// With a writable handle and zero bytes written in the session, returns true
// without polling and keeps a latched error.
bool microsdexp_sync(struct microsdexp_dev *dev);
bool microsdexp_close(struct microsdexp_dev *dev);

// ---- Positioning and 64-bit size (firmware v19.12+) ----------------------
// Seek (0x3C): move the cursor to `offset` from the start of the active
// file. Only origin 0 is defined; other values fail locally with
// MICROSDEXP_INVALID. A closed handle fails locally with MICROSDEXP_NO_FILE
// and an append handle with MICROSDEXP_INVALID. The module refuses a seek
// while a read stream has unread data or has not reached EOF, and a seek past
// EOF on a write or read/write handle (`offset == file size` is allowed); a
// read handle may seek past EOF and the next read then returns 0 bytes.
// On success the cursor cache becomes `offset` and the next read primes a
// fresh stream. Requires capability bitmap A bit 2 (MICROSDEXP_CAP_SEEK).
bool microsdexp_seek(struct microsdexp_dev *dev, uint64_t offset, uint8_t origin);
// Tell (0x3D): read the module's 8-byte little-endian cursor into *cursor.
// Always touches the bus; valid with no file open (returns the last cursor).
// Returns false on a failed or short reply with last_error() set. Requires
// capability bitmap A bit 3 (MICROSDEXP_CAP_TELL).
bool microsdexp_tell(struct microsdexp_dev *dev, uint64_t *cursor);
// Cached cursor: no bus traffic while the cache is fresh (<= 5 s); after an
// idle gap of more than 5 s, or when the cache is invalid, it refreshes with
// TELL and returns the cached value if the query fails. Returns 0 when the
// cursor is unknown. The module is authoritative; a read invalidates the
// cache because prefetch advances the module cursor.
uint64_t microsdexp_position(struct microsdexp_dev *dev);
bool microsdexp_write_text(struct microsdexp_dev *dev, const char *path, const char *text);
bool microsdexp_write_file(struct microsdexp_dev *dev, const char *path,
			   const uint8_t *data, size_t len);
// Append in committed chunks, with no manual close. This is not a transaction
// for the whole call: a multi-chunk append that fails leaves the earlier
// chunks committed.
bool microsdexp_append_text(struct microsdexp_dev *dev, const char *path, const char *text);
bool microsdexp_append_file(struct microsdexp_dev *dev, const char *path,
			    const uint8_t *data, size_t len);

struct microsdexp_file *microsdexp_open_file(struct microsdexp_dev *dev,
					      const char *path, const char *mode);
size_t microsdexp_file_write(struct microsdexp_file *file, const uint8_t *buf, size_t len);
size_t microsdexp_file_read(struct microsdexp_file *file, uint8_t *buf, size_t len);
bool microsdexp_file_sync(struct microsdexp_file *file);
bool microsdexp_file_close(struct microsdexp_file *file);

// ---- Directory and queries ------------------------------------------------
bool microsdexp_mkdir(struct microsdexp_dev *dev, const char *path);
bool microsdexp_rmdir(struct microsdexp_dev *dev, const char *path);
bool microsdexp_remove(struct microsdexp_dev *dev, const char *path);
bool microsdexp_exists(struct microsdexp_dev *dev, const char *path, bool *out);
bool microsdexp_is_directory(struct microsdexp_dev *dev, const char *path, bool *out);
bool microsdexp_file_size(struct microsdexp_dev *dev, const char *path, uint32_t *out);
// FILE_SIZE64 (0x3F): 64-bit size for FAT and exFAT; 0 for a missing file.
// Returns true only when the query completed; leaves *out at 0 otherwise.
// Requires capability bitmap A bit 2 (MICROSDEXP_CAP_SEEK).
bool microsdexp_file_size64(struct microsdexp_dev *dev, const char *path, uint64_t *out);
uint8_t microsdexp_list_dir(struct microsdexp_dev *dev, const char *path,
			    struct microsdexp_dir_entry *out, uint8_t out_cap);

// ---- Expansion pins, PWM and bit-bang -------------------------------------
// Resolve a logical pin's board name from the capability frame. Returns a
// static string such as "PA5", "PA6" or "PA7", or "" for an unknown pin ID.
const char *microsdexp_pin_name(struct microsdexp_dev *dev, uint8_t pin);
// Valid-mode mask (bits 0..4 = modes 0..4) for a logical pin; 0 when absent.
uint8_t microsdexp_pin_valid_modes(struct microsdexp_dev *dev, uint8_t pin);
// True when the pin advertises the mode and the mode is in range 0..4.
bool microsdexp_pin_mode_supported(struct microsdexp_dev *dev, uint8_t pin, uint8_t mode);
bool microsdexp_set_pin_mode(struct microsdexp_dev *dev, uint8_t pin, uint8_t mode);
bool microsdexp_write_pin(struct microsdexp_dev *dev, uint8_t pin, uint8_t value);
bool microsdexp_pwm_write(struct microsdexp_dev *dev, uint8_t pin, uint8_t duty);
void microsdexp_save_pin_modes(struct microsdexp_dev *dev);
bool microsdexp_read_pin_mode(struct microsdexp_dev *dev, uint8_t pin, uint8_t *mode);
bool microsdexp_read_all_pin_modes(struct microsdexp_dev *dev, uint8_t modes[6]);
bool microsdexp_bitbang_set_mode(struct microsdexp_dev *dev, uint8_t pin);
bool microsdexp_bitbang_buffer(struct microsdexp_dev *dev, uint16_t offset,
			       const uint8_t *data, uint8_t len);
bool microsdexp_bitbang_execute(struct microsdexp_dev *dev, uint8_t profile);
void microsdexp_bitbang_clear(struct microsdexp_dev *dev);
bool microsdexp_show_neopixels(struct microsdexp_dev *dev, uint8_t pin,
			       const uint8_t *grb, uint16_t pixel_count);

// ---- RTC, reboot, format, diagnostics -------------------------------------
bool microsdexp_set_clock(struct microsdexp_dev *dev, uint16_t year, uint8_t month,
			  uint8_t day, uint8_t hour, uint8_t minute, uint8_t second);
bool microsdexp_read_clock(struct microsdexp_dev *dev, uint16_t *year, uint8_t *month,
			   uint8_t *day, uint8_t *hour, uint8_t *minute, uint8_t *second);
void microsdexp_reboot(struct microsdexp_dev *dev);
bool microsdexp_format(struct microsdexp_dev *dev, uint8_t mode);
void microsdexp_diagnostics(struct microsdexp_dev *dev, char *buf, size_t len);

// ---- Non-blocking API (CONFIG_MICROSDEXP_ASYNC) ---------------------------
#if defined(CONFIG_MICROSDEXP_ASYNC) && CONFIG_MICROSDEXP_ASYNC
bool microsdexp_begin_open_write(struct microsdexp_dev *dev, const char *path,
				 struct microsdexp_op *op);
bool microsdexp_begin_open_read(struct microsdexp_dev *dev, const char *path,
				struct microsdexp_op *op);
bool microsdexp_begin_close(struct microsdexp_dev *dev, struct microsdexp_op *op);
bool microsdexp_begin_format(struct microsdexp_dev *dev, uint8_t mode,
			     struct microsdexp_op *op);
bool microsdexp_begin_query(struct microsdexp_dev *dev, uint8_t cmd, const char *path,
			    struct microsdexp_op *op);
/* Poll a token. While the operation runs this reads STATUS; a finished token
 * returns its latched result without another bus read. A failed STATUS read
 * returns MICROSDEXP_ASYNC_IOERR and leaves the operation pending.
 */
int microsdexp_poll_op(struct microsdexp_dev *dev, struct microsdexp_op *op);
size_t microsdexp_write_now(struct microsdexp_dev *dev, const uint8_t *buf, size_t len);
size_t microsdexp_read_now(struct microsdexp_dev *dev, uint8_t *buf, size_t len);
#endif

#ifdef __cplusplus
}
#endif
#endif // I2C_MICROSD_EXPANSION_H
