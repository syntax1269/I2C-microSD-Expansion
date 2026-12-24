#include "i2c_microsd_expansion.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "esphome/core/log.h"

#ifdef USE_TIME
#include "esphome/components/time/real_time_clock.h"
#endif

namespace esphome::i2c_microsd_expansion {

static const char *const TAG = "i2c_microsd_expansion";

namespace {

constexpr uint8_t kAddressDefault = 0x6E;
constexpr uint8_t kAddressMin = 0x6A;
constexpr uint8_t kAddressMax = 0x6F;

// The module's own budgets. They are fixed because the component does not read
// the host's bus clock: a slower bus means a longer wait, and these cover the
// slowest supported rate with margin.
constexpr uint32_t kOpTimeoutMs = 15000;
// The read drain budget can be shortened at build time so the
// timeout return path is reachable on a healthy module. The shipped default is
// the same 15 s as kOpTimeoutMs; only read_file() uses this constant.
#ifndef I2C_MICROSD_READ_TIMEOUT_MS
#define I2C_MICROSD_READ_TIMEOUT_MS 15000
#endif
constexpr uint32_t kReadTimeoutMs = I2C_MICROSD_READ_TIMEOUT_MS;
constexpr uint32_t kCommitTimeoutMs = 30000;
constexpr uint32_t kFormatTimeoutMs = 300000;
constexpr uint32_t kPollDelayMs = 2;
constexpr uint32_t kClockSyncIntervalMs = 3600000;
constexpr uint32_t kCursorRefreshMs = 5000;
constexpr uint8_t kFailureLimit = 3;
constexpr uint8_t kAddressSettleTries = 20;
constexpr uint32_t kAddressSettleDelayMs = 20;
constexpr size_t kBannerBytes = 96;
constexpr size_t kBannerCapacity = 112;
constexpr size_t kCapabilityBytes = 32;
constexpr size_t kCardInfoBytes = 24;
constexpr size_t kMaxPathBytes = 259;
// The largest payload in one transaction: the I2C bus buffer holds 128 bytes
// and the command byte takes one of them. Writes carry command plus data, and
// reads send the command as the write prefix, so both cap at 127 data bytes.
constexpr size_t kMaxBlockBytes = 127;
constexpr uint8_t kPinModeCount = 5;

enum JobStep : uint8_t {
  JS_IDLE = 0,
  JS_PRE_STATUS,
  JS_OPEN_CMD,
  JS_OPEN_WAIT,
  JS_WRITE_SEND,
  JS_WRITE_STATUS,
  JS_WRITE_CLOSE_CMD,
  JS_WRITE_CLOSE_WAIT,
  JS_APPEND_NAME,
  JS_APPEND_SEND,
  JS_APPEND_WAIT,
  JS_READ_OPEN_CMD,
  JS_READ_OPEN_WAIT,
  JS_READ_PRIME,
  JS_READ_PRIME_WAIT,
  JS_READ_STATUS,
  JS_READ_DRAIN,
  JS_READ_CLOSE_CMD,
  JS_READ_CLOSE_WAIT,
  JS_FORMAT_CMD,
  JS_FORMAT_WAIT,
  JS_CANCEL_PRE_STATUS,
  JS_CANCEL_CLOSE_CMD,
  JS_CANCEL_CLOSE_WAIT,
};

uint8_t pin_slot(uint8_t pin) {
  switch (pin) {
    case PIN_PA5:
      return 0;
    case PIN_PA6:
      return 1;
    case PIN_PA7:
      return 2;
    case PIN_PA0:
      return 3;
    case PIN_PA1:
      return 4;
    case PIN_PA4:
      return 5;
    default:
      return 0xFF;
  }
}

uint16_t crc16_ccitt(const uint8_t *data, size_t len) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < len; i++) {
    crc ^= static_cast<uint16_t>(data[i]) << 8;
    for (uint8_t bit = 0; bit < 8; bit++) {
      crc = (crc & 0x8000) ? static_cast<uint16_t>((crc << 1) ^ 0x1021) : static_cast<uint16_t>(crc << 1);
    }
  }
  return crc;
}

uint16_t read_le16(const uint8_t *p) {
  return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

uint32_t read_le32(const uint8_t *p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}

uint64_t read_le64(const uint8_t *p) {
  uint64_t value = 0;
  for (uint8_t i = 0; i < 8; i++) {
    value |= static_cast<uint64_t>(p[i]) << (8 * i);
  }
  return value;
}

void write_le64(uint8_t *p, uint64_t value) {
  for (uint8_t i = 0; i < 8; i++) {
    p[i] = static_cast<uint8_t>((value >> (8 * i)) & 0xFF);
  }
}

const char *fat_type_name(uint8_t fat_type) {
  switch (fat_type) {
    case 12:
      return "FAT12";
    case 16:
      return "FAT16";
    case 32:
      return "FAT32";
    case 64:
      return "exFAT";
    default:
      return "none";
  }
}

const char *operation_kind_name(OperationKind kind) {
  switch (kind) {
    case OperationKind::WRITE_FILE:
      return "write";
    case OperationKind::APPEND_FILE:
      return "append";
    case OperationKind::READ_FILE:
      return "read";
    case OperationKind::FORMAT_CARD:
      return "format";
    default:
      return "queued";
  }
}

uint8_t build_discovery_candidates(uint8_t *candidates, bool include_address, uint8_t address) {
  size_t count = 0;
  if (include_address) {
    candidates[count++] = address;
  }
  if (count == 0 || candidates[0] != kAddressDefault) {
    candidates[count++] = kAddressDefault;
  }
  for (uint8_t candidate = kAddressMin; candidate <= kAddressMax; candidate++) {
    bool seen = false;
    for (size_t i = 0; i < count; i++) {
      if (candidates[i] == candidate) {
        seen = true;
        break;
      }
    }
    if (!seen && count < 8) {
      candidates[count++] = candidate;
    }
  }
  return static_cast<uint8_t>(count);
}

const char *durability_name(OperationDurability durability) {
  switch (durability) {
    case OperationDurability::KNOWN:
      return "KNOWN";
    case OperationDurability::UNKNOWN:
      return "UNKNOWN";
    default:
      return "NOT_APPLICABLE";
  }
}

struct FeatureBit {
  uint32_t mask;
  bool bitmap_b;
  const char *name;
};

// Masks use the wire bit number within each bitmap (bit N is 1u << N in
// features_a or features_b); no 1<<16 shift here.
const FeatureBit kFeatureBits[] = {
    {1u << 0, false, "rename"},          {1u << 1, false, "atomic_replace"},
    {1u << 2, false, "seek"},            {1u << 3, false, "tell"},
    {1u << 4, false, "crc16"},           {1u << 24, false, "card_present"},
    {1u << 25, false, "crc32"},          {1u << 27, false, "copy_progress"},
    {1u << 0, true, "packet_crc16"},     {1u << 1, true, "file_crc32"},
    {1u << 4, true, "block_mode_persist"},
    {1u << 5, true, "block_erase_ioctl"},
    {1u << 6, true, "utf8_names"},       {1u << 7, true, "two_open_files"},
    {1u << 8, true, "exfat"},            {1u << 10, true, "neo_loop"},
};

}  // namespace

const char *Capabilities::pin_name(uint8_t pin) const {
  static const char *const kNames[] = {"PA5", "PA6", "PA7", "PA0", "PA1", "PA4"};
  const uint8_t slot = pin_slot(pin);
  if (slot >= 6) {
    return "?";
  }
  return kNames[slot];
}

uint8_t Capabilities::pin_mode_mask(uint8_t pin) const {
  const uint8_t slot = pin_slot(pin);
  if (slot >= 6) {
    return 0;
  }
  return this->pin_valid_modes[slot] & 0x1F;
}

bool Capabilities::pin_supports_mode(uint8_t pin, uint8_t mode) const {
  if (mode >= kPinModeCount) {
    return false;
  }
  const uint8_t mask = this->pin_mode_mask(pin);
  return mask != 0 && (mask & (1u << mode)) != 0;
}

// ---------------------------------------------------------------------------
// Component lifecycle
// ---------------------------------------------------------------------------

void I2CMicroSDExpansion::setup() {
  ESP_LOGCONFIG(TAG, "Setting up I2C microSD Expansion...");
  if (this->bus_ == nullptr) {
    this->mark_failed(LOG_STR("No I2C bus"));
    return;
  }
  if (!this->discover_()) {
    // Not fatal: a module can be connected or powered after boot, and a failed
    // component is never polled again. loop() keeps scanning instead.
    ESP_LOGW(TAG, "No module answered yet; discovery continues on every update");
    this->publish_unavailable_();
    return;
  }
  if (this->sync_time_) {
    this->sync_clock_from_time();
  }
}

void I2CMicroSDExpansion::update() {
  // Never touch the bus here: update() only schedules work for loop().
  this->refresh_pending_ = true;
  if (this->sync_time_ && this->time_ != nullptr &&
      (!this->clock_synced_ || (millis() - this->last_clock_sync_) >= kClockSyncIntervalMs)) {
    this->clock_sync_pending_ = true;
  }
}

void I2CMicroSDExpansion::loop() {
  if (this->job_.state == OperationState::RUNNING || this->job_.state == OperationState::CANCEL_PENDING ||
      (this->job_.state == OperationState::DETACHED && this->job_step_ != JS_IDLE)) {
    this->step_operation_();
    return;
  }
  if (!this->found_) {
    if (!this->discovery_active_) {
      if (!this->refresh_pending_) {
        return;
      }
      this->refresh_pending_ = false;
      this->start_discovery_scan_();
    }
    this->step_discovery_();
    return;
  }
  if (this->clock_sync_pending_) {
    this->clock_sync_pending_ = false;
    if (this->sync_time_ && this->time_ != nullptr) {
      this->sync_clock_from_time();
    }
    return;
  }
  if (this->refresh_pending_) {
    this->step_housekeeping_();
  }
}

void I2CMicroSDExpansion::dump_config() {
  ESP_LOGCONFIG(TAG, "I2C microSD Expansion:");
  if (!this->found_) {
    ESP_LOGCONFIG(TAG, "  Module: not found");
    return;
  }
  ESP_LOGCONFIG(TAG, "  Address: 0x%02X (%s)", this->address_, this->address_fixed_ ? "configured" : "discovered");
  ESP_LOGCONFIG(TAG, "  Identification: %s", this->banner_);
  ESP_LOGCONFIG(TAG, "  Capabilities frame: %s", this->caps_.valid ? "valid" : "not reported, baseline limits");
  ESP_LOGCONFIG(TAG, "  Limits: path %u B, write block %u B, read block %u B, open files %u",
                static_cast<unsigned>(this->caps_.max_path), static_cast<unsigned>(this->caps_.max_rx_block),
                static_cast<unsigned>(this->caps_.max_tx_block), static_cast<unsigned>(this->caps_.max_open_files));
  ESP_LOGCONFIG(TAG, "  Pin layout: %s, valid mode masks %02X %02X %02X %02X %02X %02X",
                "PA5/PA6/PA7/PA0/PA1/PA4",
                static_cast<unsigned>(this->caps_.pin_valid_modes[0]), static_cast<unsigned>(this->caps_.pin_valid_modes[1]),
                static_cast<unsigned>(this->caps_.pin_valid_modes[2]), static_cast<unsigned>(this->caps_.pin_valid_modes[3]),
                static_cast<unsigned>(this->caps_.pin_valid_modes[4]), static_cast<unsigned>(this->caps_.pin_valid_modes[5]));
  if (this->caps_.valid) {
    ESP_LOGCONFIG(TAG, "  Reported firmware: %u.%u.%u", this->caps_.fw_major, this->caps_.fw_minor, this->caps_.fw_patch);
  }
  ESP_LOGCONFIG(TAG, "  Clock sync: %s", this->sync_time_ && this->time_ != nullptr ? "on" : "off");
}

// ---------------------------------------------------------------------------
// Discovery and configuration
// ---------------------------------------------------------------------------

void I2CMicroSDExpansion::start_discovery_scan_() {
  this->discovery_previous_address_ = this->address_;
  this->discovery_count_ = build_discovery_candidates(
      this->discovery_candidates_, this->address_fixed_ || this->found_, this->address_);
  this->discovery_step_ = 0;
  this->discovery_active_ = true;
}

bool I2CMicroSDExpansion::step_discovery_() {
  if (!this->discovery_active_ || this->discovery_step_ >= this->discovery_count_) {
    this->discovery_active_ = false;
    return false;
  }
  const uint8_t candidate = this->discovery_candidates_[this->discovery_step_++];
  if (this->probe_(candidate)) {
    this->discovery_active_ = false;
    this->accept_discovered_module_(candidate);
    return true;
  }
  this->address_ = this->discovery_previous_address_;
  if (this->discovery_step_ < this->discovery_count_) {
    return false;
  }
  this->discovery_active_ = false;
  this->log_no_module_();
  this->found_ = false;
  this->publish_unavailable_();
  return false;
}

void I2CMicroSDExpansion::accept_discovered_module_(uint8_t address) {
  ESP_LOGI(TAG, "Found the module at 0x%02X", address);
  this->address_ = address;
  this->found_ = true;
  this->failures_ = 0;
  this->discovery_warned_ = false;
  if (this->job_.state == OperationState::DETACHED) {
    this->reset_job_idle_();
  }
  // A module that just restarted has its clock back at the default date.
  // Force the next poll to set it again from the time source.
  this->clock_synced_ = false;
  if (this->read_capabilities_()) {
    ESP_LOGI(TAG, "Capabilities: path %u B, write block %u B, read block %u B",
             static_cast<unsigned>(this->caps_.max_path), static_cast<unsigned>(this->caps_.max_rx_block),
             static_cast<unsigned>(this->caps_.max_tx_block));
  } else {
    ESP_LOGW(TAG, "No usable capabilities frame; using the baseline protocol limits");
  }
  this->publish_banner_();
  this->publish_features_();
}

void I2CMicroSDExpansion::log_no_module_() {
  // Say what to check the first time discovery fails, then keep the log quiet
  // until the module answers again: a node without a module must not print the
  // same paragraph on every poll.
  if (!this->discovery_warned_) {
    this->discovery_warned_ = true;
    if (this->address_fixed_) {
      ESP_LOGW(TAG,
               "Nothing answered at the configured address 0x%02X or in 0x%02X-0x%02X. Check SDA, SCL, GND and power, "
               "and confirm the address saved in the module",
               this->address_, kAddressMin, kAddressMax);
    } else {
      ESP_LOGW(TAG,
               "No module answered in 0x%02X-0x%02X. Check SDA, SCL, GND and power, and look for an unexpected address "
               "in the i2c scan",
               kAddressMin, kAddressMax);
    }
  } else {
    ESP_LOGD(TAG, "Still no module in 0x%02X-0x%02X", kAddressMin, kAddressMax);
  }
}

bool I2CMicroSDExpansion::discover_() {
  const uint8_t previous_address = this->address_;
  uint8_t candidates[8];
  const uint8_t count = build_discovery_candidates(candidates, this->address_fixed_ || this->found_, this->address_);
  for (size_t i = 0; i < count; i++) {
    if (!this->probe_(candidates[i])) {
      continue;
    }
    this->discovery_active_ = false;
    this->accept_discovered_module_(candidates[i]);
    return true;
  }

  // A failed probe leaves address_ on the last candidate it tried. Restore the
  // previous address so the warning and module_address() are not misleading.
  this->address_ = previous_address;
  this->discovery_active_ = false;
  this->log_no_module_();
  this->found_ = false;
  return false;
}

bool I2CMicroSDExpansion::probe_(uint8_t address) {
  this->address_ = address;

  StatusFrame frame;
  if (!this->read_status_(&frame)) {
    return false;
  }
  if (frame.rev != 2 || frame.state > ST_OVERFLOW || frame.error > ERR_OVERFLOW) {
    return false;
  }

  if (!this->read_raw_(CMD_VERSION, reinterpret_cast<uint8_t *>(this->banner_), kBannerBytes)) {
    return false;
  }
  this->banner_[kBannerCapacity - 1] = '\0';
  this->banner_[kBannerBytes] = '\0';
  if (this->banner_[0] != 'v' || this->banner_[1] < '0' || this->banner_[1] > '9') {
    return false;
  }
  if (strstr(this->banner_, "microSD") == nullptr) {
    return false;
  }
  return true;
}

bool I2CMicroSDExpansion::probe_settled_(uint8_t address) {
  // An address change restarts the module's I2C peripheral. It needs a moment
  // before the first frame at the new address lands, so a single probe is not
  // proof that the move failed.
  for (uint8_t attempt = 0; attempt < kAddressSettleTries; attempt++) {
    if (this->probe_(address)) {
      return true;
    }
    delay(kAddressSettleDelayMs);
  }
  return false;
}

bool I2CMicroSDExpansion::read_capabilities_() {
  uint8_t frame[kCapabilityBytes];
  if (!this->read_raw_(CMD_CAPABILITIES, frame, sizeof(frame))) {
    this->caps_ = Capabilities{};
    return false;
  }
  if (frame[0] != 2) {
    ESP_LOGW(TAG, "Capabilities frame reports protocol revision %u", static_cast<unsigned>(frame[0]));
    this->caps_ = Capabilities{};
    return false;
  }
  if (crc16_ccitt(frame, 30) != read_le16(frame + 30)) {
    ESP_LOGW(TAG, "Capabilities frame failed its CRC-16 check");
    this->caps_ = Capabilities{};
    return false;
  }
  if (frame[21] > 1 || frame[22] == 0) {
    ESP_LOGW(TAG, "Capabilities frame is not self-consistent");
    this->caps_ = Capabilities{};
    return false;
  }

  Capabilities caps;
  caps.valid = true;
  caps.fw_major = frame[1];
  caps.fw_minor = frame[2];
  caps.fw_patch = frame[3];
  caps.features_a = read_le32(frame + 4);
  caps.features_b = read_le32(frame + 8);
  caps.max_path = read_le16(frame + 12);
  caps.max_rx_block = read_le16(frame + 14);
  caps.max_tx_block = read_le16(frame + 16);
  caps.expansion_pin_count = frame[18];
  caps.card_detect = frame[19] != 0;
  caps.max_open_files = frame[20];
  caps.storage_mode = frame[21];
  caps.max_name_bytes = frame[22];
  caps.pin_name_scheme = 1;
  bool any_pin_mode = false;
  for (size_t i = 0; i < 6; i++) {
    caps.pin_valid_modes[i] = frame[24 + i] & 0x1F;
    any_pin_mode = any_pin_mode || caps.pin_valid_modes[i] != 0;
  }
  if (!any_pin_mode) {
    if (caps.expansion_pin_count == 6) {
      const uint8_t fallback[6] = {0x1F, 0x1D, 0x1D, 0x0D, 0x0F, 0x1F};
      memcpy(caps.pin_valid_modes, fallback, sizeof(fallback));
    } else {
      memset(caps.pin_valid_modes, 0, sizeof(caps.pin_valid_modes));
    }
  }

  if (caps.max_path == 0 || caps.max_path > kMaxPathBytes) {
    caps.max_path = kMaxPathBytes;
  }
  if (caps.max_rx_block == 0) {
    caps.max_rx_block = 64;
  }
  if (caps.max_rx_block > sizeof(this->tx_) - 1) {
    caps.max_rx_block = sizeof(this->tx_) - 1;
  }
  if (caps.max_tx_block == 0) {
    caps.max_tx_block = 256;
  }
  if (caps.max_tx_block > 256) {
    caps.max_tx_block = 256;
  }
  if (caps.max_open_files == 0) {
    caps.max_open_files = 1;
  }
  this->caps_ = caps;
  return true;
}

// ---------------------------------------------------------------------------
// Wire helpers
// ---------------------------------------------------------------------------

bool I2CMicroSDExpansion::write_raw_(const uint8_t *data, size_t len) {
  if (this->bus_ == nullptr) {
    return false;
  }
  return this->bus_->write(this->address_, data, len) == i2c::ERROR_OK;
}

bool I2CMicroSDExpansion::read_raw_(uint8_t command, uint8_t *data, size_t len) {
  if (this->bus_ == nullptr) {
    return false;
  }
  // One transaction: the command byte, then a repeated START and the reply.
  return this->bus_->write_readv(this->address_, &command, 1, data, len) == i2c::ERROR_OK;
}

bool I2CMicroSDExpansion::read_status_(StatusFrame *frame) {
  uint8_t buffer[12];
  if (!this->read_raw_(CMD_STATUS, buffer, sizeof(buffer))) {
    return false;
  }
  frame->rev = buffer[0];
  frame->state = buffer[1];
  frame->op_done = buffer[2];
  frame->error = buffer[3];
  frame->rx_free = read_le16(buffer + 4);
  frame->tx_avail = read_le16(buffer + 6);
  frame->result = read_le32(buffer + 8);
  return true;
}

bool I2CMicroSDExpansion::wait_op_(uint8_t baseline, uint32_t timeout_ms) {
  const uint32_t start = millis();
  // The last frame the module sent, so a timeout can say what it was doing
  // instead of only that the wait ended.
  uint8_t last_state = 0xFF;
  uint8_t last_error = ERR_NONE;
  while (millis() - start < timeout_ms) {
    StatusFrame frame;
    if (!this->read_status_(&frame)) {
      return false;
    }
    last_state = frame.state;
    last_error = frame.error;
    if (frame.op_done != baseline) {
      // A close can complete while stale prefetched read bytes still keep
      // STATUS in TX_READY; opDone advancing with no error is the contract.
      if ((frame.state == ST_COMPLETE || frame.state == ST_TX_READY) && frame.error == ERR_NONE) {
        this->last_error_ = ERR_NONE;
        return true;
      }
      if (frame.error != ERR_NONE) {
        this->last_error_ = frame.error;
      } else {
        this->last_error_ = static_cast<uint8_t>(ERR_CARD);
      }
      ESP_LOGW(TAG, "Operation failed: state %u, error %u", static_cast<unsigned>(frame.state),
               static_cast<unsigned>(frame.error));
      return false;
    }
    delay(kPollDelayMs);
  }
  ESP_LOGW(TAG, "Operation did not complete within %u ms (state %u, error %u)",
           static_cast<unsigned>(timeout_ms), static_cast<unsigned>(last_state), static_cast<unsigned>(last_error));
  this->last_error_ = ERR_CARD;
  return false;
}

bool I2CMicroSDExpansion::send_ack_(const uint8_t *data, size_t len) {
  // Commands that only change module state or stage bytes complete no
  // operation. Their whole result is the bus answer: ACK means the module took
  // them, NACK means it did not.
  if (!this->write_raw_(data, len)) {
    this->last_error_ = ERR_INVALID;
    return false;
  }
  return true;
}

bool I2CMicroSDExpansion::start_command_(const uint8_t *data, size_t len) {
  if (!this->write_raw_(data, len)) {
    this->last_error_ = ERR_CARD;
    return false;
  }
  return true;
}

bool I2CMicroSDExpansion::send_ack_nonblocking_(const uint8_t *data, size_t len) {
  return this->start_command_(data, len);
}

bool I2CMicroSDExpansion::submit_(const uint8_t *buffer, size_t len, uint32_t timeout_ms) {
  StatusFrame frame;
  // A failed pre-read must never fall back to zero: a recovered module would
  // then report the next operation's completion as this one's.
  if (!this->read_status_(&frame)) {
    ESP_LOGW(TAG, "Cannot read STATUS before submitting a command");
    this->last_error_ = ERR_INVALID;
    return false;
  }
  const uint8_t baseline = frame.op_done;
  if (!this->write_raw_(buffer, len)) {
    this->last_error_ = ERR_CARD;
    return false;
  }
  return this->wait_op_(baseline, timeout_ms);
}

bool I2CMicroSDExpansion::submit_command_(uint8_t command, uint32_t timeout_ms) {
  this->tx_[0] = command;
  return this->submit_(this->tx_, 1, timeout_ms);
}

bool I2CMicroSDExpansion::path_frame_(uint8_t command, const char *path, size_t *out_len) {
  if (path == nullptr) {
    ESP_LOGW(TAG, "Empty path");
    this->last_error_ = ERR_INVALID;
    return false;
  }
  const size_t len = strlen(path);
  if (len == 0) {
    ESP_LOGW(TAG, "Empty path");
    this->last_error_ = ERR_INVALID;
    return false;
  }
  if (len > this->caps_.max_path) {
    ESP_LOGW(TAG, "Path is %u bytes; the module accepts %u", static_cast<unsigned>(len),
             static_cast<unsigned>(this->caps_.max_path));
    this->last_error_ = ERR_INVALID;
    return false;
  }
  if (len + 2 > sizeof(this->tx_)) {
    ESP_LOGW(TAG, "Path is %u bytes; the transaction buffer holds %u", static_cast<unsigned>(len),
             static_cast<unsigned>(sizeof(this->tx_) - 2));
    this->last_error_ = ERR_INVALID;
    return false;
  }
  // The path is a NUL-terminated string; the module takes the NUL as its end.
  this->tx_[0] = command;
  memcpy(this->tx_ + 1, path, len);
  this->tx_[len + 1] = 0;
  *out_len = len + 2;
  return true;
}

bool I2CMicroSDExpansion::open_(uint8_t command, const char *path) {
  size_t len = 0;
  if (!this->path_frame_(command, path, &len)) {
    return false;
  }
  if (command == CMD_FILENAME) {
    // FILENAME only stores the path for the query that follows. It starts no
    // operation, so no completion counter ever advances for it: waiting for
    // one would hold every file query until its timeout.
    return this->send_ack_(this->tx_, len);
  }
  return this->submit_(this->tx_, len, kOpTimeoutMs);
}

bool I2CMicroSDExpansion::legacy_query_(uint8_t command, const char *path, uint32_t *result) {
  if (!this->open_(CMD_FILENAME, path)) {
    return false;
  }
  if (!this->submit_command_(command, kOpTimeoutMs)) {
    return false;
  }
  StatusFrame frame;
  if (!this->read_status_(&frame)) {
    return false;
  }
  *result = frame.result;
  return true;
}

bool I2CMicroSDExpansion::file_mode_allowed_() {
  if (this->caps_.valid && this->caps_.storage_mode != 0) {
    this->last_error_ = ERR_WRONG_MODE;
    return false;
  }
  return true;
}

bool I2CMicroSDExpansion::pending_op_blocked_() {
  if (this->operation_busy()) {
    this->last_error_ = ERR_INVALID;
    return true;
  }
  return false;
}

bool I2CMicroSDExpansion::optional_a_allowed_(uint32_t mask) {
  if (this->caps_.valid && (this->caps_.features_a & mask) == 0) {
    this->last_error_ = ERR_UNSUPPORTED;
    return false;
  }
  return true;
}

bool I2CMicroSDExpansion::ready_() const {
  if (this->bus_ == nullptr || !this->found_) {
    ESP_LOGW(TAG, "No module available");
    return false;
  }
  return true;
}

// ---------------------------------------------------------------------------
// File API
// ---------------------------------------------------------------------------

bool I2CMicroSDExpansion::write_block_(const uint8_t *data, size_t len) {
  // A WRITE only stages bytes: it completes no operation, so there is no
  // counter to wait for. The module NACKs a block while its RX buffers are
  // full, which is flow control and not a failure, so the same block is sent
  // again until the module takes it.
  const uint32_t start = millis();
  while (!this->write_raw_(data, len)) {
    StatusFrame frame;
    if (this->read_status_(&frame) && (frame.state == ST_ERROR || frame.error != ERR_NONE)) {
      this->last_error_ = frame.error != ERR_NONE ? frame.error : static_cast<uint8_t>(ERR_CARD);
      ESP_LOGW(TAG, "Write stopped: state %u, error %u", static_cast<unsigned>(frame.state),
               static_cast<unsigned>(frame.error));
      return false;
    }
    if (millis() - start >= kOpTimeoutMs) {
      ESP_LOGW(TAG, "The module did not take a write block within %u ms", static_cast<unsigned>(kOpTimeoutMs));
      this->last_error_ = ERR_QUEUE;
      return false;
    }
    delay(kPollDelayMs);
  }
  return true;
}

bool I2CMicroSDExpansion::write_file(const char *path, const uint8_t *data, size_t len) {
  if (this->pending_op_blocked_()) {
    return false;
  }
  if (!this->file_mode_allowed_()) {
    return false;
  }
  if (!this->ready_() || !this->close_open_handle_()) {
    return false;
  }
  // The module's committed-byte counter is cumulative, so its value before the
  // write is the baseline a complete commit must pass.
  StatusFrame before;
  if (!this->read_status_(&before)) {
    return false;
  }
  const uint32_t base = before.result;
  if (!this->open_(CMD_OPEN_WRITE, path)) {
    return false;
  }
  // One transaction carries the command byte and the block. The ESPHome I2C bus
  // refuses a transaction longer than its 128-byte buffer, and a refused write
  // only looks like a full module, so the block is capped one byte short of it.
  size_t chunk = this->caps_.max_rx_block;
  if (chunk == 0 || chunk > kMaxBlockBytes) {
    chunk = kMaxBlockBytes;
  }
  size_t offset = 0;
  while (offset < len) {
    size_t block = len - offset;
    if (block > chunk) {
      block = chunk;
    }
    this->tx_[0] = CMD_WRITE;
    memcpy(this->tx_ + 1, data + offset, block);
    if (!this->write_block_(this->tx_, block + 1)) {
      return false;
    }
    offset += block;
  }
  if (!this->submit_command_(CMD_CLOSE_FLUSH, kCommitTimeoutMs)) {
    return false;
  }
  // CLOSE_FLUSH closes the file, so the counter now reports what reached the
  // card. A short commit is a failed write, not a slow one.
  StatusFrame after;
  if (this->read_status_(&after) && static_cast<uint32_t>(after.result - base) < static_cast<uint32_t>(len)) {
    ESP_LOGW(TAG, "The module committed %lu of %u bytes",
             static_cast<unsigned long>(after.result - base), static_cast<unsigned>(len));
    this->last_error_ = ERR_CARD;
    return false;
  }
  return true;
}

bool I2CMicroSDExpansion::append_file(const char *path, const uint8_t *data, size_t len) {
  if (this->pending_op_blocked_()) {
    return false;
  }
  if (!this->file_mode_allowed_()) {
    return false;
  }
  if (!this->ready_() || !this->close_open_handle_()) {
    return false;
  }
  size_t chunk = this->caps_.max_rx_block;
  if (chunk == 0 || chunk > kMaxBlockBytes) {
    chunk = kMaxBlockBytes;
  }
  size_t offset = 0;
  do {
    size_t block = len - offset;
    if (block > chunk) {
      block = chunk;
    }
    // APPEND_FILE carries the payload alone and uses the stored filename; set
    // the filename before every chunk so a failed call cannot inherit another.
    size_t path_len = 0;
    if (!this->path_frame_(CMD_FILENAME, path, &path_len) ||
        !this->send_ack_(this->tx_, path_len)) {
      return false;
    }
    if (block + 1 > sizeof(this->tx_)) {
      ESP_LOGW(TAG, "Append block does not fit the transaction buffer");
      return false;
    }
    this->tx_[0] = CMD_APPEND_FILE;
    memcpy(this->tx_ + 1, data + offset, block);
    if (!this->submit_(this->tx_, block + 1, kCommitTimeoutMs)) {
      return false;
    }
    offset += block;
  } while (offset < len);
  return true;
}

bool I2CMicroSDExpansion::read_file(const char *path, uint8_t *buffer, size_t capacity, size_t *read_len) {
  if (read_len != nullptr) {
    *read_len = 0;
  }
  if (this->pending_op_blocked_()) {
    return false;
  }
  if (!this->file_mode_allowed_()) {
    return false;
  }
  if (!this->ready_()) {
    return false;
  }
  if (read_len == nullptr || !this->close_open_handle_()) {
    return false;
  }
  *read_len = 0;
  if (!this->open_(CMD_OPEN_READ, path)) {
    return false;
  }

  // The stream is drained in chunks, and every chunk starts with a request:
  // READ carries no payload, the module stages the next block, and the block
  // size is the txAvail field of STATUS. Asking first and draining second is
  // the order the protocol requires; a read of the bus without a request only
  // returns empty staging.
  // A bare request starts the stream, so the first block is staged before the
  // first drain.
  this->tx_[0] = CMD_READ;
  if (!this->send_ack_(this->tx_, 1)) {
    return false;
  }
  const uint32_t start = millis();
  size_t offset = 0;
  // A read ends in one of three clean ways: the module says COMPLETE, the
  // caller's capacity is full, or the buffer is. A budget expiry is none of
  // them, so it is tracked separately and reported as a failure.
  bool complete = false;
  while (millis() - start < kReadTimeoutMs) {
    StatusFrame frame;
    if (!this->read_status_(&frame)) {
      return false;
    }
    if (frame.state == ST_ERROR) {
      this->last_error_ = frame.error != ERR_NONE ? frame.error : static_cast<uint8_t>(ERR_CARD);
      return false;
    }
    if (frame.tx_avail == 0) {
      if (frame.state == ST_COMPLETE) {
        complete = true;
        break;
      }
      delay(kPollDelayMs);
      continue;
    }
    if (offset >= capacity) {
      complete = true;  // the caller asked for this many bytes and got them
      break;
    }
    size_t available = frame.tx_avail;
    if (this->caps_.max_tx_block != 0 && available > this->caps_.max_tx_block) {
      available = this->caps_.max_tx_block;
    }
    if (available > kMaxBlockBytes) {
      available = kMaxBlockBytes;
    }
    if (available > capacity - offset) {
      available = capacity - offset;
    }
    // The request and the drain are one transaction with a repeated START: the
    // module serves the staged block there, and a plain read returns nothing.
    if (!this->read_raw_(CMD_READ, buffer + offset, available)) {
      this->last_error_ = ERR_CARD;
      return false;
    }
    offset += available;
  }

  // OPEN_READ leaves the file open, and the module holds one file at a time, so
  // close it even when the buffer filled before the end of the file. The data
  // already read stays valid when the close fails.
  this->tx_[0] = CMD_CLOSE_FLUSH;
  if (!this->submit_(this->tx_, 1, kCommitTimeoutMs)) {
    ESP_LOGW(TAG, "Read finished but the file did not close");
  }

  *read_len = offset;
  if (!complete) {
    // The bytes read so far are valid, but the stream was cut short: a slow
    // card or a busy module must not look like the end of the file.
    ESP_LOGW(TAG, "Read stopped at the timeout after %u bytes (budget %u ms)",
             static_cast<unsigned>(offset), static_cast<unsigned>(kReadTimeoutMs));
    this->last_error_ = ERR_CARD;
    return false;
  }
  return true;
}

bool I2CMicroSDExpansion::remove_file(const char *path) {
  if (this->pending_op_blocked_() || this->file_open_) {
    this->last_error_ = ERR_INVALID;
    return false;
  }
  if (!this->file_mode_allowed_()) {
    return false;
  }
  if (!this->ready_()) {
    return false;
  }
  if (!this->open_(CMD_FILENAME, path)) {
    return false;
  }
  return this->submit_command_(CMD_REMOVE_FILE, kOpTimeoutMs);
}

bool I2CMicroSDExpansion::make_dir(const char *path) {
  if (this->pending_op_blocked_() || this->file_open_) {
    this->last_error_ = ERR_INVALID;
    return false;
  }
  if (!this->file_mode_allowed_()) {
    return false;
  }
  if (!this->ready_()) {
    return false;
  }
  if (!this->open_(CMD_FILENAME, path)) {
    return false;
  }
  return this->submit_command_(CMD_MAKE_DIR, kOpTimeoutMs);
}

bool I2CMicroSDExpansion::remove_dir(const char *path) {
  if (this->pending_op_blocked_() || this->file_open_) {
    this->last_error_ = ERR_INVALID;
    return false;
  }
  if (!this->file_mode_allowed_()) {
    return false;
  }
  if (!this->ready_()) {
    return false;
  }
  if (!this->open_(CMD_FILENAME, path)) {
    return false;
  }
  return this->submit_command_(CMD_REMOVE_DIR, kOpTimeoutMs);
}

bool I2CMicroSDExpansion::file_exists(const char *path, bool *exists) {
  if (exists != nullptr) {
    *exists = false;
  }
  if (this->pending_op_blocked_() || this->metadata_query_blocked_()) {
    this->last_error_ = ERR_INVALID;
    return false;
  }
  if (!this->file_mode_allowed_()) {
    return false;
  }
  if (exists == nullptr) {
    return false;
  }
  uint32_t result = 0;
  if (!this->legacy_query_(CMD_FILE_EXISTS, path, &result)) {
    return false;
  }
  *exists = result != 0;
  return true;
}

bool I2CMicroSDExpansion::file_size(const char *path, uint32_t *size) {
  if (size != nullptr) {
    *size = 0;
  }
  if (this->pending_op_blocked_() || this->metadata_query_blocked_()) {
    this->last_error_ = ERR_INVALID;
    return false;
  }
  if (!this->file_mode_allowed_()) {
    return false;
  }
  if (size == nullptr) {
    return false;
  }
  return this->legacy_query_(CMD_FILE_SIZE, path, size);
}

bool I2CMicroSDExpansion::file_size64(const char *path, uint64_t *size) {
  if (size != nullptr) {
    *size = 0;
  }
  if (this->pending_op_blocked_() || this->metadata_query_blocked_()) {
    this->last_error_ = ERR_INVALID;
    return false;
  }
  if (!this->file_mode_allowed_()) {
    return false;
  }
  if (!this->optional_a_allowed_(1UL << 2)) {
    return false;
  }
  if (size == nullptr || !this->ready_()) {
    return false;
  }
  size_t len = 0;
  if (!this->path_frame_(CMD_FILE_SIZE64, path, &len)) {
    return false;
  }
  if (!this->submit_(this->tx_, len, kOpTimeoutMs)) {
    return false;
  }
  uint8_t buffer[8];
  if (!this->read_raw_(CMD_FILE_SIZE64, buffer, sizeof(buffer))) {
    this->last_error_ = ERR_CARD;
    return false;
  }
  *size = read_le64(buffer);
  return true;
}

void I2CMicroSDExpansion::clear_file_state_() {
  this->file_open_ = false;
  this->read_only_ = false;
  this->read_started_ = false;
  this->written_ = 0;
}

bool I2CMicroSDExpansion::close_open_handle_() {
  if (!this->file_open_) {
    return true;
  }
  return this->close();
}

bool I2CMicroSDExpansion::open_write(const char *path) {
  if (this->pending_op_blocked_()) {
    return false;
  }
  if (!this->file_mode_allowed_()) {
    return false;
  }
  if (!this->ready_() || !this->close_open_handle_()) {
    return false;
  }
  if (!this->open_(CMD_OPEN_WRITE, path)) {
    return false;
  }
  this->file_open_ = true;
  this->read_only_ = false;
  this->read_started_ = false;
  this->written_ = 0;
  this->cursor_ = 0;
  this->cursor_valid_ = true;
  this->cursor_ms_ = millis();
  return true;
}

bool I2CMicroSDExpansion::open_read(const char *path) {
  if (this->pending_op_blocked_()) {
    return false;
  }
  if (!this->file_mode_allowed_()) {
    return false;
  }
  if (!this->ready_() || !this->close_open_handle_()) {
    return false;
  }
  if (!this->open_(CMD_OPEN_READ, path)) {
    return false;
  }
  this->file_open_ = true;
  this->read_only_ = true;
  this->read_started_ = false;
  this->written_ = 0;
  this->cursor_ = 0;
  this->cursor_valid_ = true;
  this->cursor_ms_ = millis();
  return true;
}

bool I2CMicroSDExpansion::open_read_write(const char *path) {
  if (this->pending_op_blocked_()) {
    return false;
  }
  if (!this->file_mode_allowed_()) {
    return false;
  }
  if (!this->optional_a_allowed_(1UL << 2)) {
    return false;
  }
  if (!this->ready_() || !this->close_open_handle_()) {
    return false;
  }
  if (!this->open_(CMD_OPEN_RDWR, path)) {
    return false;
  }
  this->file_open_ = true;
  this->read_only_ = false;
  this->read_started_ = false;
  this->written_ = 0;
  // OPEN_RDWR resumes the saved cursor for the same path and starts at 0 for
  // another path; query TELL before trusting position().
  this->cursor_ = 0;
  this->cursor_valid_ = false;
  this->cursor_ms_ = millis();
  return true;
}

bool I2CMicroSDExpansion::read(uint8_t *buffer, size_t capacity, size_t *read_len) {
  if (read_len != nullptr) {
    *read_len = 0;
  }
  if (this->pending_op_blocked_()) {
    return false;
  }
  if (!this->ready_() || read_len == nullptr || (buffer == nullptr && capacity > 0)) {
    return false;
  }
  *read_len = 0;
  if (!this->file_open_) {
    this->last_error_ = ERR_NO_FILE;
    return false;
  }
  if (capacity == 0) {
    return true;
  }
  if (!this->read_started_) {
    // The stream is primed on the first read, not at open, so a seek between
    // open_read() and read() is accepted by the module.
    this->tx_[0] = CMD_READ;
    if (!this->send_ack_(this->tx_, 1)) {
      const uint8_t prime_error = this->last_error_ != ERR_NONE ? this->last_error_ : static_cast<uint8_t>(ERR_CARD);
      this->tx_[0] = CMD_CLOSE_FLUSH;
      this->submit_(this->tx_, 1, kCommitTimeoutMs);
      this->last_error_ = prime_error;
      this->clear_file_state_();
      return false;
    }
    this->read_started_ = true;
    this->cursor_valid_ = false;
  }
  const uint32_t start = millis();
  size_t offset = 0;
  bool complete = false;
  while (millis() - start < kReadTimeoutMs) {
    StatusFrame frame;
    if (!this->read_status_(&frame)) {
      this->last_error_ = ERR_CARD;
      *read_len = offset;
      return false;
    }
    if (frame.state == ST_ERROR) {
      this->last_error_ = frame.error != ERR_NONE ? frame.error : static_cast<uint8_t>(ERR_CARD);
      *read_len = offset;
      return false;
    }
    if (frame.tx_avail == 0) {
      if (frame.state == ST_COMPLETE) {
        complete = true;
        break;
      }
      delay(kPollDelayMs);
      continue;
    }
    if (offset >= capacity) {
      break;
    }
    size_t available = frame.tx_avail;
    if (this->caps_.max_tx_block != 0 && available > this->caps_.max_tx_block) {
      available = this->caps_.max_tx_block;
    }
    if (available > kMaxBlockBytes) {
      available = kMaxBlockBytes;
    }
    if (available > capacity - offset) {
      available = capacity - offset;
    }
    if (!this->read_raw_(CMD_READ, buffer + offset, available)) {
      this->last_error_ = ERR_CARD;
      *read_len = offset;
      return false;
    }
    offset += available;
    if (offset >= capacity) {
      break;
    }
  }
  *read_len = offset;
  this->cursor_valid_ = false;
  this->cursor_ms_ = millis();
  if (offset >= capacity) {
    return true;
  }
  if (!complete) {
    ESP_LOGW(TAG, "Read stopped at the timeout after %u bytes (budget %u ms)",
             static_cast<unsigned>(offset), static_cast<unsigned>(kReadTimeoutMs));
    this->last_error_ = ERR_CARD;
    return false;
  }
  return true;
}

bool I2CMicroSDExpansion::write(const uint8_t *data, size_t len) {
  if (this->pending_op_blocked_()) {
    return false;
  }
  if (!this->ready_()) {
    return false;
  }
  if (!this->file_open_) {
    this->last_error_ = ERR_NO_FILE;
    return false;
  }
  if (this->read_only_ || this->read_started_) {
    this->last_error_ = ERR_INVALID;
    return false;
  }
  if (len == 0) {
    return true;
  }
  if (data == nullptr) {
    this->last_error_ = ERR_INVALID;
    return false;
  }
  size_t chunk = this->caps_.max_rx_block;
  if (chunk == 0 || chunk > kMaxBlockBytes) {
    chunk = kMaxBlockBytes;
  }
  size_t offset = 0;
  while (offset < len) {
    size_t block = len - offset;
    if (block > chunk) {
      block = chunk;
    }
    this->tx_[0] = CMD_WRITE;
    memcpy(this->tx_ + 1, data + offset, block);
    if (!this->write_block_(this->tx_, block + 1)) {
      return false;
    }
    offset += block;
    this->written_ += static_cast<uint32_t>(block);
  }
  if (this->cursor_valid_) {
    this->cursor_ += static_cast<uint64_t>(len);
  }
  this->cursor_ms_ = millis();
  return true;
}

bool I2CMicroSDExpansion::seek(uint64_t offset, uint8_t origin) {
  if (this->pending_op_blocked_()) {
    return false;
  }
  if (!this->file_mode_allowed_()) {
    return false;
  }
  if (!this->optional_a_allowed_(1UL << 2)) {
    return false;
  }
  if (origin != SEEK_ORIGIN_START) {
    ESP_LOGW(TAG, "Unsupported seek origin %u", static_cast<unsigned>(origin));
    this->last_error_ = ERR_INVALID;
    return false;
  }
  if (!this->ready_()) {
    return false;
  }
  if (!this->file_open_) {
    this->last_error_ = ERR_NO_FILE;
    return false;
  }
  this->tx_[0] = CMD_SEEK;
  write_le64(this->tx_ + 1, offset);
  this->tx_[9] = origin;
  if (!this->submit_(this->tx_, 10, kOpTimeoutMs)) {
    return false;
  }
  this->read_started_ = false;
  this->cursor_ = offset;
  this->cursor_valid_ = true;
  this->cursor_ms_ = millis();
  return true;
}

bool I2CMicroSDExpansion::tell(uint64_t *cursor) {
  if (this->pending_op_blocked_()) {
    return false;
  }
  if (!this->file_mode_allowed_()) {
    return false;
  }
  if (!this->optional_a_allowed_(1UL << 3)) {
    return false;
  }
  if (cursor == nullptr || !this->ready_()) {
    return false;
  }
  uint8_t buffer[8];
  if (!this->read_raw_(CMD_TELL, buffer, sizeof(buffer))) {
    this->last_error_ = ERR_CARD;
    return false;
  }
  this->cursor_ = read_le64(buffer);
  this->cursor_valid_ = true;
  this->cursor_ms_ = millis();
  this->last_error_ = ERR_NONE;
  *cursor = this->cursor_;
  return true;
}

uint64_t I2CMicroSDExpansion::position() {
  if (!this->file_mode_allowed_()) {
    return 0;
  }
  if (!this->found_ || this->bus_ == nullptr) {
    return this->cursor_;
  }
  if (!this->cursor_valid_ || (millis() - this->cursor_ms_) > kCursorRefreshMs) {
    uint64_t cursor = this->cursor_;
    if (this->tell(&cursor)) {
      return cursor;
    }
  }
  return this->cursor_;
}

bool I2CMicroSDExpansion::close() {
  if (this->pending_op_blocked_()) {
    return false;
  }
  if (!this->ready_()) {
    return false;
  }
  if (!this->file_open_) {
    return true;
  }
  this->tx_[0] = CMD_CLOSE_FLUSH;
  const bool ok = this->submit_(this->tx_, 1, kCommitTimeoutMs);
  this->clear_file_state_();
  this->cursor_ms_ = millis();
  return ok;
}

// ---------------------------------------------------------------------------
// Housekeeping
// ---------------------------------------------------------------------------

bool I2CMicroSDExpansion::set_clock(uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute,
                                    uint8_t second) {
  if (!this->ready_()) {
    return false;
  }
  if (year < 2000 || year > 2255 || month < 1 || month > 12 || day < 1 || day > 31 || hour > 23 || minute > 59 ||
      second > 59) {
    ESP_LOGW(TAG, "Date or time out of range");
    this->last_error_ = ERR_INVALID;
    return false;
  }
  this->tx_[0] = CMD_CLOCK;
  this->tx_[1] = static_cast<uint8_t>(year - 2000);
  this->tx_[2] = month;
  this->tx_[3] = day;
  this->tx_[4] = hour;
  this->tx_[5] = minute;
  this->tx_[6] = second;
  // The clock write is state only: it completes no operation.
  return this->send_ack_(this->tx_, 7);
}

bool I2CMicroSDExpansion::read_clock(uint16_t *year, uint8_t *month, uint8_t *day, uint8_t *hour, uint8_t *minute,
                                     uint8_t *second) {
  uint8_t buffer[6];
  if (!this->read_raw_(CMD_CLOCK, buffer, sizeof(buffer))) {
    return false;
  }
  if (year != nullptr) {
    *year = static_cast<uint16_t>(2000 + buffer[0]);
  }
  if (month != nullptr) {
    *month = buffer[1];
  }
  if (day != nullptr) {
    *day = buffer[2];
  }
  if (hour != nullptr) {
    *hour = buffer[3];
  }
  if (minute != nullptr) {
    *minute = buffer[4];
  }
  if (second != nullptr) {
    *second = buffer[5];
  }
  return true;
}

bool I2CMicroSDExpansion::sync_clock_from_time() {
#ifdef USE_TIME
  if (this->time_ == nullptr || !this->found_) {
    return false;
  }
  auto now = this->time_->now();
  if (!now.is_valid()) {
    ESP_LOGD(TAG, "Time source is not valid yet");
    return false;
  }
  const bool ok = this->set_clock(now.year, now.month, now.day_of_month, now.hour, now.minute, now.second);
  if (ok) {
    this->last_clock_sync_ = millis();
    this->clock_synced_ = true;
  }
  return ok;
#else
  ESP_LOGD(TAG, "No time component is configured; the module clock is left alone");
  return false;
#endif
}

bool I2CMicroSDExpansion::reboot() {
  if (!this->ready_()) {
    return false;
  }
  // A bare write, not a queued command: the module stops answering while it
  // restarts, and this is also the way back when the command queue is latched
  // after bad traffic and every other command returns an error.
  this->tx_[0] = CMD_REBOOT;
  if (!this->write_raw_(this->tx_, 1)) {
    return false;
  }
  // Reboot abandons queued work and drops every cached capability frame.
  this->clear_file_state_();
  if (this->operation_busy()) {
    this->reset_job_idle_();
  }
  this->caps_ = Capabilities{};
  this->banner_[0] = '\0';
  // The module is gone for a moment; publish that state now and let discovery
  // find it again on a later poll. Waiting for a failed poll can race the
  // module's return, leaving stale entities on screen.
  this->found_ = false;
  this->failures_ = 0;
  this->clock_synced_ = false;
  this->discovery_active_ = false;
  this->discovery_step_ = 0;
  this->publish_unavailable_();
  return true;
}

bool I2CMicroSDExpansion::save_config() {
  if (!this->ready_()) {
    return false;
  }
  // The EEPROM write completes no operation on the module's op counter.
  this->tx_[0] = CMD_SAVE_EEPROM;
  return this->send_ack_(this->tx_, 1);
}

bool I2CMicroSDExpansion::change_address(uint8_t new_address) {
  if (new_address < kAddressMin || new_address > kAddressMax) {
    ESP_LOGW(TAG, "0x%02X is outside the address range 0x%02X-0x%02X", static_cast<unsigned>(new_address),
             static_cast<unsigned>(kAddressMin), static_cast<unsigned>(kAddressMax));
    this->last_error_ = ERR_INVALID;
    return false;
  }
  if (!this->ready_()) {
    return false;
  }
  if (new_address == this->address_) {
    ESP_LOGI(TAG, "Module is already at 0x%02X", static_cast<unsigned>(new_address));
    return true;
  }
  const uint8_t previous = this->address_;
  this->tx_[0] = CMD_SET_ADDRESS;
  this->tx_[1] = new_address;
  // No completion wait here: the module answers at the old address for the last
  // time in this very write, so a STATUS poll would miss it. The new address is
  // proven by probing it instead.
  if (!this->write_raw_(this->tx_, 2)) {
    ESP_LOGW(TAG, "Module did not accept the move to 0x%02X", static_cast<unsigned>(new_address));
    return false;
  }
  if (!this->probe_settled_(new_address)) {
    // A module that refused the command is still at the old address. Say where
    // it is instead of leaving the hub pointing at a silent address.
    this->found_ = this->probe_settled_(previous);
    ESP_LOGW(TAG, "No answer at 0x%02X after the move; the module is %s at 0x%02X",
             static_cast<unsigned>(new_address), this->found_ ? "still" : "not", static_cast<unsigned>(previous));
    return false;
  }
  this->address_fixed_ = true;
  this->tx_[0] = CMD_SAVE_EEPROM;
  if (!this->send_ack_(this->tx_, 1)) {
    ESP_LOGW(TAG, "Moved to 0x%02X but the save failed; a module reset returns it to the old address",
             static_cast<unsigned>(new_address));
    return false;
  }
  ESP_LOGI(TAG, "Module moved to 0x%02X and the address was saved", static_cast<unsigned>(new_address));
  return true;
}

bool I2CMicroSDExpansion::format_card(uint8_t mode) {
  if (this->pending_op_blocked_() || this->file_open_) {
    this->last_error_ = ERR_INVALID;
    return false;
  }
  if (!this->file_mode_allowed_()) {
    return false;
  }
  if (mode > 2) {
    ESP_LOGW(TAG, "Unknown format mode %u", static_cast<unsigned>(mode));
    this->last_error_ = ERR_INVALID;
    return false;
  }
  if (!this->ready_()) {
    return false;
  }
  this->tx_[0] = CMD_FORMAT;
  this->tx_[1] = mode;
  return this->submit_(this->tx_, 2, kFormatTimeoutMs);
}

// ---------------------------------------------------------------------------
// Expansion pins
// ---------------------------------------------------------------------------

bool I2CMicroSDExpansion::pin_command_(uint8_t pin, bool control, uint8_t value) {
  uint8_t command = 0;
  switch (pin) {
    case PIN_PA5:
      command = control ? CMD_PA5_CONTROL : CMD_PA5_SET_MODE;
      break;
    case PIN_PA6:
      command = control ? CMD_PA6_CONTROL : CMD_PA6_SET_MODE;
      break;
    case PIN_PA7:
      command = control ? CMD_PA7_CONTROL : CMD_PA7_SET_MODE;
      break;
    case PIN_PA0:
      command = control ? CMD_PA0_CONTROL : CMD_PA0_SET_MODE;
      break;
    case PIN_PA1:
      command = control ? CMD_PA1_CONTROL : CMD_PA1_SET_MODE;
      break;
    case PIN_PA4:
      command = control ? CMD_PA4_CONTROL : CMD_PA4_SET_MODE;
      break;
    default:
      ESP_LOGW(TAG, "Unknown pin %u", static_cast<unsigned>(pin));
      return false;
  }
  if (!this->ready_()) {
    return false;
  }
  this->tx_[0] = command;
  this->tx_[1] = value;
  // Pin commands apply immediately and complete no operation.
  return this->send_ack_(this->tx_, 2);
}

bool I2CMicroSDExpansion::set_pin_mode(uint8_t pin, uint8_t mode) {
  if (mode > PIN_ANALOG_INPUT || !this->caps_.pin_supports_mode(pin, mode)) {
    ESP_LOGW(TAG, "Pin %u (%s) does not support mode %u", static_cast<unsigned>(pin), this->caps_.pin_name(pin),
             static_cast<unsigned>(mode));
    this->last_error_ = ERR_INVALID;
    return false;
  }
  return this->pin_command_(pin, false, mode);
}

bool I2CMicroSDExpansion::write_pin(uint8_t pin, bool level) {
  if (this->caps_.pin_mode_mask(pin) == 0) {
    ESP_LOGW(TAG, "Pin %u (%s) is not present", static_cast<unsigned>(pin), this->caps_.pin_name(pin));
    this->last_error_ = ERR_INVALID;
    return false;
  }
  return this->pin_command_(pin, true, level ? 1 : 0);
}

bool I2CMicroSDExpansion::pwm_write(uint8_t pin, uint8_t duty) {
  if (!this->caps_.pin_supports_mode(pin, PIN_PWM_OUTPUT)) {
    ESP_LOGW(TAG, "Pin %u (%s) has no PWM", static_cast<unsigned>(pin), this->caps_.pin_name(pin));
    this->last_error_ = ERR_INVALID;
    return false;
  }
  return this->pin_command_(pin, true, duty);
}

// ---------------------------------------------------------------------------
// Module and card information
// ---------------------------------------------------------------------------

bool I2CMicroSDExpansion::card_present(bool *present) {
  uint8_t buffer[1];
  if (!this->read_raw_(CMD_CARD_PRESENT, buffer, sizeof(buffer))) {
    return false;
  }
  *present = buffer[0] != 0;
  return true;
}

bool I2CMicroSDExpansion::card_info(CardInfo *info) {
  if (info == nullptr) {
    return false;
  }
  uint8_t frame[kCardInfoBytes];
  if (!this->read_raw_(CMD_CARD_INFO, frame, sizeof(frame))) {
    return false;
  }
  info->mounted = frame[0] != 0;
  info->fat_type = frame[1];
  info->card_type = frame[2];
  info->sector_count = read_le32(frame + 4);
  info->free_clusters = read_le32(frame + 8);
  info->err_code = read_le16(frame + 12);
  info->err_data = read_le16(frame + 14);
  info->cluster_count = read_le32(frame + 16);
  info->sck_hz = read_le32(frame + 20);
  return true;
}

bool I2CMicroSDExpansion::firmware_banner(char *buffer, size_t capacity) {
  if (buffer == nullptr || capacity == 0 || !this->found_) {
    return false;
  }
  const size_t len = strlen(this->banner_);
  const size_t copy = len < capacity - 1 ? len : capacity - 1;
  memcpy(buffer, this->banner_, copy);
  buffer[copy] = '\0';
  return true;
}

bool I2CMicroSDExpansion::read_temperature_k(uint16_t *kelvin) {
  uint8_t buffer[2];
  if (kelvin == nullptr || !this->read_raw_(CMD_TEMP_READ, buffer, sizeof(buffer))) {
    return false;
  }
  *kelvin = read_le16(buffer);
  return true;
}

bool I2CMicroSDExpansion::module_clock_hz(uint32_t *hz) {
  uint8_t buffer[4];
  if (hz == nullptr) {
    return false;
  }
  *hz = 0;
  if (!this->read_raw_(CMD_MODULE_CLOCK, buffer, sizeof(buffer))) {
    this->last_error_ = ERR_INVALID;
    return false;
  }
  *hz = read_le32(buffer);
  this->last_error_ = ERR_NONE;
  return true;
}

bool I2CMicroSDExpansion::volume_name(char *buffer, size_t capacity) {
  if (buffer == nullptr || capacity == 0) {
    return false;
  }
  uint8_t frame[16];
  if (!this->read_raw_(CMD_VOLUME_NAME, frame, sizeof(frame))) {
    return false;
  }
  frame[sizeof(frame) - 1] = '\0';
  const size_t len = strlen(reinterpret_cast<const char *>(frame));
  const size_t copy = len < capacity - 1 ? len : capacity - 1;
  memcpy(buffer, frame, copy);
  buffer[copy] = '\0';
  return true;
}

// ---------------------------------------------------------------------------
// Queued non-blocking operations
// ---------------------------------------------------------------------------

bool I2CMicroSDExpansion::copy_job_path_(const char *path) {
  if (path == nullptr || path[0] == '\0') {
    this->last_error_ = ERR_INVALID;
    return false;
  }
  const size_t len = strlen(path);
  if (len > this->caps_.max_path || len >= sizeof(this->job_path_)) {
    this->last_error_ = ERR_INVALID;
    return false;
  }
  memcpy(this->job_path_, path, len);
  this->job_path_[len] = 0;
  return true;
}

bool I2CMicroSDExpansion::submit_job_(OperationKind kind, const char *path, const uint8_t *data, size_t len,
                                      uint32_t timeout_ms) {
  if (this->operation_busy()) {
    this->last_error_ = ERR_INVALID;
    return false;
  }
  if (!this->file_mode_allowed_()) {
    return false;
  }
  if (!this->copy_job_path_(path) || !this->ready_()) {
    return false;
  }
  if (len > kQueuedPayloadBytes) {
    this->last_error_ = ERR_OVERFLOW;
    return false;
  }
  if (len > 0 && data == nullptr) {
    this->last_error_ = ERR_INVALID;
    return false;
  }
  if (len > 0) {
    memcpy(this->job_data_, data, len);
  }
  this->job_data_len_ = len;
  this->job_.kind = kind;
  this->job_.state = OperationState::RUNNING;
  this->job_.error = ERR_NONE;
  this->job_.bytes = 0;
  this->job_.overflow = false;
  this->job_.remote_started = false;
  this->job_.durability = OperationDurability::NOT_APPLICABLE;
  this->job_offset_ = 0;
  this->job_chunk_ = 0;
  this->job_param_ = 0;
  this->deadline_ms_ = millis() + timeout_ms;
  this->job_step_ = JS_PRE_STATUS;
  return true;
}

bool I2CMicroSDExpansion::submit_write_file(const char *path, const uint8_t *data, size_t len) {
  return this->submit_job_(OperationKind::WRITE_FILE, path, data, len, kCommitTimeoutMs);
}

bool I2CMicroSDExpansion::submit_append_file(const char *path, const uint8_t *data, size_t len) {
  return this->submit_job_(OperationKind::APPEND_FILE, path, data, len, kCommitTimeoutMs);
}

bool I2CMicroSDExpansion::submit_read_file(const char *path, size_t max_len) {
  if (this->operation_busy()) {
    this->last_error_ = ERR_INVALID;
    return false;
  }
  if (!this->file_mode_allowed_()) {
    return false;
  }
  if (!this->copy_job_path_(path) || !this->ready_()) {
    return false;
  }
  if (max_len > kQueuedPayloadBytes) {
    this->last_error_ = ERR_OVERFLOW;
    return false;
  }
  this->job_.kind = OperationKind::READ_FILE;
  this->job_.state = OperationState::RUNNING;
  this->job_.error = ERR_NONE;
  this->job_.bytes = 0;
  this->job_.overflow = false;
  this->job_.remote_started = false;
  this->job_.durability = OperationDurability::NOT_APPLICABLE;
  this->job_offset_ = 0;
  this->job_chunk_ = 0;
  this->job_max_len_ = max_len;
  this->deadline_ms_ = millis() + kOpTimeoutMs;
  this->job_step_ = JS_PRE_STATUS;
  return true;
}

bool I2CMicroSDExpansion::submit_format_card(uint8_t mode) {
  if (this->operation_busy()) {
    this->last_error_ = ERR_INVALID;
    return false;
  }
  if (!this->file_mode_allowed_()) {
    return false;
  }
  if (mode > 2) {
    this->last_error_ = ERR_INVALID;
    return false;
  }
  if (!this->ready_()) {
    return false;
  }
  this->job_.kind = OperationKind::FORMAT_CARD;
  this->job_.state = OperationState::RUNNING;
  this->job_.error = ERR_NONE;
  this->job_.bytes = 0;
  this->job_.overflow = false;
  this->job_.remote_started = false;
  this->job_.durability = OperationDurability::NOT_APPLICABLE;
  this->job_offset_ = 0;
  this->job_chunk_ = 0;
  this->job_param_ = mode;
  this->deadline_ms_ = millis() + kFormatTimeoutMs;
  this->job_step_ = JS_PRE_STATUS;
  return true;
}

void I2CMicroSDExpansion::cancel_operation() {
  if (this->job_.state != OperationState::RUNNING) {
    return;
  }
  if (!this->job_.remote_started) {
    this->job_.bytes = 0;
    this->finish_cancelled_(ERR_NONE, OperationDurability::NOT_APPLICABLE);
    return;
  }
  if (this->job_.kind == OperationKind::FORMAT_CARD) {
    return;
  }
  if (this->job_.kind == OperationKind::APPEND_FILE && this->job_step_ != JS_APPEND_WAIT) {
    this->job_.bytes = this->job_offset_;
    this->finish_cancelled_(ERR_NONE, OperationDurability::KNOWN);
    return;
  }
  this->job_.state = OperationState::CANCEL_PENDING;
}

void I2CMicroSDExpansion::fail_job_(uint8_t error) {
  ESP_LOGW(TAG, "Queued %s operation failed: state ERROR, error %u", operation_kind_name(this->job_.kind),
           static_cast<unsigned>(error));
  this->job_.state = OperationState::ERROR;
  this->job_.error = error;
  this->last_error_ = error;
  this->job_.durability =
      (this->job_.remote_started &&
       (this->job_.kind == OperationKind::WRITE_FILE || this->job_.kind == OperationKind::APPEND_FILE))
          ? OperationDurability::UNKNOWN
          : OperationDurability::NOT_APPLICABLE;
  this->job_step_ = JS_IDLE;
  this->clear_file_state_();
}

void I2CMicroSDExpansion::finish_job_() {
  this->job_.state = OperationState::DONE;
  this->job_.error = ERR_NONE;
  this->last_error_ = ERR_NONE;
  this->job_.durability = (this->job_.kind == OperationKind::WRITE_FILE ||
                           this->job_.kind == OperationKind::APPEND_FILE)
                              ? OperationDurability::KNOWN
                              : OperationDurability::NOT_APPLICABLE;
  this->job_step_ = JS_IDLE;
}

void I2CMicroSDExpansion::finish_cancelled_(uint8_t error, OperationDurability durability) {
  if (error == ERR_NONE && durability != OperationDurability::UNKNOWN) {
    ESP_LOGI(TAG, "Queued %s operation cancelled: state CANCELLED, error %u, durability %s",
             operation_kind_name(this->job_.kind), static_cast<unsigned>(error), durability_name(durability));
  } else {
    ESP_LOGW(TAG, "Queued %s operation cancelled: state CANCELLED, error %u, durability %s",
             operation_kind_name(this->job_.kind), static_cast<unsigned>(error), durability_name(durability));
  }
  this->job_.state = OperationState::CANCELLED;
  this->job_.error = error;
  this->last_error_ = error;
  this->job_.durability = durability;
  this->job_step_ = JS_IDLE;
  this->clear_file_state_();
}

void I2CMicroSDExpansion::detach_job_(uint8_t error) {
  if (this->job_.state == OperationState::DETACHED) {
    ESP_LOGD(TAG, "Detached %s operation close retry failed: state DETACHED, error %u; next poll retries",
             operation_kind_name(this->job_.kind), static_cast<unsigned>(error));
    this->job_step_ = JS_IDLE;
    this->clear_file_state_();
    return;
  }
  this->job_.state = OperationState::DETACHED;
  this->job_.error = error;
  this->last_error_ = error;
  this->job_.bytes = this->job_offset_;
  this->job_.durability = OperationDurability::UNKNOWN;
  this->job_.remote_started = true;
  this->job_step_ = JS_IDLE;
  this->clear_file_state_();
  ESP_LOGW(TAG,
           "Queued %s operation detached: state DETACHED, error %u, durability UNKNOWN; recovery retries the close "
           "on the next poll, or call reboot()",
           operation_kind_name(this->job_.kind), static_cast<unsigned>(error));
}

void I2CMicroSDExpansion::reset_job_idle_() {
  this->job_.state = OperationState::IDLE;
  this->job_.error = ERR_NONE;
  this->last_error_ = ERR_NONE;
  this->job_.bytes = 0;
  this->job_.overflow = false;
  this->job_.remote_started = false;
  this->job_.durability = OperationDurability::NOT_APPLICABLE;
  this->job_step_ = JS_IDLE;
  this->clear_file_state_();
}

void I2CMicroSDExpansion::step_operation_() {
  const bool recovering = this->job_.state == OperationState::DETACHED;
  if ((this->job_.state != OperationState::RUNNING && this->job_.state != OperationState::CANCEL_PENDING && !recovering) ||
      this->job_step_ == JS_IDLE) {
    return;
  }
  const bool cancelling = this->job_.state == OperationState::CANCEL_PENDING;
  if (static_cast<int32_t>(millis() - this->deadline_ms_) >= 0) {
    if (cancelling || recovering) {
      this->detach_job_(ERR_CARD);
    } else {
      this->fail_job_(ERR_CARD);
    }
    return;
  }
  StatusFrame frame;
  switch (this->job_step_) {
    case JS_PRE_STATUS:
      if (!this->read_status_(&frame)) {
        this->fail_job_(ERR_CARD);
        return;
      }
      this->op_baseline_ = frame.op_done;
      this->job_base_result_ = frame.result;
      switch (this->job_.kind) {
        case OperationKind::WRITE_FILE:
          this->job_step_ = JS_OPEN_CMD;
          break;
        case OperationKind::APPEND_FILE:
          this->job_offset_ = 0;
          this->job_step_ = JS_APPEND_NAME;
          break;
        case OperationKind::READ_FILE:
          this->job_step_ = JS_READ_OPEN_CMD;
          break;
        case OperationKind::FORMAT_CARD:
          this->job_step_ = JS_FORMAT_CMD;
          break;
        default:
          this->fail_job_(ERR_INVALID);
          break;
      }
      return;

    case JS_OPEN_CMD: {
      size_t len = 0;
      if (!this->path_frame_(CMD_OPEN_WRITE, reinterpret_cast<const char *>(this->job_path_), &len)) {
        this->fail_job_(this->last_error_ != ERR_NONE ? this->last_error_ : static_cast<uint8_t>(ERR_INVALID));
        return;
      }
      this->job_.remote_started = true;
      if (!this->start_command_(this->tx_, len)) {
        this->fail_job_(ERR_CARD);
        return;
      }
      this->job_step_ = JS_OPEN_WAIT;
      return;
    }

    case JS_OPEN_WAIT:
      if (!this->read_status_(&frame)) {
        if (cancelling) {
          this->detach_job_(ERR_CARD);
        } else {
          this->fail_job_(ERR_CARD);
        }
        return;
      }
      if (frame.state == ST_ERROR || frame.error != ERR_NONE) {
        uint8_t error = frame.error != ERR_NONE ? frame.error : static_cast<uint8_t>(ERR_CARD);
        if (cancelling) {
          this->finish_cancelled_(error, OperationDurability::KNOWN);
        } else {
          this->fail_job_(error);
        }
        return;
      }
      if (frame.op_done == this->op_baseline_ ||
          (frame.state != ST_COMPLETE && frame.state != ST_TX_READY)) {
        return;
      }
      this->op_baseline_ = frame.op_done;
      this->file_open_ = true;
      this->read_only_ = false;
      this->read_started_ = false;
      this->written_ = 0;
      this->job_offset_ = 0;
      this->job_.bytes = 0;
      this->job_step_ = cancelling ? JS_CANCEL_CLOSE_CMD : JS_WRITE_SEND;
      return;

    case JS_WRITE_SEND: {
      if (cancelling) {
        this->job_step_ = JS_CANCEL_PRE_STATUS;
        return;
      }
      if (this->job_offset_ >= this->job_data_len_) {
        this->job_step_ = JS_WRITE_CLOSE_CMD;
        return;
      }
      size_t chunk = this->caps_.max_rx_block;
      if (chunk == 0 || chunk > kMaxBlockBytes) {
        chunk = kMaxBlockBytes;
      }
      const size_t remaining = this->job_data_len_ - this->job_offset_;
      if (chunk > remaining) {
        chunk = remaining;
      }
      this->tx_[0] = CMD_WRITE;
      memcpy(this->tx_ + 1, this->job_data_ + this->job_offset_, chunk);
      if (!this->write_raw_(this->tx_, chunk + 1)) {
        this->job_step_ = JS_WRITE_STATUS;
        return;
      }
      this->job_offset_ += chunk;
      return;
    }

    case JS_WRITE_STATUS:
      if (cancelling) {
        this->job_step_ = JS_CANCEL_PRE_STATUS;
        return;
      }
      if (!this->read_status_(&frame)) {
        this->fail_job_(ERR_CARD);
        return;
      }
      if (frame.state == ST_ERROR || frame.error != ERR_NONE) {
        this->fail_job_(frame.error != ERR_NONE ? frame.error : static_cast<uint8_t>(ERR_CARD));
        return;
      }
      this->job_step_ = JS_WRITE_SEND;
      return;

    case JS_WRITE_CLOSE_CMD:
      if (cancelling) {
        this->job_step_ = JS_CANCEL_CLOSE_CMD;
        return;
      }
      this->tx_[0] = CMD_CLOSE_FLUSH;
      if (!this->start_command_(this->tx_, 1)) {
        this->fail_job_(ERR_CARD);
        return;
      }
      this->job_step_ = JS_WRITE_CLOSE_WAIT;
      return;

    case JS_WRITE_CLOSE_WAIT:
      if (!this->read_status_(&frame)) {
        if (cancelling) {
          this->detach_job_(ERR_CARD);
        } else {
          this->fail_job_(ERR_CARD);
        }
        return;
      }
      if (frame.state == ST_ERROR || frame.error != ERR_NONE) {
        uint8_t error = frame.error != ERR_NONE ? frame.error : static_cast<uint8_t>(ERR_CARD);
        if (cancelling) {
          this->detach_job_(error);
        } else {
          this->fail_job_(error);
        }
        return;
      }
      if (frame.op_done == this->op_baseline_ ||
          (frame.state != ST_COMPLETE && frame.state != ST_TX_READY)) {
        return;
      }
      if (cancelling) {
        this->job_.bytes = static_cast<uint32_t>(frame.result - this->job_base_result_);
        this->finish_cancelled_(this->job_.error, OperationDurability::KNOWN);
        return;
      }
      if (static_cast<uint32_t>(frame.result - this->job_base_result_) < this->job_data_len_) {
        this->fail_job_(ERR_CARD);
        return;
      }
      this->clear_file_state_();
      this->job_.bytes = this->job_data_len_;
      this->finish_job_();
      return;

    case JS_APPEND_NAME: {
      if (this->job_offset_ >= this->job_data_len_) {
        this->job_.bytes = this->job_data_len_;
        this->finish_job_();
        return;
      }
      size_t len = 0;
      if (!this->path_frame_(CMD_FILENAME, reinterpret_cast<const char *>(this->job_path_), &len)) {
        this->fail_job_(this->last_error_ != ERR_NONE ? this->last_error_ : static_cast<uint8_t>(ERR_INVALID));
        return;
      }
      if (!this->send_ack_nonblocking_(this->tx_, len)) {
        this->fail_job_(ERR_CARD);
        return;
      }
      this->job_step_ = JS_APPEND_SEND;
      return;
    }

    case JS_APPEND_SEND: {
      if (this->job_offset_ >= this->job_data_len_) {
        this->job_.bytes = this->job_data_len_;
        this->finish_job_();
        return;
      }
      size_t chunk = this->caps_.max_rx_block;
      if (chunk == 0 || chunk > kMaxBlockBytes) {
        chunk = kMaxBlockBytes;
      }
      const size_t remaining = this->job_data_len_ - this->job_offset_;
      if (chunk > remaining) {
        chunk = remaining;
      }
      this->tx_[0] = CMD_APPEND_FILE;
      memcpy(this->tx_ + 1, this->job_data_ + this->job_offset_, chunk);
      this->job_.remote_started = true;
      if (!this->start_command_(this->tx_, chunk + 1)) {
        this->fail_job_(ERR_CARD);
        return;
      }
      this->job_chunk_ = chunk;
      this->job_step_ = JS_APPEND_WAIT;
      return;
    }

    case JS_APPEND_WAIT:
      if (!this->read_status_(&frame)) {
        if (cancelling) {
          this->detach_job_(ERR_CARD);
        } else {
          this->fail_job_(ERR_CARD);
        }
        return;
      }
      if (frame.state == ST_ERROR || frame.error != ERR_NONE) {
        uint8_t error = frame.error != ERR_NONE ? frame.error : static_cast<uint8_t>(ERR_CARD);
        if (cancelling) {
          this->job_.bytes = this->job_offset_;
          this->job_.error = error;
          this->finish_cancelled_(error, OperationDurability::UNKNOWN);
        } else {
          this->fail_job_(error);
        }
        return;
      }
      if (frame.op_done == this->op_baseline_ ||
          (frame.state != ST_COMPLETE && frame.state != ST_TX_READY)) {
        return;
      }
      this->op_baseline_ = frame.op_done;
      this->job_offset_ += this->job_chunk_;
      this->job_.bytes = this->job_offset_;
      if (cancelling) {
        this->finish_cancelled_(ERR_NONE, OperationDurability::KNOWN);
      } else if (this->job_offset_ >= this->job_data_len_) {
        this->finish_job_();
      } else {
        this->job_step_ = JS_APPEND_NAME;
      }
      return;

    case JS_READ_OPEN_CMD: {
      size_t len = 0;
      if (!this->path_frame_(CMD_OPEN_READ, reinterpret_cast<const char *>(this->job_path_), &len)) {
        this->fail_job_(this->last_error_ != ERR_NONE ? this->last_error_ : static_cast<uint8_t>(ERR_INVALID));
        return;
      }
      this->job_.remote_started = true;
      if (!this->start_command_(this->tx_, len)) {
        this->fail_job_(ERR_CARD);
        return;
      }
      this->job_step_ = JS_READ_OPEN_WAIT;
      return;
    }

    case JS_READ_OPEN_WAIT:
      if (!this->read_status_(&frame)) {
        if (cancelling) {
          this->detach_job_(ERR_CARD);
        } else {
          this->fail_job_(ERR_CARD);
        }
        return;
      }
      if (frame.state == ST_ERROR || frame.error != ERR_NONE) {
        uint8_t error = frame.error != ERR_NONE ? frame.error : static_cast<uint8_t>(ERR_CARD);
        if (cancelling) {
          this->finish_cancelled_(error, OperationDurability::NOT_APPLICABLE);
        } else {
          this->fail_job_(error);
        }
        return;
      }
      if (frame.op_done == this->op_baseline_ ||
          (frame.state != ST_COMPLETE && frame.state != ST_TX_READY)) {
        return;
      }
      this->op_baseline_ = frame.op_done;
      this->file_open_ = true;
      this->read_only_ = true;
      this->read_started_ = false;
      this->written_ = 0;
      this->job_offset_ = 0;
      this->job_.bytes = 0;
      this->job_step_ = cancelling ? JS_CANCEL_CLOSE_CMD : JS_READ_PRIME;
      return;

    case JS_READ_PRIME:
      if (cancelling) {
        this->job_step_ = JS_CANCEL_PRE_STATUS;
        return;
      }
      this->tx_[0] = CMD_READ;
      if (!this->send_ack_nonblocking_(this->tx_, 1)) {
        this->fail_job_(ERR_CARD);
        return;
      }
      this->read_started_ = true;
      this->job_step_ = JS_READ_PRIME_WAIT;
      return;

    case JS_READ_PRIME_WAIT:
      // OP_READ advances opDone when the stream is ready. Record that advance
      // so the close wait uses the close op's own opDone as its baseline.
      if (!this->read_status_(&frame)) {
        if (cancelling) {
          this->detach_job_(ERR_CARD);
        } else {
          this->fail_job_(ERR_CARD);
        }
        return;
      }
      if (frame.state == ST_ERROR || frame.error != ERR_NONE) {
        uint8_t error = frame.error != ERR_NONE ? frame.error : static_cast<uint8_t>(ERR_CARD);
        if (cancelling) {
          this->job_.error = error;
          this->op_baseline_ = frame.op_done;
          this->job_step_ = JS_CANCEL_CLOSE_CMD;
        } else {
          this->fail_job_(error);
        }
        return;
      }
      if (frame.op_done == this->op_baseline_) {
        return;
      }
      this->op_baseline_ = frame.op_done;
      this->job_step_ = cancelling ? JS_CANCEL_CLOSE_CMD : JS_READ_STATUS;
      return;

    case JS_READ_STATUS:
      if (cancelling) {
        this->job_step_ = JS_CANCEL_PRE_STATUS;
        return;
      }
      if (!this->read_status_(&frame)) {
        this->fail_job_(ERR_CARD);
        return;
      }
      if (frame.state == ST_ERROR || frame.error != ERR_NONE) {
        this->fail_job_(frame.error != ERR_NONE ? frame.error : static_cast<uint8_t>(ERR_CARD));
        return;
      }
      if (this->job_offset_ >= this->job_max_len_) {
        this->job_step_ = JS_READ_CLOSE_CMD;
        return;
      }
      if (frame.tx_avail == 0) {
        if (frame.state == ST_COMPLETE) {
          this->job_step_ = JS_READ_CLOSE_CMD;
        }
        return;
      }
      {
        size_t available = frame.tx_avail;
        if (this->caps_.max_tx_block != 0 && available > this->caps_.max_tx_block) {
          available = this->caps_.max_tx_block;
        }
        if (available > kMaxBlockBytes) {
          available = kMaxBlockBytes;
        }
        if (available > this->job_max_len_ - this->job_offset_) {
          available = this->job_max_len_ - this->job_offset_;
        }
        if (available > kQueuedPayloadBytes - this->job_offset_) {
          available = kQueuedPayloadBytes - this->job_offset_;
        }
        if (available == 0) {
          this->job_step_ = JS_READ_CLOSE_CMD;
          return;
        }
        this->job_chunk_ = available;
        this->job_step_ = JS_READ_DRAIN;
      }
      return;

    case JS_READ_DRAIN:
      if (cancelling) {
        this->job_step_ = JS_CANCEL_PRE_STATUS;
        return;
      }
      if (!this->read_raw_(CMD_READ, this->job_read_ + this->job_offset_, this->job_chunk_)) {
        this->fail_job_(ERR_CARD);
        return;
      }
      this->job_offset_ += this->job_chunk_;
      this->job_.bytes = this->job_offset_;
      this->job_step_ = this->job_offset_ >= this->job_max_len_ ? JS_READ_CLOSE_CMD : JS_READ_STATUS;
      return;

    case JS_READ_CLOSE_CMD:
      if (cancelling) {
        this->job_step_ = JS_CANCEL_CLOSE_CMD;
        return;
      }
      this->tx_[0] = CMD_CLOSE_FLUSH;
      if (!this->start_command_(this->tx_, 1)) {
        this->clear_file_state_();
        this->fail_job_(ERR_CARD);
        return;
      }
      this->job_step_ = JS_READ_CLOSE_WAIT;
      return;

    case JS_READ_CLOSE_WAIT:
      if (!this->read_status_(&frame)) {
        this->clear_file_state_();
        if (cancelling) {
          this->detach_job_(ERR_CARD);
        } else {
          this->fail_job_(ERR_CARD);
        }
        return;
      }
      if (frame.state == ST_ERROR || frame.error != ERR_NONE) {
        uint8_t error = frame.error != ERR_NONE ? frame.error : static_cast<uint8_t>(ERR_CARD);
        this->clear_file_state_();
        if (cancelling) {
          this->detach_job_(error);
        } else {
          this->fail_job_(error);
        }
        return;
      }
      if (frame.op_done == this->op_baseline_ ||
          (frame.state != ST_COMPLETE && frame.state != ST_TX_READY)) {
        return;
      }
      if (cancelling) {
        this->job_.bytes = this->job_offset_;
        this->finish_cancelled_(this->job_.error, OperationDurability::NOT_APPLICABLE);
        return;
      }
      this->clear_file_state_();
      this->job_.bytes = this->job_offset_;
      this->finish_job_();
      return;

    case JS_FORMAT_CMD:
      this->tx_[0] = CMD_FORMAT;
      this->tx_[1] = this->job_param_;
      this->job_.remote_started = true;
      if (!this->start_command_(this->tx_, 2)) {
        this->fail_job_(ERR_CARD);
        return;
      }
      this->job_step_ = JS_FORMAT_WAIT;
      return;

    case JS_FORMAT_WAIT:
      if (!this->read_status_(&frame)) {
        this->fail_job_(ERR_CARD);
        return;
      }
      if (frame.state == ST_ERROR || frame.error != ERR_NONE) {
        this->fail_job_(frame.error != ERR_NONE ? frame.error : static_cast<uint8_t>(ERR_CARD));
        return;
      }
      if (frame.op_done == this->op_baseline_ ||
          (frame.state != ST_COMPLETE && frame.state != ST_TX_READY)) {
        return;
      }
      this->finish_job_();
      return;

    case JS_CANCEL_PRE_STATUS:
      if (!this->read_status_(&frame)) {
        this->detach_job_(ERR_CARD);
        return;
      }
      if ((frame.state == ST_ERROR || frame.error != ERR_NONE) && this->job_.error == ERR_NONE) {
        this->job_.error = frame.error != ERR_NONE ? frame.error : static_cast<uint8_t>(ERR_CARD);
      }
      this->op_baseline_ = frame.op_done;
      this->job_step_ = JS_CANCEL_CLOSE_CMD;
      return;

    case JS_CANCEL_CLOSE_CMD:
      this->tx_[0] = CMD_CLOSE_FLUSH;
      if (!this->start_command_(this->tx_, 1)) {
        this->detach_job_(ERR_CARD);
        return;
      }
      this->job_step_ = JS_CANCEL_CLOSE_WAIT;
      return;

    case JS_CANCEL_CLOSE_WAIT:
      if (!this->read_status_(&frame)) {
        this->detach_job_(ERR_CARD);
        return;
      }
      if (frame.state == ST_ERROR || frame.error != ERR_NONE) {
        if (recovering && frame.op_done == this->op_baseline_) {
          return;
        }
        this->detach_job_(frame.error != ERR_NONE ? frame.error : static_cast<uint8_t>(ERR_CARD));
        return;
      }
      if (frame.op_done == this->op_baseline_ ||
          (frame.state != ST_COMPLETE && frame.state != ST_TX_READY)) {
        return;
      }
      if (recovering) {
        ESP_LOGI(TAG, "Detached %s operation reconciled: state IDLE", operation_kind_name(this->job_.kind));
        this->reset_job_idle_();
        return;
      }
      if (this->job_.kind == OperationKind::WRITE_FILE) {
        this->job_.bytes = static_cast<uint32_t>(frame.result - this->job_base_result_);
        this->finish_cancelled_(this->job_.error, OperationDurability::KNOWN);
        return;
      }
      if (this->job_.kind == OperationKind::READ_FILE) {
        this->job_.bytes = this->job_offset_;
        this->finish_cancelled_(this->job_.error, OperationDurability::NOT_APPLICABLE);
        return;
      }
      this->detach_job_(ERR_CARD);
      return;

    default:
      if (cancelling) {
        this->detach_job_(ERR_INVALID);
      } else {
        this->fail_job_(ERR_INVALID);
      }
      return;
  }
}

// ---------------------------------------------------------------------------
// Incremental housekeeping and unavailable state
// ---------------------------------------------------------------------------

void I2CMicroSDExpansion::publish_unavailable_() {
  if (this->card_free_space_ != nullptr) {
    this->card_free_space_->publish_state(NAN);
  }
  if (this->card_capacity_ != nullptr) {
    this->card_capacity_->publish_state(NAN);
  }
  if (this->card_used_ != nullptr) {
    this->card_used_->publish_state(NAN);
  }
  if (this->temperature_ != nullptr) {
    this->temperature_->publish_state(NAN);
  }
  if (this->module_clock_ != nullptr) {
    this->module_clock_->publish_state(NAN);
  }
  if (this->card_sck_ != nullptr) {
    this->card_sck_->publish_state(NAN);
  }
  if (this->card_present_ != nullptr) {
    this->card_present_->publish_state(false);
  }
  if (this->firmware_version_ != nullptr) {
    this->firmware_version_->publish_state("unknown");
  }
  if (this->card_type_ != nullptr) {
    this->card_type_->publish_state("unknown");
  }
  if (this->volume_name_ != nullptr) {
    this->volume_name_->publish_state("unknown");
  }
  if (this->features_ != nullptr) {
    this->features_->publish_state("unknown");
  }
}

void I2CMicroSDExpansion::mark_unavailable_() {
  if (this->job_.state == OperationState::RUNNING) {
    this->fail_job_(ERR_CARD);
  } else if (this->job_.state == OperationState::CANCEL_PENDING) {
    this->detach_job_(ERR_CARD);
  }
  this->found_ = false;
  this->failures_ = 0;
  this->refresh_pending_ = false;
  this->clock_sync_pending_ = false;
  this->housekeeping_step_ = 0;
  this->discovery_active_ = false;
  this->discovery_step_ = 0;
  this->publish_unavailable_();
}

void I2CMicroSDExpansion::step_housekeeping_() {
  switch (this->housekeeping_step_) {
    case 0: {
      StatusFrame frame;
      if (!this->read_status_(&frame)) {
        if (++this->failures_ >= kFailureLimit) {
          ESP_LOGW(TAG, "Module stopped answering; it will be discovered again");
          this->mark_unavailable_();
        } else {
          this->refresh_pending_ = false;
          this->housekeeping_step_ = 0;
        }
        return;
      }
      this->failures_ = 0;
      if (this->job_.state == OperationState::DETACHED) {
        if (frame.state == ST_IDLE || frame.state == ST_COMPLETE || frame.state == ST_ERROR ||
            frame.state == ST_TX_READY) {
          this->op_baseline_ = frame.op_done;
          this->deadline_ms_ = millis() + kCommitTimeoutMs;
          this->job_step_ = JS_CANCEL_CLOSE_CMD;
        }
        this->refresh_pending_ = false;
        this->housekeeping_step_ = 0;
        return;
      }
      this->housekeeping_step_ = 1;
      return;
    }
    case 1: {
      bool present = false;
      if (this->card_present(&present) && this->card_present_ != nullptr) {
        this->card_present_->publish_state(present);
      }
      this->housekeeping_step_ = 2;
      return;
    }
    case 2: {
      CardInfo info;
      if (this->card_info(&info)) {
        if (this->card_type_ != nullptr) {
          char text[32];
          snprintf(text, sizeof(text), "%s, type %u", fat_type_name(info.fat_type), info.card_type);
          this->card_type_->publish_state(text);
        }
        const uint32_t sector_bytes = 512;
        if (this->card_capacity_ != nullptr && info.sector_count != 0) {
          this->card_capacity_->publish_state(static_cast<float>(static_cast<double>(info.sector_count) * sector_bytes));
        }
        if (info.cluster_count != 0 && info.sector_count != 0) {
          const uint32_t cluster_bytes = (info.sector_count / info.cluster_count) * sector_bytes;
          if (this->card_free_space_ != nullptr) {
            this->card_free_space_->publish_state(
                static_cast<float>(static_cast<double>(info.free_clusters) * cluster_bytes));
          }
          if (this->card_used_ != nullptr && info.free_clusters <= info.cluster_count) {
            const float used = 100.0f * static_cast<float>(info.cluster_count - info.free_clusters) /
                               static_cast<float>(info.cluster_count);
            this->card_used_->publish_state(used);
          }
        }
        if (this->card_sck_ != nullptr && info.sck_hz != 0) {
          this->card_sck_->publish_state(static_cast<float>(info.sck_hz));
        }
      }
      this->housekeeping_step_ = 3;
      return;
    }
    case 3: {
      if (this->volume_name_ != nullptr) {
        char label[16];
        if (this->volume_name(label, sizeof(label))) {
          this->volume_name_->publish_state(label);
        }
      }
      this->housekeeping_step_ = 4;
      return;
    }
    case 4: {
      if (this->temperature_ != nullptr) {
        uint16_t kelvin = 0;
        if (this->read_temperature_k(&kelvin)) {
          this->temperature_->publish_state(static_cast<float>(kelvin) - 273.15f);
        }
      }
      this->housekeeping_step_ = 5;
      return;
    }
    case 5:
    default: {
      if (this->module_clock_ != nullptr) {
        uint32_t hz = 0;
        if (this->module_clock_hz(&hz)) {
          this->module_clock_->publish_state(static_cast<float>(hz));
        }
      }
      this->housekeeping_step_ = 0;
      this->refresh_pending_ = false;
      return;
    }
  }
}

// ---------------------------------------------------------------------------
// Published state
// ---------------------------------------------------------------------------

void I2CMicroSDExpansion::publish_banner_() {
  if (this->firmware_version_ == nullptr || !this->found_) {
    return;
  }
  size_t len = 0;
  while (len < sizeof(this->banner_) && this->banner_[len] != '\0' && this->banner_[len] != '\n') {
    len++;
  }
  this->firmware_version_->publish_state(std::string(this->banner_, len));
}

void I2CMicroSDExpansion::publish_features_() {
  if (this->features_ == nullptr) {
    return;
  }
  if (!this->caps_.valid) {
    this->features_->publish_state("unknown");
    return;
  }
  char text[256];
  text[0] = '\0';
  for (const auto &bit : kFeatureBits) {
    const uint32_t bitmap = bit.bitmap_b ? this->caps_.features_b : this->caps_.features_a;
    if ((bitmap & bit.mask) == 0) {
      continue;
    }
    if (text[0] != '\0' && strlen(text) + 1 < sizeof(text)) {
      strncat(text, ",", sizeof(text) - strlen(text) - 1);
    }
    strncat(text, bit.name, sizeof(text) - strlen(text) - 1);
  }
  if (text[0] == '\0') {
    strncpy(text, "baseline", sizeof(text) - 1);
  }
  this->features_->publish_state(text);
}

void I2CMicroSDExpansion::publish_card_() {
  if (this->card_present_ != nullptr) {
    bool present = false;
    if (this->card_present(&present)) {
      this->card_present_->publish_state(present);
    }
  }

  CardInfo info;
  if (!this->card_info(&info)) {
    return;
  }

  if (this->card_type_ != nullptr) {
    char text[32];
    snprintf(text, sizeof(text), "%s, type %u", fat_type_name(info.fat_type), info.card_type);
    this->card_type_->publish_state(text);
  }

  if (this->volume_name_ != nullptr) {
    char label[16];
    if (this->volume_name(label, sizeof(label))) {
      this->volume_name_->publish_state(label);
    }
  }

  const uint32_t sector_bytes = 512;
  if (this->card_capacity_ != nullptr && info.sector_count != 0) {
    this->card_capacity_->publish_state(static_cast<float>(static_cast<double>(info.sector_count) * sector_bytes));
  }
  if (info.cluster_count != 0 && info.sector_count != 0) {
    const uint32_t cluster_bytes = (info.sector_count / info.cluster_count) * sector_bytes;
    if (this->card_free_space_ != nullptr) {
      this->card_free_space_->publish_state(static_cast<float>(static_cast<double>(info.free_clusters) * cluster_bytes));
    }
    if (this->card_used_ != nullptr) {
      const uint32_t total_clusters = info.cluster_count;
      if (total_clusters != 0 && info.free_clusters <= total_clusters) {
        const float used = 100.0f * static_cast<float>(total_clusters - info.free_clusters) /
                           static_cast<float>(total_clusters);
        this->card_used_->publish_state(used);
      }
    }
  }
  if (this->card_sck_ != nullptr && info.sck_hz != 0) {
    this->card_sck_->publish_state(static_cast<float>(info.sck_hz));
  }

  if (this->temperature_ != nullptr) {
    uint16_t kelvin = 0;
    if (this->read_temperature_k(&kelvin)) {
      this->temperature_->publish_state(static_cast<float>(kelvin) - 273.15f);
    }
  }
  if (this->module_clock_ != nullptr) {
    uint32_t hz = 0;
    if (this->module_clock_hz(&hz)) {
      this->module_clock_->publish_state(static_cast<float>(hz));
    }
  }
}

// ---------------------------------------------------------------------------
// Button actions
// ---------------------------------------------------------------------------

void I2CMicroSDExpansionButton::press_action() {
  if (this->parent_ == nullptr) {
    return;
  }
  switch (this->action_) {
    case 0:
      this->parent_->reboot();
      break;
    case 1:
      this->parent_->save_config();
      break;
    case 2:
      this->parent_->sync_clock_from_time();
      break;
    default:
      ESP_LOGW(TAG, "Unknown button action %u", static_cast<unsigned>(this->action_));
      break;
  }
}

}  // namespace esphome::i2c_microsd_expansion
