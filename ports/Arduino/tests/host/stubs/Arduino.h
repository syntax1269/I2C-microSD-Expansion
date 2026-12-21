// Minimal host stubs for compiling and testing the Arduino library off-target.
#ifndef ARDUINO_H_HOST_STUB
#define ARDUINO_H_HOST_STUB

#include <stddef.h>
#include <stdint.h>

#define F(text) (text)
#define HEX 16

class Print {
 public:
  template <typename T>
  size_t print(const T &) {
    return 0;
  }
  template <typename T>
  size_t print(const T &, int) {
    return 0;
  }
  template <typename T>
  size_t println(const T &) {
    return 0;
  }
  template <typename T>
  size_t println(const T &, int) {
    return 0;
  }
  size_t println() {
    return 0;
  }
};

unsigned long millis();
void delay(unsigned long ms);

#endif
