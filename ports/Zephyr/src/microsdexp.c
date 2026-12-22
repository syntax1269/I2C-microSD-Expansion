// Native Zephyr C driver for the I2C microSD Expansion module.
// Fixed buffers, zero heap, no C++ dependency. Repeated-START reads use
// i2c_write_read_dt(); all module-side filesystem work stays on the module.
#include "I2C_microSD_Expansion.h"
#include "I2C_microSD_Expansion_Config.h"
#include "microsdexp_internal.h"

#include <errno.h>
#include <stdarg.h>
#include <string.h>

#include <zephyr/logging/log.h>
#include <zephyr/sys/printk.h>

LOG_MODULE_REGISTER(microsdexp, CONFIG_MICROSDEXP_LOG_LEVEL);

#if defined(CONFIG_MICROSDEXP_THREAD_SAFE) && CONFIG_MICROSDEXP_THREAD_SAFE
#define MICROSDEXP_TS 1
#else
#define MICROSDEXP_TS 0
#endif

#if MICROSDEXP_TS
#define LOCK(d)   k_mutex_lock(&(d)->mtx, K_FOREVER)
#define UNLOCK(d) k_mutex_unlock(&(d)->mtx)
#else
#define LOCK(d)   ((void)0)
#define UNLOCK(d) ((void)0)
#endif

#define STATUS_BYTES 12
#define CAPS_BYTES 32
#define CARD_INFO_BYTES 24
#define MAX_ATTEMPTS_SLOW 1200
#define MAX_ATTEMPTS_FAST 400

static void set_error(struct microsdexp_dev *d, uint8_t err)
{
	d->last_error = err;
	if (err != MICROSDEXP_OK) {
		d->sticky_error = err;
	}
}

static uint8_t normalize_err(int err)
{
	if (err == 0) {
		return MICROSDEXP_OK;
	}
	if (err == -ENODEV || err == -ENXIO || err == -EADDRNOTAVAIL) {
		return MICROSDEXP_NO_MODULE;
	}
	if (err == -ETIMEDOUT || err == -EAGAIN) {
		return MICROSDEXP_TIMEOUT;
	}
	if (err == -EIO || err == -EINVAL || err == -EPROTO) {
		return MICROSDEXP_INVALID;
	}
	if (err == -ENOSPC || err == -EMSGSIZE) {
		return MICROSDEXP_OVERFLOW;
	}
	if (err == -EBUSY) {
		return MICROSDEXP_QUEUE_FULL;
	}
	return MICROSDEXP_CARD_ERR;
}

// Module STATUS.error value -> normalized driver error.
static uint8_t op_error_to_local(int op_err)
{
	switch (op_err) {
	case 0: return MICROSDEXP_OK;
	case 1: return MICROSDEXP_NO_FILE;
	case 2: return MICROSDEXP_OPEN_FAIL;
	case 3: return MICROSDEXP_CARD_ERR;
	case 4: return MICROSDEXP_QUEUE_FULL;
	case 5: return MICROSDEXP_INVALID;
	case 6: return MICROSDEXP_OVERFLOW;
	default: return MICROSDEXP_CARD_ERR;
	}
}

static bool is_card_command(uint8_t cmd)
{
	return (cmd >= CMD_WRITE_FILE && cmd <= CMD_REMOVE_FILE) ||
	       (cmd >= CMD_OPEN_WRITE && cmd <= CMD_OPEN_READ) ||
	       (cmd >= CMD_SEEK && cmd <= CMD_FILE_SIZE64) ||
	       cmd == CMD_FORMAT || cmd == CMD_CARD_INFO;
}

static bool card_present_raw(struct microsdexp_dev *d)
{
	uint8_t cmd = CMD_CARD_PRESENT;
	uint8_t present = 0;
	int err = i2c_write_read_dt(&d->bus, &cmd, 1, &present, 1);
	if (err != 0) {
		return true; // unknown: do not mislabel a bus fault as "no card"
	}
	return present != 0;
}

// Write a command with payload and a STOP (module executes on STOP).
// The command byte is sent first, then the payload, in one transaction, so the
// payload is not buffered in d->scratch and chunk size is not limited by it.
// Firmware RX_BLOCK_SIZE is 128; len must not exceed the free RX space.
static int send_cmd(struct microsdexp_dev *d, uint8_t cmd, const uint8_t *data, size_t len)
{
	d->last_active_ms = k_uptime_get_32();
	int err;
	if (len != 0 && data != NULL) {
		err = i2c_burst_write_dt(&d->bus, cmd, data, (uint32_t)len);
	} else {
		uint8_t c = cmd;
		err = i2c_write_dt(&d->bus, &c, 1);
	}
	if (err != 0 && cmd != CMD_CARD_PRESENT && is_card_command(cmd) &&
	    !card_present_raw(d)) {
		set_error(d, MICROSDEXP_NO_CARD);
	} else {
		set_error(d, normalize_err(err));
	}
	return err;
}

// Repeated-START command + read. The module discards a command on STOP.
static bool read_bytes(struct microsdexp_dev *d, uint8_t cmd, uint8_t *buf, size_t len)
{
	uint8_t c = cmd;
	d->last_active_ms = k_uptime_get_32();
	int err = i2c_write_read_dt(&d->bus, &c, 1, buf, len);
	set_error(d, normalize_err(err));
	return err == 0;
}

static uint32_t scale_timeout(const struct microsdexp_dev *d, uint32_t base)
{
	if (d->scl_hz == 0) {
		return base;
	}
	uint64_t scaled = (uint64_t)base * 100000UL / (uint64_t)d->scl_hz;
	if (scaled < (uint64_t)base) {
		scaled = (uint64_t)base;
	}
	if (d->scl_hz < 50000UL && scaled < (uint64_t)base * 2UL) {
		scaled = (uint64_t)base * 2UL;
	}
	if (scaled > 120000UL) {
		scaled = 120000UL;
	}
	return (uint32_t)scaled;
}

static bool m_status(struct microsdexp_dev *d, struct microsdexp_status *out)
{
	uint8_t *s = d->scratch;
	if (!read_bytes(d, CMD_STATUS, s, STATUS_BYTES)) {
		return false;
	}
	if (out != NULL) {
		out->rev = s[0];
		out->state = s[1];
		out->op_done = s[2];
		out->error = s[3];
		out->rx_free = (uint16_t)s[4] | ((uint16_t)s[5] << 8);
		out->tx_avail = (uint16_t)s[6] | ((uint16_t)s[7] << 8);
		out->result = (uint32_t)s[8] | ((uint32_t)s[9] << 8) |
			      ((uint32_t)s[10] << 16) | ((uint32_t)s[11] << 24);
	}
	set_error(d, MICROSDEXP_OK);
	return true;
}

static uint16_t caps_crc16(const uint8_t *p, uint8_t len)
{
	uint16_t crc = 0xFFFF;
	while (len--) {
		crc ^= (uint16_t)(*p++) << 8;
		for (uint8_t bit = 0; bit < 8; bit++) {
			crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021)
					     : (uint16_t)(crc << 1);
		}
	}
	return crc;
}

static bool read_caps_raw(struct microsdexp_dev *d, struct microsdexp_caps *out)
{
#if MICROSDEXP_SCRATCH_BYTES < CAPS_BYTES
	set_error(d, MICROSDEXP_UNSUPPORTED);
	return false;
#else
	uint8_t *s = d->scratch;
	int err;
	uint8_t cmd = CMD_CAPABILITIES;
	d->last_active_ms = k_uptime_get_32();
	err = i2c_write_read_dt(&d->bus, &cmd, 1, s, CAPS_BYTES);
	if (err != 0) {
		set_error(d, MICROSDEXP_UNSUPPORTED);
		return false;
	}
	uint16_t crc = caps_crc16(s, 30);
	uint16_t wire_crc = (uint16_t)s[30] | ((uint16_t)s[31] << 8);
	if (s[0] != 2 || crc != wire_crc || s[21] > 1 || s[22] == 0) {
		set_error(d, MICROSDEXP_INVALID);
		return false;
	}
	struct microsdexp_caps c;
	c.rev = s[0];
	c.fw_major = s[1];
	c.fw_minor = s[2];
	c.fw_patch = s[3];
	c.features_a = (uint32_t)s[4] | ((uint32_t)s[5] << 8) |
		       ((uint32_t)s[6] << 16) | ((uint32_t)s[7] << 24);
	c.features_b = (uint32_t)s[8] | ((uint32_t)s[9] << 8) |
		       ((uint32_t)s[10] << 16) | ((uint32_t)s[11] << 24);
	c.max_path = (uint16_t)s[12] | ((uint16_t)s[13] << 8);
	c.rx_block_bytes = (uint16_t)s[14] | ((uint16_t)s[15] << 8);
	c.tx_block_bytes = (uint16_t)s[16] | ((uint16_t)s[17] << 8);
	c.expansion_pin_count = s[18];
	c.card_detect_present = s[19];
	c.max_open_files = s[20];
	c.current_storage_mode = s[21];
	c.max_file_name = s[22];
	c.pin_name_scheme = MICROSDEXP_PIN_NAME_SCHEME_PA6_PA7;
	for (size_t i = 0; i < 6; i++) {
		c.pin_valid_modes[i] = s[24 + i];
	}
	if (out != NULL) {
		*out = c;
	}
	set_error(d, MICROSDEXP_OK);
	return true;
#endif
}

// Logical pin ID -> PIN_MODE_READ slot (0..5).
static uint8_t pin_slot(uint8_t pin)
{
	switch (pin) {
	case MICROSDEXP_PIN_PA5: return 0;
	case MICROSDEXP_PIN_PA6: return 1;
	case MICROSDEXP_PIN_PA7: return 2;
	case MICROSDEXP_PIN_PA0: return 3;
	case MICROSDEXP_PIN_PA1: return 4;
	case MICROSDEXP_PIN_PA4: return 5;
	default: return 0xFF;
	}
}

// Resolve the capability frame's pin names and valid-mode masks. Firmware that
// leaves bytes 23..29 zero uses the pin count: 6 selects the six-pin table,
// and any other count reports every pin absent. A module with no capability
// frame uses scheme 1 and allows modes 0..4 on every slot locally.
static void resolve_pin_metadata(const struct microsdexp_dev *d, uint8_t *scheme,
				 uint8_t masks[6])
{
	static const uint8_t fallback_six[6] = {0x1F, 0x1D, 0x1D, 0x0D, 0x0F, 0x1F};
	static const uint8_t baseline[6] = {0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F};
	uint8_t any = 0;

	*scheme = MICROSDEXP_PIN_NAME_SCHEME_PA6_PA7;
	if (d == NULL || !d->caps_ok) {
		memcpy(masks, baseline, sizeof(baseline));
		return;
	}
	for (size_t i = 0; i < 6; i++) {
		masks[i] = d->caps.pin_valid_modes[i] & 0x1F;
		any |= masks[i];
	}
	if (any == 0) {
		if (d->caps.expansion_pin_count == 6) {
			memcpy(masks, fallback_six, sizeof(fallback_six));
		} else {
			for (size_t i = 0; i < 6; i++) {
				masks[i] = 0;
			}
		}
	}
}

static uint8_t pin_valid_modes_locked(const struct microsdexp_dev *d, uint8_t pin)
{
	uint8_t slot = pin_slot(pin);
	if (slot == 0xFF) {
		return 0;
	}
	uint8_t scheme;
	uint8_t masks[6];
	resolve_pin_metadata(d, &scheme, masks);
	return masks[slot];
}

static bool pin_mode_supported_locked(const struct microsdexp_dev *d, uint8_t pin,
				      uint8_t mode)
{
	if (mode > MICROSDEXP_PIN_MODE_ANALOG_INPUT) {
		return false;
	}
	return (pin_valid_modes_locked(d, pin) & (1U << mode)) != 0;
}

static const char *pin_name_for_slot_locked(const struct microsdexp_dev *d, uint8_t slot)
{
	static const char *const names[6] = {"PA5", "PA6", "PA7", "PA0", "PA1", "PA4"};
	(void)d;
	if (slot >= 6) {
		return "";
	}
	return names[slot];
}

const char *microsdexp_pin_name(struct microsdexp_dev *dev, uint8_t pin)
{
	if (dev == NULL) {
		return "";
	}
	uint8_t slot = pin_slot(pin);
	if (slot == 0xFF) {
		return "";
	}
	LOCK(dev);
	const char *name = pin_name_for_slot_locked(dev, slot);
	UNLOCK(dev);
	return name;
}

uint8_t microsdexp_pin_valid_modes(struct microsdexp_dev *dev, uint8_t pin)
{
	if (dev == NULL) {
		return 0;
	}
	LOCK(dev);
	uint8_t mask = pin_valid_modes_locked(dev, pin);
	UNLOCK(dev);
	return mask;
}

bool microsdexp_pin_mode_supported(struct microsdexp_dev *dev, uint8_t pin, uint8_t mode)
{
	if (dev == NULL) {
		return false;
	}
	LOCK(dev);
	bool ok = pin_mode_supported_locked(dev, pin, mode);
	UNLOCK(dev);
	return ok;
}

static bool read_op_done(struct microsdexp_dev *d, uint8_t *op_done)
{
	struct microsdexp_status st;
	for (int i = 0; i < 4; i++) {
		if (m_status(d, &st)) {
			*op_done = st.op_done;
			return true;
		}
		if (i < 3) {
			k_msleep(d->poll_ms);
		}
	}
	set_error(d, MICROSDEXP_NO_MODULE);
	return false;
}

static int wait_op_complete(struct microsdexp_dev *d, uint8_t done_before,
			    uint32_t timeout_ms, bool scale)
{
	uint32_t start = k_uptime_get_32();
	uint32_t limit = scale ? scale_timeout(d, timeout_ms) : timeout_ms;
	while ((k_uptime_get_32() - start) < limit) {
		struct microsdexp_status st;
		if (!m_status(d, &st)) {
			k_msleep(d->poll_ms);
			continue;
		}
		if (st.op_done != done_before &&
		    (st.state == MICROSDEXP_ST_TX_READY ||
		     st.state == MICROSDEXP_ST_COMPLETE ||
		     st.state == MICROSDEXP_ST_ERROR)) {
			set_error(d, MICROSDEXP_OK);
			return (int)st.error;
		}
		k_msleep(d->poll_ms);
	}
	set_error(d, MICROSDEXP_TIMEOUT);
	return -1;
}

static bool wait_committed(struct microsdexp_dev *d, uint32_t target, uint32_t timeout_ms)
{
	uint32_t start = k_uptime_get_32();
	uint32_t limit = scale_timeout(d, timeout_ms);
	while ((k_uptime_get_32() - start) < limit) {
		struct microsdexp_status st;
		if (m_status(d, &st)) {
			if (st.state == MICROSDEXP_ST_ERROR) {
				set_error(d, MICROSDEXP_CARD_ERR);
				return false;
			}
			if (st.result >= target) {
				return true;
			}
		}
		k_msleep(d->poll_ms);
	}
	set_error(d, MICROSDEXP_TIMEOUT);
	return false;
}

static bool barrier_close_flush(struct microsdexp_dev *d)
{
	uint8_t db = 0;
	if (!read_op_done(d, &db)) {
		return false;
	}
	if (send_cmd(d, CMD_CLOSE_FLUSH, NULL, 0) != 0) {
		return false;
	}
	return wait_op_complete(d, db, MICROSDEXP_OP_TIMEOUT_MS, true) == 0;
}

static bool valid_path(struct microsdexp_dev *d, const char *path)
{
	if (path == NULL || path[0] == '\0') {
		set_error(d, MICROSDEXP_INVALID);
		return false;
	}
	size_t n = 0;
	while (path[n] != '\0') {
		n++;
		if (n >= (size_t)MICROSDEXP_PATH_MAX) {
			set_error(d, MICROSDEXP_INVALID);
			return false;
		}
	}
	return true;
}

static bool submit_filename(struct microsdexp_dev *d, const char *path)
{
	if (!valid_path(d, path)) {
		return false;
	}
	uint8_t *s = d->scratch;
	s[0] = CMD_FILENAME;
	size_t i = 0;
	while (path[i] != '\0' && i + 1 < (size_t)MICROSDEXP_PATH_MAX &&
	       i + 2 < sizeof(d->scratch)) {
		s[1 + i] = (uint8_t)path[i];
		i++;
	}
	s[1 + i] = 0;
	int err = i2c_write_dt(&d->bus, s, i + 2);
	set_error(d, normalize_err(err));
	return err == 0;
}

static int legacy_op(struct microsdexp_dev *d, uint8_t cmd, const char *path,
		     uint32_t *result_out)
{
	uint8_t db = 0;
	if (result_out != NULL) {
		*result_out = 0;
	}
	if (d->async_pending) {
		set_error(d, MICROSDEXP_INVALID);
		return -2;
	}
	if (!read_op_done(d, &db)) {
		return 102;
	}
	if (!submit_filename(d, path)) {
		return 100;
	}
	if (send_cmd(d, cmd, NULL, 0) != 0) {
		return 101;
	}
	int err = wait_op_complete(d, db, MICROSDEXP_OP_TIMEOUT_MS, true);
	if (err < 0) {
		set_error(d, MICROSDEXP_TIMEOUT);
		return err;
	}
	if (result_out != NULL) {
		struct microsdexp_status st;
		if (m_status(d, &st)) {
			*result_out = st.result;
		}
	}
	set_error(d, err == 0 ? MICROSDEXP_OK
			      : (err == MICROSDEXP_ERR_OPEN ? MICROSDEXP_OPEN_FAIL
							   : MICROSDEXP_CARD_ERR));
	return err;
}

// False when the cached capability frame reports raw block mode (byte 21 != 0).
// File-tier calls then fail with WRONG_MODE before any bus traffic; builds
// without a capability frame keep their old behaviour.
static bool file_mode_allowed(struct microsdexp_dev *d)
{
	if (d->caps_ok && d->caps.current_storage_mode != 0) {
		set_error(d, MICROSDEXP_WRONG_MODE);
		return false;
	}
	return true;
}

static bool metadata_query_blocked(const struct microsdexp_dev *d)
{
	return d->file_open && !d->append_mode && !d->read_only &&
	       !(d->read_started && d->written == 0);
}

static bool housekeeping_allowed(struct microsdexp_dev *d)
{
	if (!file_mode_allowed(d)) {
		return false;
	}
	if (d->file_open || d->async_pending) {
		set_error(d, MICROSDEXP_INVALID);
		return false;
	}
	return true;
}

static size_t text_length(const char *s)
{
	size_t n = 0;
	if (s != NULL) {
		while (s[n] != '\0') {
			n++;
		}
	}
	return n;
}

// ---- Init -----------------------------------------------------------------

int microsdexp_init_with_speed(struct microsdexp_dev *dev, struct i2c_dt_spec bus,
			       uint32_t scl_hz)
{
	if (dev == NULL) {
		return -EINVAL;
	}
	memset(dev, 0, sizeof(*dev));
	dev->bus = bus;
	dev->scl_hz = scl_hz != 0 ? scl_hz : CONFIG_MICROSDEXP_I2C_FREQUENCY;
	dev->addr = bus.addr;
	dev->poll_ms = MICROSDEXP_POLL_MS;
	dev->flow_poll_ms = MICROSDEXP_FLOW_POLL_MS;
	dev->read_chunk = MICROSDEXP_READ_CHUNK;
	if (dev->read_chunk > MICROSDEXP_READ_CHUNK_MAX) {
		dev->read_chunk = MICROSDEXP_READ_CHUNK_MAX;
	}
	for (size_t i = 0; i < 8; i++) {
		dev->pin_last_mode[i] = MICROSDEXP_PIN_MODE_INVALID;
	}
#if MICROSDEXP_TS
	k_mutex_init(&dev->mtx);
#endif
	if (!device_is_ready(dev->bus.bus)) {
		set_error(dev, MICROSDEXP_NO_MODULE);
		return -ENODEV;
	}

	struct microsdexp_status st;
	if (!m_status(dev, &st) || st.state == MICROSDEXP_ST_ERROR) {
		/*
		 * h3: a host that vanished mid-transaction leaves the module
		 * latched in ST_ERROR with its slave mid-frame, so the first
		 * probe fails. Send the same clearing op the other ports use,
		 * let the bus settle and retry once - two attempts total, so
		 * init stays bounded when the board is genuinely absent.
		 */
		(void)send_cmd(dev, CMD_CLOSE_FLUSH, NULL, 0);
		k_msleep(20);
		if (!m_status(dev, &st)) {
			set_error(dev, MICROSDEXP_NO_MODULE);
			return -ENODEV;
		}
	}
	uint8_t saved = dev->last_error;
	dev->caps_ok = read_caps_raw(dev, &dev->caps);
	dev->last_error = saved;
	dev->ready = true;
	set_error(dev, MICROSDEXP_OK);
	LOG_INF("module ready at 0x%02X", dev->addr);
	return 0;
}

int microsdexp_init(struct microsdexp_dev *dev, struct i2c_dt_spec bus)
{
	return microsdexp_init_with_speed(dev, bus, CONFIG_MICROSDEXP_I2C_FREQUENCY);
}

int microsdexp_init_bus(struct microsdexp_dev *dev, const struct device *bus,
			uint8_t addr, uint32_t scl_hz)
{
	if (dev == NULL || bus == NULL) {
		return -EINVAL;
	}
	struct i2c_dt_spec spec = {.bus = bus, .addr = addr};
	return microsdexp_init_with_speed(dev, spec, scl_hz);
}

bool microsdexp_is_ready(struct microsdexp_dev *dev)
{
	return dev != NULL && dev->ready && device_is_ready(dev->bus.bus);
}

uint8_t microsdexp_address(struct microsdexp_dev *dev)
{
	return dev != NULL ? dev->addr : 0;
}

void microsdexp_set_poll_interval(struct microsdexp_dev *dev, uint16_t ms)
{
	if (dev != NULL) {
		dev->poll_ms = ms;
	}
}

void microsdexp_set_read_chunk(struct microsdexp_dev *dev, size_t bytes)
{
	if (dev == NULL) {
		return;
	}
	if (bytes == 0) {
		bytes = 1;
	}
	if (bytes > MICROSDEXP_READ_CHUNK_MAX) {
		bytes = MICROSDEXP_READ_CHUNK_MAX;
	}
	dev->read_chunk = bytes;
}

size_t microsdexp_read_chunk(struct microsdexp_dev *dev)
{
	return dev != NULL ? dev->read_chunk : 0;
}

void microsdexp_recover_bus(struct microsdexp_dev *dev)
{
	if (dev == NULL) {
		return;
	}
	LOCK(dev);
	uint8_t zero = 0;
	for (int i = 0; i < 9; i++) {
		(void)i2c_write(dev->bus.bus, &zero, 0, 0);
	}
	UNLOCK(dev);
}

enum microsdexp_error microsdexp_last_error(struct microsdexp_dev *dev)
{
	return dev != NULL ? (enum microsdexp_error)dev->last_error : MICROSDEXP_NO_MODULE;
}

enum microsdexp_error microsdexp_sticky_error(struct microsdexp_dev *dev)
{
	return dev != NULL ? (enum microsdexp_error)dev->sticky_error : MICROSDEXP_NO_MODULE;
}

bool microsdexp_last_call_ok(struct microsdexp_dev *dev)
{
	return dev != NULL && dev->last_error == MICROSDEXP_OK;
}

void microsdexp_clear_error(struct microsdexp_dev *dev)
{
	if (dev != NULL) {
		dev->last_error = MICROSDEXP_OK;
		dev->sticky_error = MICROSDEXP_OK;
	}
}

bool microsdexp_file_open(struct microsdexp_dev *dev)
{
	return dev != NULL && dev->file_open;
}

// ---- Queries --------------------------------------------------------------

bool microsdexp_status(struct microsdexp_dev *dev, struct microsdexp_status *out)
{
	LOCK(dev);
	bool ok = m_status(dev, out);
	UNLOCK(dev);
	return ok;
}

bool microsdexp_capabilities(struct microsdexp_dev *dev, struct microsdexp_caps *out)
{
	LOCK(dev);
	bool ok;
	if (!dev->caps_ok && !read_caps_raw(dev, &dev->caps)) {
		ok = false;
	} else {
		dev->caps_ok = true;
		if (out != NULL) {
			*out = dev->caps;
		}
		ok = true;
	}
	UNLOCK(dev);
	return ok;
}

bool microsdexp_supports(struct microsdexp_dev *dev, uint32_t feature_bit)
{
	LOCK(dev);
	bool ok = dev->caps_ok &&
		  ((feature_bit < 0x10000UL)
			   ? ((dev->caps.features_a & feature_bit) != 0)
			   : ((dev->caps.features_b & (feature_bit >> 16)) != 0));
	UNLOCK(dev);
	return ok;
}

bool microsdexp_supports_a(struct microsdexp_dev *dev, uint32_t a_bit)
{
	LOCK(dev);
	bool ok = dev->caps_ok && ((dev->caps.features_a & a_bit) != 0);
	UNLOCK(dev);
	return ok;
}

bool microsdexp_supports_b(struct microsdexp_dev *dev, uint32_t b_bit)
{
	LOCK(dev);
	bool ok = dev->caps_ok && (b_bit < 0x10000UL) &&
		  ((dev->caps.features_b & b_bit) != 0);
	UNLOCK(dev);
	return ok;
}

bool microsdexp_card_present(struct microsdexp_dev *dev)
{
	LOCK(dev);
	bool inserted = false;
	// On modules without a hardware detect pin, a mounted card implies
	// insertion; query CARD_INFO directly instead of the detect command.
	if (dev->caps_ok && dev->caps.card_detect_present == 0) {
		inserted = read_bytes(dev, CMD_CARD_INFO, dev->scratch, CARD_INFO_BYTES) &&
			   dev->scratch[0] != 0;
		set_error(dev, inserted ? MICROSDEXP_OK : MICROSDEXP_NO_CARD);
		UNLOCK(dev);
		return inserted;
	}
	uint8_t present = 0;
	bool ok = read_bytes(dev, CMD_CARD_PRESENT, &present, 1);
	if (ok) {
		inserted = present != 0;
		set_error(dev, inserted ? MICROSDEXP_OK : MICROSDEXP_NO_CARD);
	} else {
		inserted = read_bytes(dev, CMD_CARD_INFO, dev->scratch, CARD_INFO_BYTES) &&
			   dev->scratch[0] != 0;
		set_error(dev, inserted ? MICROSDEXP_OK : MICROSDEXP_NO_CARD);
	}
	UNLOCK(dev);
	return inserted;
}

bool microsdexp_card_info(struct microsdexp_dev *dev, struct microsdexp_card_info *out)
{
	LOCK(dev);
	bool ok = false;
	if (out != NULL && read_bytes(dev, CMD_CARD_INFO, dev->scratch, CARD_INFO_BYTES)) {
		uint8_t *s = dev->scratch;
		out->mounted = s[0];
		out->fat_type = s[1];
		out->card_type = s[2];
		out->reserved = s[3];
		out->sector_count = (uint32_t)s[4] | ((uint32_t)s[5] << 8) |
				    ((uint32_t)s[6] << 16) | ((uint32_t)s[7] << 24);
		out->free_clusters = (uint32_t)s[8] | ((uint32_t)s[9] << 8) |
				     ((uint32_t)s[10] << 16) | ((uint32_t)s[11] << 24);
		out->err_code = (uint16_t)s[12] | ((uint16_t)s[13] << 8);
		out->err_data = (uint16_t)s[14] | ((uint16_t)s[15] << 8);
		out->cluster_count = (uint32_t)s[16] | ((uint32_t)s[17] << 8) |
				     ((uint32_t)s[18] << 16) | ((uint32_t)s[19] << 24);
		out->sck_hz = (uint32_t)s[20] | ((uint32_t)s[21] << 8) |
			      ((uint32_t)s[22] << 16) | ((uint32_t)s[23] << 24);
		ok = true;
	} else if (out == NULL) {
		set_error(dev, MICROSDEXP_INVALID);
	}
	UNLOCK(dev);
	return ok;
}

bool microsdexp_volume_name(struct microsdexp_dev *dev, char *buf, size_t len)
{
	LOCK(dev);
	bool ok = false;
	if (buf == NULL || len == 0) {
		set_error(dev, MICROSDEXP_INVALID);
		UNLOCK(dev);
		return false;
	}
	buf[0] = '\0';
	uint8_t raw[16];
	if (read_bytes(dev, CMD_VOLUME_NAME, raw, sizeof(raw))) {
		size_t n = 0;
		while (n < sizeof(raw) && raw[n] != 0) {
			n++;
		}
		if (n > len - 1) {
			n = len - 1;
		}
		for (size_t i = 0; i < n; i++) {
			buf[i] = (char)raw[i];
		}
		buf[n] = '\0';
		ok = true;
	}
	UNLOCK(dev);
	return ok;
}

static uint8_t firmware_banner_unlocked(struct microsdexp_dev *d, char *buf, uint8_t len)
{
	if (buf == NULL || len < 2) {
		set_error(d, MICROSDEXP_INVALID);
		return 0;
	}
	size_t want = (size_t)len - 1;
	if (want > MICROSDEXP_VERSION_BANNER_BYTES) {
		want = MICROSDEXP_VERSION_BANNER_BYTES;
	}
	if (!read_bytes(d, CMD_VERSION, (uint8_t *)buf, want)) {
		buf[0] = '\0';
		return 0;
	}
	size_t n = 0;
	while (n < want && buf[n] != '\0') {
		n++;
	}
	buf[n] = '\0';
	set_error(d, MICROSDEXP_OK);
	return (uint8_t)n;
}

uint8_t microsdexp_firmware_banner(struct microsdexp_dev *dev, char *buf, uint8_t len)
{
	LOCK(dev);
	uint8_t n = firmware_banner_unlocked(dev, buf, len);
	UNLOCK(dev);
	return n;
}

uint8_t microsdexp_version(struct microsdexp_dev *dev, char *buf, uint8_t len)
{
	LOCK(dev);
	char banner[MICROSDEXP_VERSION_BANNER_BYTES];
	uint8_t n = firmware_banner_unlocked(dev, banner, sizeof(banner));
	if (n == 0 || buf == NULL || len < 2 || (size_t)n + 1 > (size_t)len) {
		buf[0] = '\0';
		set_error(dev, MICROSDEXP_INVALID);
		UNLOCK(dev);
		return 0;
	}
	memcpy(buf, banner, (size_t)n + 1);
	set_error(dev, MICROSDEXP_OK);
	UNLOCK(dev);
	return n;
}

uint32_t microsdexp_module_clock_hz(struct microsdexp_dev *dev)
{
	LOCK(dev);
	uint32_t hz = 0;
	if (read_bytes(dev, CMD_MODULE_CLOCK, dev->scratch, 4)) {
		uint8_t *s = dev->scratch;
		hz = (uint32_t)s[0] | ((uint32_t)s[1] << 8) |
		     ((uint32_t)s[2] << 16) | ((uint32_t)s[3] << 24);
	}
	UNLOCK(dev);
	return hz;
}

uint16_t microsdexp_temperature_k(struct microsdexp_dev *dev)
{
	LOCK(dev);
	uint16_t k = 0xFFFF;
	if (read_bytes(dev, CMD_TEMP_READ, dev->scratch, 2)) {
		k = (uint16_t)dev->scratch[0] | ((uint16_t)dev->scratch[1] << 8);
	}
	UNLOCK(dev);
	return k;
}

uint16_t microsdexp_adc_pin(struct microsdexp_dev *dev, uint8_t pin)
{
	LOCK(dev);
	if (!pin_mode_supported_locked(dev, pin, MICROSDEXP_PIN_MODE_ANALOG_INPUT)) {
		set_error(dev, MICROSDEXP_INVALID);
		UNLOCK(dev);
		return 0xFFFF;
	}
	uint8_t cmd;
	switch (pin) {
	case MICROSDEXP_PIN_PA5: cmd = CMD_ADC_READ_PA5; break;
	case MICROSDEXP_PIN_PA4: cmd = CMD_ADC_READ_PA4; break;
	default:
		set_error(dev, MICROSDEXP_INVALID);
		UNLOCK(dev);
		return 0xFFFF;
	}
	uint16_t value = 0xFFFF;
	if (read_bytes(dev, cmd, dev->scratch, 2) &&
	    !(dev->scratch[0] == 0xFF && dev->scratch[1] == 0xFF)) {
		value = (uint16_t)dev->scratch[0] | ((uint16_t)dev->scratch[1] << 8);
		set_error(dev, MICROSDEXP_OK);
	}
	UNLOCK(dev);
	return value;
}

uint16_t microsdexp_adc_pa5(struct microsdexp_dev *dev)
{
	return microsdexp_adc_pin(dev, MICROSDEXP_PIN_PA5);
}

uint32_t microsdexp_committed_bytes(struct microsdexp_dev *dev)
{
	LOCK(dev);
	struct microsdexp_status st;
	uint32_t result = m_status(dev, &st) ? st.result : 0;
	UNLOCK(dev);
	return result;
}

int microsdexp_wait_for_op(struct microsdexp_dev *dev, uint8_t done_before,
			   uint32_t timeout_ms, bool scale)
{
	LOCK(dev);
	int r = wait_op_complete(dev, done_before, timeout_ms, scale);
	UNLOCK(dev);
	return r;
}

bool microsdexp_wait_for_committed(struct microsdexp_dev *dev, uint32_t target,
				   uint32_t timeout_ms)
{
	LOCK(dev);
	bool ok = wait_committed(dev, target, timeout_ms);
	UNLOCK(dev);
	return ok;
}

// ---- Synchronous file core ------------------------------------------------

static bool open_with_cmd(struct microsdexp_dev *d, uint8_t cmd, const char *path,
			  bool read_only)
{
	if (!file_mode_allowed(d)) {
		return false;
	}
	if (d->async_pending) {
		set_error(d, MICROSDEXP_INVALID);
		return false;
	}
	if (!valid_path(d, path)) {
		return false;
	}
	d->append_mode = false;
	d->read_only = false;
	d->read_write = false;
	for (int attempt = 0; attempt < 6; attempt++) {
		(void)barrier_close_flush(d);
		uint8_t db = 0;
		if (!read_op_done(d, &db)) {
			return false;
		}
		uint8_t *s = d->scratch;
		s[0] = cmd;
		size_t i = 0;
		while (path[i] != '\0' && i + 1 < (size_t)MICROSDEXP_PATH_MAX &&
		       i + 2 < sizeof(d->scratch)) {
			s[1 + i] = (uint8_t)path[i];
			i++;
		}
		s[1 + i] = 0;
		d->last_active_ms = k_uptime_get_32();
		int err = i2c_write_dt(&d->bus, s, i + 2);
		set_error(d, normalize_err(err));
		if (err != 0) {
			d->file_open = false;
			k_msleep(200);
			continue;
		}
		int op_err = wait_op_complete(d, db, MICROSDEXP_OP_TIMEOUT_MS, true);
		if (op_err == 0) {
			/* The stream primes on the first read (lazy prime), so a seek
			 * can be issued between open and read. OPEN_WRITE and OPEN_READ
			 * reset the module cursor to 0; OPEN_RDWR may restore the saved
			 * same-path cursor, so its cache starts invalid.
			 */
			struct microsdexp_status st;
			if (m_status(d, &st)) {
				d->base_written = st.result;
			}
			d->written = 0;
			d->file_open = true;
			d->read_started = false;
			d->read_only = read_only;
			d->read_write = (cmd == CMD_OPEN_RDWR);
			d->cursor_valid = (cmd != CMD_OPEN_RDWR);
			d->cursor = 0;
			d->cursor_ms = k_uptime_get_32();
			set_error(d, MICROSDEXP_OK);
			return true;
		}
		set_error(d, op_err == -1 ? MICROSDEXP_TIMEOUT : op_error_to_local(op_err));
		k_msleep(200);
	}
	d->file_open = false;
	d->read_only = false;
	d->read_write = false;
	return false;
}

static bool m_open_write(struct microsdexp_dev *d, const char *path)
{
	return open_with_cmd(d, CMD_OPEN_WRITE, path, false);
}

static bool m_open_read(struct microsdexp_dev *d, const char *path)
{
	return open_with_cmd(d, CMD_OPEN_READ, path, true);
}

static bool m_open_read_write(struct microsdexp_dev *d, const char *path)
{
	if (!file_mode_allowed(d)) {
		return false;
	}
	if (d->async_pending || !valid_path(d, path)) {
		set_error(d, MICROSDEXP_INVALID);
		return false;
	}
	if (d->caps_ok && !(d->caps.features_a & MICROSDEXP_CAP_SEEK)) {
		set_error(d, MICROSDEXP_UNSUPPORTED);
		return false;
	}
	return open_with_cmd(d, CMD_OPEN_RDWR, path, false);
}

static bool m_open_append(struct microsdexp_dev *d, const char *path)
{
	if (!file_mode_allowed(d)) {
		return false;
	}
	if (d->async_pending) {
		set_error(d, MICROSDEXP_INVALID);
		return false;
	}
	if (!valid_path(d, path)) {
		return false;
	}
	size_t i = 0;
	while (path[i] != '\0' && i + 1 < sizeof(d->append_path)) {
		d->append_path[i] = path[i];
		i++;
	}
	d->append_path[i] = '\0';
	d->append_mode = true;
	d->file_open = true;
	d->read_started = false;
	d->read_only = false;
	d->read_write = false;
	d->cursor_valid = false;
	d->written = 0;
	set_error(d, MICROSDEXP_OK);
	return true;
}

static bool append_chunk(struct microsdexp_dev *d, const uint8_t *data, size_t len)
{
	uint8_t db = 0;
	if (!read_op_done(d, &db) || !submit_filename(d, d->append_path)) {
		return false;
	}
	if (send_cmd(d, CMD_APPEND_FILE, data, len) != 0) {
		return false;
	}
	int err = wait_op_complete(d, db, MICROSDEXP_OP_TIMEOUT_MS, true);
	if (err != 0) {
		set_error(d, err == -1 ? MICROSDEXP_TIMEOUT : MICROSDEXP_CARD_ERR);
		return false;
	}
	set_error(d, MICROSDEXP_OK);
	return true;
}

static bool push_write_block(struct microsdexp_dev *d, const uint8_t *data, size_t len)
{
	uint16_t attempts = (d->scl_hz != 0 && d->scl_hz < 50000UL)
				    ? MAX_ATTEMPTS_SLOW : MAX_ATTEMPTS_FAST;
	for (uint16_t i = 0; i < attempts; i++) {
		struct microsdexp_status st;
		if (!m_status(d, &st)) {
			k_msleep(d->flow_poll_ms);
			continue;
		}
		if (st.state == MICROSDEXP_ST_ERROR) {
			set_error(d, MICROSDEXP_CARD_ERR);
			return false;
		}
		if (st.rx_free < (uint16_t)len) {
			k_msleep(d->flow_poll_ms);
			continue;
		}
		if (send_cmd(d, CMD_WRITE, data, len) == 0) {
			return true;
		}
		k_msleep(1);
	}
	set_error(d, MICROSDEXP_TIMEOUT);
	return false;
}

static size_t m_write(struct microsdexp_dev *d, const uint8_t *buf, size_t len)
{
	if (len == 0) {
		set_error(d, MICROSDEXP_OK);
		return 0;
	}
	if (d->async_pending) {
		set_error(d, MICROSDEXP_INVALID);
		return 0;
	}
	if (buf == NULL || !d->file_open) {
		set_error(d, MICROSDEXP_NO_FILE);
		return 0;
	}
	if (d->read_only || d->read_started) {
		set_error(d, MICROSDEXP_INVALID);
		return 0;
	}
	size_t off = 0;
	while (off < len) {
		size_t chunk = (len - off) > MICROSDEXP_WRITE_CHUNK
				       ? MICROSDEXP_WRITE_CHUNK : (len - off);
		bool ok = d->append_mode ? append_chunk(d, buf + off, chunk)
					 : push_write_block(d, buf + off, chunk);
		if (!ok) {
			d->written += (uint32_t)off;
			if (d->cursor_valid) {
				d->cursor += off;
				d->cursor_ms = k_uptime_get_32();
			}
			return off;
		}
		off += chunk;
	}
	d->written += (uint32_t)off;
	if (d->cursor_valid) {
		d->cursor += off;
		d->cursor_ms = k_uptime_get_32();
	}
	set_error(d, MICROSDEXP_OK);
	return off;
}

static size_t m_read(struct microsdexp_dev *d, uint8_t *buf, size_t len)
{
	if (len == 0) {
		set_error(d, MICROSDEXP_OK);
		return 0;
	}
	if (d->async_pending) {
		set_error(d, MICROSDEXP_INVALID);
		return 0;
	}
	if (!d->file_open) {
		set_error(d, MICROSDEXP_NO_FILE);
		return 0;
	}
	if (buf == NULL || d->append_mode || (!d->read_only && !d->read_write)) {
		set_error(d, MICROSDEXP_INVALID);
		return 0;
	}
	if (!d->read_started) {
		/* Lazy prime: send the first READ now so open_read()/
		 * open_read_write() can be followed by seek().
		 */
		uint8_t rcmd = CMD_READ;
		d->last_active_ms = k_uptime_get_32();
		int rerr = i2c_write_dt(&d->bus, &rcmd, 1);
		if (rerr != 0) {
			uint8_t flush = CMD_CLOSE_FLUSH;
			(void)i2c_write_dt(&d->bus, &flush, 1);
			d->file_open = false;
			d->read_started = false;
			d->read_only = false;
			d->read_write = false;
			set_error(d, MICROSDEXP_NO_FILE);
			return 0;
		}
		d->read_started = true;
	}
	d->cursor_valid = false; /* read prefetch moves the module cursor */
	size_t got = 0;
	uint32_t start = k_uptime_get_32();
	uint32_t limit = scale_timeout(d, MICROSDEXP_COMMIT_TIMEOUT_MS);
	while (got < len) {
		if ((k_uptime_get_32() - start) >= limit) {
			set_error(d, MICROSDEXP_TIMEOUT);
			return got;
		}
		struct microsdexp_status st;
		if (!m_status(d, &st)) {
			k_msleep(d->poll_ms);
			continue;
		}
		if (st.state == MICROSDEXP_ST_ERROR) {
			set_error(d, MICROSDEXP_CARD_ERR);
			return got;
		}
		if (st.tx_avail > 0) {
			size_t want = st.tx_avail;
			if (want > len - got) {
				want = len - got;
			}
			if (want > d->read_chunk) {
				want = d->read_chunk;
			}
			if (want == 0) {
				continue;
			}
			uint8_t cmd = CMD_READ;
			int err = i2c_write_read_dt(&d->bus, &cmd, 1,
						    buf + got, want);
			if (err != 0) {
				set_error(d, normalize_err(err));
				return got;
			}
			got += want;
			continue;
		}
		if (st.state == MICROSDEXP_ST_COMPLETE) {
			break;
		}
		k_msleep(d->poll_ms);
	}
	set_error(d, MICROSDEXP_OK);
	return got;
}

static bool m_sync(struct microsdexp_dev *d)
{
	if (d->async_pending) {
		set_error(d, MICROSDEXP_INVALID);
		return false;
	}
	if (!d->file_open || d->append_mode || d->read_only) {
		return true;
	}
	if (d->read_started && d->written == 0) {
		return true;
	}
	if (d->written == 0 && d->last_error != MICROSDEXP_OK) {
		return true;
	}
	uint32_t target = d->base_written + d->written;
	bool ok = wait_committed(d, target, MICROSDEXP_COMMIT_TIMEOUT_MS);
	if (ok) {
		set_error(d, MICROSDEXP_OK);
	} else if (d->last_error == MICROSDEXP_OK) {
		set_error(d, MICROSDEXP_TIMEOUT);
	}
	return ok;
}

static bool m_close(struct microsdexp_dev *d)
{
	if (d->async_pending) {
		set_error(d, MICROSDEXP_INVALID);
		return false;
	}
	if (!d->file_open) {
		return true;
	}
	if (d->append_mode) {
		d->file_open = false;
		d->append_mode = false;
		d->read_started = false;
		d->read_only = false;
		d->read_write = false;
		set_error(d, MICROSDEXP_OK);
		return true;
	}
	bool ok = m_sync(d);
	uint8_t db = 0;
	if (!read_op_done(d, &db)) {
		d->file_open = false;
		d->read_started = false;
		d->read_only = false;
		d->read_write = false;
		return false;
	}
	if (send_cmd(d, CMD_CLOSE_FLUSH, NULL, 0) != 0) {
		set_error(d, MICROSDEXP_CARD_ERR);
		d->file_open = false;
		d->read_started = false;
		d->read_only = false;
		d->read_write = false;
		return false;
	}
	int cw = wait_op_complete(d, db, MICROSDEXP_OP_TIMEOUT_MS, true);
	d->file_open = false;
	d->read_started = false;
	d->read_only = false;
	d->read_write = false;
	if (cw != 0) {
		set_error(d, cw == -1 ? MICROSDEXP_TIMEOUT : MICROSDEXP_CARD_ERR);
		return false;
	}
	set_error(d, ok ? MICROSDEXP_OK : MICROSDEXP_TIMEOUT);
	return ok;
}

static bool m_write_file(struct microsdexp_dev *d, const char *path,
			 const uint8_t *data, size_t len)
{
	if (path == NULL || data == NULL) {
		set_error(d, MICROSDEXP_INVALID);
		return false;
	}
	if (!m_open_write(d, path)) {
		return false;
	}
	if (len != 0 && m_write(d, data, len) != len) {
		(void)m_close(d);
		return false;
	}
	return m_close(d);
}

static bool m_append_file(struct microsdexp_dev *d, const char *path,
			  const uint8_t *data, size_t len)
{
	if (path == NULL || data == NULL) {
		set_error(d, MICROSDEXP_INVALID);
		return false;
	}
	if (!m_open_append(d, path)) {
		return false;
	}
	if (len != 0 && m_write(d, data, len) != len) {
		(void)m_close(d);
		return false;
	}
	return m_close(d);
}

bool microsdexp_open_write(struct microsdexp_dev *d, const char *path)
{
	LOCK(d);
	bool ok = m_open_write(d, path);
	UNLOCK(d);
	return ok;
}

bool microsdexp_open_read(struct microsdexp_dev *d, const char *path)
{
	LOCK(d);
	bool ok = m_open_read(d, path);
	UNLOCK(d);
	return ok;
}

bool microsdexp_open_append(struct microsdexp_dev *d, const char *path)
{
	LOCK(d);
	bool ok = m_open_append(d, path);
	UNLOCK(d);
	return ok;
}

size_t microsdexp_write(struct microsdexp_dev *d, const uint8_t *buf, size_t len)
{
	LOCK(d);
	size_t n = m_write(d, buf, len);
	UNLOCK(d);
	return n;
}

size_t microsdexp_read(struct microsdexp_dev *d, uint8_t *buf, size_t len)
{
	LOCK(d);
	size_t n = m_read(d, buf, len);
	UNLOCK(d);
	return n;
}

bool microsdexp_sync(struct microsdexp_dev *d)
{
	LOCK(d);
	bool ok = m_sync(d);
	UNLOCK(d);
	return ok;
}

bool microsdexp_close(struct microsdexp_dev *d)
{
	LOCK(d);
	bool ok = m_close(d);
	UNLOCK(d);
	return ok;
}

bool microsdexp_open_read_write(struct microsdexp_dev *d, const char *path)
{
	LOCK(d);
	bool ok = m_open_read_write(d, path);
	UNLOCK(d);
	return ok;
}

bool microsdexp_seek(struct microsdexp_dev *d, uint64_t offset, uint8_t origin)
{
	LOCK(d);
	bool ok = false;
	if (!file_mode_allowed(d)) {
		UNLOCK(d);
		return false;
	}
	if (d->async_pending || origin != MICROSDEXP_SEEK_ORIGIN_START) {
		set_error(d, MICROSDEXP_INVALID);
		UNLOCK(d);
		return false;
	}
	if (!d->file_open) {
		set_error(d, MICROSDEXP_NO_FILE);
		UNLOCK(d);
		return false;
	}
	if (d->append_mode) {
		set_error(d, MICROSDEXP_INVALID);
		UNLOCK(d);
		return false;
	}
	if (d->caps_ok && !(d->caps.features_a & MICROSDEXP_CAP_SEEK)) {
		set_error(d, MICROSDEXP_UNSUPPORTED);
		UNLOCK(d);
		return false;
	}
	uint8_t db = 0;
	if (!read_op_done(d, &db)) {
		UNLOCK(d);
		return false;
	}
	uint8_t payload[9];
	for (int i = 0; i < 8; i++) {
		payload[i] = (uint8_t)(offset >> (8 * i));
	}
	payload[8] = origin;
	if (send_cmd(d, CMD_SEEK, payload, sizeof(payload)) != 0) {
		UNLOCK(d);
		return false;
	}
	int op_err = wait_op_complete(d, db, MICROSDEXP_OP_TIMEOUT_MS, true);
	if (op_err == 0) {
		d->read_started = false;
		d->cursor_valid = true;
		d->cursor = offset;
		d->cursor_ms = k_uptime_get_32();
		set_error(d, MICROSDEXP_OK);
		ok = true;
	} else if (op_err > 0) {
		set_error(d, op_error_to_local(op_err));
	}
	UNLOCK(d);
	return ok;
}

static bool tell_locked(struct microsdexp_dev *d, uint64_t *cursor)
{
	if (cursor == NULL) {
		set_error(d, MICROSDEXP_INVALID);
		return false;
	}
	if (!file_mode_allowed(d)) {
		return false;
	}
	if (d->caps_ok && !(d->caps.features_a & MICROSDEXP_CAP_TELL)) {
		set_error(d, MICROSDEXP_UNSUPPORTED);
		return false;
	}
	uint8_t raw[8];
	if (!read_bytes(d, CMD_TELL, raw, sizeof(raw))) {
		return false;
	}
	uint64_t v = 0;
	for (int i = 0; i < 8; i++) {
		v |= (uint64_t)raw[i] << (8 * i);
	}
	*cursor = v;
	d->cursor = v;
	d->cursor_valid = true;
	d->cursor_ms = k_uptime_get_32();
	set_error(d, MICROSDEXP_OK);
	return true;
}

bool microsdexp_tell(struct microsdexp_dev *d, uint64_t *cursor)
{
	LOCK(d);
	bool ok = tell_locked(d, cursor);
	UNLOCK(d);
	return ok;
}

uint64_t microsdexp_position(struct microsdexp_dev *d)
{
	LOCK(d);
	uint64_t pos = 0;
	if (!file_mode_allowed(d)) {
		UNLOCK(d);
		return 0;
	}
	if (d->cursor_valid &&
	    (k_uptime_get_32() - d->cursor_ms) <= 5000UL) {
		pos = d->cursor;
		UNLOCK(d);
		return pos;
	}
	uint64_t v = 0;
	if (tell_locked(d, &v)) {
		pos = v;
	} else if (d->cursor_valid) {
		pos = d->cursor;
	}
	UNLOCK(d);
	return pos;
}

bool microsdexp_write_text(struct microsdexp_dev *d, const char *path, const char *text)
{
	LOCK(d);
	bool ok;
	if (text == NULL) {
		set_error(d, MICROSDEXP_INVALID);
		ok = false;
	} else {
		ok = m_write_file(d, path, (const uint8_t *)text, text_length(text));
	}
	UNLOCK(d);
	return ok;
}

bool microsdexp_write_file(struct microsdexp_dev *d, const char *path,
			   const uint8_t *data, size_t len)
{
	LOCK(d);
	bool ok = m_write_file(d, path, data, len);
	UNLOCK(d);
	return ok;
}

bool microsdexp_append_text(struct microsdexp_dev *d, const char *path, const char *text)
{
	LOCK(d);
	bool ok;
	if (text == NULL) {
		set_error(d, MICROSDEXP_INVALID);
		ok = false;
	} else {
		ok = m_append_file(d, path, (const uint8_t *)text, text_length(text));
	}
	UNLOCK(d);
	return ok;
}

bool microsdexp_append_file(struct microsdexp_dev *d, const char *path,
			    const uint8_t *data, size_t len)
{
	LOCK(d);
	bool ok = m_append_file(d, path, data, len);
	UNLOCK(d);
	return ok;
}

struct microsdexp_file *microsdexp_open_file(struct microsdexp_dev *d,
					      const char *path, const char *mode)
{
	LOCK(d);
	struct microsdexp_file *f = NULL;
	if (d == NULL || path == NULL || mode == NULL) {
		UNLOCK(d);
		return NULL;
	}
	bool ok = false;
	uint8_t mcode = 0;
	switch (mode[0]) {
	case 'r': case 'R': ok = m_open_read(d, path); mcode = 0; break;
	case 'w': case 'W': ok = m_open_write(d, path); mcode = 1; break;
	case 'a': case 'A': ok = m_open_append(d, path); mcode = 2; break;
	default: break;
	}
	if (ok) {
		f = &d->active_file;
		f->open = 1;
		f->error = 0;
		f->mode = mcode;
		f->dev = d;
	}
	UNLOCK(d);
	return f;
}

size_t microsdexp_file_write(struct microsdexp_file *f, const uint8_t *buf, size_t len)
{
	if (f == NULL || !f->open || f->dev == NULL) {
		return 0;
	}
	LOCK(f->dev);
	size_t n = m_write(f->dev, buf, len);
	f->error = (uint8_t)(n == len ? MICROSDEXP_OK : f->dev->last_error);
	UNLOCK(f->dev);
	return n;
}

size_t microsdexp_file_read(struct microsdexp_file *f, uint8_t *buf, size_t len)
{
	if (f == NULL || !f->open || f->dev == NULL) {
		return 0;
	}
	LOCK(f->dev);
	size_t n = m_read(f->dev, buf, len);
	f->error = (uint8_t)f->dev->last_error;
	UNLOCK(f->dev);
	return n;
}

bool microsdexp_file_sync(struct microsdexp_file *f)
{
	if (f == NULL || !f->open || f->dev == NULL) {
		return false;
	}
	LOCK(f->dev);
	bool ok = m_sync(f->dev);
	UNLOCK(f->dev);
	return ok;
}

bool microsdexp_file_close(struct microsdexp_file *f)
{
	if (f == NULL || !f->open || f->dev == NULL) {
		return false;
	}
	LOCK(f->dev);
	bool ok = m_close(f->dev);
	f->open = 0;
	UNLOCK(f->dev);
	return ok;
}

// ---- Directory and queries ------------------------------------------------

bool microsdexp_mkdir(struct microsdexp_dev *d, const char *path)
{
	LOCK(d);
	bool ok = housekeeping_allowed(d) && valid_path(d, path) &&
		  legacy_op(d, CMD_MAKE_DIR, path, NULL) == 0;
	UNLOCK(d);
	return ok;
}

bool microsdexp_rmdir(struct microsdexp_dev *d, const char *path)
{
	LOCK(d);
	bool ok = housekeeping_allowed(d) && valid_path(d, path) &&
		  legacy_op(d, CMD_REMOVE_DIR, path, NULL) == 0;
	UNLOCK(d);
	return ok;
}

bool microsdexp_remove(struct microsdexp_dev *d, const char *path)
{
	LOCK(d);
	bool ok = housekeeping_allowed(d) && valid_path(d, path) &&
		  legacy_op(d, CMD_REMOVE_FILE, path, NULL) == 0;
	UNLOCK(d);
	return ok;
}

bool microsdexp_exists(struct microsdexp_dev *d, const char *path, bool *out)
{
	LOCK(d);
	if (out != NULL) {
		*out = false;
	}
	if (metadata_query_blocked(d)) {
		set_error(d, MICROSDEXP_INVALID);
		UNLOCK(d);
		return false;
	}
	if (!file_mode_allowed(d)) {
		UNLOCK(d);
		return false;
	}
	uint32_t res = 0;
	bool ok = legacy_op(d, CMD_FILE_EXISTS, path, &res) == 0;
	if (ok && out != NULL) {
		*out = res == 1;
	}
	UNLOCK(d);
	return ok;
}

bool microsdexp_is_directory(struct microsdexp_dev *d, const char *path, bool *out)
{
	LOCK(d);
	if (out != NULL) {
		*out = false;
	}
	if (metadata_query_blocked(d)) {
		set_error(d, MICROSDEXP_INVALID);
		UNLOCK(d);
		return false;
	}
	if (!file_mode_allowed(d)) {
		UNLOCK(d);
		return false;
	}
	uint32_t res = 0;
	bool ok = legacy_op(d, CMD_IS_DIRECTORY, path, &res) == 0;
	if (ok && out != NULL) {
		*out = res == 1;
	}
	UNLOCK(d);
	return ok;
}

bool microsdexp_file_size(struct microsdexp_dev *d, const char *path, uint32_t *out)
{
	LOCK(d);
	if (out != NULL) {
		*out = 0;
	}
	if (metadata_query_blocked(d)) {
		set_error(d, MICROSDEXP_INVALID);
		UNLOCK(d);
		return false;
	}
	if (!file_mode_allowed(d)) {
		UNLOCK(d);
		return false;
	}
	uint32_t res = 0;
	bool ok = legacy_op(d, CMD_FILE_SIZE, path, &res) == 0;
	if (ok && out != NULL) {
		*out = res;
	}
	UNLOCK(d);
	return ok;
}

bool microsdexp_file_size64(struct microsdexp_dev *d, const char *path, uint64_t *out)
{
	LOCK(d);
	if (out != NULL) {
		*out = 0;
	}
	if (metadata_query_blocked(d)) {
		set_error(d, MICROSDEXP_INVALID);
		UNLOCK(d);
		return false;
	}
	if (!file_mode_allowed(d)) {
		UNLOCK(d);
		return false;
	}
	if (!valid_path(d, path)) {
		UNLOCK(d);
		return false;
	}
	if (d->caps_ok && !(d->caps.features_a & MICROSDEXP_CAP_SEEK)) {
		set_error(d, MICROSDEXP_UNSUPPORTED);
		UNLOCK(d);
		return false;
	}
	uint8_t db = 0;
	if (!read_op_done(d, &db)) {
		UNLOCK(d);
		return false;
	}
	uint8_t *s = d->scratch;
	s[0] = CMD_FILE_SIZE64;
	size_t i = 0;
	while (path[i] != '\0' && i + 1 < (size_t)MICROSDEXP_PATH_MAX &&
	       i + 2 < sizeof(d->scratch)) {
		s[1 + i] = (uint8_t)path[i];
		i++;
	}
	s[1 + i] = 0;
	d->last_active_ms = k_uptime_get_32();
	int err = i2c_write_dt(&d->bus, s, i + 2);
	set_error(d, normalize_err(err));
	if (err != 0) {
		UNLOCK(d);
		return false;
	}
	int op_err = wait_op_complete(d, db, MICROSDEXP_OP_TIMEOUT_MS, true);
	if (op_err != 0) {
		if (op_err > 0) {
			set_error(d, op_error_to_local(op_err));
		}
		UNLOCK(d);
		return false;
	}
	uint8_t raw[8];
	if (!read_bytes(d, CMD_FILE_SIZE64, raw, sizeof(raw))) {
		UNLOCK(d);
		return false;
	}
	uint64_t v = 0;
	for (int j = 0; j < 8; j++) {
		v |= (uint64_t)raw[j] << (8 * j);
	}
	if (out != NULL) {
		*out = v;
	}
	set_error(d, MICROSDEXP_OK);
	UNLOCK(d);
	return true;
}

uint8_t microsdexp_list_dir(struct microsdexp_dev *d, const char *path,
			    struct microsdexp_dir_entry *out, uint8_t out_cap)
{
	LOCK(d);
	uint8_t count = 0;
	if (!file_mode_allowed(d)) {
		UNLOCK(d);
		return 0;
	}
	if (d->async_pending) {
		set_error(d, MICROSDEXP_INVALID);
		UNLOCK(d);
		return 0;
	}
	if (!valid_path(d, path) || out == NULL || out_cap == 0) {
		UNLOCK(d);
		return 0;
	}
	uint8_t db = 0;
	if (!read_op_done(d, &db) || !submit_filename(d, path) ||
	    send_cmd(d, CMD_LIST_DIR, NULL, 0) != 0) {
		UNLOCK(d);
		return 0;
	}
	int op_err = wait_op_complete(d, db, MICROSDEXP_OP_TIMEOUT_MS, true);
	if (op_err != 0) {
		(void)barrier_close_flush(d);
		set_error(d, op_err == -1 ? MICROSDEXP_TIMEOUT : MICROSDEXP_OPEN_FAIL);
		UNLOCK(d);
		return 0;
	}
	struct microsdexp_status chk;
	if (m_status(d, &chk) && chk.state == MICROSDEXP_ST_ERROR) {
		(void)barrier_close_flush(d);
		set_error(d, MICROSDEXP_OPEN_FAIL);
		UNLOCK(d);
		return 0;
	}
	enum { P_TYPE = 0, P_NAME = 1, P_SIZE = 2 };
	uint8_t pstate = P_TYPE;
	uint8_t is_dir = 0;
	uint32_t sz_acc = 0;
	uint8_t sz_idx = 0;
	uint8_t name_idx = 0;
	bool overflow = false;
	bool finished = false;
	uint32_t start = k_uptime_get_32();
	uint32_t limit = scale_timeout(d, MICROSDEXP_COMMIT_TIMEOUT_MS);
	while (!finished) {
		if ((k_uptime_get_32() - start) >= limit) {
			set_error(d, MICROSDEXP_TIMEOUT);
			break;
		}
		struct microsdexp_status st;
		if (!m_status(d, &st)) {
			k_msleep(d->poll_ms);
			continue;
		}
		if (st.state == MICROSDEXP_ST_ERROR) {
			set_error(d, MICROSDEXP_CARD_ERR);
			count = 0;
			break;
		}
		if (st.tx_avail > 0) {
			uint8_t cmd = CMD_READ;
			size_t want = st.tx_avail;
			if (want > sizeof(d->scratch)) {
				want = sizeof(d->scratch);
			}
			if (i2c_write_read_dt(&d->bus, &cmd, 1, d->scratch, want) != 0) {
				set_error(d, MICROSDEXP_CARD_ERR);
				count = 0;
				break;
			}
			for (size_t i = 0; i < want && !finished; i++) {
				uint8_t cb = d->scratch[i];
				if (pstate == P_TYPE) {
					if (cb == 0xFF) {
						finished = true;
					} else if (cb == 'F' || cb == 'D') {
						is_dir = (cb == 'D') ? 1 : 0;
						name_idx = 0;
						sz_acc = 0;
						sz_idx = 0;
						pstate = P_NAME;
					} else {
						overflow = true;
						finished = true;
					}
				} else if (pstate == P_NAME) {
					if (cb == 0) {
						pstate = P_SIZE;
						sz_idx = 0;
					} else if (count < out_cap && name_idx < 63) {
						out[count].name[name_idx++] = (char)cb;
					}
				} else {
					sz_acc |= ((uint32_t)cb) << (8 * sz_idx);
					sz_idx++;
					if (sz_idx >= 4) {
						if (count < out_cap) {
							out[count].is_dir = is_dir;
							out[count].size = is_dir ? 0 : sz_acc;
							out[count].name[name_idx < 64 ? name_idx : 63] = '\0';
							count++;
						} else {
							count++; // keep consuming, report capped
						}
						pstate = P_TYPE;
					}
				}
			}
			continue;
		}
		if (st.state == MICROSDEXP_ST_COMPLETE) {
			break;
		}
		k_msleep(d->poll_ms);
	}
	uint8_t preserved = d->last_error;
	(void)barrier_close_flush(d);
	if (overflow) {
		set_error(d, MICROSDEXP_INVALID);
		UNLOCK(d);
		return 0;
	}
	d->last_error = preserved;
	if (count > out_cap) {
		count = out_cap;
	}
	UNLOCK(d);
	return count;
}

// ---- Pins, PWM, bit-bang --------------------------------------------------

static uint8_t pin_mode_cmd(uint8_t pin)
{
	switch (pin) {
	case MICROSDEXP_PIN_PA5: return CMD_PA5_SET_MODE;
	case MICROSDEXP_PIN_PA6: return CMD_PA6_SET_MODE;
	case MICROSDEXP_PIN_PA7: return CMD_PA7_SET_MODE;
	case MICROSDEXP_PIN_PA0: return CMD_PA0_SET_MODE;
	case MICROSDEXP_PIN_PA1: return CMD_PA1_SET_MODE;
	case MICROSDEXP_PIN_PA4: return CMD_PA4_SET_MODE;
	default: return 0;
	}
}

static uint8_t pin_control_cmd(uint8_t pin)
{
	switch (pin) {
	case MICROSDEXP_PIN_PA5: return CMD_PA5_CONTROL;
	case MICROSDEXP_PIN_PA6: return CMD_PA6_CONTROL;
	case MICROSDEXP_PIN_PA7: return CMD_PA7_CONTROL;
	case MICROSDEXP_PIN_PA0: return CMD_PA0_CONTROL;
	case MICROSDEXP_PIN_PA1: return CMD_PA1_CONTROL;
	case MICROSDEXP_PIN_PA4: return CMD_PA4_CONTROL;
	default: return 0;
	}
}

bool microsdexp_set_pin_mode(struct microsdexp_dev *d, uint8_t pin, uint8_t mode)
{
	LOCK(d);
	uint8_t cmd = pin_mode_cmd(pin);
	bool ok = false;
	if (cmd == 0 || mode > MICROSDEXP_PIN_MODE_ANALOG_INPUT ||
	    !pin_mode_supported_locked(d, pin, mode)) {
		set_error(d, MICROSDEXP_INVALID);
	} else if (pin < 8 && d->pin_last_mode[pin] == mode) {
		ok = true; // redundant apply: no bus transaction, no EEPROM churn
	} else {
		uint8_t value = mode;
		ok = send_cmd(d, cmd, &value, 1) == 0;
		if (ok && pin < 8) {
			d->pin_last_mode[pin] = mode;
		}
	}
	UNLOCK(d);
	return ok;
}

bool microsdexp_write_pin(struct microsdexp_dev *d, uint8_t pin, uint8_t value)
{
	LOCK(d);
	uint8_t cmd = pin_control_cmd(pin);
	bool ok = false;
	if (cmd == 0 || pin_valid_modes_locked(d, pin) == 0) {
		set_error(d, MICROSDEXP_INVALID);
	} else {
		ok = send_cmd(d, cmd, &value, 1) == 0;
	}
	UNLOCK(d);
	return ok;
}

bool microsdexp_pwm_write(struct microsdexp_dev *d, uint8_t pin, uint8_t duty)
{
	// Control byte is passed through unchanged: 0 = off, 255 = full.
	// The capability mask rejects PA0 and six-pin PA6/PA7 before any traffic.
	LOCK(d);
	uint8_t cmd = pin_control_cmd(pin);
	bool ok = false;
	if (cmd == 0 || pin == MICROSDEXP_PIN_PA0 ||
	    !pin_mode_supported_locked(d, pin, MICROSDEXP_PIN_MODE_PWM_OUTPUT)) {
		set_error(d, MICROSDEXP_INVALID);
	} else {
		ok = send_cmd(d, cmd, &duty, 1) == 0;
	}
	UNLOCK(d);
	return ok;
}

void microsdexp_save_pin_modes(struct microsdexp_dev *d)
{
	LOCK(d);
	(void)send_cmd(d, CMD_SAVE_EEPROM, NULL, 0);
	UNLOCK(d);
}

bool microsdexp_read_all_pin_modes(struct microsdexp_dev *d, uint8_t modes[6])
{
	LOCK(d);
	bool ok = false;
	if (modes == NULL) {
		set_error(d, MICROSDEXP_INVALID);
		UNLOCK(d);
		return false;
	}
	if (read_bytes(d, CMD_PIN_MODE_READ, modes, 6)) {
		ok = true;
	} else {
		for (int i = 0; i < 6; i++) {
			modes[i] = MICROSDEXP_PIN_MODE_INVALID;
		}
	}
	UNLOCK(d);
	return ok;
}

bool microsdexp_read_pin_mode(struct microsdexp_dev *d, uint8_t pin, uint8_t *mode)
{
	if (mode == NULL) {
		set_error(d, MICROSDEXP_INVALID);
		return false;
	}
	uint8_t slot = pin_slot(pin);
	if (slot == 0xFF) {
		*mode = MICROSDEXP_PIN_MODE_INVALID;
		set_error(d, MICROSDEXP_INVALID);
		return false;
	}
	uint8_t modes[6];
	bool ok = microsdexp_read_all_pin_modes(d, modes);
	*mode = ok ? modes[slot] : MICROSDEXP_PIN_MODE_INVALID;
	return ok;
}

bool microsdexp_bitbang_set_mode(struct microsdexp_dev *d, uint8_t pin)
{
	LOCK(d);
	bool ok = send_cmd(d, CMD_BITBANG_SET_MODE, &pin, 1) == 0;
	UNLOCK(d);
	return ok;
}

static bool m_bitbang_buffer(struct microsdexp_dev *d, uint16_t offset,
			     const uint8_t *data, uint8_t len)
{
	if (data == NULL || len == 0 ||
	    (uint32_t)offset + (uint32_t)len > MICROSDEXP_BITBANG_WORKSPACE) {
		set_error(d, MICROSDEXP_INVALID);
		return false;
	}
	uint16_t sent = 0;
	while (sent < len) {
		uint8_t chunk = (uint8_t)(len - sent);
		if (chunk > MICROSDEXP_BITBANG_MAX) {
			chunk = MICROSDEXP_BITBANG_MAX;
		}
		uint16_t off = (uint16_t)(offset + sent);
		uint8_t *s = d->scratch;
		s[0] = (uint8_t)(off & 0xFF);
		s[1] = (uint8_t)(off >> 8);
		s[2] = chunk;
		memcpy(s + 3, data + sent, chunk);
		if (send_cmd(d, CMD_BITBANG_BUFFER, s, (size_t)3 + chunk) != 0) {
			return false;
		}
		sent = (uint16_t)(sent + chunk);
	}
	return true;
}

bool microsdexp_bitbang_buffer(struct microsdexp_dev *d, uint16_t offset,
			       const uint8_t *data, uint8_t len)
{
	LOCK(d);
	bool ok = m_bitbang_buffer(d, offset, data, len);
	UNLOCK(d);
	return ok;
}

bool microsdexp_bitbang_execute(struct microsdexp_dev *d, uint8_t profile)
{
	LOCK(d);
	bool ok = send_cmd(d, CMD_BITBANG_EXECUTE, &profile, 1) == 0;
	UNLOCK(d);
	return ok;
}

void microsdexp_bitbang_clear(struct microsdexp_dev *d)
{
	LOCK(d);
	(void)send_cmd(d, CMD_BITBANG_CLEAR, NULL, 0);
	UNLOCK(d);
}

bool microsdexp_show_neopixels(struct microsdexp_dev *d, uint8_t pin,
			       const uint8_t *grb, uint16_t pixel_count)
{
	LOCK(d);
	bool ok = false;
	if (grb == NULL || pixel_count == 0 || (uint32_t)pixel_count * 3UL > 255UL) {
		set_error(d, MICROSDEXP_INVALID);
		UNLOCK(d);
		return false;
	}
	if (send_cmd(d, CMD_BITBANG_SET_MODE, &pin, 1) != 0) {
		UNLOCK(d);
		return false;
	}
	uint16_t bytes = (uint16_t)(pixel_count * 3U);
	uint16_t sent = 0;
	while (sent < bytes) {
		uint8_t chunk = (uint8_t)(bytes - sent);
		if (!m_bitbang_buffer(d, sent, grb + sent, chunk)) {
			UNLOCK(d);
			return false;
		}
		sent = (uint16_t)(sent + chunk);
	}
	uint8_t profile = MICROSDEXP_BITBANG_PROFILE_NEOPIXEL;
	ok = send_cmd(d, CMD_BITBANG_EXECUTE, &profile, 1) == 0;
	UNLOCK(d);
	return ok;
}

// ---- RTC, reboot, format --------------------------------------------------

bool microsdexp_set_clock(struct microsdexp_dev *d, uint16_t year, uint8_t month,
			  uint8_t day, uint8_t hour, uint8_t minute, uint8_t second)
{
	LOCK(d);
	bool ok = false;
	if (year < 2000U || year > 2255U) {
		set_error(d, MICROSDEXP_INVALID);
		UNLOCK(d);
		return false;
	}
	uint8_t b[6] = {(uint8_t)(year - 2000U), month, day, hour, minute, second};
	ok = send_cmd(d, CMD_CLOCK, b, sizeof(b)) == 0;
	UNLOCK(d);
	return ok;
}

bool microsdexp_read_clock(struct microsdexp_dev *d, uint16_t *year, uint8_t *month,
			   uint8_t *day, uint8_t *hour, uint8_t *minute, uint8_t *second)
{
	LOCK(d);
	bool ok = read_bytes(d, CMD_CLOCK, d->scratch, 6);
	if (ok) {
		uint8_t *s = d->scratch;
		if (year != NULL) *year = (uint16_t)2000U + (uint16_t)s[0];
		if (month != NULL) *month = s[1];
		if (day != NULL) *day = s[2];
		if (hour != NULL) *hour = s[3];
		if (minute != NULL) *minute = s[4];
		if (second != NULL) *second = s[5];
	}
	UNLOCK(d);
	return ok;
}

void microsdexp_reboot(struct microsdexp_dev *d)
{
	LOCK(d);
	int err = send_cmd(d, CMD_REBOOT, NULL, 0);
	d->async_pending = false;
	d->file_open = false;
	d->read_started = false;
	d->read_only = false;
	d->read_write = false;
	d->cursor_valid = false;
	d->cursor = 0;
	d->cursor_ms = 0;
	d->append_mode = false;
	d->written = 0;
	d->base_written = 0;
	d->caps_ok = false;
	d->ready = false;
	for (size_t i = 0; i < 8; i++) {
		d->pin_last_mode[i] = MICROSDEXP_PIN_MODE_INVALID;
	}
	set_error(d, normalize_err(err));
	UNLOCK(d);
}

bool microsdexp_format(struct microsdexp_dev *d, uint8_t mode)
{
	LOCK(d);
	bool ok = false;
	if (!file_mode_allowed(d)) {
		UNLOCK(d);
		return false;
	}
	if (d->async_pending || mode > 2) {
		set_error(d, MICROSDEXP_INVALID);
		UNLOCK(d);
		return false;
	}
	uint8_t db = 0;
	if (!read_op_done(d, &db) || send_cmd(d, CMD_FORMAT, &mode, 1) != 0) {
		UNLOCK(d);
		return false;
	}
	// Unscaled: a large-card rebuild needs the dedicated budget.
	int err = wait_op_complete(d, db, MICROSDEXP_FORMAT_TIMEOUT_MS, false);
	if (err != 0) {
		set_error(d, err == -1 ? MICROSDEXP_TIMEOUT : MICROSDEXP_CARD_ERR);
	} else {
		d->file_open = false;
		d->append_mode = false;
		d->read_started = false;
		d->read_only = false;
		d->read_write = false;
		d->cursor_valid = false;
		d->cursor = 0;
		set_error(d, MICROSDEXP_OK);
		ok = true;
	}
	UNLOCK(d);
	return ok;
}

// ---- Diagnostics ----------------------------------------------------------

static void diag_append(char *buf, size_t size, size_t *pos, const char *fmt, ...)
{
	if (*pos >= size) {
		return;
	}
	va_list ap;
	va_start(ap, fmt);
	int n = vsnprintk(buf + *pos, size - *pos, fmt, ap);
	va_end(ap);
	if (n < 0) {
		*pos = size;
	} else if ((size_t)n >= size - *pos) {
		*pos = size;
	} else {
		*pos += (size_t)n;
	}
}

static const char *pin_mode_name(uint8_t mode)
{
	switch (mode) {
	case MICROSDEXP_PIN_MODE_DIGITAL_OUTPUT: return "DIGITAL_OUTPUT";
	case MICROSDEXP_PIN_MODE_PWM_OUTPUT:     return "PWM_OUTPUT";
	case MICROSDEXP_PIN_MODE_DIGITAL_INPUT:  return "DIGITAL_INPUT";
	case MICROSDEXP_PIN_MODE_INPUT_PULLUP:   return "INPUT_PULLUP";
	case MICROSDEXP_PIN_MODE_ANALOG_INPUT:   return "ANALOG_INPUT";
	case MICROSDEXP_PIN_MODE_INVALID:        return "absent";
	default:                                 return "unknown";
	}
}

void microsdexp_diagnostics(struct microsdexp_dev *d, char *buf, size_t len)
{
	if (buf == NULL || len == 0) {
		return;
	}
	LOCK(d);
	size_t pos = 0;
	buf[0] = '\0';
	struct microsdexp_status st;
	bool status_ok = m_status(d, &st);
	struct microsdexp_card_info ci;
	bool card_ok = status_ok && read_bytes(d, CMD_CARD_INFO, d->scratch, CARD_INFO_BYTES) &&
		       d->scratch[0] != 0;
	if (card_ok) {
		uint8_t *s = d->scratch;
		ci.mounted = s[0];
		ci.fat_type = s[1];
		ci.card_type = s[2];
		ci.reserved = s[3];
		ci.sector_count = (uint32_t)s[4] | ((uint32_t)s[5] << 8) |
				  ((uint32_t)s[6] << 16) | ((uint32_t)s[7] << 24);
		ci.free_clusters = (uint32_t)s[8] | ((uint32_t)s[9] << 8) |
				   ((uint32_t)s[10] << 16) | ((uint32_t)s[11] << 24);
		ci.cluster_count = (uint32_t)s[16] | ((uint32_t)s[17] << 8) |
				   ((uint32_t)s[18] << 16) | ((uint32_t)s[19] << 24);
	}
	char banner[MICROSDEXP_VERSION_BANNER_BYTES];
	uint8_t banner_len = status_ok ? firmware_banner_unlocked(d, banner, sizeof(banner)) : 0;
	uint16_t year;
	uint8_t mo, da, hr, mi, se;
	bool clock_ok = read_bytes(d, CMD_CLOCK, d->scratch, 6);
	if (clock_ok) {
		year = (uint16_t)2000U + (uint16_t)d->scratch[0];
		mo = d->scratch[1]; da = d->scratch[2]; hr = d->scratch[3];
		mi = d->scratch[4]; se = d->scratch[5];
	}
	uint8_t modes[6];
	bool modes_ok = read_bytes(d, CMD_PIN_MODE_READ, modes, 6);
	if (!modes_ok) {
		for (int i = 0; i < 6; i++) {
			modes[i] = MICROSDEXP_PIN_MODE_INVALID;
		}
	}
	uint32_t mhz = 0;
	if (read_bytes(d, CMD_MODULE_CLOCK, d->scratch, 4)) {
		uint8_t *s = d->scratch;
		mhz = (uint32_t)s[0] | ((uint32_t)s[1] << 8) |
		      ((uint32_t)s[2] << 16) | ((uint32_t)s[3] << 24);
	}

	diag_append(buf, len, &pos, "I2C microSD Expansion\n");
	diag_append(buf, len, &pos, "---------------------\n");
	diag_append(buf, len, &pos, "Module detected:   %s\n", status_ok ? "yes" : "no");
	if (clock_ok) {
		diag_append(buf, len, &pos, "Current Date/Time: %04u-%02u-%02u %02u:%02u:%02u\n",
			    (unsigned)year, (unsigned)mo, (unsigned)da, (unsigned)hr,
			    (unsigned)mi, (unsigned)se);
	} else {
		diag_append(buf, len, &pos, "Current Date/Time: n/a\n");
	}
	diag_append(buf, len, &pos, "Protocol version:  %s\n",
		    status_ok ? (st.rev == 2 ? "2" : "unknown") : "n/a");
	diag_append(buf, len, &pos, "Firmware version:  ");
	if (banner_len > 0) {
		diag_append(buf, len, &pos, "%s", banner);
	} else {
		diag_append(buf, len, &pos, "unknown\n");
	}
	diag_append(buf, len, &pos, "SD card detected:  %s\n",
		    card_ok && ci.mounted ? "yes" : "no");
	const char *fs = "unknown";
	if (card_ok) {
		switch (ci.fat_type) {
		case 12: fs = "FAT12"; break;
		case 16: fs = "FAT16"; break;
		case 32: fs = "FAT32"; break;
		case 64: fs = "exFAT"; break;
		default: break;
		}
	}
	diag_append(buf, len, &pos, "Filesystem:        %s\n", card_ok ? fs : "n/a");
	diag_append(buf, len, &pos, "Capacity:          %u MiB\n",
		    card_ok ? (unsigned)((uint64_t)ci.sector_count * 512ULL / 1048576ULL) : 0U);
	diag_append(buf, len, &pos, "Free clusters:     %s\n",
		    card_ok ? (ci.free_clusters > 0 ? "available" : "unknown") : "n/a");
	diag_append(buf, len, &pos, "I2C address:       0x%02X\n", d->addr);
	diag_append(buf, len, &pos, "I2C speed:         %u kHz\n",
		    (unsigned)(d->scl_hz / 1000UL));
	diag_append(buf, len, &pos, "Module Clock:      %s\n",
		    mhz != 0 ? "available" : "n/a");
		for (int i = 0; i < 6; i++) {
		diag_append(buf, len, &pos, "PIN %s:           %s\n",
			    pin_name_for_slot_locked(d, (uint8_t)i),
			    modes_ok ? pin_mode_name(modes[i]) : "n/a");
	}
	diag_append(buf, len, &pos, "Communication:     %s\n",
		    status_ok && st.error == MICROSDEXP_ERR_NONE ? "OK" : "CHECK");
	UNLOCK(d);
	LOG_INF("diagnostics: %u bytes", (unsigned)pos);
}

// ---- Non-blocking API -----------------------------------------------------

#if defined(CONFIG_MICROSDEXP_ASYNC) && CONFIG_MICROSDEXP_ASYNC

static bool submit_open_cmd(struct microsdexp_dev *d, uint8_t cmd, const char *path,
			    struct microsdexp_op *op, uint8_t kind)
{
	if (!file_mode_allowed(d)) {
		return false;
	}
	if (d->async_pending) {
		set_error(d, MICROSDEXP_INVALID);
		return false;
	}
	if (op == NULL || !valid_path(d, path)) {
		return false;
	}
	uint8_t db = 0;
	if (!read_op_done(d, &db)) {
		return false;
	}
	uint8_t *s = d->scratch;
	s[0] = cmd;
	size_t i = 0;
	while (path[i] != '\0' && i + 1 < (size_t)MICROSDEXP_PATH_MAX &&
	       i + 2 < sizeof(d->scratch)) {
		s[1 + i] = (uint8_t)path[i];
		i++;
	}
	s[1 + i] = 0;
	int err = i2c_write_dt(&d->bus, s, i + 2);
	set_error(d, normalize_err(err));
	if (err != 0) {
		return false;
	}
	op->done_before = db;
	op->kind = kind;
	op->complete = 0;
	op->result = MICROSDEXP_ASYNC_OK;
	d->async_pending = true;
	d->append_mode = false;
	d->read_started = false;
	d->read_only = (kind == MICROSDEXP_OP_OPEN_READ);
	d->read_write = false;
	d->cursor = 0;
	d->cursor_valid = (kind == MICROSDEXP_OP_OPEN_READ || kind == MICROSDEXP_OP_OPEN_WRITE);
	d->cursor_ms = k_uptime_get_32();
	d->written = 0;
	d->file_open = (kind == MICROSDEXP_OP_OPEN_WRITE || kind == MICROSDEXP_OP_OPEN_READ);
	return true;
}

bool microsdexp_begin_open_write(struct microsdexp_dev *d, const char *path,
				 struct microsdexp_op *op)
{
	LOCK(d);
	bool ok = submit_open_cmd(d, CMD_OPEN_WRITE, path, op, MICROSDEXP_OP_OPEN_WRITE);
	UNLOCK(d);
	return ok;
}

bool microsdexp_begin_open_read(struct microsdexp_dev *d, const char *path,
				struct microsdexp_op *op)
{
	LOCK(d);
	bool ok = submit_open_cmd(d, CMD_OPEN_READ, path, op, MICROSDEXP_OP_OPEN_READ);
	UNLOCK(d);
	return ok;
}

bool microsdexp_begin_close(struct microsdexp_dev *d, struct microsdexp_op *op)
{
	LOCK(d);
	bool ok = false;
	if (op == NULL || d->async_pending) {
		set_error(d, MICROSDEXP_INVALID);
		UNLOCK(d);
		return false;
	}
	if (d->append_mode) {
		d->file_open = false;
		d->append_mode = false;
		d->read_started = false;
		d->read_only = false;
		d->read_write = false;
		set_error(d, MICROSDEXP_OK);
		UNLOCK(d);
		return false;
	}
	if (!d->file_open) {
		UNLOCK(d);
		return false;
	}
	uint8_t db = 0;
	if (!read_op_done(d, &db) || send_cmd(d, CMD_CLOSE_FLUSH, NULL, 0) != 0) {
		UNLOCK(d);
		return false;
	}
	op->done_before = db;
	op->kind = MICROSDEXP_OP_CLOSE;
	op->complete = 0;
	op->result = MICROSDEXP_ASYNC_OK;
	d->async_pending = true;
	ok = true;
	UNLOCK(d);
	return ok;
}

bool microsdexp_begin_format(struct microsdexp_dev *d, uint8_t mode,
			     struct microsdexp_op *op)
{
	LOCK(d);
	bool ok = false;
	if (!file_mode_allowed(d)) {
		UNLOCK(d);
		return false;
	}
	if (op == NULL || mode > 2 || d->async_pending) {
		set_error(d, MICROSDEXP_INVALID);
		UNLOCK(d);
		return false;
	}
	uint8_t db = 0;
	if (!read_op_done(d, &db) || send_cmd(d, CMD_FORMAT, &mode, 1) != 0) {
		UNLOCK(d);
		return false;
	}
	op->done_before = db;
	op->kind = MICROSDEXP_OP_FORMAT;
	op->complete = 0;
	op->result = MICROSDEXP_ASYNC_OK;
	d->async_pending = true;
	ok = true;
	UNLOCK(d);
	return ok;
}

bool microsdexp_begin_query(struct microsdexp_dev *d, uint8_t cmd, const char *path,
			    struct microsdexp_op *op)
{
	LOCK(d);
	bool ok = false;
	if ((cmd == CMD_FILE_SIZE || cmd == CMD_FILE_EXISTS ||
	     cmd == CMD_IS_DIRECTORY || cmd == CMD_FILE_SIZE64) &&
	    !file_mode_allowed(d)) {
		UNLOCK(d);
		return false;
	}
	if (op == NULL || d->async_pending) {
		set_error(d, MICROSDEXP_INVALID);
		UNLOCK(d);
		return false;
	}
	uint8_t db = 0;
	if (!read_op_done(d, &db)) {
		UNLOCK(d);
		return false;
	}
	if (path != NULL && path[0] != '\0' && !submit_filename(d, path)) {
		UNLOCK(d);
		return false;
	}
	if (send_cmd(d, cmd, NULL, 0) != 0) {
		UNLOCK(d);
		return false;
	}
	op->done_before = db;
	op->kind = MICROSDEXP_OP_QUERY;
	op->complete = 0;
	op->result = MICROSDEXP_ASYNC_OK;
	d->async_pending = true;
	ok = true;
	UNLOCK(d);
	return ok;
}

int microsdexp_poll_op(struct microsdexp_dev *d, struct microsdexp_op *op)
{
	LOCK(d);
	int result;
	struct microsdexp_status st;
	if (op == NULL) {
		result = MICROSDEXP_ASYNC_IOERR;
	} else if (op->complete) {
		result = op->result;
	} else if (!m_status(d, &st)) {
		result = MICROSDEXP_ASYNC_IOERR;
	} else if (st.op_done == op->done_before) {
		result = MICROSDEXP_ASYNC_BUSY;
	} else if (!d->async_pending) {
		/* No live operation of ours: release the token cleanly. */
		op->complete = 1;
		op->result = MICROSDEXP_ASYNC_OK;
		result = MICROSDEXP_ASYNC_OK;
	} else {
		d->async_pending = false;
		if (st.error != 0 &&
		    (op->kind == MICROSDEXP_OP_OPEN_WRITE ||
		     op->kind == MICROSDEXP_OP_OPEN_READ)) {
			d->file_open = false;
			d->read_started = false;
			d->read_only = false;
		} else {
			switch (op->kind) {
			case MICROSDEXP_OP_OPEN_READ:
				/* The stream primes on the first read/read_now. */
				d->base_written = st.result;
				d->read_started = false;
				break;
			case MICROSDEXP_OP_OPEN_WRITE:
				d->base_written = st.result;
				break;
			case MICROSDEXP_OP_CLOSE:
				d->file_open = false;
				d->read_started = false;
				d->read_only = false;
				d->read_write = false;
				break;
			default:
				break;
			}
		}
		set_error(d, st.error == 0 ? MICROSDEXP_OK
					   : (st.error == MICROSDEXP_ERR_OPEN
						      ? MICROSDEXP_OPEN_FAIL
						      : MICROSDEXP_CARD_ERR));
		result = (int)st.error;
		op->complete = 1;
		op->result = (int8_t)result;
	}
	UNLOCK(d);
	return result;
}

size_t microsdexp_write_now(struct microsdexp_dev *d, const uint8_t *buf, size_t len)
{
	LOCK(d);
	size_t written = 0;
	if (buf == NULL || len == 0 || !d->file_open || d->async_pending) {
		set_error(d, MICROSDEXP_NO_FILE);
		UNLOCK(d);
		return 0;
	}
	if (d->read_only || d->read_started) {
		set_error(d, MICROSDEXP_INVALID);
		UNLOCK(d);
		return 0;
	}
	if (d->append_mode) {
		set_error(d, MICROSDEXP_INVALID);
		UNLOCK(d);
		return 0;
	}
	if (len > MICROSDEXP_WRITE_CHUNK) {
		len = MICROSDEXP_WRITE_CHUNK;
	}
	struct microsdexp_status st;
	if (!m_status(d, &st)) {
		set_error(d, MICROSDEXP_NO_MODULE);
		UNLOCK(d);
		return 0;
	}
	if (st.state != MICROSDEXP_ST_ERROR && st.rx_free >= (uint16_t)len &&
	    send_cmd(d, CMD_WRITE, buf, len) == 0) {
		d->written += (uint32_t)len;
		if (d->cursor_valid) {
			d->cursor += len;
			d->cursor_ms = k_uptime_get_32();
		}
		written = len;
	}
	UNLOCK(d);
	return written;
}

size_t microsdexp_read_now(struct microsdexp_dev *d, uint8_t *buf, size_t len)
{
	LOCK(d);
	size_t got = 0;
	if (buf == NULL || len == 0 || !d->file_open || d->async_pending) {
		UNLOCK(d);
		return 0;
	}
	if (d->append_mode || (!d->read_only && !d->read_write)) {
		set_error(d, MICROSDEXP_INVALID);
		UNLOCK(d);
		return 0;
	}
	if (!d->read_started) {
		/* Lazy prime on the first read_now(); the module stages data
		 * asynchronously.
		 */
		uint8_t rcmd = CMD_READ;
		d->last_active_ms = k_uptime_get_32();
		if (i2c_write_dt(&d->bus, &rcmd, 1) != 0) {
			uint8_t flush = CMD_CLOSE_FLUSH;
			(void)i2c_write_dt(&d->bus, &flush, 1);
			d->file_open = false;
			d->read_started = false;
			d->read_only = false;
			d->read_write = false;
			set_error(d, MICROSDEXP_NO_FILE);
			UNLOCK(d);
			return 0;
		}
		d->read_started = true;
	}
	d->cursor_valid = false;
	struct microsdexp_status st;
	if (!m_status(d, &st)) {
		set_error(d, MICROSDEXP_NO_MODULE);
		UNLOCK(d);
		return 0;
	}
	if (st.state == MICROSDEXP_ST_ERROR || st.tx_avail == 0) {
		UNLOCK(d);
		return 0;
	}
	got = st.tx_avail;
	if (got > len) {
		got = len;
	}
	if (got > d->read_chunk) {
		got = d->read_chunk;
	}
	uint8_t cmd = CMD_READ;
	if (i2c_write_read_dt(&d->bus, &cmd, 1, buf, got) != 0) {
		set_error(d, MICROSDEXP_CARD_ERR);
		UNLOCK(d);
		return 0;
	}
	set_error(d, MICROSDEXP_OK);
	UNLOCK(d);
	return got;
}

#endif // CONFIG_MICROSDEXP_ASYNC
