#pragma once
namespace esphome::host_stub_log {
template <typename... Args>
inline void swallow(const char *, Args &&...) {}
}  // namespace esphome::host_stub_log
#define ESP_LOGCONFIG(tag, ...) ::esphome::host_stub_log::swallow(tag, ##__VA_ARGS__)
#define ESP_LOGW(tag, ...) ::esphome::host_stub_log::swallow(tag, ##__VA_ARGS__)
#define ESP_LOGI(tag, ...) ::esphome::host_stub_log::swallow(tag, ##__VA_ARGS__)
#define ESP_LOGD(tag, ...) ::esphome::host_stub_log::swallow(tag, ##__VA_ARGS__)
