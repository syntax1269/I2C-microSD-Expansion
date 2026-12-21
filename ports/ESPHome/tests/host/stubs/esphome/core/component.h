#pragma once
#include <cstdint>
namespace esphome {
namespace setup_priority {
constexpr float BUS = -10.0f;
}
class Component {
 public:
  virtual ~Component() = default;
  virtual void setup() {}
  virtual void loop() {}
  virtual void dump_config() {}
  virtual float get_setup_priority() const { return 0.0f; }
  void mark_failed(const char *) { failed_ = true; }
  bool is_failed() const { return failed_; }
 protected:
  bool failed_{false};
};
class PollingComponent : public Component {
 public:
  virtual void update() {}
};
}  // namespace esphome
#define LOG_STR(text) (text)
