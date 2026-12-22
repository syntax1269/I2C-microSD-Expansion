# I²C microSD Expansion — ESP-IDF component

**Add FAT16, FAT32 and exFAT storage to any ESP32-family project over two I²C wires.**

The I²C microSD Expansion module owns the SD card and the filesystem. Your
firmware opens files, writes and reads bytes, lists directories, queries card
health and drives the module's spare pins — without an SD driver, an SPI bus, a
FAT/exFAT stack or a level shifter in your application.

This component is the native ESP-IDF host library for the
[I²C microSD Expansion](https://github.com/syntax1269/I2C-microSD-Expansion)
module. It talks to the module
through `driver/i2c_master.h`, needs **ESP-IDF 5.2 or newer** (tested on
ESP-IDF 5.4.5), and has no Arduino framework dependency. The same API family is available for
[Arduino](https://github.com/syntax1269/I2C-microSD-Expansion_Arduino),
[CircuitPython](https://github.com/syntax1269/I2C_microSD_Expansion_CircuitPython),
[MicroPython](https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython) and
[Qwiic Python](https://github.com/syntax1269/I2C_microSD_Expansion_Qwiic_Py), so a
product can move between hosts without relearning the storage layer. The
[Zephyr](https://github.com/syntax1269/I2C_microSD_Expansion_Zephyr) and
[ESPHome](https://github.com/syntax1269/I2C-microSD-Expansion_ESPHome) ports expose
the same wire protocol in C.
Source and issue tracker: [I2C_microSD_Expansion_ESP-IDF](https://github.com/syntax1269/I2C_microSD_Expansion_ESP-IDF).

**Where to buy:** the assembled [I²C microSD Expansion Module](https://www.tindie.com/products/uniquediscoveries/i2c-microsd-expansion-module/) is available from Unique Discoveries on Tindie.

---

## Why use the module?

| Task | Without the module | With the module |
|---|---|---|
| Write a data file | SD library + SPI + several pins + level shifting | `microSDexp.writeText("log.csv", row)` |
| Read a config file | Same, plus FAT/exFAT parsing and RAM buffers | `openRead()` → `read()` |
| List a directory | Write your own FAT/exFAT directory parser | `listDir()` returns ready-to-use entries |
| Check card health | Mount the volume and parse the CSD | `cardInfo()` returns capacity, FAT type, card clock |
| Long file names | LFN support costs code size | Works out of the box (paths up to 259 characters) |
| Blink an indicator | Another GPIO and a timer, competing with Wi-Fi | One command starts a timed script on the module |
| Drive a WS2812B strip | RMT/SPI timing against a preemptive RTOS | The module bit-bangs the frame itself |

One file is open per module at a time, by design. `close()` and `sync()` are a
**committed-data barrier**: they return after the module reports the bytes
written to the card (and, for `close()`, the file closed), so a clean restart
sees them. `sync()` waits without closing; with a writable streaming handle and
zero bytes written in the session, it returns `true` without polling and keeps a
latched error, and while an async operation is pending it refuses locally with
`MICROSDEXP_INVALID`. In revision 2, `exists()`, `isDirectory()`, `fileSize()`
and `fileSize64()` refuse locally with `MICROSDEXP_INVALID` and no bus traffic
while a writable streaming handle is open so they cannot replace the commit
counter in `STATUS.result`; read-only and append handles may query, and queries
leave the cursor and read stream intact. They are **not** a power-failure
transaction guarantee. The card may
still be finishing internal flash work, and a cut during a directory or FAT
metadata update can damage the filesystem and may require filesystem repair or
a reformat. Use the staged, checksummed pattern
in `examples/ConfigSaveLoad` for settings that must survive an unclean cut.

State is **per instance** by default: each `I2CmicroSD` owns its active-file
handle and I/O buffer, so one object per module keeps several modules
independent. Define `I2CMICROSD_GLOBAL_STATE=1` for the legacy single shared
handle/buffer — smallest RAM, but safe for exactly one instance only.

What is still shared is the **physical I²C bus**: one controller, one set of
pins and one clock for every device on it. Two instances can share a bus, but
their independence is state, not concurrency.

The library is not reentrant, interrupt-safe or thread-safe. Do not call it from
an ISR, and serialize access if more than one task can reach the same instance
or the bus (the HTTP examples rely on the server task serializing handlers).

---

## Requirements

* **ESP-IDF 5.2 or newer** (tested on ESP-IDF 5.4.5), C++17, and an ESP32,
  ESP32-S3, ESP32-C3 or other ESP32-family target.
* An **I²C microSD Expansion module** with a microSD card — FAT16, FAT32 or
  exFAT, or a card the module can format in place (no PC required).
* Two signal wires plus power. No external level shifter, no external pull-ups.

---

## Wiring

| Host | Module |
|---|---|
| Any GPIO (examples use 21) | SDA |
| Any GPIO (examples use 22) | SCL |
| GND | GND |
| 3.3 V **or** 5 V | Power (choose one — never both) |

* SDA/SCL pass through an on-module level translator: the external side is
  referenced to VIN (3.3 V or 5 V) so 3.3 V and 5 V host logic is accepted;
  the MCU side is 3.3 V.
* 3.3 kΩ pull-ups are fitted on the module. If your board already has them,
  remove the module's via the underside trace cut.
* Expansion pins are direct 3.3 V MCU pins and are not 5 V tolerant; the
  absolute maximum is VDD + 0.3 V (3.6 V at VDD = 3.3 V). A 5 V WS2812B strip
  needs a level shifter on its data input. The pin names and valid modes come
  from the capability frame; see
  [Expansion pins, PWM and NeoPixel](#expansion-pins-pwm-and-neopixel).

The pins are passed to `begin()`; there is no separate `Wire.begin()` step.
See [the wiring guide](https://i2c-microsd-expansion-esp-idf.readthedocs.io/en/latest/wiring.html) for the pinout and board notes.

---

## Install

**From the ESP Component Registry:**

```sh
idf.py add-dependency "syntax1269/i2c_microsd_expansion^0.1.0"
```

**From source:** copy the `i2c_microsd_expansion/` folder into your project's
`components/` directory, or point `EXTRA_COMPONENT_DIRS` at it. Each example in
this repository does the latter, so it builds straight from a checkout.

---

## Quick start

```cpp
#include "I2C_microSD_Expansion.h"

I2CmicroSD microSDexp;

extern "C" void app_main(void) {
  // Component creates the bus on SDA=21, SCL=22 and probes 0x6E.
  if (!microSDexp.begin(21, 22, 0x6E, 400000)) {
    ESP_LOGE("app", "module not found (%d)", (int)microSDexp.lastError());
    return;
  }

  microSDexp.writeText("HELLO.TXT", "HELLO-WORLD");   // open, write, commit, close

  if (microSDexp.openRead("HELLO.TXT")) {
    char buf[32] = {0};
    size_t n = microSDexp.read((uint8_t *)buf, sizeof(buf) - 1);
    ESP_LOGI("app", "read %u: %s", (unsigned)n, buf);
    microSDexp.close();
  }
}
```

Default address `0x6E`, default bus speed 400 kHz. 100 kHz, 400 kHz and 1 MHz are
supported; `microSDexp.address()` reports the address `begin()` actually bound,
including a fallback to `0x6A`–`0x6F` for a module that was re-addressed.

---

## Bus ownership

Two `begin()` overloads, because applications differ:

```cpp
// A) The component creates and owns the bus on these pins.
//    end() (or the destructor) deletes the device and the bus.
I2CmicroSD a;
a.begin(21, 22, 0x6E, 400000);

// B) Add the module to a bus your application already owns, so other I²C
//    devices can share it. The component never deletes that bus.
i2c_master_bus_handle_t shared_bus = /* your i2c_new_master_bus() handle */;
I2CmicroSD b;
b.begin(shared_bus, 0x6C, 400000);
```

`end()` removes only what the instance added. Call it before re-binding the
same object (for example after rebooting the module).

The clock is a property of the controller, not of a module. On a shared bus,
keep `clockHz` equal to the rate the other devices use: the ESP-IDF master
driver applies it to this device's transactions and the library uses it for
timeout scaling, so a mismatch shows up as unexpected timeouts rather than as
a different bus speed. When the component creates the bus, the same value is
the bus speed.

---

## Using the library

### Files

```cpp
// One-shot helpers: open, write, commit and close in a single call.
microSDexp.writeText("data.log", "a,b,c\n");      // create/truncate
microSDexp.appendText("log.csv", "1,2,3\n");      // per-chunk commit
microSDexp.appendFile("raw.bin", bytes, len);     // binary payload

// Streaming for large files or incremental writes.
if (microSDexp.openWrite("BIG.BIN")) {
  microSDexp.write(chunk, chunk_len);             // flow-paced
  microSDexp.sync();                              // optional: commit, stay open
  microSDexp.close();
}
```

`write()` waits while the module's buffers are full instead of dropping bytes.
`read()` returns `0` at end of file. Append durability is per chunk, not per
call: each 64 B chunk is committed and closed on the module before the next
starts, so an append handle needs no `close()`. A call that spans several
chunks is **not transactional** — if the bus, card or power fails part-way,
`appendFile()` returns `false` and the earlier chunks stay in the file. Treat
the result as a committed prefix, not an all-or-nothing write. Keep one record
within one chunk, or add a length/checksum and validate on read (see
`examples/ConfigSaveLoad`).

### Directories and queries

```cpp
microSDexp.mkdir("logs");                 // one level at a time
microSDexp.remove("old.tmp");
microSDexp.rmdir("empty");

bool present = false;
microSDexp.exists("DATA.BIN", &present);  // checked: false means "query failed"

uint32_t size = 0;
microSDexp.fileSize("DATA.BIN", &size);   // checked overload

DirEntry entries[16];
uint8_t n = microSDexp.listDir("/", entries, 16);
```

`exists()`, `fileSize()` and `isDirectory()` also have one-argument forms that
return a sentinel (`false` / `0`). Use the checked overloads when "missing" and
"I²C error" lead to different behaviour — see
[`examples/CheckedQueries`](https://github.com/syntax1269/I2C-microSD-Expansion/tree/main/ports/ESP-IDF/examples/CheckedQueries).

A `listDir()` return equal to the array capacity means **possibly truncated**,
not an exact fit.

### Card and module information

```cpp
CardInfo info;
if (microSDexp.cardInfo(&info)) {
  ESP_LOGI(TAG, "mounted=%d fat=%d sectors=%lu card_sck=%lu",
           info.mounted, info.fatType, (unsigned long)info.sectorCount,
           (unsigned long)info.sckHz);
}

char banner[96];
microSDexp.version(banner, sizeof(banner));   // three-line identification banner
uint32_t hz = microSDexp.moduleClockHz();     // measured module CPU clock
char label[16];
microSDexp.volumeName(label, sizeof(label));  // FAT volume label
uint16_t kelvin = microSDexp.temperatureK();  // 0xFFFF on error
uint16_t adc = microSDexp.adcPA5();           // 0xFFFF on error / unavailable
```

`version()` needs a 96-byte buffer and fails cleanly (`0` +
`MICROSDEXP_INVALID`) rather than truncating; `firmwareBanner()` truncates on
purpose. `cardInfo().sckHz` is the negotiated card clock and the best predictor
of throughput.

### Capability discovery

Not every module revision implements every command. Ask instead of guessing:

```cpp
Capabilities caps;
if (microSDexp.capabilities(&caps)) {
  ESP_LOGI(TAG, "protocol %d, max open files %d", caps.rev, caps.maxOpenFiles);
  if (microSDexp.supportsB(CapBBit::EXFAT)) { /* ... */ }
}
```

A module that predates the capability frame answers `MICROSDEXP_UNSUPPORTED`,
which is not fatal: the core file, pin and bit-bang API still work.

Bytes 23–29 of the frame carry the pin layout: `pinNameScheme` (always `1`)
and six `pinValidModes` masks in wire-slot order (PA5, PA6, PA7, PA0, PA1, PA4).
Logical IDs map 0=PA0, 1=PA1, 2=PA6, 3=PA7, 4=PA4, 5=PA5; any other scheme value
is normalized to `1`. Each mask bit is one mode (`0` digital output, `1` PWM,
`2` digital input, `3` input with pull-up, `4` analog input); zero means
absent. Any non-zero mask block is authoritative for all six slots. A
pre-extension frame that leaves all masks zero uses the six-pin fallback for
count 6 (`1F 1D 1D 0D 0F 1F`) and reports scheme `1` with all masks `0x00` for
any other count. A missing or invalid capability frame uses scheme `1` with
mask `1F` on every slot and the module remains the authority. Use
`pinSlotName()`, `pinName()`, `pinModeMask()` and `pinSupportsMode()` to read
the resolved values.

### Expansion pins, PWM and NeoPixel

The six-pin layout is the only supported layout:

| Pin (wire slot 0..5) | Valid modes |
|---|---|
| PA5 | all 5 modes + ADC read (`0x18`) |
| PA6 | digital + analog input; no PWM, no ADC read command |
| PA7 | digital + analog input; no PWM, no ADC read command |
| PA0 | digital only |
| PA1 | digital + PWM |
| PA4 | all 5 modes + ADC read (`0x34`) |

The command names `PA6_SET_MODE` and `PA7_SET_MODE` address logical IDs 2 and 3
(PA6 and PA7). The library checks `pinSupportsMode()` before sending
`setPinMode()`, `pwmWrite()` or `adcPin()`, and rejects an absent pin or
unsupported mode with `MICROSDEXP_INVALID` and no bus traffic.

```cpp
microSDexp.setPinMode(MICROSDEXP_PIN_PA5, MICROSDEXP_PIN_MODE_DIGITAL_OUTPUT);
microSDexp.writePin(MICROSDEXP_PIN_PA5, 1);

microSDexp.setPinMode(MICROSDEXP_PIN_PA5, MICROSDEXP_PIN_MODE_PWM_OUTPUT);
microSDexp.pwmWrite(MICROSDEXP_PIN_PA5, 128);      // duty 0..255

uint8_t frame[8 * 3] = {0};                        // GRB, green first
microSDexp.showNeoPixels(MICROSDEXP_PIN_PA5, frame, 8);
```

Pin modes take effect in module RAM immediately. Call `savePINMode()` once when
the configuration is final: it persists modes and the I²C address to EEPROM and
is never written automatically, which is what keeps the EEPROM healthy.

The bit-bang workspace is 256 bytes, so a NeoPixel frame is at most 255 bytes
(85 pixels). Keep the bus quiet while a frame is clocked out.

### Clock and housekeeping

```cpp
microSDexp.setClock(2026, 11, 30, 9, 30, 0);   // FAT timestamps for new files
microSDexp.readClock(&year, &month, &day, &hour, &minute, &second);
microSDexp.reboot();
microSDexp.format(0);                          // DESTRUCTIVE: 0 auto, 1 FAT, 2 exFAT
```

The module's clock is a software RTC, not a battery-backed one: it starts at a
default date on boot and advances once set. `format()` rebuilds the filesystem
and can take tens of seconds; it has its own 300 s budget instead of the normal
15 s operation timeout. Mode `0` selects FAT16/FAT32 on cards up to 32 GiB and
exFAT above 32 GiB; mode `1` forces FAT; mode `2` forces exFAT (at least
512 MiB, firmware with the exFAT capability bit). Other mode values are
rejected with `MICROSDEXP_INVALID` before bus traffic.

### Diagnostics

```cpp
microSDexp.logDiagnostics();                   // through ESP_LOGI

char report[768];
if (microSDexp.diagnostics(report, sizeof(report)) != 0) {
  printf("%s\n", report);                      // caller-owned buffer
}
```

`diagnostics()` returns the number of characters written, or `0` if the buffer
is too small. Neither form allocates. The report is safe to call before a
successful `begin()` — unreadable fields print `n/a`.

### Errors

`lastError()` is the result of the most recent call and can be overwritten by
internal traffic. `stickyError()` is the first failure since `clearError()` and
is the one to check after a sequence of operations.

| Code | Meaning |
|---|---|
| `MICROSDEXP_OK` | No error |
| `MICROSDEXP_NO_MODULE` | Module not responding |
| `MICROSDEXP_NO_FILE` | No file open |
| `MICROSDEXP_OPEN_FAIL` | Open rejected (bad path) |
| `MICROSDEXP_CARD_ERR` | Card / filesystem error |
| `MICROSDEXP_QUEUE_FULL` | Module queue full |
| `MICROSDEXP_INVALID` | Bad argument, or a NACKed/malformed transaction |
| `MICROSDEXP_OVERFLOW` | Module buffers full |
| `MICROSDEXP_TIMEOUT` | Operation timed out |
| `MICROSDEXP_NO_CARD` | No card inserted |
| `MICROSDEXP_UNSUPPORTED` | Command not implemented by this module |

## Non-blocking API (ESP-IDF)

`beginOpenWrite()`, `beginOpenRead()`, `beginClose()`, `beginFormat()` and
`beginQuery()` submit one command and return without waiting. Each
`pollOp()` call performs one `STATUS` read and returns `MICROSDEXP_ASYNC_BUSY`
(-1), `MICROSDEXP_ASYNC_OK` (0), a module error 1..6, or
`MICROSDEXP_ASYNC_IOERR` (-2) when the `STATUS` read failed and the operation
stays pending. A finished token is latched. `writeNow()` and `readNow()` move
only the bytes that fit now; `0` means try again, not failure.
`committedBytes()` reports the commit counter. The API is compiled out with
`-DI2CMICROSD_NO_ASYNC=1`. See the [API reference](https://i2c-microsd-expansion-esp-idf.readthedocs.io/en/latest/api.html) and the
`AsyncWrite` example.

---

## Performance guidance

Throughput is dominated by two clocks: your I²C bus and the card's own SPI
clock, which the module negotiates and reports as `cardInfo().sckHz`.

* Use **400 kHz** as a default; it is reliable on breadboards and short cables.
* Use **1 MHz** when the wiring is short and clean — it roughly halves the time
  a given transfer spends on the bus.
* A card that negotiates a faster SPI clock makes more difference than card
  capacity or FAT type.
* Small transfers are latency-bound: batch rows in RAM and write in larger
  blocks (`examples/SensorRingLogger`), and use the one-shot helpers for whole
  files.
* The first write after a module reset is slower while the card re-trains.

---

## Examples

Every example is a standalone project under [`examples/`](https://github.com/syntax1269/I2C-microSD-Expansion/tree/main/ports/ESP-IDF/examples).

| Example | Shows |
|---|---|
| `QuickStart` | Write a file and read it back — start here |
| `basic` | Guided tour: identity, capabilities, diagnostics, bus modes |
| `BasicReadWrite` | 64 KB round trip with CRC-32 |
| `FileSizeCheck` | Query size, read exactly that many bytes |
| `FilePosition` | `openReadWrite` / `seek` / `tell` / `position` / `fileSize64` and the storage-mode check |
| `OneShotFiles` | `writeText` / `appendText` / `appendFile` |
| `CheckedQueries` | Checked query overloads |
| `LongFileName` | Long names and nested directories |
| `ConfigSaveLoad` | Stage, verify, promote a settings file |
| `Diagnostics` | One-page health report |
| `AbruptRecovery` | Recover from an interrupted write / module reset |
| `AsyncWrite` | Non-blocking submit/poll API |
| `SensorRingLogger` | Batched logging with periodic commits |
| `SetClock` | FAT timestamp clock |
| `PwmFade` | PWM fade on an expansion pin |
| `NeoPixelBlit` | WS2812B strip via the bit-bang engine |
| `BitBangScript` | Timed pin-edge script |
| `ThresholdBitbangAlert` | CSV logging with a module-side strobe |
| `TwoInstances` | Two modules on one caller-owned bus |
| `DualModuleMirror` | Failover between two modules |
| `WebSDModule` | Browser file manager (synchronous API) |
| `WebSDModuleAsync` | Browser file manager (non-blocking API) |
| `WebSDModuleSlim` | Compact browser file manager |

```sh
cd examples/QuickStart
idf.py set-target esp32
idf.py build flash monitor
```

---

## Troubleshooting

| Symptom | Likely cause | Fix |
|---|---|---|
| `begin()` returns false | Wrong pins/address, no common ground, or both supplies connected | Check wiring; scan for `0x6E`; power from 3.3 V **or** 5 V |
| `MICROSDEXP_NO_CARD` | No card inserted | Insert a card; `cardPresent()` reports the state |
| Card not mounted | Unformatted or unmounted card | Call `format(0)` once; use `format(2)` to force exFAT — check `CARD_INFO.mounted` and `fat_type` afterward |
| `TIMEOUT` | Bus too slow for the operation, or the module stopped answering | Lower the clock to 100/400 kHz; check power |
| `OVERFLOW` | Writing faster than the module commits | The library flow-paces; check the card and wiring |
| `OPEN_FAIL` | Bad path or no card | Check the path syntax and `cardPresent()` |
| Short reads or corrupted data | Long or unterminated wiring, missing GND | Shorten wires, common ground, lower the bus clock |
| Strip stays dark | Pin not an output, or wrong data pin | `setPinMode(pin, DIGITAL_OUTPUT)` first; check DIN |
| Last pixels show an old colour | Bus traffic during a frame | Wait a frame time after `showNeoPixels()` |
| Module stuck after malformed traffic | Out-of-order or invalid commands latched the state | **Last resort:** `reboot()`; retrying alone will not clear it |

More detail in the [wiki](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/ports/ESP-IDF/wiki/Home.md), especially
[Status and Polling](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/ports/ESP-IDF/wiki/Status-and-Polling.md) and the
[Direct IÂ²C Guide](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/ports/ESP-IDF/wiki/Direct-I2C-Guide.md).

---

## Raw block mode

This port has no raw-sector API. When the cached capability frame reports raw block mode (`storage_mode == 1`), file, directory, query, format and positioning calls are refused locally with `MICROSDEXP_WRONG_MODE` (`11`) before bus traffic. See the [raw block mode guide](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/docs/raw-block-mode.md) for the mode contract and warnings.

## Version and verification

`ports.json` at the repository root is the authoritative release version for
this port. `i2c_microsd_expansion/idf_component.yml` is the package and
registry manifest synchronized with it by `scripts/validate_versions.py`;
`docs/conf.py` and `CHANGELOG.md` mirror the same number.
`i2c_microsd_expansion/README.md` is a copy of this file for the registry
package, and `scripts/validate_versions.py` keeps the two identical.

Declared minimum: ESP-IDF 5.2, the first release with the `driver/i2c_master.h`
API used here. Tested version: ESP-IDF 5.4.5. Host-side error-path tests
(`tests/host/test_transaction_errors.cpp`, 37 tests covering all 22 shared conformance scenarios) run with a host C++17
compiler against stub headers; see [tests/host/README.md](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/ports/ESP-IDF/tests/host/README.md)
for the command and what they prove. They do not replace an ESP-IDF build or a
bench run with a module.

## Documentation

* API reference and build notes: [docs/index.rst](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/ports/ESP-IDF/docs/index.rst) â
  published at <https://i2c-microsd-expansion-esp-idf.readthedocs.io/>
* Ready-to-run projects: [examples/](https://github.com/syntax1269/I2C-microSD-Expansion/tree/main/ports/ESP-IDF/examples)
* Host tests: [tests/host/README.md](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/ports/ESP-IDF/tests/host/README.md)
* Deeper technical notes: [wiki/Home.md](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/ports/ESP-IDF/wiki/Home.md)

Build the docs locally with:

```sh
pip install -r docs/requirements.txt
sphinx-build -b html docs _build/html
```

---

## Ownership

This port is owned and maintained solely by [syntax1269](https://github.com/syntax1269).

## License

MIT. See [LICENSE](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/ports/ESP-IDF/LICENSE). Not affiliated with the SD Association.


## Ownership and concurrency

Multiple modules at different addresses on one bus are supported with separate driver instances. One active host controller owns each module/address; one active file session and one async operation are allowed per module. Two instances can share a bus, but their independence is state, not concurrency. The library is not reentrant, interrupt-safe or thread-safe and supplies no shared-bus lock: serialize bus access across tasks, never call from an ISR, and do not make concurrent calls on the same instance. See the [central contract](https://github.com/syntax1269/I2C-microSD-Expansion/blob/main/docs/concurrency-and-ownership.md) for the per-port matrix.
