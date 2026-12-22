# Ownership and concurrency

All seven host libraries follow the same ownership rule:

- One active host controller per module/address.
- One active module file session and one async operation per module.
- Multiple driver instances may control modules at different addresses on one
  shared I²C bus, without concurrent access to the same module.
- The library supplies no shared-bus lock across instances. The application must
  serialize bus access across tasks/threads; Zephyr's optional per-instance mutex
  protects one instance only.
- Never call from an ISR. The libraries are not reentrant.

## Per-port matrix

| Port | Multiple modules on one bus | Shared-bus locking | Same-instance concurrent calls | ISR/callback safety | Thread/task notes |
|---|---|---|---|---|---|
| Arduino | Yes, at different addresses with separate instances | Application serializes bus access | Not allowed; not reentrant | Never call from an ISR | No internal lock; serialize across tasks or interrupt-free sections |
| CircuitPython | Yes, at different addresses with separate instances | Application serializes bus access | Not allowed; one file/one async op | Never call from an ISR or interrupt callback | Direct calls from one execution context; guard if sharing a bus across contexts |
| Qwiic Python | Yes, at different addresses with separate instances | Application serializes bus access | Not allowed; one file/one async op | Never call from an ISR or signal handler | CPython threads need an application lock around shared-bus access; no internal lock |
| MicroPython | Yes, at different addresses with separate instances | Application serializes bus access | Not allowed; one file/one async op | Never call from an ISR or hard IRQ | No internal lock; serialize tasks/threads and IRQ handlers |
| ESP-IDF | Yes, at different addresses with separate instances | Application serializes bus access | Not thread-safe or reentrant; one file/one async op | Never call from an ISR | Two instances can share a bus, but their independence is state, not concurrency; serialize tasks |
| Zephyr | Yes, at different addresses with separate instances | Application serializes bus access across instances | `CONFIG_MICROSDEXP_THREAD_SAFE=y` (default) locks each public call per instance; `=n` removes the mutex for single-threaded use | Never call from an ISR; the mutex is not an ISR lock | Default mutex blocks concurrent callers for the whole call and costs one `k_mutex` per instance; it does not lock another instance's bus transactions |
| ESPHome | Yes, two or more components at different addresses on one bus | Single-threaded ESPHome loop serializes access | Queued API rejects a concurrent submit; one file/one async op | Never call from an ISR; main/loop/lambda context only | Blocking helpers block the loop; update poll and queued operations run in loop steps |

The supported multi-device arrangement is pinned by the Python
`multiple-addresses` scenarios, Arduino `test_two_modules_shared_bus`,
ESP-IDF/Zephyr two-instance host tests and the ESPHome two-instance host test and
`tests/configs/multi_module.yaml`. Same-module concurrent access is rejected by
the `one-open-file` and pending-async refusal tests.
