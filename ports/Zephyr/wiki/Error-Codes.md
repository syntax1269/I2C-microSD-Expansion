# Error codes

Three accessors cover error state:

- `microsdexp_last_error()` — result of the most recent call;
- `microsdexp_sticky_error()` — first failure since
  `microsdexp_clear_error()`, so internal traffic cannot hide a real fault;
- `microsdexp_last_call_ok()` — shorthand for `last_error() == OK`.

| Code | Meaning | Usual fix |
|---|---|---|
| `MICROSDEXP_OK` | No error | — |
| `MICROSDEXP_NO_MODULE` | No response on the I²C bus | Check wiring, address and power |
| `MICROSDEXP_NO_FILE` | No file open | Open before reading or writing |
| `MICROSDEXP_OPEN_FAIL` | Open rejected | Check the path; a missing directory fails the open |
| `MICROSDEXP_CARD_ERR` | Card or filesystem error | Check the card is seated and has space |
| `MICROSDEXP_QUEUE_FULL` | Module request queue full | Retry after the current operation completes |
| `MICROSDEXP_INVALID` | Invalid argument, malformed request, or rejected/NACKed transaction | Check lengths, modes, dates and bus wiring |
| `MICROSDEXP_OVERFLOW` | Module buffers full | Write in smaller chunks or slow down |
| `MICROSDEXP_TIMEOUT` | Operation timed out | Lower the bus speed; timeouts scale with the clock |
| `MICROSDEXP_NO_CARD` | No card inserted | Insert a card; `card_present()` reports it |
| `MICROSDEXP_UNSUPPORTED` | Command or feature not implemented | Fall back; check `supports()` first |

Timeouts scale with the configured bus clock. `microsdexp_format()` is the
exception: it uses a dedicated, unscaled budget because a FAT/exFAT rebuild
takes far longer than any file operation. `FORMAT` accepts mode `0` (auto),
`1` (force FAT) and `2` (force exFAT); any other mode returns
`MICROSDEXP_INVALID` without bus traffic.

The non-blocking API returns its own values — `MICROSDEXP_ASYNC_BUSY`,
`MICROSDEXP_ASYNC_OK`, `MICROSDEXP_ASYNC_IOERR` — or a module error code from
`microsdexp_poll_op()`.

## Reporting a problem

Capture the output of `microsdexp_diagnostics()` and the values of
`last_error()` and `sticky_error()`. Together they show the bus state, card
state, pin modes and the first fault, which is usually enough to identify the
cause without a logic analyser.
