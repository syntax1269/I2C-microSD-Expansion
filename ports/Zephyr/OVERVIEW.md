# Design overview — Zephyr port

This document explains how the Zephyr driver is put together and why. For
usage, start with [`README.md`](README.md); for the API, see
[`docs/api.rst`](docs/api.rst).

## Why a native Zephyr driver

Zephyr is used for small, deterministic devices where an Arduino-style
`setup()`/`loop()` model and a global `Wire` object do not fit. A native port
lets an application treat the module as an ordinary I²C device described in the
devicetree, while keeping the same command set, file API, expansion-pin control
and diagnostics as the other host ports.

The module itself is unchanged: it owns the SD card and the FAT16/FAT32/exFAT
filesystem and speaks the same I²C protocol on every hardware revision. This repository only
replaces the *host* side.

## The C API

The public surface is C: a caller-owned `struct microsdexp_dev` and
`microsdexp_*()` functions. That choice keeps the driver usable from C and C++
applications, needs no runtime component, maps onto Zephyr's C-centric build
and sample conventions, and produces small, portable host code.

Design rules:

- Every function takes `struct microsdexp_dev *` as its first argument. All
  state — bus spec, mutex, scratch buffer, open-file handle, caches and error
  slots — lives in that struct. There is no heap allocation and no global
  mutable state.
- One-shot helpers stream through fixed-size internal buffers; callers can also
  use the streaming open/write/close API with their own buffers.
- File, directory and pin helpers mirror the names used by the other ports in
  `microsdexp_*()` form, so examples and knowledge transfer between them.
- Diagnostics are available both as a formatted caller buffer (for telemetry
  or a console) and through Zephyr logging.

## Transport

Zephyr's `i2c_transfer()` performs the write-then-read transaction the protocol
requires without an intervening STOP, so the driver does not need the
no-STOP emulation used on some other hosts. The bus device, address and clock
all come from devicetree; the driver never hard-codes pins.

Timeouts scale with the configured bus clock so a slow bus does not fail
prematurely, and `microsdexp_format()` keeps a dedicated long budget because a
filesystem rebuild takes far longer than any file operation.

## Memory model

Everything is fixed-size and caller-owned:

| Buffer | Size | Purpose |
|---|---|---|
| `scratch` | `CONFIG_MICROSDEXP_SCRATCH_BYTES` (128) | STATUS, capability and card-info reads, filename staging |
| `append_path` | `CONFIG_MICROSDEXP_PATH_MAX` (260) | Append bookkeeping |
| `pin_last_mode` | 8 bytes | Avoid redundant mode writes to the module's EEPROM |

Write payloads are not buffered in `scratch`: the command byte is sent
separately, so a 128-byte write block does not collide with the staging buffer.
Disk data therefore costs stack or static memory only where your application
puts it.

## Threading

With `CONFIG_MICROSDEXP_THREAD_SAFE=y` (the default) each public function takes
the instance mutex for the whole call. Contexts share nothing, so several
modules on one bus are independent. Disable the option only for
single-threaded applications that need the smallest footprint; the underlying
single-open-file rule still applies.

## Protocol boundary

The driver keeps the protocol facts that applications may need (command bytes,
STATUS layout, capability bits) but does not expose the module's internals. The
host moves bytes; the module does all SD and filesystem work. An I²C ACK is not
a commit — `microsdexp_sync()` and `microsdexp_close()` wait for the module's
committed-byte counter before reporting success.

## Relationship to the other ports

Protocol, command IDs, frame layouts and error codes are shared and unchanged.
Only host-side transport, timing, logging and build integration differ. That is
why the samples in this repository cover the same ground as the Arduino,
ESP-IDF and Python ports, and why behaviour learned on one port applies to the
others.

## Repository layout

```
zephyr/    module metadata, Kconfig, CMake integration
include/   public C API
src/       transport, state machine, helpers
dts/       devicetree binding and vendor prefix
samples/   nine runnable samples
docs/      Sphinx documentation
wiki/      longer-form guides and protocol notes
```
