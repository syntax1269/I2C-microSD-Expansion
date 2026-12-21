#pragma once
#include <cstddef>
#include <cstdint>
namespace esphome::i2c {
enum ErrorCode : uint8_t {
  ERROR_OK = 0,
  ERROR_TIMEOUT = 1,
  ERROR_NACK = 2,
  ERROR_UNKNOWN = 3,
};
class I2CBus {
 public:
  virtual ~I2CBus() = default;
  virtual ErrorCode write(uint8_t address, const uint8_t *data, size_t len) = 0;
  virtual ErrorCode write_readv(uint8_t address, const uint8_t *prefix, size_t prefix_len, uint8_t *data,
                                size_t len) = 0;
};
}  // namespace esphome::i2c
