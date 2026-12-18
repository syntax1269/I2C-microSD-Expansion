# address-change — ESPHome example

Move the module off the default address `0x6E` and back, without editing a
register by hand and without adding an `address:` line afterwards.

**What you will learn**

- why a module needs its own address when another device already answers at
  `0x6E`
- how `change_address()` moves the module, follows it, and saves the new address
  to the module's EEPROM
- why discovery then finds the module at the new address on the next boot, with
  the same configuration file

**Hardware:** I²C microSD Expansion module with a FAT16/FAT32/exFAT-formatted microSD card;
SDA → GPIO21, SCL → GPIO22, GND, 3.3 V (or 5 V, never both). The module's
3.3 kΩ pull-ups mean no external pull-ups are needed.

**Run**

```sh
esphome run address_change.yaml
```

**Expected output.** The node starts, discovery reports the address it settled
on, and the `Module address` entity reads `0x6E`:

```text
[i2c_microsd_expansion:141]:   Address: 0x6E (discovered)
[sd_address]: the module now answers at 0x6B
```

Press **Move module to 0x6B**. The log shows the move, and the `Module address`
entity changes to `0x6B` within one poll. Press **Move module back to 0x6E** to
return.

**What the move does**

1. The hub sends command `0x16` with the new address. The module answers at the
   new address from that moment on.
2. The hub probes the new address and only reports success when the module
   answers there with a status frame and its banner.
3. The hub sends `SAVEEEPROM` (`0x1A`), so the address survives a power cycle.
4. The hub remembers the new address and keeps polling it.

If the module does not answer at the new address, the hub goes back to the old
one and logs where the module is. Nothing is left pointing at a silent address.

**After the move**

Nothing changes in the configuration. The hub still scans `0x6A`–`0x6F` at
start-up, so the next boot finds the module at `0x6B`:

```text
[i2c_microsd_expansion:141]:   Address: 0x6B (discovered)
```

Two modules on one bus need two addresses and two hub entries. Set `address:` on
each hub only when you want a named module to win over discovery order:

```yaml
i2c_microsd_expansion:
  - id: log_card
    address: 0x6B
  - id: settings_card
    address: 0x6C
```

**Rules and limits**

- The valid range is `0x6A`–`0x6F`. A value outside it is refused before any bus
  traffic, with `last_error()` set to `ERR_INVALID` (5).
- A module that has been moved is found by discovery, so a plain
  `i2c_microsd_expansion:` block is enough. The `address:` option is a hint that
  makes one module first in the scan order.
- Keep the card out of the move: the address command touches no file, so a write
  in progress is not affected. Do not move the module in the middle of a
  `format_card()` call.

See the [example index](../README.md) and the
[component README](../../README.md) for the rest of the set.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
