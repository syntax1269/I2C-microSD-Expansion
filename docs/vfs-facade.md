# VFS facade contract

The CircuitPython, Qwiic Python and MicroPython ports expose the same
`I2CmicroSDVfs` facade over the module's file API. This page is the shared
support table and exception mapping; each port's API page repeats the table with
its runtime notes.

## Operation support

| Operation | Contract |
|---|---|
| `mount(readonly=False, mkfs=False)` | `mkfs=True` raises `ENOTSUP`; an open file raises `EMFILE`; raw mode raises `EINVAL`. Returns `None`. |
| `umount()` | Closes any open facade handle, releases the host guard, and returns `None`. |
| `open(path, mode="r")` | Modes `r`, `rb`, `w`, `wb`, `a`, `ab` only. Other modes raise `EINVAL`; a write mode on a read-only mount raises `EROFS`; a second open or busy session raises `EMFILE`; a missing read path raises `ENOENT`; raw mode raises `EINVAL`. Returns a context-managed file handle. |
| `ilistdir(path="/")`, `listdir(path="/")` | Return tuples `(name, type, inode, size)` and names; raw mode raises `EINVAL`. |
| `stat(path="/")` | Returns a 10-tuple; root is a directory; missing paths raise `ENOENT`; raw mode raises `EINVAL`. While a writable streaming handle is open (including a read/write handle that wrote bytes and then started reading), `stat` on a path other than `/` raises `EIO` without bus traffic (the driver's write-session query guard); `ilistdir()`/`listdir()` remain available in that state. |
| `statvfs(path="/")` | Returns a 10-tuple from `CARD_INFO`; an unmounted card raises `EIO`; raw mode raises `EINVAL`. |
| `mkdir(path)`, `remove(path)`, `rmdir(path)` | Return `None` on success; driver failures map as in the exception table; raw mode raises `EINVAL`. |
| `rename(old, new)` | Always raises `ENOTSUP` until firmware rename exists. |
| `sync()` | Returns `None` on success; driver sync failure raises `EIO`; raw mode raises `EINVAL`. |
| `ioctl(op, arg=0)` | Facade ops `1` (init/mode check), `2` (unmount) and `3` (sync) return `0`; any other op raises `ENOTSUP`. |
| Handle `read`, `readinto`, `write`, `flush`, `close` | Standard file-like operations; handles are context managers. `read`/`write` on the wrong direction raise `OSError(9)`. A failed `flush` or `close` raises `EIO`, marks the handle closed and releases the host guard. |

Only one file may be open at a time. A raw-mode capability frame
(`current_storage_mode != 0`) rejects every file VFS operation with `EINVAL`
before bus traffic; do not use the facade while raw block mode or a host-mounted
filesystem owns the card.

## Exception mapping

| Errno | Name | Cause |
|---|---|---|
| 2 | `ENOENT` | Missing file, missing path or no card. |
| 5 | `EIO` | Driver, bus, query (including a write-session metadata query refusal), sync, flush or close failure; unmounted card for `statvfs`. |
| 22 | `EINVAL` | Raw mode, invalid mode/path, or a closed handle operation. |
| 24 | `EMFILE` | Second open or busy host session. |
| 30 | `EROFS` | Write open on a read-only mount. |
| 95 | `ENOTSUP` | `rename`, `mount(mkfs=True)`, or unsupported `ioctl`. |

After a failed `flush` or `close`, the handle is closed and the host file guard
is released. Data beyond the committed prefix is not guaranteed: reopen the
file and verify its contents, and retry only after the underlying error is
cleared.

## Per-port differences

| Port | Notes |
|---|---|
| CircuitPython | No pluggable `vfs.mount()` runtime API; call the facade methods directly. `sync()` and handle `flush()` call the driver sync for any open writable handle, including append. |
| Qwiic Python | Same direct-call facade on CPython; `sync()` and handle `flush()` call the driver sync for any open writable handle, including append. |
| MicroPython | Can be passed to `vfs.mount(sd_vfs, "/sd")` or called directly. Facade `sync()` only syncs a write-open handle; append `flush()` is a no-op because append chunks commit independently. Stream `ioctl` supports operations 1 (flush), 3 (poll), 4 (close) and 11 (buffer size); facade `ioctl` supports 1, 2 and 3. |
