# ESP-IDF examples

Every folder here is a complete, standalone ESP-IDF project that uses the
sibling `i2c_microsd_expansion` component. Pick the one closest to what you are
building, open it, and flash it — there is no shared setup step.

```sh
cd QuickStart
idf.py set-target esp32        # or esp32s3 / esp32c3
idf.py build flash monitor
```

**Wiring used by every example:** SDA -> GPIO21, SCL -> GPIO22, GND, and 3.3 V
(or 5 V — one only, never both). The pins are named constants at the top of each
`main/app_main.cpp`, so a different board is a two-line change. The module's
3.3 kΩ pull-ups mean you normally do not need to add any.

## Start here

| Example | What it shows |
|---|---|
| [`QuickStart`](QuickStart/) | Write a file and read it back — the five-minute introduction |
| [`basic`](basic/) | Guided tour: identity, capabilities, one-shot and streaming calls, diagnostics |

## Files and directories

| Example | What it shows |
|---|---|
| [`BasicReadWrite`](BasicReadWrite/) | Verified 64 KB round trip with CRC-32 |
| [`FileSizeCheck`](FileSizeCheck/) | Query the size, then read exactly that many bytes |
| [`FilePosition`](FilePosition/) | Seek, tell, resume-open, 64-bit size and the storage-mode check |
| [`OneShotFiles`](OneShotFiles/) | `writeText` / `appendText` / `appendFile` helpers |
| [`CheckedQueries`](CheckedQueries/) | Checked `exists` / `fileSize` / `isDirectory` |
| [`LongFileName`](LongFileName/) | Long names and nested directories |
| [`ConfigSaveLoad`](ConfigSaveLoad/) | Stage, verify, then promote a settings file |
| [`Diagnostics`](Diagnostics/) | One-page health report, console and buffer form |

## Robustness

| Example | What it shows |
|---|---|
| [`AbruptRecovery`](AbruptRecovery/) | Recover after an interrupted write / module reset |
| [`AsyncWrite`](AsyncWrite/) | Non-blocking submit/poll file API |
| [`SensorRingLogger`](SensorRingLogger/) | Batch samples in RAM, flush in efficient blocks |

## Pins and indicators

| Example | What it shows |
|---|---|
| [`NeoPixelBlit`](NeoPixelBlit/) | WS2812B strip driven by the module's bit-bang engine |
| [`BitBangScript`](BitBangScript/) | Timed pin-edge script running on the module |
| [`ThresholdBitbangAlert`](ThresholdBitbangAlert/) | CSV logging with a module-side strobe |
| [`PwmFade`](PwmFade/) | PWM fade on an expansion pin, with capability-checked mode validation |
| [`SetClock`](SetClock/) | FAT timestamp clock |

## Multiple modules

| Example | What it shows |
|---|---|
| [`TwoInstances`](TwoInstances/) | Two modules, one caller-owned bus, independent handles |
| [`DualModuleMirror`](DualModuleMirror/) | Fail over to a second module when the first stops answering |

## Web interfaces

| Example | What it shows |
|---|---|
| [`WebSDModule`](WebSDModule/) | Full browser file manager (synchronous file API) |
| [`WebSDModuleAsync`](WebSDModuleAsync/) | The same manager using the non-blocking API |
| [`WebSDModuleSlim`](WebSDModuleSlim/) | Compact browser file manager |

The web examples need Wi-Fi credentials: run `idf.py menuconfig` and fill in
**I²C microSD Expansion web demo → WiFi SSID / password**. With the SSID left
empty they start their own access point (`microsd-expansion` / `microsd-demo`,
`192.168.4.1`), which is the quickest way to try them on a desk.

## Common conventions

These examples deliberately share a shape, so you can move between them:

* **One instance per module**, created as a file-scope object and opened with
  `begin()`. The component creates the bus unless you pass it one.
* **Every call is checked.** Storage code that ignores return values turns a
  wiring fault into silent data loss.
* **Fixed buffers, no heap.** Sizes are compile-time constants, so RAM use is
  predictable and visible in the map file.
* **Comments explain the why**, including the mistake each example avoids.

When an example finishes its work it calls `end()`; the destructor does the
same, but the explicit call documents who owns the bus.

---

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.
