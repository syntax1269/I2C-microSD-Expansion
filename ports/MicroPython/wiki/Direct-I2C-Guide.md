# Direct I²C Guide

How to talk to the module without the library, using MicroPython's I²C API.

## Transaction shape

Every command is one address phase plus a command byte:

- **Write commands:** `START, addr+W, cmd, [payload...], STOP`. STOP is
  significant — the module latches the transaction on STOP.
- **Read commands:** `START, addr+W, cmd, repeated START, addr+R, data..., STOP`.

The command byte is **discarded on STOP**, so a read must not be split into a
write transaction followed by a separate read transaction.

## Two MicroPython mechanisms

### 1. `readfrom_mem()` — hardware I²C

```python
from machine import I2C, Pin
i2c = I2C(0, scl=Pin(22), sda=Pin(21), freq=100000)
status = bytes(i2c.readfrom_mem(0x6E, 0x20, 12, addrsize=8))
banner = bytes(i2c.readfrom_mem(0x6E, 0x0F, 32, addrsize=8))
```

The "memory address" argument is the command byte. MicroPython performs the
write-then-read in one host transfer, so this works on ESP32 hardware I²C,
where a separate `writeto(stop=False)` + `readfrom()` pair does not.

### 2. Explicit repeated START — SoftI2C

```python
from machine import SoftI2C, Pin
i2c = SoftI2C(scl=Pin(22), sda=Pin(21), freq=100000)
i2c.writeto(0x6E, bytes([0x20]), False)   # no STOP
status = bytes(i2c.readfrom(0x6E, 12))
```

`readfrom_mem()` is not supported by `SoftI2C` on MicroPython, so this path is
the fallback. The driver auto-detects which one works on the first read.

!!! note "Do not use `writeto(stop=False)` + `readfrom()` on ESP32 hardware I²C"
    It returns all zeros: MicroPython issue #7134. `readfrom_mem()` is the fix.

## Common commands

| Command | ID | Response |
|---|---|---|
| VERSION | `0x0F` | NUL-terminated banner |
| MODULE_CLOCK | `0x1B` | 4 B LE Hz |
| VOLUME_NAME | `0x1F` | 16 B NUL-terminated label |
| STATUS | `0x20` | 12 B frame |
| CARD_INFO | `0x29` | 24 B snapshot |
| CARD_PRESENT | `0x39` | 1 B flag |
| CAPABILITIES | `0x45` | 32 B capability frame (bytes 23–29: pin scheme + valid-mode masks) |

`FORMAT (0x28)` is a write command with a one-byte payload: `0` automatic
(FAT16/FAT32 up to 32 GiB, exFAT above), `1` force FAT, `2` force exFAT. All
modes destroy the card contents; poll STATUS after STOP.

## Streaming file writes over raw I²C

```
1. open:    W [0x21, ...path bytes..., 0x00]
2. poll STATUS until opDone advances
3. baseline = STATUS.result
4. for each block (<=128 B):
       while True:
           if W [0x22, ...block...] ACK: break
           if STATUS.state == ERROR: abort
           sleep_ms(2)
5. close:   W [0x24]
6. poll until STATUS.result >= baseline + total_bytes
```

## Clock stretching

The module holds SCL low only while copying bytes or staging a response —
tens of microseconds at most. Any spec-compliant master must support that.
`SoftI2C` samples SCL in software and is the safest choice on hosts with known
hardware-I²C quirks.
