# Arduino verification status

This page separates the documented Arduino contract from what CI proves today
and what still needs a bench run. CI compiles the QuickStart, NanoMinimal and
Tiny85-compatible flavours with PlatformIO. There is no Arduino host mock suite;
off-target host stub tests cover all 23 shared conformance scenarios plus the
file API and Tiny sync/query regression checks (see `tests/host/README.md`).
A compile pass proves the code builds for the selected board; it does not prove
runtime behaviour on a board and module.

| Behaviour | Documented contract | Automated proof (build-only / none) | Hardware status (`pending` or recorded run reference) | Notes |
|---|---|---|---|---|
| `close()` | Commits pending bytes, closes the module file and clears file state; an append handle closes as a no-op success. Repeated calls on an already closed handle return success. | Build-only: QuickStart, NanoMinimal and Tiny85-compatible flavours compile in CI. | `pending` | No host mock; timing, retries and card commit order need a board, module and card. |
| `sync()` | Waits until every byte written so far is committed to the card and returns `true` only then; a timeout or card error returns `false` with an error code. | Build-only. | `pending` | Check repeated calls, card error and commit timeout on hardware. |
| Append chunking | Append mode commits each chunk as its own APPEND operation; a multi-chunk call is not a transaction and can leave a committed prefix after failure. `close()` on an append handle is a no-op success. | Build-only. | `pending` | Test a multi-chunk append and an interrupted transfer on hardware. |
| Two-instance state | Each `I2CmicroSD` instance owns its active-file handle and fixed I/O buffer by default; `I2CMICROSD_GLOBAL_STATE=1` restores the legacy single shared state for single-instance builds. | Build-only. | `pending` | Test two modules on one bus with independent handles and addressing. |
| Shared-bus clock ownership | The physical I²C clock belongs to the controller, not one module; `configureBus()` sets and remembers the shared rate, and `begin(address)` keeps it. | Build-only. | `pending` | Confirm the clock is unchanged after library calls and that instances agree on timeout scaling. |
| Non-reentrancy | The library is not reentrant, interrupt-safe or thread-safe; callers must serialize access to an instance and the bus and must not call from an ISR. | Build-only. | `pending` | Confirm nested calls during a blocking operation are refused or documented, and record the bench result. |

Record hardware runs with the
[hardware test record template](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/validation/HARDWARE-TEST-LOG.md).
Leave a row `pending` until the run happens and its raw capture is recorded.
