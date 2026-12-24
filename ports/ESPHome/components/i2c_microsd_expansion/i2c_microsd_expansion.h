#pragma once

#include <cstddef>
#include <cstdint>

#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/button/button.h"
#include "esphome/components/i2c/i2c_bus.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/core/component.h"
#include "esphome/core/hal.h"

// Forward declared: the time component is optional, and its header only exists
// in a build that loaded it.
namespace esphome::time {
class RealTimeClock;
}  // namespace esphome::time

namespace esphome::i2c_microsd_expansion {

// Command bytes of the wire protocol, revision 2.
enum Command : uint8_t {
  CMD_FILENAME = 0x01,
  CMD_WRITE_FILE = 0x02,
  CMD_READ_FILE = 0x03,
  CMD_APPEND_FILE = 0x04,
  CMD_FILE_SIZE = 0x05,
  CMD_FILE_EXISTS = 0x06,
  CMD_IS_DIRECTORY = 0x07,
  CMD_LIST_DIR = 0x08,
  CMD_MAKE_DIR = 0x09,
  CMD_REMOVE_DIR = 0x0A,
  CMD_REMOVE_FILE = 0x0B,
  CMD_CLOCK = 0x0E,
  CMD_VERSION = 0x0F,
  CMD_PA5_SET_MODE = 0x10,
  CMD_PA5_CONTROL = 0x11,
  CMD_PA6_SET_MODE = 0x12,
  CMD_PA6_CONTROL = 0x13,
  CMD_PA7_SET_MODE = 0x14,
  CMD_PA7_CONTROL = 0x15,
  CMD_SET_ADDRESS = 0x16,
  CMD_TEMP_READ = 0x17,
  CMD_SAVE_EEPROM = 0x1A,
  CMD_MODULE_CLOCK = 0x1B,
  CMD_PIN_MODE_READ = 0x1E,
  CMD_VOLUME_NAME = 0x1F,
  CMD_STATUS = 0x20,
  CMD_OPEN_WRITE = 0x21,
  CMD_WRITE = 0x22,
  CMD_READ = 0x23,
  CMD_CLOSE_FLUSH = 0x24,
  CMD_OPEN_READ = 0x25,
  CMD_FORMAT = 0x28,
  CMD_CARD_INFO = 0x29,
  CMD_REBOOT = 0x2F,
  CMD_PA0_SET_MODE = 0x32,
  CMD_PA0_CONTROL = 0x33,
  CMD_PA1_SET_MODE = 0x35,
  CMD_PA1_CONTROL = 0x36,
  CMD_PA4_SET_MODE = 0x37,
  CMD_PA4_CONTROL = 0x38,
  CMD_CARD_PRESENT = 0x39,
  CMD_SEEK = 0x3C,
  CMD_TELL = 0x3D,
  CMD_OPEN_RDWR = 0x3E,
  CMD_FILE_SIZE64 = 0x3F,
  CMD_CAPABILITIES = 0x45,
};

// Origin byte of SEEK: absolute from the start of the file. Origins other
// than 0 are reserved and rejected.
enum SeekOrigin : uint8_t {
  SEEK_ORIGIN_START = 0,
};

// STATUS.state values.
enum State : uint8_t {
  ST_IDLE = 0,
  ST_ACCEPTED = 1,
  ST_BUSY_RX = 2,
  ST_BUSY_SD = 3,
  ST_TX_READY = 4,
  ST_COMPLETE = 5,
  ST_ERROR = 6,
  ST_OVERFLOW = 7,
};

// STATUS.error values.
enum Error : uint8_t {
  ERR_NONE = 0,
  ERR_NO_FILE = 1,
  ERR_OPEN = 2,
  ERR_CARD = 3,
  ERR_QUEUE = 4,
  ERR_INVALID = 5,
  ERR_OVERFLOW = 6,
  // Local-only classification for an optional capability that is clear.
  ERR_UNSUPPORTED = 10,
  // Local-only refusal (no STATUS error value): the cached CAPABILITIES frame
  // reports raw block mode, so file-tier calls fail before any bus traffic.
  ERR_WRONG_MODE = 11,
};

// Expansion-pin modes (PIN_MODE_READ values).
enum PinMode : uint8_t {
  PIN_DIGITAL_OUTPUT = 0,
  PIN_PWM_OUTPUT = 1,
  PIN_DIGITAL_INPUT = 2,
  PIN_INPUT_PULLUP = 3,
  PIN_ANALOG_INPUT = 4,
};

// Logical pin IDs. The module numbers its pins, the connector does not.
enum Pin : uint8_t {
  PIN_PA0 = 0,
  PIN_PA1 = 1,
  PIN_PA6 = 2,
  PIN_PA7 = 3,
  PIN_PA4 = 4,
  PIN_PA5 = 5,
};

/// Decoded STATUS frame (12 bytes on the wire, little-endian).
struct StatusFrame {
  uint8_t rev{0};
  uint8_t state{0};
  uint8_t op_done{0};
  uint8_t error{0};
  uint16_t rx_free{0};
  uint16_t tx_avail{0};
  uint32_t result{0};
};

/// Decoded CARD_INFO frame (24 bytes on the wire, little-endian).
struct CardInfo {
  bool mounted{false};
  uint8_t fat_type{0};
  uint8_t card_type{0};
  uint32_t sector_count{0};
  uint32_t free_clusters{0};
  uint16_t err_code{0};
  uint16_t err_data{0};
  uint32_t cluster_count{0};
  uint32_t sck_hz{0};
};

/// What the module says it implements (CAPABILITIES, 0x45).
///
/// Every field is a fallback until the frame has been read and validated. A
/// module that predates the command answers with a NACK, which leaves the
/// baseline defaults in place.
struct Capabilities {
  bool valid{false};
  bool card_detect{false};
  uint8_t fw_major{0};
  uint8_t fw_minor{0};
  uint8_t fw_patch{0};
  uint8_t storage_mode{0};
  uint8_t max_open_files{1};
  uint8_t max_name_bytes{11};
  uint8_t expansion_pin_count{0};
  uint16_t max_path{259};
  uint16_t max_rx_block{64};
  uint16_t max_tx_block{256};
  uint32_t features_a{0};
  uint32_t features_b{0};
  /// Always 1: PA5/PA6/PA7/PA0/PA1/PA4.
  uint8_t pin_name_scheme{1};
  /// Valid mode masks in PIN_MODE_READ wire slot order. Without a CAPABILITIES
  /// frame, scheme 1 and mask 0x1F on every slot allow modes 0..4 locally.
  uint8_t pin_valid_modes[6]{0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F};

  /// Resolved name for logical pin ID 0-5, or "?" for another ID.
  const char *pin_name(uint8_t pin) const;
  /// Valid mode bitmask for logical pin ID 0-5; 0 means absent.
  uint8_t pin_mode_mask(uint8_t pin) const;
  /// True when the pin exists and the mode is in its valid mode mask.
  bool pin_supports_mode(uint8_t pin, uint8_t mode) const;
};

/// Bounded payload buffer for one queued operation.
inline constexpr size_t kQueuedPayloadBytes = 1024;

enum class OperationKind : uint8_t { NONE, WRITE_FILE, APPEND_FILE, READ_FILE, FORMAT_CARD };
enum class OperationState : uint8_t {
  IDLE = 0,
  RUNNING = 1,
  DONE = 2,
  ERROR = 3,
  CANCEL_PENDING = 4,
  CANCELLED = 5,
  DETACHED = 6,
};
enum class OperationDurability : uint8_t {
  NOT_APPLICABLE = 0,
  KNOWN = 1,
  UNKNOWN = 2,
};
struct OperationResult {
  OperationKind kind{OperationKind::NONE};
  OperationState state{OperationState::IDLE};
  uint8_t error{ERR_NONE};
  size_t bytes{0};
  bool overflow{false};
  bool remote_started{false};
  OperationDurability durability{OperationDurability::NOT_APPLICABLE};
};

class I2CMicroSDExpansion;

/// One action on the module, exposed as an ESPHome button.
class I2CMicroSDExpansionButton : public button::Button {
 public:
  void set_parent(I2CMicroSDExpansion *parent) { this->parent_ = parent; }
  void set_action(uint8_t action) { this->action_ = action; }

 protected:
  void press_action() override;

  I2CMicroSDExpansion *parent_{nullptr};
  uint8_t action_{0};
};

/// Host for the I²C microSD Expansion module.
///
/// The component needs no address in the configuration: `setup()` scans
/// `0x6A`-`0x6F`, accepts only a module that answers with a revision-2 STATUS
/// frame and a plausible identification banner, then reads the CAPABILITIES
/// frame and takes its path and block limits from it.
class I2CMicroSDExpansion : public PollingComponent {
 public:
  static constexpr size_t kQueuedPayloadBytes = 1024;
  void setup() override;
  void update() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::BUS - 1.0f; }

  void set_i2c_bus(i2c::I2CBus *bus) { this->bus_ = bus; }
  void set_address(uint8_t address) {
    this->address_ = address;
    this->address_fixed_ = true;
  }
  void set_time(time::RealTimeClock *clock) { this->time_ = clock; }
  void set_sync_time(bool sync) { this->sync_time_ = sync; }

  void set_firmware_version_text_sensor(text_sensor::TextSensor *sensor) { this->firmware_version_ = sensor; }
  void set_card_type_text_sensor(text_sensor::TextSensor *sensor) { this->card_type_ = sensor; }
  void set_volume_name_text_sensor(text_sensor::TextSensor *sensor) { this->volume_name_ = sensor; }
  void set_features_text_sensor(text_sensor::TextSensor *sensor) { this->features_ = sensor; }
  void set_card_free_space_sensor(sensor::Sensor *sensor) { this->card_free_space_ = sensor; }
  void set_card_capacity_sensor(sensor::Sensor *sensor) { this->card_capacity_ = sensor; }
  void set_card_used_sensor(sensor::Sensor *sensor) { this->card_used_ = sensor; }
  void set_temperature_sensor(sensor::Sensor *sensor) { this->temperature_ = sensor; }
  void set_module_clock_sensor(sensor::Sensor *sensor) { this->module_clock_ = sensor; }
  void set_card_sck_sensor(sensor::Sensor *sensor) { this->card_sck_ = sensor; }
  void set_card_present_binary_sensor(binary_sensor::BinarySensor *sensor) { this->card_present_ = sensor; }

  /// True once a module has answered and been configured.
  bool module_present() const { return this->found_; }
  /// The address discovery settled on; `0` before a module is found.
  uint8_t module_address() const { return this->found_ ? this->address_ : 0; }
  const Capabilities &capabilities() const { return this->caps_; }
  const char *pin_name(uint8_t pin) const { return this->caps_.pin_name(pin); }
  uint8_t pin_mode_mask(uint8_t pin) const { return this->caps_.pin_mode_mask(pin); }
  bool pin_supports_mode(uint8_t pin, uint8_t mode) const { return this->caps_.pin_supports_mode(pin, mode); }
  uint8_t last_error() const { return this->last_error_; }

  // Non-blocking queued operations. Each loop() call performs at most one I2C
  // transaction. One operation at a time; a second submit is refused with
  // ERR_INVALID. Payloads are copied into a fixed 1024-byte buffer.
  bool submit_write_file(const char *path, const uint8_t *data, size_t len);
  bool submit_append_file(const char *path, const uint8_t *data, size_t len);
  bool submit_read_file(const char *path, size_t max_len);
  bool submit_format_card(uint8_t mode);
  bool operation_busy() const {
    return this->job_.state == OperationState::RUNNING ||
           this->job_.state == OperationState::CANCEL_PENDING ||
           this->job_.state == OperationState::DETACHED;
  }
  OperationState operation_state() const { return this->job_.state; }
  const OperationResult &last_operation() const { return this->job_; }
  const uint8_t *operation_data() const {
    return this->job_.kind == OperationKind::READ_FILE ? this->job_read_ : this->job_data_;
  }
  size_t operation_data_size() const { return this->job_.bytes; }
  void cancel_operation();

  // BLOCKING file API, safe to call from a lambda. Paths are NUL-terminated
  // ASCII. These helpers wait up to the operation/commit/format budget.
  bool write_file(const char *path, const uint8_t *data, size_t len);
  bool append_file(const char *path, const uint8_t *data, size_t len);
  bool read_file(const char *path, uint8_t *buffer, size_t capacity, size_t *read_len);
  bool remove_file(const char *path);
  bool make_dir(const char *path);
  bool remove_dir(const char *path);
  bool file_exists(const char *path, bool *exists);
  bool file_size(const char *path, uint32_t *size);
  bool file_size64(const char *path, uint64_t *size);

  // Offset-based file handle (firmware v19.12+). One file at a time, like
  // the one-shot calls above. open_read() does not start the read stream
  // until the first read(), so open_read() -> seek() -> read() works.
  bool open_write(const char *path);
  bool open_read(const char *path);
  bool open_read_write(const char *path);
  bool read(uint8_t *buffer, size_t capacity, size_t *read_len);
  bool write(const uint8_t *data, size_t len);
  bool seek(uint64_t offset, uint8_t origin = SEEK_ORIGIN_START);
  bool tell(uint64_t *cursor);
  /// Last known cursor; refreshes it with TELL after 5 s of idle time.
  uint64_t position();
  bool close();

  // Housekeeping.
  bool set_clock(uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute, uint8_t second);
  bool read_clock(uint16_t *year, uint8_t *month, uint8_t *day, uint8_t *hour, uint8_t *minute, uint8_t *second);
  bool sync_clock_from_time();
  bool reboot();
  bool save_config();
  bool format_card(uint8_t mode);

  /// Move the module to another address in `0x6A`-`0x6F` and follow it there.
  ///
  /// The new address is written to the module's EEPROM, so the module keeps it
  /// after a power cycle. A module that has already been moved is found again
  /// by discovery, so no `address:` line is needed for the next boot.
  bool change_address(uint8_t new_address);

  // Expansion pins.
  bool set_pin_mode(uint8_t pin, uint8_t mode);
  bool write_pin(uint8_t pin, bool level);
  bool pwm_write(uint8_t pin, uint8_t duty);

  // Module and card information.
  bool card_present(bool *present);
  bool card_info(CardInfo *info);
  bool firmware_banner(char *buffer, size_t capacity);
  bool read_temperature_k(uint16_t *kelvin);
  bool module_clock_hz(uint32_t *hz);
  bool volume_name(char *buffer, size_t capacity);

 protected:
  bool discover_();
  bool step_discovery_();
  void start_discovery_scan_();
  void accept_discovered_module_(uint8_t address);
  void log_no_module_();
  bool probe_(uint8_t address);
  bool probe_settled_(uint8_t address);
  bool read_capabilities_();
  bool read_status_(StatusFrame *frame);
  bool write_raw_(const uint8_t *data, size_t len);
  /// Send a command that completes no operation, and accept only the ACK.
  bool send_ack_(const uint8_t *data, size_t len);
  bool start_command_(const uint8_t *data, size_t len);
  bool send_ack_nonblocking_(const uint8_t *data, size_t len);
  void step_operation_();
  void step_housekeeping_();
  void fail_job_(uint8_t error);
  void finish_job_();
  void finish_cancelled_(uint8_t error, OperationDurability durability);
  void detach_job_(uint8_t error);
  void reset_job_idle_();
  void publish_unavailable_();
  void mark_unavailable_();
  bool metadata_query_blocked_() const {
    return this->file_open_ && !this->read_only_ &&
           !(this->read_started_ && this->written_ == 0);
  }
  bool copy_job_path_(const char *path);
  bool submit_job_(OperationKind kind, const char *path, const uint8_t *data, size_t len, uint32_t timeout_ms);
  bool read_raw_(uint8_t command, uint8_t *data, size_t len);
  bool wait_op_(uint8_t baseline, uint32_t timeout_ms);
  bool submit_(const uint8_t *buffer, size_t len, uint32_t timeout_ms);
  bool write_block_(const uint8_t *data, size_t len);
  bool submit_command_(uint8_t command, uint32_t timeout_ms);
  bool path_frame_(uint8_t command, const char *path, size_t *out_len);
  bool open_(uint8_t command, const char *path);
  bool close_open_handle_();
  void clear_file_state_();
  bool legacy_query_(uint8_t command, const char *path, uint32_t *result);
  bool pin_command_(uint8_t pin, bool control, uint8_t value);
  /// False when the cached capability frame reports raw block mode; sets
  /// last_error() to ERR_WRONG_MODE. Older modules without the frame pass.
  bool file_mode_allowed_();
  bool pending_op_blocked_();
  bool optional_a_allowed_(uint32_t mask);
  bool ready_() const;
  void publish_card_();
  void publish_banner_();
  void publish_features_();

  i2c::I2CBus *bus_{nullptr};
  time::RealTimeClock *time_{nullptr};
  uint8_t address_{0x6E};
  bool address_fixed_{false};
  bool found_{false};
  bool sync_time_{true};
  bool clock_synced_{false};
  uint8_t last_error_{ERR_NONE};
  uint8_t failures_{0};
  bool file_open_{false};
  bool read_only_{false};
  bool read_started_{false};
  uint32_t written_{0};
  bool cursor_valid_{false};
  uint64_t cursor_{0};
  uint32_t cursor_ms_{0};
  uint8_t discovery_candidates_[8]{};
  uint8_t discovery_step_{0};
  uint8_t discovery_count_{0};
  uint8_t discovery_previous_address_{0x6E};
  bool discovery_active_{false};
  /// True once the actionable discovery warning has been logged, so a missing
  /// module does not repeat the same paragraph on every poll.
  bool discovery_warned_{false};
  uint32_t last_clock_sync_{0};
  bool refresh_pending_{false};
  bool clock_sync_pending_{false};
  uint8_t housekeeping_step_{0};

  OperationResult job_;
  uint32_t deadline_ms_{0};
  uint8_t op_baseline_{0};
  uint8_t job_step_{0};
  size_t job_offset_{0};
  size_t job_chunk_{0};
  size_t job_data_len_{0};
  uint32_t job_base_result_{0};
  uint8_t job_param_{0};
  size_t job_max_len_{0};
  uint8_t job_path_[260]{};
  uint8_t job_data_[kQueuedPayloadBytes]{};
  uint8_t job_read_[kQueuedPayloadBytes]{};

  Capabilities caps_;
  char banner_[112]{};

  text_sensor::TextSensor *firmware_version_{nullptr};
  text_sensor::TextSensor *card_type_{nullptr};
  text_sensor::TextSensor *volume_name_{nullptr};
  text_sensor::TextSensor *features_{nullptr};
  sensor::Sensor *card_free_space_{nullptr};
  sensor::Sensor *card_capacity_{nullptr};
  sensor::Sensor *card_used_{nullptr};
  sensor::Sensor *temperature_{nullptr};
  sensor::Sensor *module_clock_{nullptr};
  sensor::Sensor *card_sck_{nullptr};
  binary_sensor::BinarySensor *card_present_{nullptr};

  /// One transaction buffer: a command byte, the longest path the module
  /// accepts and its NUL terminator. Fixed size, so the component never
  /// allocates.
  uint8_t tx_[261]{};
};

}  // namespace esphome::i2c_microsd_expansion
