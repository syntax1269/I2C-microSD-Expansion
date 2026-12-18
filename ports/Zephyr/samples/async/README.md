# async — submit, poll, and never sleep inside a transfer

The non-blocking API in one loop: submit an open, move bytes only when the
module has room, close to commit, then read the file back. `poll_op()` reads
STATUS while the operation runs and returns the latched result once complete,
so the application decides the pacing.

Reach for this pattern when the calling thread has other work — sampling a
sensor, servicing a protocol, refreshing a display — and cannot afford to block
for the duration of a file operation.

## Build

```sh
west build -p always -b <board> samples/async \
  -- -DZEPHYR_EXTRA_MODULES=<path-to-this-directory>
west flash
```

Requires `CONFIG_MICROSDEXP_ASYNC=y`, which is the default and is set
explicitly in this sample's `prj.conf`.

## What you will see

- the number of bytes committed by the async write;
- the text read back;
- no long blocking pauses: each poll is at most one bus transaction.

## Next

`samples/throughput` measures what the bus can actually sustain.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
