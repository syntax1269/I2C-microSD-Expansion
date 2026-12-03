# Status and Polling

An ACK means "accepted into RAM", not "committed to the card". This page
explains the STATUS frame (`0x20`) that the driver uses internally.

## STATUS fields

`StatusFrame` maps the 12-byte frame:

| Field | Width | Meaning |
|---|---|---|
| `rev` | 1 | Protocol revision (2) |
| `state` | 1 | Current state machine state |
| `op_done` | 1 | Sequence number of the last completed op |
| `error` | 1 | Error code of the last op |
| `rx_free` | 2 | Free RX bytes (write capacity) |
| `tx_avail` | 2 | Staged TX bytes waiting for the master |
| `result` | 4 | Latched query result / committed-byte counter |

States: `0` IDLE, `1` ACCEPTED, `2` BUSY_RX, `3` BUSY_SD, `4` TX_READY,
`5` COMPLETE, `6` ERROR, `7` OVERFLOW. Always wait for a **terminal** state
(COMPLETE / ERROR / OVERFLOW); a fast host may never see the intermediate ones.

## Waiting for an operation

The driver captures `opDone` before submitting a command and polls until it
changes. If you drive raw I²C yourself, do the same, comparing with **inequality**
(the counter wraps at 255):

```python
before = read_status().op_done
# submit command
while True:
    st = read_status()
    if st is not None and st.op_done != before:
        break
    time.sleep_ms(2)
```

Capturing `opDone` *after* submitting can miss a fast completion and report a
false success on the next poll.

## Commit progress

`STATUS.result` is a sticky latch. For write sessions it holds the cumulative
committed byte count. The driver records a baseline after `open_write()` and
`sync()` waits until `result >= baseline + bytes_written`.

```python
st = microSDexp.read_status()
st.result        # bytes committed this session
st.rx_free       # free module RX bytes
st.tx_avail      # bytes staged for a read drain
```

## Read draining

A read stream is driven by `tx_avail`: the module stages bytes in TX buffers
and the host drains them with `READ (0x23)` until EOF. The driver's `read(n)`
handles this loop; raw implementations must poll `tx_avail` and stop on the
`0xFF` stream terminator / COMPLETE state.

## Host reset recovery

Because the module auto-closes after 5 s of silence, a host that resets in the
middle of a transfer does not leave the card permanently busy. On the next
`STATUS` poll the module reports COMPLETE with an advanced `opDone`. The
library's `begin()` uses a fresh `opDone` baseline so a stale completion cannot
be mistaken for a new one.
