# card-maintenance — ESPHome example

Read the card's real geometry, format a card only when it is armed, and restart
the module from the dashboard.

**What you will learn**

- how `card_info()` reports mount state, FAT type, sectors, clusters and the
  card's SPI clock in one frame
- how to guard `format_card()` so one tap cannot erase a card
- why a format pauses the node, and when to use the module's `reboot` button

**Hardware:** I²C microSD Expansion module with a microSD card — any card, since
the format button makes an empty filesystem on it (mode `0` picks FAT16/FAT32
up to 32 GiB and exFAT above). SDA → GPIO21, SCL → GPIO22, GND, 3.3 V (or 5 V,
never both).

**Run**

```sh
esphome run card_maintenance.yaml
```

**Expected output.** Press **Show card details**:

```text
[sd_maint]: mounted, FAT type 2, 3155227 sectors, 128000/129024 clusters free, 4000000 Hz
```

The exact numbers come from the card. `mounted, ...` means the module holds a
working filesystem; `not mounted` means the card is missing, unreadable or has
no supported filesystem, and a format is the usual fix.

**The two-step format**

1. Turn on **Confirm format**. This is a switch in RAM only, and it returns to
   off after a reboot.
2. Press **Format the card**. The press turns the switch off first, then calls
   `format_card(0)`, so a second press needs a second confirmation.

`0` means automatic: the module keeps a filesystem that already works and
builds FAT16/FAT32 on cards up to 32 GiB or exFAT above 32 GiB when the card is
empty or unreadable. `1` forces a fresh FAT build. `2` forces exFAT; it needs
exFAT support in CAPABILITIES bitmap B bit 8 and a card of at least 512 MiB,
and older firmware rejects it. All three modes erase every file on the card.

**What a format does to the node**

- The call can take minutes. The component allows up to 300 s for it.
- The bus is busy while it runs, so this example's own entities stop updating.
  A networked node looks offline in the dashboard until the call returns.
- Every file on the card is gone. There is no undo.

Do not press it while a `write_file()` or `append_file()` is running elsewhere on
the same hub. The module has one file open at a time.

**The housekeeping buttons**

| Button | Call | Use it when |
|---|---|---|
| Save module settings | `save_config()` | Pin modes or the I²C address should survive a power cycle |
| Restart module | `reboot()` | The module stays silent after bad bus traffic — the component's own recovery retries, and a restart is the hard reset |

After **Restart module** the hub reports the module as absent for a moment, then
discovery finds it again on a later poll. No node restart is needed.

**Adapt it**

- Keep the format guard and drop the rest. A field unit needs the guard more
  than it needs the details.
- Publish `card_details` as an attribute of an existing entity instead of its own
  text entity, if the dashboard is crowded.
- Put the measure of the card in a template sensor when you want history:
  `card_capacity` and `card_free_space` are already numbers.

**Limits worth knowing**

- `card_info()` is a direct frame read, not a cached value. It costs one small
  transaction, so do not call it in a tight loop.
- A format does not test the card. A card that fails after a format is a card to
  replace, not to format again.
- The `Last action` entity keeps its text until the next press. It is there so a
  failed call is visible after the log has scrolled.

See the [example index](../README.md) and the
[component README](../../README.md) for the rest of the set.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
