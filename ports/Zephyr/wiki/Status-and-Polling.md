# Status and polling

`microsdexp_status(&sd, &st)` reads the STATUS frame:

| Field | Meaning |
|---|---|
| `rev` | Protocol revision (2 on current modules) |
| `state` | Module state machine |
| `op_done` | Completed-operation counter |
| `error` | Last module-side error |
| `rx_free` | Bytes the module can still accept for a write |
| `tx_avail` | Bytes staged and ready to read back |
| `result` | Operation result, or committed byte count during a write |

States: `MICROSDEXP_ST_IDLE`, `_ACCEPTED`, `_BUSY_RX`, `_BUSY_SD`, `_TX_READY`,
`_COMPLETE`, `_ERROR`, `_OVERFLOW`.

Module errors: `MICROSDEXP_ERR_NONE`, `_NO_FILE`, `_OPEN`, `_CARD`, `_QUEUE`,
`_INVALID`, `_OVERFLOW`.

## Completion

Commands execute on STOP, and operations complete asynchronously. Capture
`op_done` before submitting, then `microsdexp_wait_for_op()` waits for it to
change. `microsdexp_wait_for_committed(target, ...)` waits until
`result >= target`, which is the durability point for a write.

## Async tokens

`struct microsdexp_op` holds the captured counter, a kind tag, the completion
latch and the latched result; treat it as opaque. `microsdexp_poll_op()` reads
STATUS while the operation runs and returns the latched result without another
read once complete, so the caller controls the pacing. See [[File-Operations]].

## Card presence

`microsdexp_card_present()` reports whether a card is inserted. On modules
without a hardware detect pin it falls back to the mounted flag.
`microsdexp_card_info()` gives the full snapshot: mount state, FAT type, sector
and cluster counts, free clusters and the negotiated card SPI clock.

## Reading the raw frame

If you are debugging a bus with a logic analyser, the STATUS frame is 12 bytes:
revision, state, `op_done`, error, free-write space (16-bit), staged-read bytes
(16-bit) and the 32-bit result. The public struct exposes the same fields in
host order, so prefer it over decoding bytes yourself.
