# ESPHome examples

Every file here is a complete ESPHome configuration that uses the sibling
`components/i2c_microsd_expansion` component. Pick the one closest to what you
are building, copy it into your ESPHome configuration folder, and run it — there
is no shared setup step.

```sh
esphome run quickstart.yaml
```

**Wiring used by every example:** SDA → GPIO21, SCL → GPIO22, GND, and 3.3 V
(or 5 V — one only, never both). The pins sit at the top of each file, so a
different board is a two-line change. The module's 3.3 kΩ pull-ups mean you
normally do not need to add any.

## The set

| Example | What it shows |
|---|---|
| [`quickstart.yaml`](quickstart.yaml) | Find the module, read the card and the module state — the five-minute introduction |
| [`data-logger/`](data-logger/) | Append a CSV row to the card on a schedule and keep a running error count |
| [`queued-write/`](queued-write/) | Queue a write from a button and poll `operation_state()` without blocking the loop |
| [`address-change/`](address-change/) | Move the module to another I²C address from ESPHome, and keep it there |
| [`file-manager/`](file-manager/) | Write, append, read, check and delete a file from entities — a card form in the dashboard |
| [`file-position/`](file-position/) | Seek, tell, resume-open, 64-bit size and the storage-mode check from a button |
| [`expansion-pins/`](expansion-pins/) | Use the module's own pins as a PWM dimmer and a heartbeat output |
| [`card-maintenance/`](card-maintenance/) | Read the card geometry, format with a two-step guard, restart the module |

Every folder has a `README.md` in the same shape: what you will learn, the
hardware, how to run it, the expected output, and the limits.

## Common conventions

These examples deliberately share a shape, so you can move between them:

* **No address in the configuration.** The hub scans `0x6A`–`0x6F` and takes the
  module it finds, so the same file works with a module at the default address
  and with one that was moved earlier.
* **Built from this repository.** Each file points `external_components` at
  `../components` for a checkout, and names the GitHub source in a comment for a
  node that pulls the component from the repository.
* **Prefer queued operations.** The blocking file helpers can hold the loop for
  up to 15 s (operation), 30 s (commit) or 300 s (format) during a fault. Use
  `submit_write_file()`, `submit_append_file()`, `submit_read_file()` or
  `submit_format_card()` and poll `operation_state()`; `loop()` performs at
  most one I²C transaction per call (the call that finds the module chains its
  probe, banner and capabilities reads). The data-logger example keeps the short
  blocking append for simplicity and checks `module_present()` first.
* **Every call is checked.** The file calls return a `bool`; the examples log the
  reason from `last_error()` instead of ignoring it.
* **Comments explain the why**, including the mistake each example avoids.
* **A card call takes time.** One file call holds the lambda for tens of
  milliseconds, which is longer than the 50 ms ESPHome expects from a lambda, so
  a log line about a long interval is normal for a card write. It is a timing
  note, not a fault.

When an example needs a network, the `wifi:` and `api:` blocks are shown as
comments, so `esphome config` and `esphome compile` work on a desk with no
secrets file.

## Which example to start from

| Your goal | Start with |
|---|---|
| "Does it work?" | `quickstart.yaml` |
| Record sensor values over time | `data-logger/` |
| Two modules, or a name clash at `0x6E` | `address-change/` |
| Put a file on the card and read it again | `file-manager/` |
| Overwrite bytes at an offset, or check a file's position | `file-position/` |
| Drive an LED, a relay or a strip clock | `expansion-pins/` |
| Empty or check a card in the field | `card-maintenance/` |

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
