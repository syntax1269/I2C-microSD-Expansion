# Zephyr host-side tests

These tests compile the real `src/microsdexp.c` as standard C against minimal stubs
for Zephyr I2C, device, kernel, devicetree and logging headers. They prove
transport error mapping, failed and malformed frame handling, STATUS-poll
timeout exhaustion, recovery after a transient bus error, per-instance handles,
local capability-gate refusals and all 22 shared conformance scenarios from
`tests/conformance/scenarios.json` without hardware or a west workspace. The C
compile also checks that the driver has no C++ dependency.

Run from `ports/Zephyr` with a host C compiler:

```sh
gcc -std=iso9899:2011 -Wall -Wextra \
  -DCONFIG_MICROSDEXP_ASYNC=1 \
  -Itests/host/stubs -I../../tests/conformance -Iinclude -Isrc \
  tests/host/test_microsdexp_errors.c src/microsdexp.c \
  -o /tmp/zephyr_microsdexp_host && /tmp/zephyr_microsdexp_host
```

Expected output: `Zephyr host tests: 38 passed`.

These tests do not build a Zephyr target, prove timing on a board, or replace a
bench run with a module and card. Target builds and supported boards are listed
in the port README and release workflow.
