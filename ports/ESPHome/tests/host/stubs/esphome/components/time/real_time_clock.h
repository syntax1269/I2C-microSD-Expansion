#pragma once
namespace esphome::time {
class RealTimeClock {
 public:
  struct Time {
    bool valid{false};
    uint16_t year{2000};
    uint8_t month{1};
    uint8_t day_of_month{1};
    uint8_t hour{0};
    uint8_t minute{0};
    uint8_t second{0};
    bool is_valid() const { return valid; }
  };
  Time now() const { return Time{}; }
};
}  // namespace esphome::time
