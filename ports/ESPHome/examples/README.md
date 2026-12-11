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

## Start here

| Example | What it shows |
|---|---|
| [`quickstart.yaml`](quickstart.yaml) | Find the module, read the card and the module state — the five-minute introduction |
| [`address-change/`](address-change/) | Move the module to another I²C address from ESPHome, and keep it there |

## Files and pins

| Example | What it shows |
|---|---|
| [`data-logger/`](data-logger/) | Append a CSV row to the card on a schedule and keep a running error count |

## Common conventions

These examples deliberately share a shape, so you can move between them:

* **No address in the configuration.** The hub scans `0x6A`–`0x6F` and takes the
  module it finds, so the same file works with a module at the default address
  and with one that was moved earlier.
* **Built from this repository.** Each file points `external_components` at
  `../components` for a checkout, and names the GitHub source in a comment for a
  node that pulls the component from the repository.
* **Every call is checked.** The file calls return a `bool`; the examples log the
  reason from `last_error()` instead of ignoring it.
* **Comments explain the why**, including the mistake each example avoids.

When an example needs a network, the `wifi:` and `api:` blocks are shown as
comments, so `esphome config` and `esphome compile` work on a desk with no
secrets file.
