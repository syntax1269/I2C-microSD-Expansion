# Arduino host tests

These tests compile the library with a C++17 host compiler and scripted
`Arduino.h` / `Wire.h` stubs. They need no board or PlatformIO. The full harness
runs all 22 shared conformance scenarios from `tests/conformance/scenarios.json`
plus the file API regression tests.

Run from `ports/Arduino`:

```sh
g++ -std=c++17 -Wall -Wextra -I tests/host/stubs -I ../../tests/conformance -I src \
  tests/host/test_file_api.cpp src/I2C_microSD_Expansion.cpp -o /tmp/arduino_host && /tmp/arduino_host
g++ -std=c++17 -Wall -Wextra -DTinyi2cStorage -DI2CMICROSD_TINY_TRANSPORT_WIRE=1 \
  -I tests/host/stubs -I ../../tests/conformance -I src tests/host/test_tiny_sync.cpp src/I2C_microSD_Expansion_Tiny.cpp \
  -o /tmp/arduino_tiny_host && /tmp/arduino_tiny_host
```

Expected output:

```text
Arduino host tests: 28 passed
Arduino Tiny host tests: 1 passed
```
