# ESPHome host tests

These tests compile the component with a C++17 host compiler and scripted
ESPHome/I2C stubs. They need no board, ESPHome install or network.

Run from `ports/ESPHome`:

```sh
g++ -std=c++17 -Wall -Wextra -I tests/host/stubs -I ../../tests/conformance -I components/i2c_microsd_expansion \
  components/i2c_microsd_expansion/i2c_microsd_expansion.cpp tests/host/test_component.cpp \
  -o /tmp/esphome_host && /tmp/esphome_host
```

Expected output:

```text
ESPHome host tests: 7 passed
```

The fake bus covers discovery, capabilities, blocking handles, queued
operations, slow commits, NACKs, timeouts and bounded reads. Each `loop()` call
is checked for the one-transaction budget.
