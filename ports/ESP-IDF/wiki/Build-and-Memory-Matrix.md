# Build & Memory Notes (ESP-IDF component)

## What the component needs

| Item | Value |
|---|---|
| Framework | ESP-IDF 5.2 or newer |
| Language | C++17, `driver/i2c_master.h` |
| Component name | `i2c_microsd_expansion` |
| Manifest | `idf_component.yml` (v0.1.10, `idf: ">=5.2"`) |
| Dependencies | `driver`, `esp_timer`, `esp_rom`, `freertos`, `log` |
| Heap | None from the library; fixed buffers only |
| Per-instance RAM | 128-byte scratch buffer + 320-byte transaction buffer + one file handle |
| Bus sharing | Yes, with `begin(bus, addr, hz)` |

The numbers above come from `I2C_microSD_Expansion_Config.h`: the scratch buffer
matches the module's staging block, and the transaction buffer holds a command
byte plus the longest payload (a 259-character path and its terminator). Both are
members of the instance, so two modules cost two buffers — or one, with
`I2CMICROSD_GLOBAL_STATE=1`.

## What is compiled

* The full API is compiled by default. There are no reduced build flavours on
  this port.
* `I2CMICROSD_NO_ASYNC=1` compiles out the submit/poll API if flash is tight.
* `I2CMICROSD_GLOBAL_STATE=1` shares one handle and one buffer between all
  instances (single-module builds only).

The source keeps a few `Tinyi2cStorage` / `I2CSDMODULE_MINIMAL` guards for source
parity with the small-host ports. ESP-IDF builds never define them, so they do
not change what you get.

## Bus ownership

* `begin(sdaPin, sclPin, address, clockHz)` creates an I²C master bus that the
  component owns; `end()` or the destructor removes the device and deletes the
  bus.
* `begin(i2c_master_bus_handle_t, address, clockHz)` adds a device to a bus your
  application owns, so the same bus can serve other I²C peripherals. In this
  mode the component never deletes the bus.

## Checking your own build

Build the example that is closest to your project, then look at the size
report:

```sh
cd examples/QuickStart
idf.py set-target esp32
idf.py build size
```

The component's contribution is small compared with the Wi-Fi and HTTP stacks
that the web examples pull in. If flash is tight, build with
`-DI2CMICROSD_NO_ASYNC=1` to remove the non-blocking API, and keep the web
examples out of a production image — they are demos, not dependencies.

## Timing notes

* Operation timeouts scale with the I²C clock (`base × 100000 / scl_hz`) and are
  capped at 120 s. `format()` uses its own unscaled 300 s budget.
* The module flushes and closes an open file after 5 s of bus silence. A host
  that pauses longer must re-open the file (see the recovery example).
* A frame or script being clocked out by the bit-bang engine keeps the module
  busy; the bus answers with NACKs until it finishes, which is why examples wait
  a frame time before sending the next command.
