# Protocol documentation

`Protocol-Reference.md` is the single authoritative description of the wire
protocol. Every host library implements it; no library defines a private wire
variant.

## Files

| File | Purpose |
|---|---|
| `Protocol-Reference.md` | Command set, frames, STATUS rules, errors and timing |
| `conformance.md` | Shared requirements and native test entry points for each library |

Each host library also includes a `wiki/Protocol-Reference.md` copy for local
reference. The authoritative details are the same in every copy.

## Using the protocol

- Use a host library if one is available for your platform. It provides the
  native file, directory, pin and diagnostics API.
- Use this reference when writing your own driver, debugging bus traffic or
  checking protocol-level behaviour.
- Read `conformance.md` for the behaviour a driver must implement and the
  native test entry points for each library.

## Compatibility

The module answers at `0x6E`, supports `0x6A`–`0x6F`, and uses one command per
transaction. A host that implements the reference page can talk to the module
without any of the seven libraries.

The module does not require a specific host language or package manager. The
protocol contract is independent of the library API naming.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
