# ESP-IDF host-side tests

These tests compile the real `I2C_microSD_Expansion.cpp` against minimal stub
headers for the ESP-IDF I2C master, FreeRTOS timing and logging APIs. They prove
transport error mapping, failed STATUS handling, recovery after a transient bus
error, per-instance handles, and local capability-gate refusals without
hardware or a full ESP-IDF toolchain.

Run from `ports/ESP-IDF` with a host C++17 compiler:

```sh
g++ -std=c++17 -DI2CSD_HOST_TEST \
  -Itests/host/stubs -I../../tests/conformance -Ii2c_microsd_expansion/include \
  tests/host/test_transaction_errors.cpp \
  i2c_microsd_expansion/src/I2C_microSD_Expansion.cpp \
  -o /tmp/i2csd_idf_host && /tmp/i2csd_idf_host
```

Expected output: `ESP-IDF host tests: 15 passed`.

These tests do not build an ESP-IDF target, prove timing on a board, or replace
a bench run with a module and card. Full target builds run in the release
workflow with ESP-IDF 5.4.5.
